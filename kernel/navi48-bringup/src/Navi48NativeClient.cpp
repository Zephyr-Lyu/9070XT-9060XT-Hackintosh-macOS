//
//  Navi48NativeClient.cpp - see the header. The contract is an internal design note (ABI 1.1 addendum: selectors 9..14, 0.0.603; ABI 1.9: selector 21, the class rename and the uid-88 policy, 0.0.612).
//
// VCN48-BEGIN
#include "amd/vcn_service.h"
// VCN48-END
#include "card_profile.h"   // Amdgpu::tester_desktop()
#include "Navi48NativeClient.hpp"
// VCN55-BEGIN
#include "amd/vcn50.h"
// VCN55-END
#include "Navi48Bringup.hpp"
#include "amd/amdgpu_init.h"
#include "amd/native_s1c.h"
#include "amd/native_open_policy_pure.h"   // The open decision (uid 88 behind navi48-metal-ws=1)
#include "amd/amdgpu_log.h"
#include "dcn/navi48_dcn.hpp"
#include "Navi48MetalNub.hpp"   // (ABI 1.8) selectors 19 / 20; 0.0.656 (G6): registeredAccelerator()
#include "amd/native_disp.h"     // (K1) n48disp_on_ws_client_closed

#include <IOKit/IOLib.h>
#include <libkern/OSAtomic.h>
#include <pexpert/pexpert.h>   // PE_parse_boot_argn (navi48-metal-ws)
#include <sys/kauth.h>        // kauth_cred_get / kauth_cred_getuid: the opening thread's credential
#include <kern/task.h>         // current_task (selector 21: only a thread of the owning task may import)
#include <sys/proc.h>          // (G4) proc_name / proc_selfpid - the opener's executable name for the APP allow-list
#include "amd/native_g4_pure.h"   // kLogPerSec, ws_already_open (g2) via g4
#include "amd/native_appident.h"        // 0.1.165: which program the opener is, beyond its name
#include "amd/native_appident_pure.h"
#include "Navi48AppKey.h"      // (G4) n48a_comm_key (shared with tools/pc/navi48test.c)

#define NCLOG(fmt, ...) AMDGPU_LOG("native-s1c", fmt, ##__VA_ARGS__)

OSDefineMetaClassAndStructors(IOAccelNavi48NativeClient, IOUserClient)

IOReturn IOAccelNavi48NativeClient::create(Navi48Bringup *owner, IOService *attachTo, n48native::policy::Route route, task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties,
                                    IOUserClient **handler) {
	if (!owner || !attachTo || !handler) return kIOReturnBadArgument;
	if (!n48native::policy::route_valid((uint32_t)route)) return kIOReturnBadArgument;
	// (G6) the Navi48Bringup route attaches to the owner itself; the accelerator route attaches to the accelerator the aux kext handed in (start() proves it is the registered one) - never to the owner.
	if (route == n48native::policy::kRouteBringup && static_cast<IOService *>(owner) != attachTo) return kIOReturnBadArgument;
	if (route == n48native::policy::kRouteAccelerator && static_cast<IOService *>(owner) == attachTo) return kIOReturnBadArgument;
	auto *uc = OSTypeAlloc(IOAccelNavi48NativeClient);
	if (!uc) return kIOReturnNoMemory;
	if (!uc->initWithTask(owningTask, securityID, type, properties)) {
		uc->release();
		return kIOReturnNotPrivileged;   // non-root (the contract maps it to -EACCES)
	}
	uc->owner = owner;
	uc->route = route;
	// The gate, exclusivity and the fresh tree. Nothing has been attached yet, so a refusal is a plain release.
	// (G2) the open returns this client's session (slot, id); the WindowServer note is set by the open itself (`hangtest` refuses by name while one is open).
	amdgpu::N1cRef ref { 0u, 0u };
	const IOReturn rc = amdgpu::n1c_open(*owner->bringupContext(), uc->wsSession, &ref, uc->appSession);   // An application may get an extended slot
	if (rc != kIOReturnSuccess) { uc->release(); return rc; }
	uc->sessSlot = ref.slot; uc->sessId = ref.id;
	// (G4) an APP session is marked before the client is returned (no selector can have run yet); if the mark is refused the session is closed again.
	if (uc->appSession) {
		const IOReturn mrc = amdgpu::n1c_mark_app(ref, uc->appKey);
		if (mrc != kIOReturnSuccess) { amdgpu::n1c_close(ref, "app mark refused"); uc->release(); return mrc; }
	}
	uc->opened = true;
	if (!uc->attach(attachTo)) { amdgpu::n1c_close(ref, "attach failed"); uc->opened = false; uc->release(); return kIOReturnInternalError; }
	if (!uc->start(attachTo))  { uc->detach(attachTo); amdgpu::n1c_close(ref, "start failed"); uc->opened = false; uc->release(); return kIOReturnInternalError; }
	*handler = uc;
	return kIOReturnSuccess;
}

// The boot-arg navi48-metal-ws, latched once (0 unset, 1 off, 2 on; n48native::policy::kLatch*). Default OFF: with it absent the open policy below is exactly the old one.
static volatile UInt32 gMetalWsLatch = n48native::policy::kLatchUnset;
void IOAccelNavi48NativeClient::latchBootArgs() {
	uint32_t v = 0;
	bool present = PE_parse_boot_argn("navi48-metal-ws", &v, sizeof(v));
	if (amdgpu::tester_desktop()) { present = true; v = 1u; }   // (981) tester step 4
	(void)OSCompareAndSwap(n48native::policy::kLatchUnset, n48native::policy::latch_value(present, v), &gMetalWsLatch);   // the first writer wins; never re-read
}

bool IOAccelNavi48NativeClient::initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties) {
	if (!super::initWithTask(owningTask, securityID, type, properties)) return false;
	// Root (administrator) as always; ALSO uid 88 (_windowserver) only when boot-arg navi48-metal-ws=1 was latched and no client is open. The decision is
	// n48native::policy::open_decision (pure, host-tested): with the boot-arg absent it is "admit iff administrator", the 0.0.611 policy. IOServiceOpen runs on the caller's
	// thread, so kauth_cred_get() is the opener's credential (its effective uid).
	privileged = false;
	if (gMetalWsLatch == n48native::policy::kLatchUnset) latchBootArgs();
	const bool admin = clientHasPrivilege(securityID, kIOClientPrivilegeAdministrator) == kIOReturnSuccess;
	const uint32_t uid = (uint32_t)kauth_cred_getuid(kauth_cred_get());
	// (G4) the third role. Only an ordinary user (uid >= 501, not root) with BOTH boot-args set is ever looked up: proc_name(proc_selfpid()) (the opener's executable name,
	// Navi48AppKey.h) against the kernel allow-list. With the boot-args off nothing here runs and app_refine hands back open_decision's verdict unchanged.
	const bool appsOn = amdgpu::n1c_apps_enabled();
	bool onAllow = false, struckOut = false;
	if (appsOn && !admin && uid >= n48native::policy::kAppMinUid) {
		char comm[N48A_COMM_MAX + 1] = { 0 };
		proc_name(proc_selfpid(), comm, (int)sizeof comm);   // the p_comm of the opening process (IOServiceOpen runs on its thread); the same pair Navi48Bringup.cpp already uses
		comm[N48A_COMM_MAX] = 0;
		onAllow = amdgpu::n1c_app_allowed(comm, &struckOut);   // Also false for a listed name with 3 strikes (struckOut)
		// macOS's own video services are admitted by name even when the allow-list service has not filled the table (a boot without a
		// confirmed Metal desktop: RX 9060 XT tester with two DisplayPort monitors, 28 Nov 2026 - every browser video fell back to the CPU with
		// VTDecompressionSessionCreate -12907 because "VTDecoderXPCServ" was refused). p_comm is cut at 16 characters.
		// 0.1.165: the built-in names are the SYSTEM's video services, so only the system volume's own copy is admitted by them (a program
		// copied or built under one of these names is not; n1c_ident_builtin_ok is true when the kernel cannot tell where the caller runs from).
		if (!onAllow && !struckOut && (strncmp(comm, "VTDecoderXPCServ", 16) == 0 || strncmp(comm, "VTEncoderXPCServ", 16) == 0) && amdgpu::n1c_ident_builtin_ok(comm)) {
			onAllow = true;
			static volatile UInt32 gVtBuiltinLogged = 0;
			if (gVtBuiltinLogged < 4u && OSIncrementAtomic((volatile SInt32 *)&gVtBuiltinLogged) < 4) NCLOG("app open: \"%s\" admitted by the built-in video service list (0.1.72)", comm);
		}
		appKey = n48a_comm_key(comm);
		// 0.1.165: the name is listed; is this the program the list means? (amd/native_appident_pure.h. Not armed: kUnarmed, the name decides as in
		// 0.1.164 and the session is checked once when the table is armed.) An application opens for ITSELF: a client made for another task is
		// refused, so that "the calling process" below and in externalMethod is always the one that was checked. A refusal is no strike.
		bool identRefused = false;
		if (onAllow) {
			memcpy(appComm, comm, sizeof appComm);
			identVerdict = owningTask == current_task() ? amdgpu::n1c_ident_check(comm, false) : (uint32_t)n48native::ident::kRefused;
			identPending = identVerdict == n48native::ident::kUnarmed;
			if (!n48native::ident::admitted(identVerdict)) { onAllow = false; identRefused = true; }
		}
		static volatile UInt32 gAppOpenLogged = 0;   // the first 64 lines: every Metal-enumerating process probes the bundle's gate once, so a refusal must not flood the log
		if (gAppOpenLogged < 64u && OSIncrementAtomic((volatile SInt32 *)&gAppOpenLogged) < 64) NCLOG("app open: uid %u process \"%s\" key %#llx: %s", uid, comm, (unsigned long long)n48a_comm_key(comm), onAllow ? "on the allow-list" : identRefused ? "REFUSED: the name is on the allow-list, this program is not the one the list means" : struckOut ? "REFUSED: 3 strikes (automatic recoveries blamed on this name this boot)" : "NOT on the allow-list (add it with: navi48test accel appallow add <name>)");
		// 0.1.165: an identity refusal names itself beyond the first 64 lines too (the first 8, then every 1024th), and an admission says what it rests on.
		static uint64_t gIdentRefusedLogged = 0;
		if (identRefused && n48native::g4::wsvram_log(__atomic_fetch_add(&gIdentRefusedLogged, 1ull, __ATOMIC_RELAXED)))
			NCLOG("app open REFUSED: \"%s\" (uid %u) is a listed name, but this program is not signed by a pinned team and does not run from a pinned place or the system volume%s", comm, uid, owningTask == current_task() ? "" : " (it opened for another task)");
		static volatile UInt32 gIdentAdmitLogged = 0;
		if (onAllow && identVerdict != n48native::ident::kUnarmed && gIdentAdmitLogged < 64u && OSIncrementAtomic((volatile SInt32 *)&gIdentAdmitLogged) < 64) NCLOG("app open: \"%s\" identity: %s", comm, n48native::ident::verdict_text(identVerdict));
	}
	const n48native::policy::OpenDecision d = n48native::policy::app_refine(
	    n48native::policy::open_decision(admin, uid, n48native::policy::latch_is_on(gMetalWsLatch),
	                                          n48native::g2::ws_already_open(appsOn, amdgpu::n1c_is_open(), amdgpu::n1c_ws_is_open())), uid, appsOn, onAllow);   // Apps ON = only a WindowServer session blocks a WindowServer open
	if (!d.admit) {
		if (d.reason != n48native::policy::kReasonAppNotAllowed) {   // A not-allow-listed app is logged by the rate-limited "app open" line above
			uint32_t suppressed = 0;   // At most n48native::g4::kLogPerSec of these lines per second (every Metal process of a user session probes the open)
			if (amdgpu::n1c_log_gate(&suppressed)) {
				if (suppressed != 0u) NCLOG("open refused: %u earlier line(s) of this kind were suppressed by the rate limit (%u per second)", suppressed, n48native::g4::kLogPerSec);
				NCLOG("open refused: uid %u, reason: %s", uid, n48native::policy::open_reason_text(d.reason));
			}
		}
		return false;
	}
	NCLOG("open admitted: uid %u, reason: %s", uid, n48native::policy::open_reason_text(d.reason));
	privileged = true;
	adminClient = d.reason == n48native::policy::kReasonAdmin;   // The uid-88 path is NOT an administrator (selector_allowed limits it)
	wsSession = d.reason == n48native::policy::kReasonWindowServer;   // (G2) THIS client's session is WindowServer's (the close-disarm rule keys on it)
	appSession = d.reason == n48native::policy::kReasonApp;           // (G4) THIS client is an allow-listed user application (never ReadRegs / scanout; the 25 % VRAM budget)
	task = owningTask;
	// 0.1.165: an APP client compares the calling task with `task` at every call. The reference keeps that comparison honest after the opener
	// died while another task still holds the connection (the address could otherwise belong to a new task).
	if (appSession && owningTask != nullptr) { task_reference(owningTask); taskHeld = true; }
	return true;
}

void IOAccelNavi48NativeClient::free() {
	if (taskHeld && task != nullptr) { task_deallocate(task); taskHeld = false; }
	super::free();
}

bool IOAccelNavi48NativeClient::start(IOService *provider) {
	// (G6) the provider must be what the route says. Bringup route: the owner (a Navi48Bringup, as before 0.0.656). Accelerator route: the accelerator the aux kext registered with device_open (identity only). Nothing else.
	const bool isOwner = provider != nullptr && provider == static_cast<IOService *>(owner) && OSDynamicCast(Navi48Bringup, provider) != nullptr;
	const bool isAccel = provider != nullptr && provider == Navi48MetalNub::registeredAccelerator();
	if (!n48native::policy::start_provider_ok(route, isOwner, isAccel)) return false;
	return super::start(provider);
}

// Cleanup is idempotent (n1c_close), and runs from every path the contract names: clientClose, clientDied (which calls clientClose) and stop.
void IOAccelNavi48NativeClient::stop(IOService *provider) {
	if (opened) { if (!amdgpu::n1c_dp_pause_closing(amdgpu::N1cRef{ sessSlot, sessId })) n48disp_on_ws_client_closed(wsSession); amdgpu::n1c_unmap_for_close(amdgpu::N1cRef{ sessSlot, sessId }, this); amdgpu::n1c_close(amdgpu::N1cRef{ sessSlot, sessId }, "stop"); opened = false; }   // 0.0.617 (K1); 0.0.627: keyed on THIS session being WindowServer's
	super::stop(provider);
}

IOReturn IOAccelNavi48NativeClient::clientClose() {
	if (opened) { if (!amdgpu::n1c_dp_pause_closing(amdgpu::N1cRef{ sessSlot, sessId })) n48disp_on_ws_client_closed(wsSession); amdgpu::n1c_unmap_for_close(amdgpu::N1cRef{ sessSlot, sessId }, this); amdgpu::n1c_close(amdgpu::N1cRef{ sessSlot, sessId }, "clientClose"); opened = false; terminate(); }   // (K1) the WindowServer client's close disarms an armed display pipe FIRST, with no lock held (0.0.627: keyed on THIS session being WindowServer's)
	return kIOReturnSuccess;
}

IOReturn IOAccelNavi48NativeClient::clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory) {
	if (!memory) return kIOReturnBadArgument;
	*memory = nullptr;
	if (!opened) return kIOReturnNotReady;
	if (appSession && (identRevoked || current_task() != task)) return kIOReturnNotPermitted;   // 0.1.165: the opener's task only, and not after the identity check took the session away
	return amdgpu::n1c_memory_for_handle(amdgpu::N1cRef{ sessSlot, sessId }, (uint32_t)type, options, memory);
}

// Every selector's shape is checked here, exactly: scalar counts, struct input/output sizes, and that nothing arrives out of line.
IOReturn IOAccelNavi48NativeClient::externalMethod(uint32_t selector, IOExternalMethodArguments *args, IOExternalMethodDispatch *dispatch,
                                            OSObject *target, void *reference) {
	(void)dispatch; (void)target; (void)reference;
	if (!args || !opened) return kIOReturnNotReady;
	// 0.1.165 (amd/native_appident_pure.h): an APP session belongs to the process that opened it. Only that task may call (a connection
	// handed to another process is of no use there), a session admitted by name before the identity table was armed is checked once now that
	// it is, and a session admitted by its signature's team ends when the signature stops being valid. WindowServer and root never come here.
	if (appSession) {
		if (current_task() != task) {
			static volatile UInt32 gForeignTaskLogged = 0;
			if (gForeignTaskLogged < 16u && OSIncrementAtomic((volatile SInt32 *)&gForeignTaskLogged) < 16) NCLOG("selector %u refused: the APP session of \"%s\" was called by a task that did not open it", selector, appComm);
			return kIOReturnNotPermitted;
		}
		if (identRevoked) return kIOReturnNotPermitted;
		if (n48native::ident::late_check_due(identPending, amdgpu::n1c_ident_armed())) {
			const uint32_t v = amdgpu::n1c_ident_check(appComm, true);
			if (!n48native::ident::admitted(v)) {
				identRevoked = true;
				amdgpu::n1c_ident_note_revoked(appComm, "it was admitted by name before the identity table was armed and is not the program the list means");
				return kIOReturnNotPermitted;
			}
			if (v != n48native::ident::kUnarmed) { identVerdict = v; identPending = false; }
		} else if (n48native::ident::sig_recheck_due(identVerdict) && !amdgpu::n1c_ident_sig_ok()) {
			identRevoked = true;
			amdgpu::n1c_ident_note_revoked(appComm, "it was admitted by its signature's team and the signature is no longer valid");
			return kIOReturnNotPermitted;
		}
	}
	// (S3 resume) the session door. While the system sleeps and the driver brings the card back, a call waits here.
	struct S3Door { bool in; explicit S3Door(uint32_t id) : in(amdgpu::n1c_s3_enter(id)) {} ~S3Door() { if (in) amdgpu::n1c_s3_leave(); } } door(sessId);
	if (!door.in) return kIOReturnNotReady;
	if (args->structureInputDescriptor != nullptr || args->structureOutputDescriptor != nullptr) return kIOReturnBadArgument;
	const uint32_t sic = args->scalarInputCount, soc = args->scalarOutputCount, sis = args->structureInputSize, sos = args->structureOutputSize;
	const uint64_t *si = args->scalarInput;
	uint64_t *so = args->scalarOutput;
	const amdgpu::N1cRef r { sessSlot, sessId };   // (G2) this client's session, carried by every engine call
	auto shape = [&](uint32_t wantSic, uint32_t wantSoc, uint32_t wantSis, uint32_t wantSos) {
		return sic == wantSic && soc == wantSoc && sis == wantSis && sos == wantSos &&
		       (wantSis == 0 || args->structureInput != nullptr) && (wantSos == 0 || args->structureOutput != nullptr);
	};
// VCN48-BEGIN
	if(selector>=N48V_CREATE&&selector<=N48V_ENCODE){   // REVIEW 955: + ENCODE
		if(!n48vcnrt::enabled())return kIOReturnUnsupported;
		if(current_task()!=task||(!adminClient&&!appSession))return kIOReturnNotPrivileged;
		const uint32_t input=selector==N48V_CREATE?sizeof(n48v_create):selector==N48V_DECODE?sizeof(n48v_decode):selector==N48V_ENCODE?sizeof(n48v_encode):0;
		if(!shape(input?0:1,0,input,sizeof(n48v_reply)))return kIOReturnBadArgument;
		const uint64_t handle=selector==N48V_DECODE?static_cast<const n48v_decode*>(args->structureInput)->handle:selector==N48V_ENCODE?static_cast<const n48v_encode*>(args->structureInput)->handle:input?0:si[0];
// VCN55-BEGIN
        if(n48vcn50::mode2()){
            auto&reply=*static_cast<n48v_reply*>(args->structureOutput);reply={};reply.version=1;
            reply.reason=UINT32_MAX; // distinguishes an early native gate from a service reply
            reply.flags=n48vcn50::replyFlags();
            const auto rc=n48vcn48::native(*owner,r,selector,args->structureInput,handle,&reply);
            if(reply.reason==UINT32_MAX){
                reply.reason=uint32_t(rc==kIOReturnBadArgument?n48vcnrt::Code::Argument:
                    rc==kIOReturnBusy?n48vcnrt::Code::Busy:n48vcnrt::Code::Owner);
                reply.flags=n48vcn50::replyFlags();
            }
            char line[192];
            snprintf(line,sizeof line,"VCN55 selector=%u rc=%08x reason=%u flags=%x session=%u (%s)",
                     selector,unsigned(rc),reply.reason,reply.flags,r.id,n48vcnrt::name(n48vcnrt::Code(reply.reason)));
            owner->setProperty("Navi48,VCNServiceLastReply",line);
            if(selector==N48V_CREATE||selector==N48V_DESTROY){char table[512];strlcpy(table,n48vcn48::sessionTable(),sizeof table);owner->setProperty("Navi48,VCNSessions",table);}   // 0.1.171
            return rc; // preserve native failure semantics and ABI size
        }
// VCN55-END
		const IOReturn vrc=n48vcn48::native(*owner,r,selector,args->structureInput,handle,static_cast<n48v_reply*>(args->structureOutput));
		if(selector==N48V_CREATE||selector==N48V_DESTROY){char table[512];strlcpy(table,n48vcn48::sessionTable(),sizeof table);owner->setProperty("Navi48,VCNSessions",table);}   // 0.1.171: ioreg, no sudo
		return vrc;
	}
// VCN48-END
	// (G6) a client attached to the accelerator reaches the APP selector set (0, 1, 3..8, 21) ONLY, whatever its role: 19 / 20 (the Metal nub publish / withdraw) would terminate its own provider, ReadRegs and the
	// scanout set belong to the Navi48Bringup route. (The checks below still apply on top: this one only narrows.)
	if (!n48native::policy::route_selector_ok(route, selector)) {
		static volatile UInt32 gRouteSelRefusedLogged = 0;
		if (gRouteSelRefusedLogged < 16u && OSIncrementAtomic((volatile SInt32 *)&gRouteSelRefusedLogged) < 16) NCLOG("selector %u refused: not permitted on the accelerator route (APP selector set only)", selector);
		return kIOReturnNotPrivileged;
	}
	// (review item E) a client admitted by the uid-88 rule reaches only selectors 0..14 and 21. An administrator client reaches every selector, as before.
	if (!n48native::policy::selector_allowed(adminClient, selector)) {
		static volatile UInt32 gSelRefusedLogged = 0;
		if (gSelRefusedLogged < 16u && OSIncrementAtomic((volatile SInt32 *)&gSelRefusedLogged) < 16) NCLOG("selector %u refused: not permitted for a uid-88 (non-administrator) client", selector);
		return kIOReturnNotPrivileged;
	}
	// (G4) an APP client reaches only Hello, QueryInfo, BoCreate .. WaitSeq (3..8) and BoImportHost: never ReadRegs, the scanout set or 15..20. (The gate above already let it past 0..14 and 21.)
	if (appSession && !n48native::policy::selector_allowed_for_app(selector)) {
		static volatile UInt32 gAppSelRefusedLogged = 0;
		if (gAppSelRefusedLogged < 16u && OSIncrementAtomic((volatile SInt32 *)&gAppSelRefusedLogged) < 16) NCLOG("selector %u refused: not permitted for an APP (user application) client", selector);
		return kIOReturnNotPrivileged;
	}
	// (diagnostic only, no behaviour change) a selector that takes 20 ms or longer leaves one line in the ring log with its
	// length, when it began (uptime), the calling process and its first two argument words. WaitSeq waits by design and is left out.
	// The first 24 of each selector, then every 32nd. Read with: grep -a 'slow call' /var/log/navi48-blackbox/kernel-*.txt
	// (the call that BEGAN first among overlapping long ones is the one the others waited for).
	struct N48SlowCall {
		uint32_t sel; uint64_t t0, a0, a1;
		N48SlowCall(uint32_t s, uint64_t x, uint64_t y) : sel(s), t0(mach_absolute_time()), a0(x), a1(y) {}
		~N48SlowCall() {
			if (sel == N48N_SEL_WAITSEQ) return;
			uint64_t ns = 0; absolutetime_to_nanoseconds(mach_absolute_time() - t0, &ns);
			if (ns < 20000000ull) return;
			static volatile SInt32 gSlow[32];
			const SInt32 n = OSIncrementAtomic(&gSlow[sel < 32u ? sel : 31u]);
			if (n >= 24 && (n & 31) != 0) return;
			char comm[32] = { 0 }; proc_selfname(comm, (int)sizeof comm);
			uint64_t up = 0; absolutetime_to_nanoseconds(t0, &up);
			NCLOG("slow call: selector %u took %llu ms (began at uptime %llu ms) in %s pid %d; argument words %#llx %#llx; number %d of this selector",
			      sel, (unsigned long long)(ns / 1000000ull), (unsigned long long)(up / 1000000ull), comm, proc_selfpid(), (unsigned long long)a0, (unsigned long long)a1, (int)n + 1);
		}
	};
	const uint64_t *const n48sw = (sis >= 16u && args->structureInput != nullptr) ? static_cast<const uint64_t *>(args->structureInput) : nullptr;
	const N48SlowCall n48slow(selector, n48sw ? n48sw[0] : (sic > 0u ? args->scalarInput[0] : 0ull), n48sw ? n48sw[1] : (sic > 1u ? args->scalarInput[1] : 0ull));
	switch (selector) {
	case N48N_SEL_HELLO:
		if (!shape(2, 4, 0, 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_hello(r, si[0], si[1], so);
	case N48N_SEL_QUERYINFO:
		if (!shape(0, 0, 0, sizeof(n48n_info))) return kIOReturnBadArgument;
		return amdgpu::n1c_query_info(r, static_cast<n48n_info *>(args->structureOutput));
	case N48N_SEL_READREGS: {
		if (sic != 3 || soc != 0 || sis != 0) return kIOReturnBadArgument;
		if (si[1] < 1 || si[1] > 16 || sos != (uint32_t)si[1] * 4u || args->structureOutput == nullptr) return kIOReturnBadArgument;
		return amdgpu::n1c_read_regs(r, si[0], si[1], si[2], static_cast<uint32_t *>(args->structureOutput));
	}
	case N48N_SEL_BOCREATE:
		if (!shape(0, 4, sizeof(n48n_gem_create_in), 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_bo_create(r, static_cast<const n48n_gem_create_in *>(args->structureInput), so);
	case N48N_SEL_BOFREE:
		if (!shape(1, 0, 0, 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_bo_free(r, si[0]);
	case N48N_SEL_GEMVA:
		if (!shape(0, 0, sizeof(n48n_gem_va), 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_gem_va(r, static_cast<const n48n_gem_va *>(args->structureInput));
	case N48N_SEL_CTX:
		if (!shape(0, 0, sizeof(n48n_ctx), sizeof(n48n_ctx))) return kIOReturnBadArgument;
		return amdgpu::n1c_ctx(r, static_cast<const n48n_ctx *>(args->structureInput), static_cast<n48n_ctx *>(args->structureOutput));
	case N48N_SEL_SUBMIT: {
		// 32 + 32*n bytes: the size is checked against num_ibs inside the parser; here only the shape and the ceiling.
		if (sic != 0 || soc != 1 || sos != 0 || sis < 32u + 32u || sis > 32u + 32u * N48N_MAX_IBS || args->structureInput == nullptr)
			return kIOReturnBadArgument;
		return amdgpu::n1c_submit(r, static_cast<const uint8_t *>(args->structureInput), sis, so);
	}
	case N48N_SEL_WAITSEQ:
		if (!shape(3, 3, 0, 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_wait(r, si[0], si[1], so);
	// ---- ABI 1.1: the scanout selectors. bind() arms the display layer (idempotent; it writes no register) - on a native boot no
	// accel verb ever does, so the first scanout call is what binds it.
	case N48N_SEL_SCAN_QUERY:
		if (!shape(0, 0, 0, sizeof(n48n_scan_query))) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_scan_query(r, static_cast<n48n_scan_query *>(args->structureOutput));
	case N48N_SEL_SCAN_ACQUIRE:
		if (!shape(1, 2, 0, 0)) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_scan_acquire(r, si[0], so);
	case N48N_SEL_SCAN_REGISTER:
		if (!shape(0, 2, sizeof(n48n_scan_reg), 0)) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_scan_register(r, static_cast<const n48n_scan_reg *>(args->structureInput), so);
	case N48N_SEL_SCAN_PRESENT:
		if (!shape(2, 3, 0, 0)) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_scan_present(r, si[0], si[1], so);
	case N48N_SEL_SCAN_STATUS:
		if (!shape(0, 0, 0, sizeof(n48n_scan_status))) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_scan_status(r, static_cast<n48n_scan_status *>(args->structureOutput));
	case N48DPF_SELECTOR:
		if (!shape(1, 0, sizeof(n48dpf_request), sizeof(n48dpf_reply))) return kIOReturnBadArgument;
		return amdgpu::n1c_dp_frame_control(r, si[0], static_cast<const n48dpf_request *>(args->structureInput), static_cast<n48dpf_reply *>(args->structureOutput));
	case N48DP_SELECTOR:
		if (!shape(1, 0, sizeof(n48dp_msg), sizeof(n48dp_msg))) return kIOReturnBadArgument;
		return amdgpu::n1c_dp_pause_control(r, si[0], static_cast<const n48dp_msg *>(args->structureInput), static_cast<n48dp_msg *>(args->structureOutput), owner);
	case N48N_SEL_SCAN_RELEASE:
		if (!shape(0, 2, 0, 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_scan_release(r, so);
	// ---- ABI 1.11 (0.0.661, M6 Stage 1b): instance 2 (the monitor B). Same shape rules; the latches, the instance and every refusal are n1c_scanx_*'s own (before any register read).
	case N48N_SEL_SCANX_ACQUIRE: {
		if (!(soc == 4u || soc == 5u) || !shape(2, soc, 0, 0)) return kIOReturnBadArgument;      // ABI 1.12: four output words (1.11) or five (the fifth is the instance's geometry)
		if (n48m6_latched_on() && n48m6flip_latched_on()) (void)n48dcn::bind(owner);   // N1: the display layer is bound only AFTER the latch check, so 'latch off -> nothing touched' is literal
		uint64_t o5[5] = { 0, 0, 0, 0, 0 };
		const IOReturn arc = amdgpu::n1c_scanx_acquire(r, si[0], si[1], o5);
		if (arc == kIOReturnSuccess) for (uint32_t i = 0; i < soc; i++) so[i] = o5[i];      // exactly as many words as the caller's buffer holds
		return arc;
	}
	case N48N_SEL_SCANX_REGISTER:
		if (!shape(1, 2, sizeof(n48n_scan_reg), 0)) return kIOReturnBadArgument;
		if (n48m6_latched_on() && n48m6flip_latched_on()) (void)n48dcn::bind(owner);   // N1: the display layer is bound only AFTER the latch check, so 'latch off -> nothing touched' is literal
		return amdgpu::n1c_scanx_register(r, si[0], static_cast<const n48n_scan_reg *>(args->structureInput), so);
	case N48N_SEL_SCANX_PRESENT:
		if (!shape(3, 3, 0, 0)) return kIOReturnBadArgument;
		if (si[0] == 0ull) { (void)n48dcn::bind(owner); return amdgpu::n1c_scan_slot_format(r, si[1], si[2], so); }   // Instance 0 = the main monitor's slot-format note
		if (n48m6_latched_on() && n48m6flip_latched_on()) (void)n48dcn::bind(owner);   // N1: the display layer is bound only AFTER the latch check, so 'latch off -> nothing touched' is literal
		return amdgpu::n1c_scanx_present(r, si[0], si[1], si[2], so);
	case N48N_SEL_SCANX_STATUS:
		if (!shape(1, 4, 0, sizeof(n48n_scan_status))) return kIOReturnBadArgument;
		if (n48m6_latched_on() && n48m6flip_latched_on()) (void)n48dcn::bind(owner);   // N1: the display layer is bound only AFTER the latch check, so 'latch off -> nothing touched' is literal
		return amdgpu::n1c_scanx_status(r, si[0], static_cast<n48n_scan_status *>(args->structureOutput), so);
	case N48N_SEL_SCANX_RELEASE:
		if (!shape(1, 2, 0, 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_scanx_release(r, si[0], so);
	// ---- ABI 1.2: the DISPCLK/DPPCLK experiment. bind() arms the display layer (idempotent; no register written): the step reads the OTG frame
	// counter through the scanout status code.
	case N48N_SEL_DAL_STEP:
		if (!shape(2, 0, 0, sizeof(n48n_dal_result))) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_dal_step(r, si[0], si[1], static_cast<n48n_dal_result *>(args->structureOutput));
	// ---- ABI 1.3: the timed mode trial. bind() arms the display layer (idempotent; on a native boot it also takes the golden register copy, read-only).
	case N48N_SEL_MODE_TRIAL:
		if (!shape(3, 0, 0, sizeof(n48n_mode_result))) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_mode_trial(r, si[0], si[1], si[2], static_cast<n48n_mode_result *>(args->structureOutput));
	// ---- ABI 1.7: the HELD mode of row 120. bind() as for the trial.
	case N48N_SEL_MODE_HOLD:
		if (!shape(2, 0, 0, sizeof(n48n_mode_result))) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_mode_hold(r, si[0], si[1], static_cast<n48n_mode_result *>(args->structureOutput));
	case N48N_SEL_MODE_RELEASE:
		if (!shape(1, 0, 0, sizeof(n48n_mode_result))) return kIOReturnBadArgument;
		(void)n48dcn::bind(owner);
		return amdgpu::n1c_mode_release(r, si[0], static_cast<n48n_mode_result *>(args->structureOutput));
	// ---- ABI 1.8: the Metal nub (milestone #9, route A). Publish / withdraw a software IOService under Navi48Bringup for the aux accelerator kext to match.
	// No register is written; every gate is n48metal::publish_verdict (amd/native_metal_pure.h).
	case N48N_SEL_METAL_NUB_PUBLISH:
		if (!shape(1, 4, 0, 0)) return kIOReturnBadArgument;
		return Navi48MetalNub::selectorPublish(owner, si[0], so);
	case N48N_SEL_METAL_NUB_WITHDRAW:
		if (!shape(1, 1, 0, 0)) return kIOReturnBadArgument;
		return Navi48MetalNub::selectorWithdraw(si[0], so);
	// ---- ABI 1.9: host-memory import (milestone #11 step 11c). The task is the one this client was opened with (the caller's own address space).
	// ---- roadmap-4k160 0.0.963: the shared VRAM shadows of big IOSurfaces (this session's own BOs only) ----
	case N48N_SEL_SHADOW_BIND:
		// 0.1.164: still seven words (the shipped RADV library passes no other count); with flags bit 2 the upper halves of [3] and [4] carry the token.
		if (!shape(7, 4, 0, 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_shadow_bind(r, si[0], si[1], si[2], si[3], si[4], si[5], si[6], so);
	case N48N_SEL_SHADOW_SEED:
		if (!shape(3, 4, 0, 0)) return kIOReturnBadArgument;
		return amdgpu::n1c_shadow_seed(r, si[0], si[1], si[2], so);
	case N48N_SEL_BO_IMPORT_HOST:
		if (!shape(4, 4, 0, 0)) return kIOReturnBadArgument;
		// (review item B) only a thread of the task this client was opened with may import: the range is read from THAT task's address space.
		if (!n48native::policy::import_caller_ok(current_task(), task)) {
			static volatile UInt32 gImportCallerLogged = 0;
			if (OSCompareAndSwap(0, 1, &gImportCallerLogged)) NCLOG("import refused: the caller is not the task that opened this client (logged once)");
			return kIOReturnNotPermitted;
		}
		return amdgpu::n1c_bo_import_host(r, task, si[0], si[1], si[2], si[3], so);
	default:
		break;
	}
	return kIOReturnBadArgument;   // an unknown selector on the native client: nothing falls through to IOUserClient's dispatch
}
