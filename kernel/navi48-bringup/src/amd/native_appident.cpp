//
//  native_appident.cpp - 0.1.165: the kernel half of the application identity check. The rules, the table and the verb are
//  native_appident_pure.h (host-tested: tests/appident_test.cpp); this file asks the kernel about the calling process and
//  keeps the table.
//
//  THE THREE KERNEL FUNCTIONS. What a process is signed with and where its executable lives are not in the public KPI sets:
//  cs_valid, csproc_get_teamid and proc_getexecutablevnode are exported by the kernel in com.apple.kpi.private only
//  (measured on 25.6.0: the kernel's __LINKINFO,__symbolsets). This kext is linked into the kernel by OpenCore, which resolves
//  a symbol against the kernel's whole export table whatever set it is in: the kext has imported _strnstr and
//  _thread_call_cancel_wait (both in com.apple.kpi.private only) since its first release and is loaded with them.
//  The three are imported WEAK all the same: a kernel that does not have one of them leaves the import unresolved, the kext
//  still loads (it already carries one weak import that no kernel resolves, ____chkstk_darwin), and the check that needs the
//  function is reported as absent (verb o[4]) instead of the driver being left out of the boot. Nothing is called before
//  resolved() said it is there.
//
#include "native_appident.h"
#include "native_appident_pure.h"
#include "native_g4_pure.h"   // wsvram_log: the first 8 lines of a kind, then every 1024th
#include "amdgpu_log.h"

#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <libkern/OSAtomic.h>
#include <libkern/OSKextLib.h>   // gOSKextUnresolved
#include <pexpert/pexpert.h>     // PE_parse_boot_argn
#include <sys/proc.h>            // current_proc
#include <sys/vnode.h>           // vn_getpath, vnode_put
#include <sys/param.h>           // MAXPATHLEN

extern "C" {
extern struct proc *current_proc(void);   // com.apple.kpi.bsd (bsd/sys/proc.h; the kernel SDK's copy does not declare it)
// bsd/sys/codesign.h and bsd/sys/proc_internal.h (not in the kernel SDK's headers). Weak: see the head of this file.
extern int cs_valid(struct proc *p) __attribute__((weak_import));
extern const char *csproc_get_teamid(struct proc *p) __attribute__((weak_import));
extern struct vnode *proc_getexecutablevnode(struct proc *p) __attribute__((weak_import));   // returned with an iocount: vnode_put
}

#define IDLOG(fmt, ...) AMDGPU_LOG("native-s1c", fmt, ##__VA_ARGS__)

namespace amdgpu {
using namespace n48native::ident;

// An unresolved weak import is the address of gOSKextUnresolved under Apple's linker (libkern/OSKextLib.h) and may be 0 under
// another one: both mean "not there".
template <class F> static inline bool resolved(F *f) { return f != nullptr && reinterpret_cast<const void *>(f) != gOSKextUnresolved; }
static bool can_path() { return resolved(&proc_getexecutablevnode); }
static bool can_team() { return resolved(&cs_valid) && resolved(&csproc_get_teamid); }

static State gIdent;                 // under gIdentLock (static: zero at every boot = not armed, both tables empty)
static IOLock *gIdentLock;
static volatile UInt32 gIdentArmed;  // a copy of gIdent.armed for the lock-free question "is there anything to check?"
static volatile UInt32 gIdentSwitch; // boot-arg navi48-appident, latched once: 0 unread, 1 off, 2 on
static uint64_t gIdentCount[kVerdictCount];   // atomics: opens by verdict
static uint64_t gIdentLate, gIdentRevoked;    // atomics: late checks run, sessions taken away

static IOLock *ident_lock() {
    if (gIdentLock == nullptr) {
        IOLock *l = IOLockAlloc();
        if (l != nullptr && !OSCompareAndSwapPtr(nullptr, l, (void *volatile *)&gIdentLock)) IOLockFree(l);
    }
    return gIdentLock;
}
// boot-arg navi48-appident=0 switches the identity check off for the boot: the commit is refused (code 1) and the name decides,
// exactly as in 0.1.164. Absent or anything else: on.
static bool switch_on() {
    UInt32 l = gIdentSwitch;
    if (l == 0u) {
        uint32_t v = 1;
        const bool present = PE_parse_boot_argn("navi48-appident", &v, sizeof(v));
        const UInt32 want = (present && v == 0u) ? 1u : 2u;
        if (OSCompareAndSwap(0u, want, &gIdentSwitch))
            IDLOG("boot-arg navi48-appident %s: the identity check of applications is %s for this boot (it also needs the allow-list service to arm it); kernel functions: executable path %s, signature team %s",
                  present ? (v == 0u ? "=0" : "present") : "absent", want == 2u ? "AVAILABLE" : "OFF (applications are told apart by name only)",
                  can_path() ? "yes" : "NO", can_team() ? "yes" : "NO");
        l = gIdentSwitch;
    }
    return l == 2u;
}

bool n1c_ident_is_verb(uint64_t arg) { return is_ident_op(arg); }
bool n1c_ident_armed() { return __atomic_load_n(&gIdentArmed, __ATOMIC_ACQUIRE) != 0u; }

IOReturn n1c_ident_verb(uint64_t arg, uint64_t *o) {
    IOLock *l = ident_lock();
    if (l == nullptr) return kIOReturnNoMemory;
    const bool on = switch_on();
    IOLockLock(l);
    const bool wasArmed = gIdent.armed; const uint64_t commits = gIdent.commits;
    const uint32_t rc = verb(gIdent, on, can_path(), can_team(), arg, o);
    const bool armed = gIdent.armed; const uint32_t pins = gIdent.tab[gIdent.live].n; const bool committed = gIdent.commits != commits;
    __atomic_store_n(&gIdentArmed, armed ? 1u : 0u, __ATOMIC_RELEASE);
    IOLockUnlock(l);
    o[7] = __atomic_load_n(&gIdentCount[kBySystem], __ATOMIC_RELAXED); o[8] = __atomic_load_n(&gIdentCount[kByTeam], __ATOMIC_RELAXED);
    o[9] = __atomic_load_n(&gIdentCount[kByPath], __ATOMIC_RELAXED);   o[10] = __atomic_load_n(&gIdentCount[kByName], __ATOMIC_RELAXED);
    o[11] = __atomic_load_n(&gIdentCount[kRefused], __ATOMIC_RELAXED); o[12] = __atomic_load_n(&gIdentRevoked, __ATOMIC_RELAXED);
    // One line per commit that arms or changes the size, and per disarm: a fill is two calls per pin and is not logged.
    static uint32_t gLastPins = ~0u;
    if (committed && (!wasArmed || pins != gLastPins)) { gLastPins = pins; IDLOG("appident: ARMED with %u pin(s): a listed name is now admitted only for the program the list means", pins); }
    if (wasArmed && !armed) IDLOG("appident: DISARMED by the allow-list service: applications are told apart by name only");
    return rc == kOk || rc == kExists ? kIOReturnSuccess : rc == kFull ? kIOReturnNoSpace : rc == kOff ? kIOReturnNotPermitted :
           rc == kSequence ? kIOReturnNotReady : rc == kUnsupported ? kIOReturnUnsupported : kIOReturnBadArgument;
}

// What the kernel knows about the calling process. No lock is held: vn_getpath may wait for the file system.
static void gather(const char *comm, Facts *f, bool wantName) {
    memset(f, 0, sizeof(*f));
    struct proc *p = current_proc();
    if (p == nullptr) return;
    if (wantName) f->name = key_of(kKindName, comm, text_len(comm, N48A_COMM_MAX));
    if (can_team() && cs_valid(p) != 0) {
        const char *team = csproc_get_teamid(p);   // points into the signature of the process's own executable: it lives as long as the process, and the process is the caller
        if (team != nullptr && team[0] != 0) { f->team = key_of(kKindTeam, team, text_len(team, 64)); f->teamValid = true; }
    }
    if (can_path()) {
        struct vnode *vp = proc_getexecutablevnode(p);
        if (vp != nullptr) {
            char *buf = static_cast<char *>(IOMalloc(MAXPATHLEN));
            int len = MAXPATHLEN;
            if (buf != nullptr && vn_getpath(vp, buf, &len) == 0) {
                const size_t n = text_len(buf, MAXPATHLEN);
                f->system = system_path(buf, n);
                f->fileIsName = file_is_name(buf, n, comm);
                f->nPath = path_keys(buf, n, f->path, kMaxPathKeys);
            }
            if (buf != nullptr) IOFree(buf, MAXPATHLEN);
            vnode_put(vp);
        }
    }
}

uint32_t n1c_ident_check(const char *comm, bool late) {
    if (!n1c_ident_armed()) return kUnarmed;
    IOLock *l = ident_lock();
    if (l == nullptr) return kUnarmed;
    // The facts live on the heap: forty 16-byte keys would be most of a kilobyte of kernel stack.
    Facts *f = static_cast<Facts *>(IOMalloc(sizeof(Facts)));
    if (f == nullptr) return kUnarmed;   // no memory to check with: the name decides, as before the table was armed
    gather(comm, f, true);
    IOLockLock(l);
    const uint32_t v = decide(gIdent.armed, gIdent.tab[gIdent.live], *f);
    IOLockUnlock(l);
    IOFree(f, sizeof(Facts));
    if (v < kVerdictCount) __atomic_fetch_add(&gIdentCount[v], 1ull, __ATOMIC_RELAXED);
    if (late) __atomic_fetch_add(&gIdentLate, 1ull, __ATOMIC_RELAXED);
    return v;
}

bool n1c_ident_builtin_ok(const char *comm) {
    if (!can_path()) return builtin_ok(false, false);
    Facts *f = static_cast<Facts *>(IOMalloc(sizeof(Facts)));
    if (f == nullptr) return false;
    gather(comm, f, false);
    const bool ok = builtin_ok(true, f->system && f->fileIsName);
    IOFree(f, sizeof(Facts));
    return ok;
}

bool n1c_ident_sig_ok() {
    if (!can_team()) return true;
    struct proc *p = current_proc();
    return p != nullptr && cs_valid(p) != 0;
}

void n1c_ident_note_revoked(const char *comm, const char *why) {
    const uint64_t n = __atomic_fetch_add(&gIdentRevoked, 1ull, __ATOMIC_RELAXED);
    if (n48native::g4::wsvram_log(n)) IDLOG("appident: the session of \"%s\" is closed to further calls: %s (session %llu taken away this boot)", comm, why, (unsigned long long)n + 1ull);
}

}  // namespace amdgpu
