//
//  native_s1c.h - the kernel half of native-stack step S1c (kext 0.0.601): the engine behind the native user client
//  (Navi48NativeClient, type 'N48N'). Contract: an internal design note. Default OFF: nothing here runs unless a client opens,
//  and a client opens only on a native boot (navi48-native=1 accepted) whose S1b self-test reported POSITIVE PASS.
//
//  One client at a time, on VMID 8 (0.0.627: up to four with boot-arg navi48-multisession=1, VMIDs 8..11), with a fresh empty 4-level tree per client. All GPU work goes through the kernel GFX ring (the
//  KGQ) with the ring-safety rules of the contract section 6: a free-space check against the write-back rptr, one client lock, a
//  kext-global ring lock, and a HUNG latch after which memory is leaked instead of freed.
//
// VCN60-BEGIN
#include "vcn60_pure.h"
// VCN60-END
#pragma once
#include <stdint.h>
#include <IOKit/IOReturn.h>
#include <IOKit/IOTypes.h>
#include <mach/mach_types.h>   // task_t (0.0.612: n1c_bo_import_host)

#include "../Navi48NativeABI.h"
#include "../Navi48DpFrame.h"
#include "amdgpu_init.h"
#include "native_s1b.h"
#include "native_s1c_pure.h"

class IOMemoryDescriptor;
class IOService;
struct Navi48DpSnapshotCopyReport;
class IOUserClient;       // N1c_unmap_for_close

namespace amdgpu {

constexpr uint32_t kN1cKextBuild = 664;   // the REAL build: Hello / QueryInfo report it; tests/native_s2a_test.cpp, native_s2_dal_test.cpp and native_s2d_test.cpp pin it to Info.plist so it cannot go stale again

// Legacy-client sites refused once the native VM self-test has touched the GPU (contract 6.2). The legacy ring writers and the pool
// users that share vram_alloc without a lock.
enum N1cLegacySite : uint32_t { kN1cSiteSelfTest = 2, kN1cSiteAllocVRAM = 3, kN1cSiteFreeVRAM = 4, kN1cSiteWriteVRAM = 5 };
// True (refuse, log once per site) when native_s1b_latched(); false otherwise, which is EVERY non-native boot.
bool n1c_refuse_legacy(uint32_t site);

// (GPU-apps G2) the caller's session. The client keeps the reference n1c_open filled in and passes it to every call; a stale reference (its
// session closed, or the slot re-opened by another client: a different id) is refused with NotReady. slot 0..3 = VMID 8..11; id 0 = none.
struct N1cRef { uint32_t slot; uint32_t id; };
// Open: gate checks, exclusivity, and the fresh tree. Returns kIOReturnSuccess, NotReady (gate / S1b / HUNG / device not ready),
// ExclusiveAccess (a client is open; 0.0.627 with boot-arg navi48-multisession=1: no free slot, a G1 test holds the GPU, or a WindowServer open while
// any session is open) or NoMemory. Logs one line per refusal. ws: the caller was admitted by the uid-88 (WindowServer) rule. *out: the session.
IOReturn n1c_open(BringupContext &ctx, bool ws = false, N1cRef *out = nullptr, bool app = false);   // App = the opener was admitted by the allow-list rule (it may get an extended slot)
// Close (clientClose / clientDied / stop): idempotent. `how` names the caller in the log line.
void n1c_close(const N1cRef &ref, const char *how);
bool n1c_is_open();   // any session open
// (S3 resume, native_s1c.cpp at the end) the session door and the two carry-over steps around the resume ladder
bool n1c_s3_enter(uint32_t sessId);
void n1c_s3_hold_old(uint32_t seconds);   // Only the sessions from before the sleep wait, for `seconds`
void n1c_s3_leave();
uint32_t n1c_s3_hold(bool on, uint32_t waitMs);
uint32_t n1c_s3_redirect(bool on);     // The applications' own mappings of visible video memory wait / run again
uint32_t n1c_s3_wait_idle(uint32_t waitMs);   // Queued work finishes before the copy (bounded)
void n1c_s3_pre_ladder();
void n1c_s3_post_ladder();
void n1c_s3_probe_all(const char *when);   // Context registers and root entries of the open sessions, logged
void n1c_s3_owned_ranges(void (*fn)(void *, uint64_t mc, uint64_t bytes, uint32_t kind), void *ctx);   // Kind 0 = page-table block, 1 = visible buffer
// (ABI 1.8) read-only views for the Metal nub's gate. Hello done on the live session / the GPU declared HUNG this boot.
bool n1c_hello_done();
bool n1c_hung();
bool n1c_vram_stats(const DeviceContext &dev, uint64_t &used, uint64_t &available);

// Selector bodies. The caller (the client) has already checked scalar counts and struct sizes EXACTLY. Every one returns NotReady
// until Hello succeeded. Locking is described in the contract: all but QueryInfo / ReadRegs / WaitSeq take the client lock.
IOReturn n1c_hello(const N1cRef &ref, uint64_t clientAbi, uint64_t flags, uint64_t out[4]);
IOReturn n1c_query_info(const N1cRef &ref, n48n_info *out);
IOReturn n1c_read_regs(const N1cRef &ref, uint64_t dwordOff, uint64_t count, uint64_t instance, uint32_t *out);
IOReturn n1c_bo_create(const N1cRef &ref, const n48n_gem_create_in *in, uint64_t out[4]);
IOReturn n1c_bo_free(const N1cRef &ref, uint64_t handle);
// 0.0.612 (ABI 1.9), selector 21: import [hostVa, hostVa + size) of `task`'s address space (the caller's own: the client passes the task it was opened with) as a SYSTEM-memory BO. gpuVa == 0: handle
// only (map later with GemVa MAP); else map at import at gpuVa with the GemVa vm `flags`. out[0] handle [1] size [2] GPU VA mapped (0 if none) [3] N48N_PLACED_HOST_IMPORT. Limits and order: native_hostimport_pure.h.
IOReturn n1c_bo_import_host(const N1cRef &ref, task_t task, uint64_t hostVa, uint64_t size, uint64_t flags, uint64_t gpuVa, uint64_t out[4]);
// (review item A) latch this GPU's PCI BARs (n entries, base + FULL size each, 0 <= n <= 7) once at start; the first call wins, later calls are ignored. With nothing latched every host import is refused.
void n1c_latch_pci_bars(const uint64_t *base, const uint64_t *size, uint32_t n);
// (ReBAR item 5) IOPCIFamily and config space disagree on BAR0 (address, or a BAR0 IOPCIFamily dropped, or the ReBAR size): true makes n1c_open refuse (NotReady). First call wins, like the BAR latch.
void n1c_latch_bar0_conflict(bool conflict);
IOReturn n1c_gem_va(const N1cRef &ref, const n48n_gem_va *in);
// roadmap-4k160 0.0.963 (selectors 48 / 49): the shared VRAM shadows of big IOSurfaces (see native_s1c.cpp above n1c_gem_va).
IOReturn n1c_shadow_bind(const N1cRef &ref, uint64_t handle, uint64_t sid, uint64_t wh, uint64_t bpr, uint64_t pf, uint64_t alloc, uint64_t flags, uint64_t out[4]);
IOReturn n1c_shadow_seed(const N1cRef &ref, uint64_t op, uint64_t handle, uint64_t seed, uint64_t out[4]);
IOReturn n1c_ctx(const N1cRef &ref, const n48n_ctx *in, n48n_ctx *out);
IOReturn n1c_submit(const N1cRef &ref, const uint8_t *in, uint32_t size, uint64_t *seqOut);
IOReturn n1c_wait(const N1cRef &ref, uint64_t target, uint64_t timeoutNs, uint64_t out[3]);
// ---- ABI 1.1 (kext 0.0.603, native S2a): the scanout selectors 9..14. Same shape rules as the selectors above (the client checked counts and
// sizes exactly); all need Hello. Lock order: gCliLock, then the scanout (DCN) lock inside n48dcn::scan*. Contract: NATIVE-S1C-ABI.md, "ABI 1.1 addendum".
IOReturn n1c_scan_query(const N1cRef &ref, n48n_scan_query *out);
IOReturn n1c_scan_acquire(const N1cRef &ref, uint64_t flags, uint64_t out[2]);
IOReturn n1c_scan_register(const N1cRef &ref, const n48n_scan_reg *in, uint64_t out[2]);
IOReturn n1c_scan_present(const N1cRef &ref, uint64_t slot, uint64_t flags, uint64_t out[3]);
IOReturn n1c_scan_slot_format(const N1cRef &ref, uint64_t slot, uint64_t flags, uint64_t out[3]);   // 0.0.997
IOReturn n1c_scan_status(const N1cRef &ref, n48n_scan_status *out);
IOReturn n1c_scan_release(const N1cRef &ref, uint64_t out[2]);
// Private producer pause: disabled until full paired owner/cursor/lifetime qualification.
// Request/resume are kernel-only, no user-controlled mode or hardware operations.
IOReturn n1c_dp_pause_control(const N1cRef &, uint64_t op, const n48dp_msg *, n48dp_msg *, IOService *provider);
IOReturn n1c_dp_pause_request(const N1cRef &, const n48dp_msg *, uint64_t deadlineNs, n48dp_msg *);
IOReturn n1c_dp_pause_resume(const N1cRef &, const n48dp_msg *, n48dp_msg *);
IOReturn n1c_dp_pause_owner(uint32_t generation,N1cRef *,n48dp_msg *);
bool n1c_dp_pause_drained(const N1cRef &,const n48dp_msg &);
// Kernel-only preparation cancellation; no user selector. Never frees pins.
bool n1c_dp_abort_begin(const N1cRef&,const n48dp_msg&,uint32_t lease,uint64_t endUs);
bool n1c_dp_abort_owned(const N1cRef&,const n48dp_msg&,uint32_t lease);
bool n1c_dp_abort_resume(const N1cRef&,const n48dp_msg&,uint32_t lease);
// Kernel-only observation on quiesce failure, never an admission/completion proof.
// Every set bit reports the named condition; validity bits are positive evidence.
enum N1cDpPauseDiagMask : uint32_t {
    kN1cDpDiagSessionValid       = 1u << 0, // reference and Hello still valid
    kN1cDpDiagWindowServer       = 1u << 1,
    kN1cDpDiagTokenValid         = 1u << 2, // epoch/session/generation/request
    kN1cDpDiagGenerationValid    = 1u << 3, // owner generation equals live generation
    kN1cDpDiagAttached           = 1u << 4,
    kN1cDpDiagClosing            = 1u << 5,
    kN1cDpDiagProvider           = 1u << 6,
    kN1cDpDiagRegistrationKnown  = 1u << 7,
    kN1cDpDiagCpuAlias           = 1u << 8,
    kN1cDpDiagHung               = 1u << 9,
    kN1cDpDiagPoisoned           = 1u << 10,
    kN1cDpDiagRecovering         = 1u << 11,
    kN1cDpDiagRecoverySeen       = 1u << 12,
    kN1cDpDiagWbMapped           = 1u << 13,
    kN1cDpDiagWbValid            = 1u << 14, // mapped raw value is not UINT64_MAX
    kN1cDpDiagDrainRequestValid  = 1u << 15,
    kN1cDpDiagScanOwnerMismatch  = 1u << 16, // nonzero scan owner differs from session
    kN1cDpDiagRetained           = 1u << 17
};
struct N1cDpPauseDiag {
    uint32_t phase, fault, mask, liveGeneration;
    uint64_t generation, request, drainRequest, drainSeq, emitted, retired;
};
// CPU memory only, session -> gCliLock; no gate update, allocation, retain or IO.
// False means no live Hello/session snapshot; output is initialized if nonnull.
// WB and global emitted may advance independently: this does not replace drained().
bool n1c_dp_pause_diagnose(const N1cRef &,const n48dp_msg &,N1cDpPauseDiag *);
bool n1c_dp_pause_closing(const N1cRef &);
// Kernel-only primary whole-BO snapshot; unique 1..3 ranges for exactly three
// current slots. Refuses CPU mappings, alias/HDMI overlap and stale ownership.
// Caller must still acquire the separate provider/cursor exclusion and prove
// physical console-aperture disjointness. Does not qualify raw GPU submissions.
struct N1cDpRange { uint64_t mc, bytes; };
IOReturn n1c_dp_protected_ranges(const N1cRef &,const n48dp_msg &,N1cDpRange out[3],uint32_t *count);
// Frozen-main experiment only. This allocation has no BO handle, client PTE or
// mapping descriptor. All states retain it until reboot; there is no free API.
struct N1cDpSnapshot {
    N1cDpRange range; // whole allocator extent (may include trailing padding)
    uint64_t sourceMC, imageBytes, copyNonce, epoch, session, request;
    uint32_t generation, pitch, width, height;
};
IOReturn n1c_dp_snapshot_prepare(const N1cRef &,const n48dp_msg &,uint64_t sourceMC,
                                 uint32_t pitch,uint32_t width,uint32_t height,N1cDpSnapshot *);
IOReturn n1c_dp_snapshot_mark_copy(const N1cRef &,const n48dp_msg &,const N1cDpSnapshot &);
IOReturn n1c_dp_snapshot_seal(const N1cRef &,const n48dp_msg &,const N1cDpSnapshot &,
                            const ::Navi48DpSnapshotCopyReport &);
IOReturn n1c_dp_snapshot_activate(const N1cRef &,const n48dp_msg &,const N1cDpSnapshot &,uint64_t holdToken);
bool n1c_dp_snapshot_healthy(const N1cRef &,const n48dp_msg &,const N1cDpSnapshot &);

// Kernel-private triple pool. Original registrations are cached BEFORE the
// display table is rebound. No slot is represented by a userspace handle/PTE.
struct N1cDpFramePool {
    N1cDpRange range[3];
    uint64_t stagingMC[3],epoch,session,request;
    uint32_t generation,pitch,width,height,initialSlot,reserved;
};
IOReturn n1c_dp_frame_prepare(const N1cRef &,const n48dp_msg &,const N1cDpSnapshot &,N1cDpFramePool *);
// Called only AFTER DCN has prepared/activated the exact private table and both
// halves have latched initialSlot. Keeps pause ACKED; only selector28 can present.
IOReturn n1c_dp_frame_activate(const N1cRef &,const n48dp_msg &,const N1cDpFramePool &,uint64_t holdToken);
bool n1c_dp_frame_healthy(const N1cRef &,const n48dp_msg &,const N1cDpFramePool &);
IOReturn n1c_dp_frame_control(const N1cRef &,uint64_t op,const n48dpf_request *,n48dpf_reply *);
// Internal manual return: Busy means poll outside native/scan locks. No public
// verb, cancellation, storage release or old producer resume is implied.
IOReturn n1c_dp_frame_return_begin(const N1cRef &,const n48dp_msg &,uint64_t deadlineNs);
bool n1c_dp_frame_return_owned(const N1cRef &,const n48dp_msg &);
IOReturn n1c_dp_frame_return_resume(const N1cRef&,const n48dp_msg&);
IOReturn n1c_dp_round_rearm(const N1cRef&);   // roadmap-4k160 827: forget a finished round, keep its three buffers for the next
bool n1c_dp_frame_return_ready(const N1cRef&,const n48dp_msg&);

// Kernel-only cursor reservation. Four immutable64KiB image slots, never
// exposed as BO, PTE or user mapping; retained for the boot on every outcome.
struct N1cDpCursorStorage {N1cDpRange range;uint64_t epoch,session,request;uint32_t generation,reserved;};
IOReturn n1c_dp_cursor_prepare(const N1cRef &,const n48dp_msg &,N1cDpCursorStorage *);
bool n1c_dp_cursor_upload(const N1cRef &,const n48dp_msg &,const N1cDpCursorStorage &,unsigned set,const uint32_t *twoImages);
IOReturn n1c_d2cur_storage(uint64_t *mc);                        // The second display's two cursor slots (retained for the boot)
bool n1c_d2cur_upload(unsigned slot,const uint32_t *image16384);  // One 128 x 128 image into slot 0 / 1, read back

// ---- ABI 1.11 (0.0.661, M6 Stage 1b) + 1.12 (0.0.662, M6 Stage 2): selectors 22..26, instance 2 (the monitor B) or - with navi48-m6flip1 - 1 (the monitor A). inst must be one of them. Unsupported with navi48-m6 / navi48-m6flip OFF; Contract: NATIVE-S7-MULTIMON.md "Q2: Stage 1b build contract".
IOReturn n1c_scanx_acquire(const N1cRef &ref, uint64_t inst, uint64_t flags, uint64_t out[5]);   // Out[4] = the instance's geometry (w | h << 16 | pitch_px << 32); the client copies as many words as the caller asked for (4 or 5)
IOReturn n1c_scanx_register(const N1cRef &ref, uint64_t inst, const n48n_scan_reg *in, uint64_t out[2]);
IOReturn n1c_scanx_present(const N1cRef &ref, uint64_t inst, uint64_t slot, uint64_t flags, uint64_t out[3]);
IOReturn n1c_scanx_status(const N1cRef &ref, uint64_t inst, n48n_scan_status *out, uint64_t sout[4]);
IOReturn n1c_scanx_release(const N1cRef &ref, uint64_t inst, uint64_t out[2]);
// ---- ABI 1.2 (kext 0.0.604, native S2-DISPCLK): selector 15. Runs one named experiment step of an internal design note (1 E1b, 2 E2, 3 E3, 4 E4)
// against the DAL mailbox (smu_dal.cpp) and fills *out. BadArgument for a step outside 1..4 or non-zero flags, NotReady until Hello; otherwise
// Success with the verdict inside *out (DENIED when the gate, the navi48-dalsmc level, the order, the latch or a concurrent step refuses it).
// The client lock is NOT held while the step runs (it sleeps for up to ~65 s): a busy flag refuses a second concurrent step.
IOReturn n1c_dal_step(const N1cRef &ref, uint64_t step, uint64_t flags, n48n_dal_result *out);
// ---- ABI 1.3 (kext 0.0.605, native S2d): selector 16. Runs one timed mode trial (row 50 or 120, dwell in ms) through n48dcn::modeTrial and fills *out (n48n_mode_result).
// BadArgument for non-zero flags or a null out, NotReady until Hello; otherwise Success with the verdict inside *out (DENIED when nothing was written). The client lock is NOT held
// while the trial runs (it sleeps for up to dwell + ~12 s); the trial's own busy flag refuses a second one.
IOReturn n1c_mode_hold(const N1cRef &ref, uint64_t maxMs, uint64_t flags, n48n_mode_result *out);   // (ABI 1.7) the row-120 HELD mode; returns with the mode UP (or the trial's ordinary verdict)
IOReturn n1c_mode_release(const N1cRef &ref, uint64_t flags, n48n_mode_result *out);                // (ABI 1.7) end the hold, wait, the final result
IOReturn n1c_mode_trial(const N1cRef &ref, uint64_t row, uint64_t dwellMs, uint64_t flags, n48n_mode_result *out);   // (ABI 1.4) flags = N48N_MODE_TF_*, the result is 512 B
// clientMemoryForType(type = BO handle): the +1 descriptor to map, or NotFound / NotPermitted.
IOReturn n1c_memory_for_handle(const N1cRef &ref, uint32_t handle, IOOptionBits *options, IOMemoryDescriptor **memory);

// ---- 0.0.635 (multi-monitor stages M4c / M4d, `accel disp2 plane 2`): the monitor B plane's two scanout buffers; 0.0.655: ONE PAIR PER INSTANCE (inst 1 = the monitor A's `disp2 plane 1`, inst 2 = the monitor B's). Allocated from the visible pool (vram_alloc) UNDER THE NATIVE
// CLIENT LOCK gCliLock, which is the lock every other user of the shared pools holds (lock order: gCliLock, then the display lock). `bytes` each, 64 KiB aligned (a multiple of 64 KiB: the monitor A's is 127 x 64 KiB = 8,323,072, the monitor B's 225 x 64 KiB),
// inside the BAR0 aperture (offset + size <= bar0Size). mc[k] = the MC address, off[k] = the BAR0 byte offset (0-based). At most ONE pair per instance is held: a second alloc for the same instance while held is refused (kIOReturnExclusiveAccess); the
// other instance's pair (held or pinned) never blocks it. Free gives BOTH back (the caller does it only after the instance's HUBP clock reads off); with none held it is a no-op. Neither touches a register or any memory.
IOReturn n1c_d2_alloc(BringupContext &ctx, uint32_t inst, uint64_t bytes, uint64_t mc[2], uint64_t off[2]);
void n1c_d2_free(uint32_t inst);
// (M5, `accel disp2 fbhold 2`) pin the pair for the rest of the boot (the framebuffer scans A, WindowServer maps it). pin: under gCliLock, true only when the allocator holds exactly mc[0] / mc[1] for that instance and nothing was pinned yet. While
// pinned n1c_d2_free is a LOGGED NO-OP (nothing returns to the allocator; the pair stays held, so a second alloc is refused as before). There is no unpin: a reboot is the release. 0.0.655: per instance.
bool n1c_d2_pin(uint32_t inst, const uint64_t mc[2]);
bool n1c_d2_pinned(uint32_t inst);
// VCN55-BEGIN
uint32_t vcn55ScanOwner(); // atomic identity only; never a client/scan lock
// VCN60-BEGIN
bool vcn60PresentationOwner(const N1cRef&,const n48dp_msg&,n48vcn60::Failure&);
// VCN60-END
bool vcn55PresentationOwner(const N1cRef&,const n48dp_msg&);
// VCN55-END

// ---- 0.0.623: GPU-apps stage G1, hang recovery (native_g1_pure.h). DEFAULT OFF: boot-arg navi48-g1=1, latched once. -------------------------
bool n1c_g1_latched_on();
// The uid-88 (WindowServer) note is now set by n1c_open itself (its `ws` argument) and cleared by that session's close (0.0.623-0.0.626: n1c_note_ws_session).
// accel actions 100 hangtest / 101 hangrecover / 102 hangstat. `o` receives n48native::g1::kOutN (13) scalars; o[0] is the verdict code.
IOReturn n1c_g1_verb(uint32_t action, uint64_t arg, BringupContext &ctx, uint64_t *o);

// ---- 0.0.627: GPU-apps stage G2, several sessions (native_g2_pure.h). DEFAULT OFF: boot-arg navi48-multisession=1, latched once. -------------------
bool n1c_multi_latched_on();
// accel action 103 `sessstat <page>`: page 0..3 one session slot (VMID 8..11), 4 the global page. `o` receives n48native::g2::kOutN (13) scalars; read-only.
IOReturn n1c_g2_stat(uint64_t page, uint64_t *o);
void n1c_fence_wake();   // (C3c-2) the EOP interrupt wakes the waits napping in wait_relax
void n1c_vm_fault(uint8_t client, uint8_t vmid, uint8_t vmidSrc, uint32_t d0, uint32_t d1);
void n1c_userq_eop(uint8_t ringId, uint32_t d0);   // (C5 / K1) an end-of-pipe entry, counted for the user-queue experiment while it runs
   // (C3d) an IH fault entry, charged to its session

// ---- 0.0.640: GPU-apps stage G4, ordinary user applications (native_g4_pure.h). DEFAULT OFF: boot-args navi48-apps=1 AND navi48-multisession=1, each latched once. -----------------
bool n1c_apps_enabled();                       // both latches ON
void n1c_set_quar_narrow(bool narrow);         // NVRAM navi48-quarnarrow=1 = the narrow quarantine; set before any session opens
// Is the process called `comm` (proc_selfname of the opener) on the kernel allow-list? false whenever the role is disabled. The list is empty at every boot and changes only through accel 104.
// roadmap-4k160 895: keys of the allow-list given at the start of the boot (NVRAM navi48-applist, amd/n48_applist_pure.h). Returns how many are on the list afterwards.
uint32_t n1c_app_allow_preload(const uint64_t *keys, uint32_t n);
bool n1c_app_allowed(const char *comm, bool *struckOut);   // *struckOut = listed but out of strikes (3 recoveries blamed on that name this boot)
// Mark the session `ref` (just returned by n1c_open) as an APP session: it then refuses ReadRegs and the scanout / mode / DAL calls by itself. NotPermitted when the role is disabled.
// `key` = the opener's executable-name key (the strike count's key).
IOReturn n1c_mark_app(const N1cRef &ref, uint64_t key);
bool n1c_ws_is_open();
bool n1c_ws_active();                          // true while a WindowServer session is open and has not entered close teardown
bool n1c_ws_ever_opened();                     // roadmap-4k160: a WindowServer native session was opened at least once this boot                          // 0.0.641: a WindowServer session is open (apps ON: the open policy's alreadyOpen input)
void n1c_note_system_shutdown();               // latched on kIOMessageSystemWillPowerOff / kIOMessageSystemWillRestart
bool n1c_system_shutting_down();
// The client class calls this BEFORE n1c_close (apps ON only; a no-op otherwise): remove the CPU mappings IOUserClient still holds for the session's visible-VRAM BOs.
void n1c_unmap_for_close(const N1cRef &ref, IOUserClient *uc);
bool n1c_log_gate(uint32_t *suppressed);        // Rate limit for the "open refused" log line (true = log it; *suppressed = lines dropped in the last window)
// accel action 104 `appallow <add|remove|list|strikes>`: root-only (the legacy user client), exists only with the role enabled. `o` receives n48native::g4::kOutN (13) scalars; o[0] is the code.
IOReturn n1c_app_verb(uint64_t arg, uint64_t *o);

// ---- 0.0.650: GPU-apps stage G5 Stage 1, the application credit (native_g5_pure.h). DEFAULT OFF: boot-arg navi48-g5=1 AND navi48-multisession=1, latched once. -----------------
bool n1c_g5_latched_on();                       // both latches ON
// accel action 103 `sessstat 5`: the G5 page (exists only with G5 ON). `o` receives n48native::g2::kOutN (13) scalars; read-only.
IOReturn n1c_g5_stat(uint64_t *o);

} // namespace amdgpu
