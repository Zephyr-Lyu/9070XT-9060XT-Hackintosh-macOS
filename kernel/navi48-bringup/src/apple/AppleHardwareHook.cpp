//
//  AppleHardwareHook.cpp — see the header.
//
#include "AppleHardwareHook.hpp"
#include "../amd/n48log.h"
#include "../amd/n48cap.h"    // 0.0.282: the binary capture ring
#include "../amd/amdgpu_gmc.h"   // amdgpu::kVramHiTailReserve — see
#include "../dcn/navi48_dcn.hpp"
extern void navi48_note_external_vram_mapping(); // retained aliases block DP ownership for this boot
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOService.h>          //: locate Apple's accelerator
#include <IOKit/IORegistryEntry.h>    //        via the service plane
#include <IOKit/IODeviceTreeSupport.h> // 918: gIODTPlane (the ARV watch's NVRAM breadcrumb)
#include <pexpert/pexpert.h>
#include <kern/thread.h>            // kernel_thread_start - see hw_hook_kiq_stamp
#include <kern/clock.h>             // clock_get_uptime - the boot chain's step timings
#include <mach/mach_time.h>         // build 0.0.551: mach_absolute_time - the copy-guard wait's wall-clock cap
#include <sys/proc.h>               // 0.0.268: proc_selfpid/proc_selfname for attribution
#include "Navi48Ttl.hpp"
#include "Navi48AccelPeer.hpp"     // 0.0.368: navi48_peer_reset_replay_keys - RULE E1's reset-and-replay evidence
#include "xlat12.h"                 // renderxlat: the gfx10.3 -> gfx12 render-state translator
#include "xlat12_ib.h"              //: the IB-level driver (census / blank / translate)
#include "xlat12_headless.h"        // 0.0.369: the setup-half recogniser, BEHIND gXdHeadless (OFF by default)
#include "gfx_ramtop.h"             // 0.0.386: the host-page range guard's bound, from the EFI memory map
#include "arv_watch_pure.h"         // 918: the ARV watch's decisions
#include "gfx_neuter.h"             // 0.0.278: the GFX neuter's one-dword rewrite
#include "display_pipe_guard.h"     // 0.0.286: the display-pipe safety core's WRITE_DATA guard (host-tested)
#include "gfx_capture_scan.h"       // 0.0.282: what a GFX IB points at, for the source capture (host-tested)
#include "gfx_probe_plan.h"         // 0.0.283: the copy-back probe's target choice (host-tested)
#include "gfx_xlat_verdict.h"       // 0.0.282: the order of the blocking reasons over one frame (host-tested)
#include "gfx_src_decide.h"         // step 3: program identification, verdict -> action, per-pid/per-key tally (host-tested)
#include "gfx_reloc.h"              //: the vertex-relocation arena in the ring region we own (host-tested)
#include "gfx_commit.h"             // 0.0.352: X1 - the COMMIT gate over an in-place IB rewrite and its read-back (host-tested)
#include "gfx_fillset.h"            // 0.0.404 (a items 1-7,b): the first-shot FILL-SET RESERVATION's pure state
#include "gfx_fs85.h"               // build 0.0.530 (an internal design note): switch 85 SOURCE FILLS (S1 twin, S2, S3)
                                    // machine - the switch, the expiry, the one report format (host-tested,
                                    // tests/gfx_fillset_test.cpp). The kext half is below, behind `accel gfxneuter 33`,
                                    // OFF BY DEFAULT AND OFF AT BOOT
#include "gfx_lutfill.h"            // 0.0.401: the identity LUT's pure parts - the slot-4 decode,
                                    // the extent/page bookkeeping, the FPU-free identity ramp and the ONE report format
                                    // (host-tested, tests/gfx_lutfill_test.cpp). The kext half is below, behind
                                    // `accel gfxneuter 32 | M << 8`, OFF BY DEFAULT AND OFF AT BOOT
#include "gfx_dep.h"                // 0.0.353: X9 - the frame-to-frame dependency the per-frame ladder cannot see (host-tested)
#include "gfx_cp_build.h"           // 0.0.393: the consumer list's three loops, ONE copy the kext and its test share
#include "gfx_memdst.h"             // R1 (an internal design note Q2): the memory-destination rung, over the final candidate
#include "gfx_e1.h"                 // 0.0.368: RULE E1 - the ONE arm-time ring history that may let EARLY go live (host-tested)
#include "gfx_forgive.h"            // 0.0.372: X9-F - the ONE pre-baseline dropped-write forgiveness (host-tested, DEFAULT OFF)
#include "gfx_keystone.h"           // 0.0.373: X10 - may the root keystone be armed for THIS committing frame, and
                                    // may the frame then run (host-tested; inert unless COMMIT is armed)
#include "gfx_flightring.h"         // C5 part 1 (an internal design note Q1): the flight ring replacing the single
                                    // kstone flight record (host-tested with planted defects; inert while nothing has
                                    // spent a shot this boot - a zero-initialised ring is 16 FREE entries)
#include "gfx_fence828.h"           // 0.0.377: the ONE-DWORD un-NOP of Apple's own buried end-of-pipe
                                    // RELEASE_MEM (host-tested with planted defects; inert unless COMMIT is armed AND
                                    // `accel gfxneuter 16 | 1 << 8` was thrown this boot)
#include "shadercache.h"            // milestone 3: the hash-keyed gfx1201 shader cache the decision looks programs up in
#include "xlat12_desc.h"            //: gfx10.3 -> gfx12 image/sampler descriptors (generated by tools/gen-desc-xlat.py)
#include "rootwrite_guards.h"       // 0.0.250: the G1..G6 refusal predicate for increment (iii)'s root PDE write.
                                    // Deliberately a pure, dependency-free header so tests/rootwrite_guards_test.cpp
                                    // compiles the IDENTICAL code and can drive every guard through its REFUSAL path -
                                    // G1/G2/G3 fail silently and off-target, so a passing hardware run cannot prove them.

#include "ctx_latch.h"               // the context latch (notes/M4-CONTEXT-LATCH.md): pure, tests/ctx_latch_test.cpp
#include "sdma_drain_xlat.h"         // 0.0.269: the PTEPDE/GCVM translation, shared by xlatregs and the drain;
                                    // pure, so tests/sdma_drain_xlat_test.cpp compiles the identical code
#include "gfx_desc_port.h"           // M4-DESC-KEXT-PORT: the descriptor path's snapshot read and producer ledger (host-tested)
#include "ws_resprov.h"              // : the residency copy as a provenance source, and its gfx10 -> gfx12 re-tile
#include "gfx_rpunmapq.h"            // build 0.0.453 item 6: the busy-lock unmap queue, race-free (host-tested,
                                    // tests/gfx_rpunmapq_test.cpp with real concurrent threads). Pure C11 atomics; no
                                    // register, no I/O, no gXdLock.
#include "ws_ident.h"                // 0.0.362: WindowServer's identity by the OWNER of its VM context (host-tested,
                                    // tests/ws_ident_test.cpp) - replaces every "VMID 2 is WindowServer" assumption
#include "ws_valid.h"                // M4-WS-VMID-VALID: the VALID bit of WindowServer's page-table base, at COMMIT only (host-tested,
                                    // tests/ws_valid_test.cpp)
#include "f3_reader.h"               // 0.0.363: F3's full-coverage writer reader and the per-frame key/time line (host-tested,
                                    // tests/f3_reader_test.cpp) - READ-ONLY, log lines only
#include "gfx_classa.h"              // 0.0.385: the class-A instrument - the carve fill's dword, the register
                                    // table (every offset asserted against gc_12_0_0_offset.h by tests/gfx_classa_test.cpp)
                                    // and the two match rules. Pure arithmetic: no read, no write, no register in it
#include "gfx_ringidle.h"            // 0.0.387 (arm14): the idle-time ring write's table, its
                                    // value derivation from d_rings' own expressions, its fail-closed idle ladder and
                                    // its log formats (host-tested, tests/gfx_ringidle_test.cpp). Pure arithmetic:
                                    // no read, no write and no register access in it. DEFAULT OFF - it acts only
                                    // when `accel gfxneuter 26 | 1 << 8` asks, and at most once per boot
#include "gfx_rasterarm.h"           // 0.0.389 (notes 880 H6, 881): GAP 1 - the raster/CB delta and RSRC3_GS on the ARMED
                                    // path, behind `accel gfxneuter 27 | M << 8`, OFF BY DEFAULT (host-tested,
                                    // tests/gfx_rasterarm_test.cpp). Two pure functions over one flag: no read, no
                                    // write, no register access, and OFF it is 0.0.388's armed path dword for dword
#include "gfx_tgtsample.h"           // 0.0.386: the COMMIT-gate BEFORE/AFTER sample of the committed frame's own colour
                                    // target - geometry, row digest, diff, verdict and the two take-rules (host-tested,
                                    // tests/gfx_tgtsample_test.cpp). ZERO write primitives; DEFAULT OFF
#include "gfx_mib.h"                // 0.0.421 (MIB-COMMIT B10): MIB-0 - the READ-ONLY census of a frame's
                                    // IBs and of the committing path, active with EVERY switch off. Pure classifier +
                                    // one report format, host-tested (tests/gfx_mib_test.cpp). Changes no byte.
#include "gfx_unitdefer.h"          // build 0.0.506: switch 70, the deferred room retry - pure,
                                    // host-tested (tests/gfx_mib_units_checks.h checks506). DEFAULT OFF
#include "gfx_mibseg.h"             // 0.0.446: the `mibseg:` per-segment status counter for nib >= 2
                                    // frames - pure buckets + report formats, host-tested (gfx_mib_test.cpp, and
                                    // gfx_dep_test.cpp over F48's real segments). Read-only; changes no byte.
#include "gfx_mmprio.h"             // 0.0.433 (an internal design note): MM-window priority for the
                                    // policy pass - pure nesting/yield/bound decisions and the `mmprio:` report format,
                                    // host-tested (tests/gfx_mmprio_test.cpp). The live state is Navi48Bringup.cpp's.
#include "gfx_pgmid.h"              // 0.0.434 (an internal design note Part 1): program-identity
                                    // cost - the head-first `n48_pgm_need` and the always-on `pgmid:` report format,
                                    // host-tested (tests/gfx_pgmid_test.cpp). The live state is declared beside
                                    // gfxsrc_pgm_profile, which is the only caller.
#include "gfx_heapgen.h"            // build 0.0.495: switch 62, the shader-heap copy / substitution race
#include "gfx_clock88.h"            // build 0.0.512 Part B: the clock's source, instrumentation only
#include "gfx_cycle515.h"           // build 0.0.515: Part A's would-gate counters (A2 NOT built) and
                                    // Part B's per-row elision counters for COMMITTED frames - read-only, host-tested
                                    // (tests/gfx_cycle515_test.cpp over run10u)
#include "gfx_present73.h"          // build 0.0.516: switch 73, hold a present whose plane's last
                                    // P did not commit (tests/gfx_present73_test.cpp over run10u's P sequence)
#include "gfx_walknop75.h"          // build 0.0.519: switch 75, a flight NOPed at the ring walk retires at once
                                    // (tests/gfx_walknop75_test.cpp over run10w's token seq 3)
#include "gfx_subst_pool.h"         // build 0.0.484 (an internal design note Q2 K1-K7): the program and image limits
                                    // (gfx_subst_caps.h, with their static_asserts), the program read, the "is this
                                    // OURS" byte compare and the recognition pool's build - host-tested
                                    // (tests/gfx_pgmid_test.cpp, tests/sc_census_test.cpp)
#include "hybrid_policy.h"          // build 0.0.503 (HYBRID.md H1): switch 68's mid-arm guard (n48_hy_switch_refused)
#include "gfx_spill.h"              // build 0.0.522: switch 76, the kext spill tier's slice table
#include "gfx_rnforgive.h"          // build 0.0.523: switch 77, the ring-neuter forgiveness (pure half)
#include "gfx_cgredo.h"             // build 0.0.523: switch 78, the copy-guard redo's undo (pure half)
#include "gfx_t0src.h"             // build 0.0.524 (an internal design note): switch 79, S's texture-0 source (read-only)
#include "gfx_cycle80.h"            // build 0.0.525 (an internal design note): switch 80, cycle completeness
#include "gfx_p86.h"               // build 0.0.531: switch 86, the present-time retirement re-check
#include "gfx_p87.h"               // build 0.0.531 item 4b: switch 87, the text-element instrument
#include "gfx_p94.h"               // build 0.0.538: switch 94, present-time promotion without gXdLock
#include "gfx_p95.h"               // build 0.0.538: switch 95, replay a held present
#include "gfx_late540.h"            // build 0.0.540 item 6: late-phase evidence (capture window, gate reason, segment)
#include "gfx_wo99.h"               // build 0.0.541 item 6: switch 99, the witness-overflow relaxation's switch and instruments
#include "gfx_r5win104.h"           // build 0.0.547 ( fix (1)): switch 104, the R5' BLIND window and the first-BLIND line (pure)
#include "gfx_rectfb105.h"          // build 0.0.547 ( fix (3)): switch 105, a RECTLIST fallback never commits as a triangle (pure)
#include "gfx_hm100.h"              // build 0.0.543 item A: switch 100, the per-call host-page map cache (pure)
#include "gfx_stale103.h"           // build 0.0.544 ( item (1)): switch 103, the stale-input gate and the interaction instruments (pure)
#include "gfx_ks81.h"               // build 0.0.526: the marker window timed; switch 81 (flip kept, M3, M4)
#include "gfx_ks90.h"               // build 0.0.534: switch 90, the expiry check defers on a busy gXdLock
#include "gfx_rv92.h"               // build 0.0.536: switch 92, the RectPosTexFast_VS v3 image (N48_RV92_*)
#include "gfx_lut107.h"             // build 0.0.550: switch 107, the LUT learn retries; plane fails closed without a LUT
#include "gfx_cgw108.h"             // build 0.0.550: switch 108, the copy-guard wait under switch 37
#include "gfx_bb552.h"              // build 0.0.552 ( PLAN (2)/(3)): switch 109 (the resprov table's capacity), switch 110 (the AN row)
#include "gfx_lutidx111.h"          // build 0.0.553: switch 111, the LUT learn reads the heap entry the draw names (pure)
#include "gfx_admit112.h"           // build 0.0.554 (ADMIT-STALE-112.md): switch 112, admit stale (pure: the EVER ledger, the decision, the lines)
#include "gfx_r3hit.h"              // build 0.0.550: the R3 hazard-hit line and the namer identity (log-only)
                                    // (tests/gfx_cycle80_test.cpp over run11c's real sequence)
                                    // (tests/gfx_spill_test.cpp)

#define HWLOG(fmt, ...) ::amdgpu::n48_logf("AppleHardwareHook: " fmt "\n", ##__VA_ARGS__)

namespace n48 {

// build 0.0.541 (switch 98, gfx_wc98.h): a remap's bracket (hook_unmapVA, hook_mapVA). The generation and the in-flight count
// move at the call's entry and at EVERY return (RAII). Moving them only ever invalidates switch 98's cache.
static void wc98_ws_gen_note();   // build 0.0.541: defined beside gWs (under gWsLock at every caller)
template <uint32_t In, uint32_t Out> struct Wc98Remap {
    Wc98Remap() { n48_wc_enter(&gN48WcGen, In); }
    ~Wc98Remap() { n48_wc_leave(&gN48WcGen, Out); }
    Wc98Remap(const Wc98Remap &) = delete;
    Wc98Remap &operator=(const Wc98Remap &) = delete;
};

// Measured from com.apple.kext.AMDRadeonX6000, Tahoe 26.6.2.
//
// The accelerator personality instantiates AMDNavi21GraphicsAccelerator, whose
// newHWInterface allocates an AMDNavi21Hardware — a 265-slot vtable.
static constexpr unsigned kHwVtableSlots   = 265;
static constexpr unsigned kFlushHdpSlot    = 62;   // 0x1f0  GFX10Hardware::flushHDPCache()
static constexpr unsigned kGetVmmSlot      = 93;   // 0x2e8  returns this->0x380
static constexpr unsigned kHwAnchorA       = 88;   // both anchors live in X6000's own __text
static constexpr long     kHwDeltaFlushToA = -0x22c9c;
static constexpr unsigned kHwAnchorB       = 84;   // Hardware::isDeviceValid()
static constexpr long     kHwDeltaFlushToB = 0x3edc;
static constexpr uintptr_t kFlushHdpPageOff = 0x5b0;

// AMDHardware::registerChannel(IAMDHWChannel*) — vtable slot 102 (byte 0x330).
//
// THE WINDOW. Traced on hardware: all 25 channels are registered at
// 9661 ms and the one and only submitCommandBuffer lands at 9694 ms — an 11 ms
// window. Enabling the rings on demand at ~43 s is ~33 s too late, so every
// submit has already bailed. Apple would normally enable them itself via
// powerUp -> powerUpHWEngines -> startHWEngines, but NOTHING in that chain ever
// runs (measured two independent ways: fbt counts of 0 on every override with a
// positive control that fired, and Hardware->0x30f == 0, the flag powerUp sets).
//
// Our hooks install ~7.5 ms BEFORE the first registration, so hooking this slot
// puts the enable inside the window.
//
// Slot verified in the LIVE class's table, not the base: the object is a
// Navi21Hardware, whose slot 62 decodes to page 0x5b0 — matching the
// kFlushHdpPageOff this file already checks on hardware — while the base
// AMDHardware table holds a different function there. In both tables slot 102 is
// registerChannel @0xbe2c822 and slot 101 is getHWChannel(int) @0xbe2c810, so it
// is not overridden and the anchor geometry is stable.
static constexpr unsigned  kRegisterChannelSlot  = 102;  // byte 0x330
static constexpr unsigned  kRegChanAnchorSlot    = 101;  // getHWChannel(int)
static constexpr long      kRegChanDeltaToAnchor = 0x12;
static constexpr uintptr_t kRegChanPageOff       = 0x822;

static uint64_t hook_registerChannel(void *self, void *channel);
static uint32_t enable_all_rings(bool verbose);
static uint64_t hook_submitCommandBuffer(void *self, void *info);

// Three more Hardware slots on the same path, all of which program the memory
// controller. They run BEFORE flushAndInvalidateCaches, so hooking that alone
// does not protect the machine:
//
//   allocateAndInitAMDHWVMHubs() -> newGCHub()/newMMHub(), then init() on each,
//                                   and those inits fill VM registers
//   setVMRegisters()             -> writes VM registers directly
//
static constexpr unsigned kSetVmRegsSlot    = 191;  // 0x5f8 GFX10Hardware::setVMRegisters()
static constexpr long     kHwDeltaVmRegsToB = 0x3a9a;
static constexpr uintptr_t kSetVmRegsPageOff = 0x16e;
static constexpr unsigned kNewGcHubSlot     = 247;  // 0x7b8 -> AMDGCHub_10_3_0
static constexpr unsigned kNewMmHubSlot     = 248;  // 0x7c0 -> AMDMMHub_2_1_0

// Both hub classes have 39-slot vtables with identical geometry; only the page
// offset of init() distinguishes them.
// THE CHOKE POINT. Every MMIO write Apple's accelerator makes goes through
// AMDHWRegisters::write(regDwordIndex, value), and it is VIRTUAL — slot 36. The
// read-modify-write helpers (slots 37-39) call it virtually too, so one hook
// catches all of them. Hooking this is worth more than any number of high-level
// hooks: it is the difference between guessing which methods touch hardware and
// knowing.
//
// Hardware slot 187 allocates the registers object, so we hook that and patch
// what it returns — the same lazy trick used for the VM manager and the hubs.
static constexpr unsigned kAllocHwRegsSlot   = 187;  // 0x5d8 Hardware::allocateAMDHWRegisters()
static constexpr long     kHwDeltaAllocRegsToB = -0xb8a;
static constexpr uintptr_t kAllocHwRegsPageOff = 0xb4a;
static constexpr unsigned kRegsVtableSlots   = 48;
static constexpr unsigned kRegWriteSlot      = 36;   // 0x120 AMDHWRegisters::write(uint32, uint32)
static constexpr unsigned kRegsAnchor        = 35;   // AMDHWRegisters::read(uint32)
static constexpr long     kRegsDeltaWriteToAnchor = 0x9a;
static constexpr uintptr_t kRegWritePageOff  = 0x520;

// How many individual writes to spell out in the log before switching to counting.
// The full trace is the point, but the ring is 512 KiB and shared.
static constexpr uint32_t kRegWriteLogBudget = 256;

// Hub vtable layout, recovered from the shipping binary. Nothing patches these
// any more (see hook_newGCHub), but they are hard-won ABI facts and the next
// person to look at the hubs will want them rather than re-deriving them:
//
//   slot 35  init()            a thunk -> AMDHWVMHub::init; wires the object,
//                              writes NO registers, sets this->0x10 = interface
//   slot 36  fillVMRegisters() fills a struct; the write happens later in
//                              GFX10Hardware::setVMRegisters (slot 191)
[[maybe_unused]] static constexpr unsigned kHubVtableSlots   = 39;
[[maybe_unused]] static constexpr unsigned kHubInitSlot      = 35;   // 0x118
[[maybe_unused]] static constexpr unsigned kHubAnchor        = 36;   // fillVMRegisters()
[[maybe_unused]] static constexpr long     kHubDeltaInitToAnchor = 0x2be;
[[maybe_unused]] static constexpr uintptr_t kGcHubInitPageOff = 0xd46;
[[maybe_unused]] static constexpr uintptr_t kMmHubInitPageOff = 0x226;

// The VM manager is an AMDRadeonX6000_AMDGFX10VMM, 83 slots.
static constexpr unsigned kVmmVtableSlots  = 83;
static constexpr unsigned kInvalidateSlot  = 71;   // 0x238  GFX10VMM::programAndInvalidateVM()
static constexpr unsigned kVmmAnchor       = 70;   // GFX10VMM::invalidateVM()
static constexpr long     kVmmDeltaInvToAnchor = 0xea;
static constexpr uintptr_t kInvalidatePageOff  = 0x824;

// 0.0.247 — the per-context lifecycle pair, for the OBSERVE-ONLY hooks below.
// CONFIRMED against com.apple.kext.AMDRadeonX6000 (Tahoe 26.6.2, build 25G83):
//   __ZTV26AMDRadeonX6000_AMDGFX10VMM 0xbf33f78 slot 40 -> 0xbe14a22
//       __ZN23AMDRadeonX6000_AMDHWVMM15createVMContextEP27AMDRadeonX6000_AMDAccelTask
//                                              slot 41 -> 0xbe14aaa
//       __ZN23AMDRadeonX6000_AMDHWVMM16releaseVMContextEP30AMDRadeonX6000_IAMDHWVMContext
//   __ZTV23AMDRadeonX6000_AMDHWVMM    0xbf30778 carries the SAME two targets, so the
//       pair does not depend on which VMM subclass the accelerator instantiated.
// The call sites agree: AMDAccelTask::init @0xbdf5468 reaches slot 40 as
// `bdf5556: ff 90 40 01 00 00  callq *0x140(%rax)` (0x140/8 = 40) and stores the
// result at task+0x260; AMDAccelTask::free @0xbdf575e reads task+0x260 back and
// reaches slot 41 as `bdf57cd: ff 91 48 01 00 00  callq *0x148(%rcx)` (0x148/8 = 41).
static constexpr unsigned  kCreateVMContextSlot   = 40;   // 0x140
static constexpr unsigned  kReleaseVMContextSlot  = 41;   // 0x148
static constexpr uintptr_t kCreateVMContextPageOff  = 0xa22;
static constexpr uintptr_t kReleaseVMContextPageOff = 0xaaa;
static constexpr long      kVmmDeltaRelToCreate     = 0x88;  // 0xbe14aaa - 0xbe14a22
// AMDHWVMContext object layout, all CONFIRMED from AMDHWVMContext::init @0xbe11384:
//   +0x28  the owning AMDAccelTask*        (be113ea: 4c 89 63 28  movq %r12, 0x28(%rbx))
//   +0x98  the AMD_VMPT_CTL, one 64-byte entry per level (mapVMPT/freeVMPT index it
//          with `shlq $0x6`), whose +0x20 is the level's block ADDRESS in Apple's arena
//   0x158  the whole object (createVMContext: `movl $0x158, %edi` into operator new),
//          so +0x98+0x20 = 0xb8 is well inside it
static constexpr uintptr_t kVmCtxTaskOff     = 0x28;
static constexpr uintptr_t kVmCtxVmptCtlOff  = 0x98;
static constexpr uintptr_t kVmptBlockAddrOff = 0x20;
static constexpr uintptr_t kVmCtxObjSize     = 0x158;
// Rule 35 is about not dereferencing Apple's pointers blindly; this is the half of
// it a compiler can check. Both fields we read out of an AMDHWVMContext must lie
// wholly inside the object Apple allocated, or the guard in vmctx_read_root() is
// reading someone else's memory no matter how good its identity check is.
static_assert(kVmCtxVmptCtlOff + kVmptBlockAddrOff + sizeof(uint64_t) <= kVmCtxObjSize,
              "the root block address must lie inside AMDHWVMContext (0x158 bytes)");
static_assert(kVmCtxTaskOff + sizeof(void *) <= kVmCtxObjSize,
              "the task pointer must lie inside AMDHWVMContext (0x158 bytes)");

// 0.0.252 — AMDHWVMContext::unmapVA, THE WITHDRAWAL POINT for increment (iii).
//
// established that the root page is handed back to Apple's arena BEFORE
// releaseVMContext (VMM slot 41) ever runs, which kills withdrawing at slot 41 and
// kills never withdrawing. inferred pageOffPD as the path that does it;
// **r88 FALSIFIED that** - pageOffPD fired once, for a context that never
// had a root, and never for the three client contexts. Its first instruction is
// `cmpl $0x0, 0xc8(%rdi)`, so once the unmap path has torn the directory down
// there is nothing left for it to do, which explains the single stray fire.
//
// The real path, from the caller enumeration in:
//     unmapVA (slot 37) -> unmapVMPT -> freeVmBlock -> arena return, then zero
//
// PROVENANCE, and it needs no segment arithmetic at all. 0.0.250's comment placed
// these vtable words at file offsets computed from a mis-paired __DATA fileoff and
// was wrong by 0x1000, so this rests on a byte-pattern search instead: the slot-37
// raw word `42 25 e1 4b 00 00 40 00` occurs EXACTLY ONCE in the whole binary, at
// file offset 0x1732a8, and decodes (rule 54, target = raw & 0x3FFFFFFF) to
// 0xbe12542 == __ZN29AMDRadeonX6000_AMDHWVMContext7unmapVAEyy, which `nm` confirms
// independently. Slot 38's word sits at exactly +8 and decodes to 0xbe12818 ==
// pageOffPD - which is why each can anchor the other. Positive control on the slot
// arithmetic: slot 18 -> 0xbe11490, AMDHWVMContext::free, a function ENTRY as a
// vtable slot must be. (The report's "free @0xbe114a9" is the freeVMPT CALL SITE
// inside it; the two differ by 0x19 and that is what makes the control mean
// something.) All CONFIRMED.
//
// unmapVA is (this, uint64 va, uint64 size) - rdi/rsi/rdx, from
// `be12542 cmpq 0x80(%rdi), %rsi` - and it does NOT delete the context: that is
// releaseVMContext, later. So the object is still alive when it returns and can be
// sampled a SECOND time, which is the whole basis of the teardown detection below.
//
// WHY THERE IS NO PREDICATE AT ENTRY. unmapVMPT decrements the level's live-entry
// count and frees the block the instant it reaches zero:
//     be1244b  subl %r13d, 0x30(%r9)     ; ctl->0x30 -= entries just unmapped
//     be12481  cmpl $0x0, 0x30(%rdi)     ; ctl->0x30 == 0 ?
//     be12485  jne  0xbe12532            ;   non-zero -> do NOT free this block
//     be1251c  callq freeVmBlock         ;   zero -> ARENA RETURN
//     be1252a  movq $0x0, 0x20(%rdi)     ;   then zero ctx+0x98+0x20
// Whether a given unmapVA reaches the ROOT block is therefore decided INSIDE that
// recursion, after this hook has already run. Reading the count at entry does not
// discriminate either: every VA this project has observed lives in root[0], so the
// root count reads 1 for a client's entire life and is still 1 on the very call
// that empties it. Hence the design is predicate-free, and 0.0.252 only MEASURES.
//
// *** THE HAZARD THAT WOULD HAVE KILLED THIS SHAPE IS CONFIRMED ABSENT. ***
// The obvious fear is that freeVMPT walks the root page's 512 PDEs and frees each
// child it finds - which would follow OUR slot-511 entry and hand OUR L1 block to
// Apple's allocator. It does not. freeVMPT @0xbe114ec recurses over APPLE'S OWN
// in-kernel AMD_VMPT_CTL TREE and never reads a PDE:
//   be11508  movq 0x38(%rsi), %rsi       ; ctl->0x38 = the child CTL array
//   be11518  movq 0xd8(%r14), %rax       ; ctx->0xd8 = the per-level descriptor table
//   be1152a  cmpl $0x0, 0xc(%rax,%rdx)   ; leveldesc[level]+0xc = the child COUNT
//   be11545  cmpl $0x0, 0x30(%rsi,%r12)  ; skip a child whose +0x30 is zero
//   be11560  callq 0xbe114ec             ; recurse on the CHILD CTL STRUCT
//   be1157f  addq $0x40, %r12            ; 64-byte stride
// Apple holds no CTL child record for an entry we poked directly into the page, so
// it can never follow it and never free our block. Only the root page itself goes
// back to the arena - which is precisely what the withdrawal exists to survive.
// 0.0.252 — THE HOOKED SLOT AND THE ANCHOR SWAP PLACES. retracted's
// mechanism: pageOffPD is not on a client context's teardown path at all, and the
// real path is unmapVA (slot 37) -> unmapVMPT -> freeVmBlock. So slot 37 is now
// what we replace, and slot 38 - whose bytes are equally confirmed - is what we
// validate the geometry against. The delta is the same number read the other way.
static constexpr unsigned  kVmCtxVtableSlots   = 49;
static constexpr unsigned  kUnmapVASlot        = 37;   // byte 0x128, unmapVA   <- HOOKED
static constexpr unsigned  kVmCtxAnchorSlot    = 38;   // byte 0x130, pageOffPD <- the ANCHOR
static constexpr uintptr_t kUnmapVAPageOff     = 0x542;
static constexpr uintptr_t kVmCtxAnchorPageOff = 0x818;
static constexpr long      kVmCtxDeltaAnchorToHook = 0x2d6;  // 0xbe12818 - 0xbe12542

// 0.0.257 — mapVA, THE ARM POINT, and it is the slot immediately BELOW unmapVA.
//
// Verified the way slot 37 was verified and NOT by segment arithmetic, which is what
// got wrong: the slot-36 raw word `f0 20 e1 4b 00 00 40 00` occurs EXACTLY ONCE
// in the shipping binary, at file offset 0x1732a0, decoding (rule 54) to 0xbe120f0 ==
// __ZN29AMDRadeonX6000_AMDHWVMContext5mapVAEyP13IOAccelMemoryyyN24AMDRadeonX6000_
// IAMDHWVMM10VmMapFlagsE, which nm confirms independently. Slot 37's word sits at
// 0x1732a8, exactly +8. Positive control: slot 18's word occurs once at 0x173210,
// which is the slot-0 base 0x173180 + 18*8 - so the slot arithmetic reproduces from a
// second, independent direction.
//
// mapVA is (this, uint64 va, IOAccelMemory*, uint64, uint64, VmMapFlags). We only
// delegate and sample, so the trailing arguments are passed straight through.
static constexpr unsigned  kMapVASlot          = 36;   // byte 0x120, mapVA     <- HOOKED
static constexpr uintptr_t kMapVAPageOff       = 0x0f0;
static constexpr long      kVmCtxDeltaUnmapToMap = 0x452;  // 0xbe12542 - 0xbe120f0
static_assert(kMapVASlot < kVmCtxVtableSlots,
              "mapVA must lie inside the AMDHWVMContext vtable");
static_assert(kMapVASlot + 1u == kUnmapVASlot,
              "mapVA and unmapVA are adjacent slots (36/37), as their bytes show");
static_assert(kUnmapVASlot < kVmCtxVtableSlots,
              "unmapVA must lie inside the AMDHWVMContext vtable");
static_assert(kVmCtxAnchorSlot < kVmCtxVtableSlots,
              "the anchor slot must lie inside the AMDHWVMContext vtable");

// ctl->0x30 is the level's LIVE-ENTRY COUNT, and its fall to zero is what frees
// the block (be1244b subl / be12481 cmpl / be12485 jne / be1251c freeVmBlock).
// For the ROOT ctl (&ctx->0x98) that field is literally ctx+0xc8 - corroborated
// independently by unmapVA's own tail, which tests `cmpl $0x0, 0xc8(%rbx)` at
// be12600 before releasing the VMID. Read-only here, and read as a witness: the
// count is raised ONLY by mapVMPT (be11c79 addl, be11d07/be11e3d incl), so our
// MMIO-poked slot-511 entry is invisible to it. CONFIRMED.
static constexpr uintptr_t kVmptEntryCountOff = 0x30;
static_assert(kVmCtxVmptCtlOff + kVmptEntryCountOff + sizeof(uint32_t) <= kVmCtxObjSize,
              "the root entry count must lie inside AMDHWVMContext (0x158 bytes)");

// The root slot increment (iii) claims: VA [0x23F0000000, 0x2400000000).
// Defined HERE, rather than down with the `ringmap` block that also uses it,
// because the pageOffPD withdrawal above needs it and is necessarily defined far
// earlier in this file (it must precede hook_createVMContext, which installs it).
//: slot 511 read free and EXACTLY ZERO in every root table ever dumped.
static constexpr uint32_t kRingRootSlot = 511u;

static constexpr unsigned  kVtHeaderWords = 2;
static constexpr uintptr_t kKernelHalfBase = 0xFFFFFF7F00000000ULL;

static constexpr unsigned kSetMemAllocEnabledSlot = 78;
static constexpr unsigned  kSetVirtualSpaceReadySlot = 77;      // byte 0x268
static constexpr long      kSetVirtualSpaceReadyDelta = 0x122ec; // slot78 - slot77
static constexpr uintptr_t kSetVirtualSpaceReadyPageOff = 0x29e;
static constexpr uintptr_t kSetMemAllocEnabledPageOff   = 0x58a;

// --- Apple's GART, and mirroring its mappings into ours -------------------
//
// Hardware+0x378 is the AMDHWGart. Confirmed two independent ways: the
// setVirtualSpaceReady cascade calls this->0x378->vtbl[0x158] and AMDHWGart
// slot 43 (byte 0x158) IS AMDHWGart::setVirtualSpaceReady; the
// setMemoryAllocationsEnabled cascade calls this->0x378->vtbl[0x178] and slot 47
// (byte 0x178) IS AMDHWGart::setMemoryAllocationsEnabled.
//
// AMDHWGart vtable, 57 slots:
//   slot 38 (0x130) updatePageTable(IOAccelSysMemory*, uint64, bool, bool)  page 0xaf4
//   slot 39 (0x138) clearPageTable(uint64, uint64)                          page 0xcfa
//   slot 40 (0x140) add(IOMemoryDescriptor*, uint64*, uint32, ...)          page 0x106
//
// We hook `add`, not `updatePageTable`, because `add` is handed a plain
// IOMemoryDescriptor whose physical segments we can walk with public IOKit
// (getPhysicalSegment). Reading pages back out of an IOAccelSysMemory would mean
// guessing at Apple's private layout, which this project has been burned by.
static constexpr uintptr_t kHardwareGartOff     = 0x378;
static constexpr unsigned  kGartVtableSlots     = 57;
static constexpr unsigned  kGartAddSlot         = 40;   // byte 0x140
static constexpr unsigned  kGartAnchorSlot      = 39;   // clearPageTable
static constexpr long      kGartAddDelta        = 0x40c; // add - clearPageTable
static constexpr uintptr_t kGartAddPageOff      = 0x106;
static constexpr uintptr_t kGartClearPageOff    = 0xcfa;
// updatePageTable(IOAccelSysMemory*, uint64 gpuAddr, bool, bool) — slot 38 (byte
// 0x130), the path Apple ACTUALLY uses for the user-queue ring and its command
// buffers (they are IOAccelSysMemory, not IOMemoryDescriptor, so `add` above is
// never called for them — measured 0.0.80,). Anchored against clearPageTable
// (slot 39) just like `add` is.
static constexpr unsigned  kGartUpdatePTSlot    = 38;   // byte 0x130
static constexpr long      kGartUpdatePTDelta   = -0x206; // updatePageTable - clearPageTable
static constexpr uintptr_t kGartUpdatePTPageOff = 0xaf4;
// Accessors ON THE IOAccelSysMemory object, ABI read straight out of Apple's own
// updatePageTable @0xbe0daf4: getLength (slot 36) returns the byte length;
// getPhysicalSegment (slot 43) takes (byteOffset, uint64* outLen) and returns a
// physical address. We call these on the sysmem to recover the exact pages Apple
// mapped, rather than parsing its private layout.
static constexpr unsigned  kSysMemGetLengthSlot = 36;   // byte 0x120
static constexpr unsigned  kSysMemGetSegSlot    = 43;   // byte 0x158
// AMDHWMemory::enableAllocations() — vtable slot 35 (byte 0x118) on the memory
// manager, which hangs off Hardware+0x370.
static constexpr uintptr_t kHardwareMemMgrOff      = 0x370;
static constexpr unsigned  kEnableAllocationsSlot  = 35;      // byte 0x118
static constexpr unsigned  kDisableAllocationsSlot = 36;      // byte 0x120, anchor
static constexpr long      kEnableAllocationsDelta = 0xd6;    // slot36 - slot35
static constexpr uintptr_t kEnableAllocationsPageOff  = 0xcde;
static constexpr uintptr_t kDisableAllocationsPageOff = 0xdb4;   // byte 0x270
static void   **gHwVt        { nullptr };   // our copy of the Hardware vtable
static void    *gHardware    { nullptr };   // the Hardware instance itself
static void   **gVmmVt       { nullptr };   // our copy of the VM manager vtable
[[maybe_unused]] static void **gGcHubVt { nullptr };
[[maybe_unused]] static void **gMmHubVt { nullptr };
static void    *gOrigGetVmm  { nullptr };
static void    *gOrigNewGcHub{ nullptr };
static void    *gOrigNewMmHub{ nullptr };
static void   **gRegsVt      { nullptr };
static void    *gOrigAllocRegs{ nullptr };
static void    *gOrigRegRead { nullptr };
static void    *gOrigRegisterChannel { nullptr };
static bool     gInRegisterChannel   { false };
static uint32_t gRegWrites   { 0 };
static uint32_t gHdpFlushes  { 0 };
static uint32_t gVmInvals    { 0 };
static uint32_t gVmRegWrites { 0 };
static uint32_t gHubInits    { 0 };

uint32_t hw_hook_hdp_flushes()   { return gHdpFlushes; }
uint32_t hw_hook_vm_invalidates(){ return gVmInvals; }
uint32_t hw_hook_reg_writes()    { return gRegWrites; }

// ---------------------------------------------------------------- replacements

// GFX10Hardware::flushHDPCache() — a register write at a GFX10 offset.
// Doing nothing is correct here: the accelerator is still initialising, nothing
// has been submitted through its GART, and there is no stale HDP data to flush.
// If that stops being true, route this to the bring-up kext's own gfx12 HDP
// flush rather than re-enabling Apple's.
static uint64_t hook_flushHDPCache(void * /*self*/) {
    gHdpFlushes++;
    if (gHdpFlushes <= 4)
        HWLOG("flushHDPCache #%u intercepted (Apple would write a GFX10 register here)", gHdpFlushes);
    return 0;
}

// GFX10VMM::programAndInvalidateVM(const AMD_VM_INVALIDATE_INFO*) — writes the
// invalidate request register and then POLLS the ACK. This is the call that hung
// the machine. The caller ignores the return value.
static uint64_t hook_programAndInvalidateVM(void * /*self*/, const void * /*info*/) {
    gVmInvals++;
    if (gVmInvals <= 4)
        HWLOG("programAndInvalidateVM #%u intercepted — THIS is the call that hard-hung 0.0.52 "
              "(writes a GFX10 invalidate register, then polls an ACK that never sets on gfx12)",
              gVmInvals);
    return 0;
}

// GFX10Hardware::setVMRegisters() — writes VM registers at GFX10 offsets.
// Returning success without writing leaves the memory controller exactly as our
// own bring-up left it, which is the configuration the GPU is actually running.
static uint64_t hook_setVMRegisters(void * /*self*/) {
    gVmRegWrites++;
    if (gVmRegWrites <= 4)
        HWLOG("setVMRegisters #%u intercepted (Apple would reprogram the VM registers with "
              "GFX10 offsets; ours are already correct for gfx12)", gVmRegWrites);
    return 1;
}

// GCHub/MMHub init() — NO LONGER INTERCEPTED, and the reason is worth keeping.
//
// This hook used to no-op the hubs' init() on the stated grounds that "these
// fill VM registers ... reprogramming MMHUB under a live console is the exact
// failure that produced screen corruption at stage 3". **That justification was
// wrong**, and it cost a kernel panic on 0.0.58.
//
// Slot 35 on GCHub_10_3_0 is a thunk:
//
//     leaq __ZTV25AMDRadeonX6000_AMDHWVMHub(%rip), %rax
//     jmpq *0x128(%rax)                  ; -> AMDHWVMHub::init
//
// and AMDHWVMHub::init writes NO registers at all. It is pure object wiring; its
// last act is
//
//     movq %r14, 0x10(%rbx)              ; this->0x10 = theHardwareInterface
//
// Skipping it leaves that member NULL, and the very next thing the accelerator
// does is GCHub_10_3_0::fillVMRegisters, which opens with
//
//     movq 0x10(%rdi), %rdi              ; hub->0x10
//     movq (%rdi), %rax                  ; <-- page fault, CR2 = 0
//
// That is the panic, at fillVMRegisters+0x41, and it was self-inflicted.
//
// The registers these hubs describe are not written here either: the hubs FILL A
// STRUCT (GFX10VMM::fillVMRegisters memsets this+0xba0 for 0x6b0 bytes and hands
// it to each hub). The actual programming happens later in setVMRegisters, which
// is slot 191 and is still intercepted, and every MMIO write goes through the
// AMDHWRegisters::write choke point regardless.
//
// So the hubs are left alone. Protection stays where the writes actually are.

// AMDHWRegisters::write(regDwordIndex, value) — every MMIO write lands here.
//
// WRITES ARE BLOCKED, NOT FORWARDED. Apple is programming a gfx12 part with GFX10
// register offsets; letting any of it through is how 0.0.52 hard-hung the machine.
// Blocking is also the measurement: this log is the complete list of registers
// Apple's accelerator wants to write during bring-up, which is the specification
// a real Navi48Hardware would have to satisfy.
// --- the ring pointer register shadow -------------------------------------
//
// Blocking every MMIO write is correct (see above) but it breaks exactly one
// thing we now need: AMDRTRing::enable() cannot complete while its readback
// fails. `AMDRTRing::programReadAndWritePointers` @0xbe1bde2 does, verbatim:
//
//     write(ring->0x8c, lo32(value << ring->0x9c))      rptr lo
//     write(ring->0x90, hi32(value << ring->0x9c))      rptr hi   (if index != 0)
//     write(ring->0x94, lo32(value << ring->0xa0))      wptr lo
//     write(ring->0x98, hi32(value << ring->0xa0))      wptr hi   (if index != 0)
//     r12 = read(0x8c) | read(0x90) << 32 ; r12 >>= ring->0x9c
//     r13 = read(0x94) | read(0x98) << 32 ; r13 >>= ring->0xa0
//     if (r12 != value || r13 != value) return false        // xor ebx,ebx
//
// It is a PURE ECHO: whatever it wrote, shifted back, must equal what it was
// given. So remembering the written value and handing it back is sufficient and
// complete — nothing has to be synthesised, and nothing reaches silicon. On this
// card the four indices are 0x193b-0x193e, which are Navi21 SDMA RB_RPTR/RB_WPTR
// offsets; the real gfx12 SDMA1 QUEUE1 registers are 0x06db-0x06de, so
// letting these through would poke unrelated gfx12 state.
//
// Only indices explicitly armed by enable_sdma_rings() are shadowed, and only
// after a write has been seen. Every other register keeps today's behaviour
// exactly: writes blocked, reads passed through to real hardware.
// One entry per ring pointer register. Apple registers 6+ SDMA rings on this
// card and each needs four (rptr lo/hi, wptr lo/hi), so 8 overflowed after two
// rings and every later ring logged "table full" (measured 0.0.84). 32 channels
// x 4 is the hard ceiling; 64 covers it with room and costs 768 bytes.
static constexpr unsigned kShadowMax = 64;
static struct { uint32_t reg; uint32_t val; bool written; } gShadow[kShadowMax];
static uint32_t gShadowArmed { 0 };
static uint32_t gShadowHits  { 0 };

static int shadow_find(uint32_t reg) {
    for (uint32_t i = 0; i < gShadowArmed; i++)
        if (gShadow[i].reg == reg) return (int)i;
    return -1;
}

// Register index 0 means "no register" to Apple (programReadAndWritePointers
// skips those writes), so it is never a legal shadow target.
static bool shadow_arm(uint32_t reg, const char *what) {
    if (reg == 0) return false;
    if (shadow_find(reg) >= 0) return true;          // already armed
    if (gShadowArmed >= kShadowMax) {
        HWLOG("shadow: table full, cannot arm %s reg 0x%05x", what, reg);
        return false;
    }
    gShadow[gShadowArmed] = { reg, 0, false };
    gShadowArmed++;
    HWLOG("shadow: armed %s dword 0x%05x (byte 0x%06x)", what, reg, reg * 4);
    return true;
}

static uint64_t hook_regWrite(void * /*self*/, uint32_t reg, uint32_t value) {
    gRegWrites++;
    const int s = shadow_find(reg);
    if (s >= 0) {
        gShadow[s].val     = value;
        gShadow[s].written = true;
        HWLOG("regwrite #%u SHADOWED: dword 0x%05x (byte 0x%06x) <- 0x%08x "
              "(remembered, not written to hardware)",
              gRegWrites, reg, reg * 4, value);
        return 0;
    }
    if (gRegWrites <= kRegWriteLogBudget)
        HWLOG("regwrite #%u BLOCKED: dword 0x%05x (byte 0x%06x) <- 0x%08x",
              gRegWrites, reg, reg * 4, value);
    else if (gRegWrites == kRegWriteLogBudget + 1)
        HWLOG("regwrite: budget of %u lines reached; still blocking, now only counting",
              kRegWriteLogBudget);
    return 0;
}

// AMDHWRegisters::read(regDwordIndex) — slot 35, byte 0x118.
//
// Signature confirmed from the call sites in programReadAndWritePointers:
// `movl idx,%esi; callq *0x118(%rax)` with the result taken from %eax — two
// arguments, 32-bit return. The two high-half readbacks do `shlq $0x20,%rax`
// and the two low-half ones `movl %eax,%r12d`, so bits above 31 are discarded
// either way and a uint64_t return is safe.
//
// Unshadowed registers fall through to Apple's real read. Reads do not change
// device state, and leaving them alone preserves the behaviour this hook has
// had since it was written — only the armed ring pointers are answered locally.
typedef uint32_t (*RegReadFn)(void *, uint32_t);

// --- 0.0.178: the registers doStart's post-MAP_QUEUES gate reads -----------
//
// GFX10PM4Engine::doStart @0xbe242d9..0xbe24369, after it stores engine+0x340:
//
//   read(socRegOffset 0x0f60) -> r12d           dword 0x21c0  CP_RB0_RPTR
//   read(socRegOffset 0x1df5) -> r15d           dword 0x3055  CP_RB0_WPTR_HI
//   read(socRegOffset 0x1df4) -> eax            dword 0x3054  CP_RB0_WPTR
//   0xbe24357  movq 0x50(%rbx),%rcx ; cmpl $0,0x54(%rcx) ; jne doStop
//   0xbe24361  testl %r12d,%r12d               ; jne doStop     <-- RPTR != 0
//   0xbe24366  orl %r15d,%eax ; jne doStop                      <-- WPTR != 0
//
// i.e. "is the hardware GFX ring I just mapped idle?". Ours is not: the ladder
// mapped OUR kernel GFX queue onto GFX pipe0/queue0 before Apple's accelerator
// ever loaded, and it has run test packets, so 0x21c0 and 0x3054 both read 0x4a.
//
// THE GATE SHADOW. While the gfxmap emulator is armed but has NOT verified the
// takeover (`proceed` false), a read of 0x21c0 whose LIVE value is 0 returns 1,
// which forces the gate to fail and doStart to take its bounded doStop path.
// That is the safe direction: it can only ever stop Apple going further, never
// let it go further than the hardware justifies. When `proceed` is true — set
// only after CP_GFX_HQD_ACTIVE reads 1 and rptr == wptr == 0 on the queue we
// just mapped — live values pass straight through. Nothing is shadowed when the
// emulator is not armed, so every other verb behaves exactly as it did in 0.0.177.
static constexpr uint32_t kRegCpRb0Rptr       = 0x21c0;   // CP_RB0_RPTR
static constexpr uint32_t kRegCpRb0Cntl       = 0x3041;   // CP_RB0_CNTL
static constexpr uint32_t kRegCpRb0Wptr       = 0x3054;   // CP_RB0_WPTR
static constexpr uint32_t kRegCpRb0WptrHi     = 0x3055;   // CP_RB0_WPTR_HI
static constexpr uint32_t kRegCpGfxHqdActive  = 0x30e0;   // CP_GFX_HQD_ACTIVE
static constexpr uint32_t kRegGrbmGfxCntl     = 0xa900;   // the real gfx12 GRBM select
static constexpr uint32_t kRegReadTraceBudget = 16;

static volatile uint32_t gGfxMapArmed   { 0 };   // the gfxmap emulator is armed
static volatile uint32_t gGfxMapProceed { 0 };   // the takeover was VERIFIED
static volatile uint32_t gGateShadows   { 0 };   // 0x21c0 reads answered with 1
static uint32_t gRegReadTrace[4] { 0, 0, 0, 0 }; // per-dword trace counters

static int regread_trace_slot(uint32_t reg, const char **nameOut) {
    switch (reg) {
    case kRegCpRb0Rptr:      *nameOut = "CP_RB0_RPTR";       return 0;
    case kRegCpRb0Wptr:      *nameOut = "CP_RB0_WPTR";       return 1;
    case kRegCpRb0WptrHi:    *nameOut = "CP_RB0_WPTR_HI";    return 2;
    case kRegCpGfxHqdActive: *nameOut = "CP_GFX_HQD_ACTIVE"; return 3;
    default: return -1;
    }
}

static uint64_t hook_regRead(void *self, uint32_t reg) {
    const int s = shadow_find(reg);
    if (s >= 0 && gShadow[s].written) {
        gShadowHits++;
        HWLOG("regread SHADOWED: dword 0x%05x (byte 0x%06x) -> 0x%08x",
              reg, reg * 4, gShadow[s].val);
        return gShadow[s].val;
    }
    const uint32_t live = gOrigRegRead
        ? reinterpret_cast<RegReadFn>(gOrigRegRead)(self, reg) : 0u;

    const char *name = nullptr;
    const int t = regread_trace_slot(reg, &name);
    if (t >= 0 && gRegReadTrace[t] < kRegReadTraceBudget) {
        gRegReadTrace[t]++;
        HWLOG("regread TRACE #%u: dword 0x%05x (byte 0x%06x) %s -> 0x%08x (LIVE)",
              gRegReadTrace[t], reg, reg * 4, name, live);
    }

    if (reg == kRegCpRb0Rptr && gGfxMapArmed && !gGfxMapProceed && live == 0) {
        gGateShadows = gGateShadows + 1;
        HWLOG("regread gate-shadow #%u: dword 0x%05x CP_RB0_RPTR reads 0x00000000 "
              "live, returning 0x00000001 — the gfxmap emulator has NOT verified "
              "that Apple's ring owns pipe0/queue0, so doStart's gate at 0xbe24361 "
              "must FAIL and take doStop. Nothing else is shadowed.",
              gGateShadows, reg);
        return 1;
    }
    return live;
}

// ---------------------------------------------------------------- vtable surgery

// Copy a vtable, verify its geometry, replace one slot, repoint the instance.
static bool patch_one(void *obj, void **&saved, unsigned slots, unsigned slot,
                      unsigned anchor, long expectDelta, uintptr_t expectPage,
                      void *replacement, const char *what) {
    if (!obj) return false;
    void ***s = reinterpret_cast<void ***>(obj);
    void  **vt = *s;
    if (!vt) return false;
    if (saved && vt == saved + kVtHeaderWords) return true;   // already ours

    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[slot]);
    const uintptr_t b = reinterpret_cast<uintptr_t>(vt[anchor]);
    if (a < kKernelHalfBase || b < kKernelHalfBase) {
        HWLOG("%s: vtable slots are not kernel addresses (%p / %p) - REFUSING", what, (void *)a, (void *)b);
        return false;
    }
    if ((long)(a - b) != expectDelta || (a & 0xFFF) != expectPage) {
        HWLOG("%s: vtable geometry mismatch (delta %#lx expected %#lx, page %#lx expected %#lx) "
              "- REFUSING", what, (long)(a - b), expectDelta,
              (unsigned long)(a & 0xFFF), (unsigned long)expectPage);
        return false;
    }
    const size_t bytes = (slots + kVtHeaderWords) * sizeof(void *);
    void **copy = static_cast<void **>(IOMalloc(bytes));
    if (!copy) { HWLOG("%s: IOMalloc failed", what); return false; }
    memcpy(copy, vt - kVtHeaderWords, bytes);
    copy[kVtHeaderWords + slot] = replacement;
    saved = copy;
    __asm__ __volatile__("sfence" ::: "memory");
    *s = copy + kVtHeaderWords;
    HWLOG("%s hooked at %p (was %p)", what, obj, (void *)a);
    return true;
}

// Patch a SECOND slot into a vtable patch_one has already copied.
//
// patch_one deliberately refuses to run twice on one object, and it copies the
// table before replacing a slot, so a second call cannot add another hook. The
// shadow needs both write (36) and read (35), so the extra slot goes straight
// into the copy we already own. No geometry check is repeated here because
// patch_one's check already covers it: it verifies slot 36 against slot 35 AS
// THE ANCHOR, so a table that passed is one whose slot 35 is AMDHWRegisters::read.
static bool patch_extra(void **saved, unsigned slot, void *replacement,
                        void **origOut, const char *what) {
    if (!saved) return false;
    void **entry = saved + kVtHeaderWords + slot;
    if (*entry == replacement) return true;      // already ours; keep the saved original
    const uintptr_t orig = reinterpret_cast<uintptr_t>(*entry);
    if (orig < kKernelHalfBase) {
        HWLOG("%s: slot %u is not a kernel address (%p) - REFUSING", what, slot, (void *)orig);
        return false;
    }
    *origOut = *entry;
    __asm__ __volatile__("sfence" ::: "memory");
    *entry = replacement;
    HWLOG("%s hooked (slot %u, was %p)", what, slot, (void *)orig);
    return true;
}

// Patch an AMDHWRegisters instance so write (36) and read (35) are ours.
//
// WHY THIS IS NOT ONLY CALLED FROM THE FACTORY HOOK. Hooking Hardware slot 187
// and patching what it returns is the same lazy trick that works for the VM
// manager and the hubs -- but it does NOT work here, and the difference is
// ordering, measured on an earlier run:
//
//     [42.904907]  slot 187 allocRegisters -> ours      our patch goes in
//     [42.942938]  newGCHub #1 -> ...                   fires: hub built later
//     [42.942940]  newMMHub #2 -> ...                   fires
//     (allocateAMDHWRegisters: never fires, 0 regwrites logged)
//
// The hubs are created after we patch, so their factories fire. The registers
// object is built during Hardware's own init -- before our TTL hook exists --
// so slot 187 is already spent by the time we own it, and the live object keeps
// Apple's vtable. The result was the opposite of what the log claimed: MMIO
// writes were never actually being blocked.
//
// So patch the object at the point of USE instead, reached the same way Apple
// reaches it (ring->0x68). patch_one's geometry check is what makes that safe:
// hand it something that is not an AMDHWRegisters and it refuses rather than
// corrupting a vtable.
static bool ensure_regs_hooked(void *regs, const char *why) {
    if (!regs) return false;
    if (patch_one(regs, gRegsVt, kRegsVtableSlots, kRegWriteSlot, kRegsAnchor,
                  kRegsDeltaWriteToAnchor, kRegWritePageOff,
                  reinterpret_cast<void *>(&hook_regWrite), "AMDHWRegisters::write")) {
        patch_extra(gRegsVt, kRegsAnchor, reinterpret_cast<void *>(&hook_regRead),
                    &gOrigRegRead, "AMDHWRegisters::read");
        return true;
    }
    HWLOG("regs-hook: refused to patch %p (%s)", regs, why);
    return false;
}

static void *hook_allocHwRegisters(void *self) {
    typedef void *(*Fn)(void *);
    void *regs = reinterpret_cast<Fn>(gOrigAllocRegs)(self);
    ensure_regs_hooked(regs, "from allocateAMDHWRegisters");
    return regs;
}

// The hub factories are still hooked, but only to observe. Their init() is left
// to run for real — see the note above.
static void *hook_newGCHub(void *self) {
    typedef void *(*Fn)(void *);
    void *hub = reinterpret_cast<Fn>(gOrigNewGcHub)(self);
    gHubInits++;
    HWLOG("newGCHub #%u -> %p (init left INTACT; it only wires the object)",
          gHubInits, hub);
    return hub;
}

static void *hook_newMMHub(void *self) {
    typedef void *(*Fn)(void *);
    void *hub = reinterpret_cast<Fn>(gOrigNewMmHub)(self);
    gHubInits++;
    HWLOG("newMMHub #%u -> %p (init left INTACT; it only wires the object)",
          gHubInits, hub);
    return hub;
}

// ---------------------------------------------------------------------------
// 0.0.247 — VMM slots 40/41 in OBSERVE-ONLY mode. MILESTONE 3 step 4: the
// read-only boot notes/an internal review note.1 requires BEFORE increment
// (iii)'s single 8-byte root PDE write.
//
// *** THESE HOOKS WRITE NOTHING, ANYWHERE. *** Each calls Apple's function and
// records what it saw. No register, no page table and no Apple object is
// modified, and nothing here arms anything.
//
// Why the pair exists. The review's identity guards G1/G2 want the root
// page-table address read out of the context object that OWNS it, rather than
// inferred from a CONTEXT2 BASE write seen in ring memory - r80 measured the
// register going stale while the memory did not, which is exactly how a
// write lands in a page that has changed owner.
//
// *** ONE CORRECTION TO THE REVIEW, made from the binary rather than by
// spending a boot on it. *** an internal review note.2 says the slot-40 hook
// should "call Apple's, get ctx, read *(uint64_t*)(ctx+0x98+0x20) = the
// authoritative root address". It is the right field and the WRONG MOMENT: at
// slot-40 return that field is always zero, because AMDHWVMContext::init
// @0xbe11384 ends by zeroing the whole AMD_VMPT_CTL -
//
//     be113ea: 4c 89 63 28            movq %r12, 0x28(%rbx)   ; ctx->0x28 = the task
//     be11436: 31 c0                  xorl %eax, %eax
//     be11438: 48 89 83 98 00 00 00   movq %rax, 0x98(%rbx)
//     be1143f / be11446 / be1144d:    ... 0xa0, 0xa8, 0xb0 ...
//     be11454: 48 89 83 b8 00 00 00   movq %rax, 0xb8(%rbx)   ; <- 0x98 + 0x20
//
// - and the root block is allocated LAZILY on the first mapVA. mapVMPT
// @0xbe1189c tests the level entry's block address (`be1193f: cmpq $0x0,
// 0x20(%r12,%rax)`, entries 64 bytes apart) and only then allocates; allocVMBlock
// @0xbe1413c returns whether that same field became non-zero (`be141e3: cmpq
// $0x0, 0x20(%rbx)` then `setne`). A hook that read the field once at slot-40
// return would therefore record 0 for every context and settle nothing.
//
// So the instrument samples the field at THREE moments: at create (PREDICTED
// zero, and kept precisely so that prediction is tested rather than assumed),
// ON DEMAND from the `vmctx` verb while a client is alive - which is the
// measurement the review actually wants, and the only one comparable with
// vmroots' SDMA-derived root - and at release, before delegating to Apple.
//
// Rule 35 ("never dereference a CPU pointer Apple passes through the TTL unless
// we mapped it") governs the read. It is honoured by construction: ctx is read
// ONLY between slot 40 and slot 41 for that same ctx, only while our own record
// says the context is live, and only behind an identity check - ctx must still
// be a kernel address, its vtable must still be the pointer we saw at create,
// and ctx->0x28 must still be the task we recorded. AMDHWVMContext is 0x158
// bytes, so +0x98+0x20 = 0xb8 is well inside the object.

struct VmCtxObs {
    void    *ctx;
    void    *task;
    void    *vt;             // ctx's vtable at create — half of the identity check
    uint64_t rootAtCreate;   // PREDICTED 0, see above
    uint64_t rootAtRelease;
    uint32_t seq;            // creation order, so the log can be read as a sequence
    uint32_t state;          // 0 free, 1 live, 2 released
    uint32_t relSeq;         // 0.0.248: WHICH release this was (gVmCtxReleases at slot 41)
    uint32_t createsAtRelease; // 0.0.248: gVmCtxCreates at that instant — the ORDERING record
    // 0.0.250/0.0.252 — the teardown withdrawal and the root write, per context.
    void    *vtPatched;       // the vtable COPY we installed on this object, or null
    uint64_t rootWritten;     // the EXACT entry we wrote into root[511]; 0 = we wrote none
    uint64_t rootPageAtWrite; // the root page we wrote it into, cached at write time
    uint32_t wrote;           // 1 once the write landed for this context
    uint32_t withdrawn;       // 1 once the teardown hook withdrew it (idempotent)
    uint32_t unmapFires;      // how many times unmapVA (slot 37) fired for this context
    uint32_t mapFires;        // 0.0.257: how many times mapVA (slot 36) fired for it
    int      pid;             // 0.0.276: the process whose thread created it (createVMContext runs there)
    char     pname[20];
    // 0.0.356 (review change 3) — THE BLOCK-CLEAR WITNESS, recorded by the mapVA hook
    // at the instant this context's root page APPEARED (ctx+0x98+0x20 zero -> non-zero):
    // the page, and root[0] as it read then. rootwrite_guard_check's G5 requires root[0]
    // to have been ZERO then and to be a live arena PDE now; only the PTEPDE that follows
    // Apple's deferred clearWithDMA writes root[0], so that pair means the clear is behind
    // us. Recorded for EVERY transition, independent of whether an arm is attempted.
    uint32_t xSeen;           // a transition was observed for this record
    uint32_t xEnt0Read;       // and root[0] was read at it (0 = the MM window refused)
    uint64_t xRoot;           // the root page that appeared
    uint64_t xEnt0;           // root[0] at that instant
    // 0.0.374 — WHOSE TLB WAS INVALIDATED FOR THE ENTRY CURRENTLY STANDING, AND WHETHER IT
    // ACKNOWLEDGED. Every path that puts our entry into root[511] writes this pair (rootwrite_arm_context
    // and hook_unmapVA's re-arm); the withdrawal clears the ack because nothing of ours is standing. ZERO
    // IN EITHER FIELD MEANS NOT KNOWN, and every reader must treat not-known as NOT ACKNOWLEDGED - the
    // fail-closed direction, and the same rule gfx_keystone.h applies to a walk bit that never got set.
    // The pair exists because the two readers both need it and neither can reconstruct it: the keystone's
    // idempotent (ALREADY) path performs no invalidate of its own, and hook_unmapVA's withdraw/re-arm runs
    // in a different call with no RootArmExtra in hand.
    uint32_t tlbVmidAtWrite;  // the VMID passed to navi48_gmc_flush_tlb_vmid for the standing entry
    uint32_t tlbAckAtWrite;   // 1 iff that invalidate returned true (its engine-17 ACK bit was observed)
    // 0.0.384 — THE DEFERRED WITHDRAWAL. A withdrawal REQUESTED by an unmapVA that arrived while a
    // committed frame was in flight, and not yet performed. It is a REQUEST, not a state of the page: root[511]
    // still holds our entry while this is 1, which is the whole point. Cleared the moment the request is applied,
    // and also when the record is retired because Apple freed the page under a deferral. All four are written and
    // read ONLY from hook_unmapVA, on whatever thread the unmap arrived on, and they never gate a write on their
    // own: `rootwrite_withdraw_check` still authorises every clear, exactly as it did in 0.0.383.
    uint32_t ksDeferPending;  // 1 = a withdrawal is owed for this context
    uint32_t ksDeferFires;    // how many unmap fires were deferred since the request was recorded
    uint32_t ksDeferAtFire;   // the fire number (e->unmapFires) at which the FIRST deferral was recorded
    uint64_t ksDeferAtUs;     // the flight's start stamp at that instant, for the time-in-flight arithmetic
    // 0.0.423 (KEYSTONE-A-PRIME) — THE PER-CONTEXT "AN UNMAP THAT DID NOT DECIDE DEFER" MARKER. hook_unmapVA
    // increments it at ENTRY, before it reads the flight ring (C5 part 1, gKsRing) or decides anything. A call that
    // decides DEFER clears NOTHING, so
    // it RELEASES it at once (n48_ks_withdraw_hold == 0); every other call holds it and releases it on its one exit,
    // after its withdraw/re-arm/free/refusal branch. The COMMIT-time keystone REFUSES while it is NON-ZERO (no write, no
    // wait) and RE-READS it, with root[511], AFTER its four walks.: arm26's keystone ran while hook_unmapVA was
    // inside a withdrawal, so a write there would leave our PDE in Apple's table during Apple's own unmapVA. Accessed
    // only with __ATOMIC_SEQ_CST.
    // 0.0.418 (E4): a COUNTER, not a flag — two overlapping unmaps of one context must both be visible, so the first to
    // finish leaves it non-zero while the second is still in its window. The decrement is saturating (never below zero).
    uint32_t ksWithdrawing;
};
// 0.0.248 — widened for the TWO-CLIENT observe boot. One Metal client used
// SIX of these in r84/r85 and released none of them, so a second client could
// overflow a 16-entry table and lose exactly the context the boot exists to watch;
// a released entry is never reclaimed either (state stays 2 on purpose, so the
// history survives). 48 slots and a 32-line log cap cost ~2 KiB of static data and
// a few log lines. gVmCtxOverflow still reports the truth if even this is too small.
static constexpr unsigned kVmCtxSlots  = 48;
static constexpr unsigned kVmCtxLogCap = 32;
static VmCtxObs gVmCtx[kVmCtxSlots] {};
static uint32_t gVmCtxCreates   { 0 };
static uint32_t gVmCtxReleases  { 0 };
static uint32_t gVmCtxOverflow  { 0 };   // contexts seen past kVmCtxSlots
static uint32_t gVmCtxNonZeroAtCreate { 0 };   // the count that would FALSIFY the correction
static bool     gVmCtxHooked    { false };
static bool     gVmCtxGeomBad   { false };
static void    *gOrigCreateVMContext  { nullptr };
static void    *gOrigReleaseVMContext { nullptr };

// ---------------------------------------------------------------------------------------------------------------------
// THE CONTEXT LATCH (notes/M4-BOOT-RACE.md (d), notes/M4-CONTEXT-LATCH.md; the policy is ctx_latch.h, host-tested).
// ---------------------------------------------------------------------------------------------------------------------
// hook_createVMContext is the door every client passes before it can map or submit anything. With navi48-boot-chain bit 5
// the door is CLOSED from the moment the mode is configured (kext start, or `accel bootchain` before `fire`) and OPENS only
// at the chain's end, on one sample in which the SDMA drain, the render drain, the source hook and the ring neuter all
// report themselves live (latch_live_mask, below the source hook). A client that arrives while it is closed sleeps on
// gLatchLock until one BOOT-WIDE deadline (the first waiter anchors it, kLatchBoundNs later) and is then PARKED - never
// handed NULL, which panics in AMDAccelTask::free (see hook_createVMContext) - until an open admits it. kernel_task (pid 0)
// passes in every state: Apple's own start
// creates the kernel's context before accelerator-started (hp1/hp2 driverlog 1811 < 2043), i.e. before this chain exists.
//
// WHAT THE WAITING THREAD HOLDS (M4-CONTEXT-LATCH.md section 3, CONFIRMED by disassembly): it is inside
// IOAccelSharedUserClient2::start, which took the accelerator's main mutex (lck_mtx_lock(accel->0x88) at 0x145ad07d) and
// holds it across sharedStart -> createShared -> IOAccelShared2::init -> createUserGPUTask -> AMDAccelTask::init -> here.
// The chain never takes that mutex directly (the census in section 3). The deadline cannot BREAK a deadlock here - the only
// safe refusal at this door is parking - but its timeout line reports whether the chain moved while this thread waited
// (gChainProgress), so a deadlock is named, not guessed.
static constexpr uint64_t kLatchBoundNs = 30ull * 1000ull * 1000ull * 1000ull;   // 30 s: ~3x the chain's 10.3 s, 1/4 of watchdogd's 120 s
static n48_latch          gLatch {};           // zero-initialised = CLOSED and NOT enforced (0.0.360 behaviour)
static IOLock            *gLatchLock { nullptr };
static volatile uint32_t  gChainProgress { 0 };   // bumped by every boot-chain log line (CHAINLOG)
static constexpr unsigned kLatchPids = 12;
static struct {
    uint64_t passOff, admitted, bypassed, waited, refusedFailed, refusedTimeout, refusedIntr;
    uint64_t maxWaitUs, userSubsBeforeOpen, deadlockSuspected, openAtUs, logLines;
} gLatchStats {};
static struct { int pid; char name[20]; uint32_t waited, admitted, refused; uint64_t waitUs; } gLatchPid[kLatchPids] {};

static uint64_t latch_now_us() {
    uint64_t t = 0, ns = 0;
    clock_get_uptime(&t);
    absolutetime_to_nanoseconds(t, &ns);
    return ns / 1000ull;
}

// Every boot-chain line carries mach uptime in microseconds, stamped where it is written (the eleventh way to be wrong:
// dating an event by when an instrument noticed it).
#define CHAINLOG(fmt, ...) do { gChainProgress++; const uint64_t _cl_t = latch_now_us(); \
    HWLOG("boot-chain: [up %llu.%06llu s] " fmt, _cl_t / 1000000ull, _cl_t % 1000000ull, ##__VA_ARGS__); } while (0)

static void latch_note_pid(int pid, const char *nm, uint32_t d, bool waited, uint64_t waitUs) {
    for (unsigned i = 0; i < kLatchPids; i++) {
        if (gLatchPid[i].pid != pid && gLatchPid[i].name[0]) continue;
        if (!gLatchPid[i].name[0]) {
            gLatchPid[i].pid = pid;
            strlcpy(gLatchPid[i].name, nm[0] ? nm : "?", sizeof(gLatchPid[i].name));
        }
        if (waited) { gLatchPid[i].waited++; gLatchPid[i].waitUs += waitUs; }
        if (n48_latch_calls_apple(d)) gLatchPid[i].admitted++; else gLatchPid[i].refused++;
        return;
    }
}

// The gate for one createVMContext call, on the caller's own thread. It RETURNS ONLY TO CALL APPLE: PASS_OFF, ADMIT or
// BYPASS. A client the latch does not admit WAITS to the boot-wide deadline and is then PARKED - it keeps sleeping in 10 s
// slices and decides again - because a NULL context panics the kernel (AMDAccelTask::free 0xbdf576c dereferences
// this->0x10, which IOAccelTask::init writes only after a context exists; ctx_latch.h, M4-CONTEXT-LATCH.md section 3). A
// parked client is admitted if a slow chain opens the latch later; a FAILED latch parks it until the boot ends.
static void latch_gate(void *task) {
    if (!gLatch.enforced) { gLatchStats.passOff++; return; }   // set once before `fire`; never cleared after
    const int pid = proc_selfpid();
    const uint32_t who = pid == 0 ? N48_LC_KERNEL : N48_LC_CLIENT;   // IDENTITY: the calling proc, never the time
    char nm[32] = { 0 };
    proc_selfname(nm, (int)sizeof(nm));
    const uint64_t t0 = latch_now_us();
    const uint32_t prog0 = gChainProgress;
    uint32_t d = N48_LD_REFUSE_FAILED, st = N48_LATCH_FAILED, parkSlices = 0;
    bool waited = false, parked = false;
    if (who == N48_LC_KERNEL && !gLatchLock) { d = N48_LD_BYPASS; st = gLatch.state; }
    else if (!gLatchLock) {
        // Configure could not allocate the lock (latch FAILED at configure): nothing can wake anyone, so the client parks on
        // plain sleeps. It never calls Apple.
        for (;;) {
            if (!parked) {
                parked = true;
                HWLOG("ctx-latch: pid %d (%s) PARKED (no latch lock: FAILED at configure) - it will never call Apple this boot",
                      pid, nm);
            }
            IOSleep(10000);
        }
    } else {
        int wr = THREAD_AWAKENED;
        IOLockLock(gLatchLock);
        for (;;) {
            uint64_t now = 0;
            clock_get_uptime(&now);
            d = n48_latch_decide(&gLatch, who, now, wr == THREAD_INTERRUPTED ? 1u : 0u);
            const uint32_t act = n48_latch_action(d);
            if (act == N48_LA_CALL_APPLE) break;
            if (act == N48_LA_SLEEP_TO_DEADLINE) {
                if (!waited) {
                    waited = true;
                    gLatchStats.waited++;
                    uint64_t dns = 0;
                    absolutetime_to_nanoseconds(gLatch.deadline, &dns);
                    HWLOG("ctx-latch: [up %llu.%06llu s] pid %d (%s) WAITS in createVMContext (task %p) - the latch is CLOSED; "
                          "boot-wide deadline at up %llu.%06llu s. It holds no context, so it has submitted nothing and Apple "
                          "holds no stamp of it.", t0 / 1000000ull, t0 % 1000000ull, pid, nm, task,
                          dns / 1000000000ull, (dns / 1000ull) % 1000000ull);
                }
                // THREAD_UNINT, as Apple's own waiting_for_fEnabled sleeps on this accelerator (Navi48AccelPeer.cpp): a
                // signal must not change what the latch decides.
                wr = IOLockSleepDeadline(gLatchLock, &gLatch, gLatch.deadline, THREAD_UNINT);
                continue;
            }
            // N48_LA_PARK. Counted and explained once, then a line a minute.
            if (!parked) {
                parked = true;
                const uint64_t tp = latch_now_us();
                const uint32_t moved = gChainProgress - prog0;
                switch (d) {
                case N48_LD_REFUSE_FAILED:  gLatchStats.refusedFailed++; break;
                case N48_LD_REFUSE_TIMEOUT: gLatchStats.refusedTimeout++; break;
                default:                    gLatchStats.refusedIntr++; break;
                }
                if (d == N48_LD_REFUSE_TIMEOUT && waited && !moved) gLatchStats.deadlockSuspected++;
                HWLOG("ctx-latch: [up %llu.%06llu s] pid %d (%s) %s after %llu us; latch %s (%s). PARKED, NOT refused with NULL: "
                      "a NULL context panics in AMDAccelTask::free (0xbdf576c). It never calls Apple while the latch is not "
                      "OPEN. The boot chain logged %u line(s) while it waited%s", tp / 1000000ull, tp % 1000000ull, pid, nm,
                      n48_latch_decision_name(d), (unsigned long long)(tp - t0), n48_latch_state_name(gLatch.state),
                      n48_latch_fail_name(gLatch.fail_why), moved,
                      d != N48_LD_REFUSE_TIMEOUT ? "." : moved ? " - the chain is SLOW, not stuck: it may still open the latch."
                      : " - *** DEADLOCK SUSPECTED ***: no chain progress while this thread holds the accelerator mutex "
                        "(accel->0x88, taken in IOAccelSharedUserClient2::start). Parking cannot break it; a clean refusal "
                        "door upstream of the task (createUserGPUTask / newUserClient) is the fix.");
            } else if (++parkSlices % 6u == 0u) {
                HWLOG("ctx-latch: pid %d (%s) still PARKED (%u s; latch %s)", pid, nm, parkSlices * 10u,
                      n48_latch_state_name(gLatch.state));
            }
            uint64_t now2 = 0, slice = 0;
            clock_get_uptime(&now2);
            nanoseconds_to_absolutetime(10ull * 1000ull * 1000ull * 1000ull, &slice);
            wr = IOLockSleepDeadline(gLatchLock, &gLatch, now2 + slice, THREAD_UNINT);
        }
        st = gLatch.state;
        IOLockUnlock(gLatchLock);
    }
    const uint64_t t1 = latch_now_us(), waitUs = t1 - t0;
    if (d == N48_LD_ADMIT) gLatchStats.admitted++;
    else if (d == N48_LD_BYPASS) gLatchStats.bypassed++;
    if (waited && waitUs > gLatchStats.maxWaitUs) gLatchStats.maxWaitUs = waitUs;
    latch_note_pid(pid, nm, d, waited || parked, (waited || parked) ? waitUs : 0);
    if (gLatchStats.logLines < 256u) {   // cap 256 lines: bypasses are once per boot, clients once per context
        gLatchStats.logLines++;
        HWLOG("ctx-latch: [up %llu.%06llu s] createVMContext from pid %d (%s), task %p: %s%s; waited %llu us; latch %s "
              "(live at open %#x). Calling Apple's createVMContext.", t1 / 1000000ull, t1 % 1000000ull, pid, nm, task,
              n48_latch_decision_name(d), parked ? " AFTER BEING PARKED" : waited ? " AFTER WAITING" : "",
              (unsigned long long)((waited || parked) ? waitUs : 0), n48_latch_state_name(st), gLatch.live_at_open);
    }
}

// The table is written from Apple's own threads with no lock, exactly as the
// counters above it are (gVmInvals++ has been doing this since 0.0.52). For a
// read-only instrument with a handful of contexts a double-claimed slot would
// cost one duplicated log line and nothing else; a lock here would be the only
// lock in this file and would be new risk on Apple's thread for no measurement.
static VmCtxObs *vmctx_claim(void) {
    for (unsigned i = 0; i < kVmCtxSlots; i++)
        if (gVmCtx[i].state == 0) return &gVmCtx[i];
    gVmCtxOverflow++;
    return nullptr;
}

// 0.0.249 — r86 measured Apple REUSING a freed AMDHWVMContext allocation at
// the SAME address: create #5 and create #6 were both ctx 0xffffff86a99e8580, with
// different AMDAccelTasks and a release between them. A released entry keeps its slot
// on purpose (the history is the evidence), so a match on the pointer ALONE found the
// stale released record first and attributed the live client's release to it — which
// cost r86 its R2 measurement and suppressed the recycle check.
//
// This is not merely an instrument bug. Review guard G1 identifies a context by its
// pointer too, and.4 puts a mis-bound G1 in its worst row: a write at an address
// from a context Apple has already torn down, silent corruption of another process's
// GPU memory. Prefer a LIVE record; fall back to a released one only when no live
// record matches, so a genuine double-release is still recognised rather than lost.
static VmCtxObs *vmctx_find(void *ctx) {
    VmCtxObs *released = nullptr;
    for (unsigned i = 0; i < kVmCtxSlots; i++) {
        if (gVmCtx[i].state == 0 || gVmCtx[i].ctx != ctx) continue;
        if (gVmCtx[i].state == 1) return &gVmCtx[i];      // live wins, always
        if (!released) released = &gVmCtx[i];
    }
    return released;
}

// 0.0.249 — how many times a NEW context arrived at the address of one we already
// have a record for. r86 measured this happening; counting it turns "Apple reuses
// context pointers" from an anecdote into a rate, and any guard keyed on a pointer
// has to survive it.
static uint32_t gVmCtxPtrReuse { 0 };

// Read the root page-table address out of a LIVE context, behind the identity
// check rule 35 demands. Returns false (and leaves rootOut 0) when the record is
// not live, the pointer is not a kernel address, or the object no longer looks
// like the one we saw at create — which is what a recycled AMDHWVMContext would
// look like. READ-ONLY: it dereferences and returns, and writes nothing.
static bool vmctx_read_root(const VmCtxObs &e, uint64_t &rootOut, const char **whyOut) {
    rootOut = 0;
    const char *why = nullptr;
    if (e.state != 1 || !e.ctx)
        why = "not live";
    else if (reinterpret_cast<uintptr_t>(e.ctx) < kKernelHalfBase)
        why = "ctx is not a kernel address";
    // 0.0.250: the vtable may legitimately be OUR COPY now. patch_vmctx installs a
    // patched duplicate on every context we record, so that AMDHWVMContext slot 37
    // (unmapVA, 0.0.252) reaches our hook. Accept either the vtable seen at create or
    // the copy installed on THIS record - anything else is still a recycled object,
    // which is the case this check exists to catch.
    else if (*reinterpret_cast<void **>(e.ctx) != e.vt &&
             (!e.vtPatched || *reinterpret_cast<void **>(e.ctx) != e.vtPatched))
        why = "ctx vtable CHANGED - the object was recycled";
    else if (*reinterpret_cast<void **>(reinterpret_cast<uintptr_t>(e.ctx) + kVmCtxTaskOff) != e.task)
        why = "ctx->0x28 task CHANGED - the object was recycled";
    if (whyOut) *whyOut = why ? why : "identity check passed";
    if (why) return false;
    rootOut = *reinterpret_cast<uint64_t *>(reinterpret_cast<uintptr_t>(e.ctx)
                                            + kVmCtxVmptCtlOff + kVmptBlockAddrOff);
    return true;
}

// ---------------------------------------------------------------------------
// 0.0.252 — AMDHWVMContext slot 37 (unmapVA): THE WITHDRAWAL POINT, and in this
// build an OBSERVER THAT WRITES NOTHING.
//
// The whole of increment (iii) turns on this hook existing. Our root PDE lives in
// slot 511 of a page APPLE owns, allocates lazily and recycles; measured that
// the page is back in Apple's arena before releaseVMContext (VMM slot 41) runs, and
// is the next client's leaf page within ~4 s. So the entry must be withdrawn
// EARLIER than slot 41, and the entry to the unmapVA that frees the root is the
// last instant at which ctx+0xb8 still names the page AND the page is still ours.
//
// Three properties make this safe, all established from the binary (see the
// constants block above for the bytes):
//   1. at unmapVA ENTRY nothing has been freed - the arena return is downstream,
//      at freeVmBlock 0xbe11874, reached from unmapVMPT be1251c;
//   2. freeVMPT/unmapVMPT walk Apple's own CTL tree and never read a PDE, so Apple
//      can never follow our slot-511 entry into our L1 block;
//   3. the hook is installed PER OBJECT, on a private copy of the vtable, only for
//      contexts we recorded at slot 40. Apple's shared class vtable is never
//      written, and a context we did not record runs entirely unmodified code.
//
// THIS BUILD MEASURES ONLY.'s falsifier - "the field is already 0 at entry,
// or unmapVA never fires for a client ctx" - has never been evaluated, because the
// hook point that would have evaluated it never fired. Until it is, nothing is
// armed and nothing is withdrawn: `rootwrite 1` refuses outright (see the verb),
// so no code path in 0.0.252 can write into Apple's page table at all.
//
// THREAD CONTEXT, recorded as SUSPECTED rather than assumed. navi48_vram_read_mm
// takes a blocking IOLock and is documented "Thread context only", so a slot-37
// call arriving at interrupt context would be a problem. Evidence that it does
// not: unmapVA itself calls beginVMPTUpdate (be1257d) and endDMAUpdates (be125f4),
// which submit SDMA work, and r88's slot-38 hook called these same helpers from
// Apple's own thread without incident. Not proven; if a panic ever lands here,
// this paragraph is the first suspect.

// Defined further down beside the vmib walker. Declared here because the pageOffPD
// hook needs it and must be defined ahead of hook_createVMContext.
static uint64_t vmib_to_vram_off(uint64_t addr, uint64_t fbStart, uint64_t vramSize,
                                 bool &okOut);

// 0.0.257 — THE ARM, as one function with two callers.
//
// Declared here and defined far below beside `rootwrite`, the same idiom
// vmib_to_vram_off above uses, because the mapVA hook needs it thousands of lines
// before the verb does. It is deliberately NOT duplicated into the hook: this is the
// sequence that writes eight bytes into a live Apple page table, and two copies of it
// drifting apart is the defect removed from the ring-region size and the one
//'s reporting bug was a milder form of.
//
// Evaluates G1-G6 unchanged against `target` at `targetRoot`, and performs the
// two-call high-dword-first write when `perform` and every guard passes. Returns the
// guard number that refused, or kRootWriteOk (0) when the write was made.
struct VmCtxObs;
struct RootArmExtra;   // 0.0.356: the owner-selected verb mode's extra inputs, defined with the arm
// 0.0.259: `fromHook` carries the identity evidence the verb does not have - the
// mapVA zero -> non-zero transition proves Apple's lazy allocator handed this page to
// this context inside that very call. Only that path may re-adopt a stale entry. This
// declaration MUST match the definition's arity: an earlier version of this change left
// it at three arguments while the definition took four, and the hook's call site below
// resolved against this line and failed to compile.
static uint32_t rootwrite_arm_context(VmCtxObs *target, uint64_t targetRoot, bool perform,
                                      bool fromHook, const RootArmExtra *extra = nullptr);
static bool rootwrite_read_rlc_power(uint32_t &gpm, uint32_t &pg);   // 0.0.356, read-only

static uint32_t gVmCtxPatched     { 0 };   // contexts whose vtable we replaced with our copy
static uint32_t gVmCtxPatchFail   { 0 };   // contexts whose vtable geometry REFUSED the patch
static uint32_t gUnmapFires       { 0 };   // slot-37 calls seen for contexts we recorded
static uint32_t gUnmapLogged      { 0 };
static uint32_t gUnmapRootFreed   { 0 };   // calls where the root went non-zero -> 0 (P2)
static uint32_t gUnmapRootSurvived{ 0 };   // calls the root SURVIVED (P3: re-arm traffic)
static uint32_t gUnmapRootZeroAtEntry { 0 };  // THE FALSIFIER: already 0 when we were called
static uint32_t gUnmapSlotReadFail{ 0 };   // MM-window refusals reading root[511]
static uint32_t gWithdrawals      { 0 };   // root entries withdrawn at teardown
static uint32_t gWithdrawRefusals { 0 };   // G7 refusals: the slot no longer held our value
static uint32_t gWithdrawLogged   { 0 };
// 0.0.253 — the re-arm half. r89 measured the root SURVIVING 10 of 11 unmaps,
// so these are the counters of the common path, not of an exceptional one.
static uint32_t gRearms           { 0 };   // entries put back after a surviving unmap
static uint32_t gRearmRefusals    { 0 };   // the page survived but the slot was not reclaimable
static uint32_t gRearmSkippedFreed{ 0 };   // Apple freed the root: nothing to put back (intended)
static uint32_t gRearmLogged      { 0 };
static uint32_t gSlotTlbNoAck     { 0 };   // 0.0.356: withdraw/re-arm invalidates that got NO ACK
static void    *gOrigUnmapVA      { nullptr };
// 0.0.257 — the ARM POINT. r91 proved the arm cannot be placed from a
// step list: the root does not exist until Apple's lazy allocation runs inside mapVA,
// and the register naming it is programmed later still by SDMA our takeover releases.
// So we arm from AMDHWVMContext::mapVA (vtable slot 36, byte 0x120 -> 0xbe120f0), on
// the instant ctx->0x98+0x20 first becomes non-zero, under the SAME G1-G6.
static uint32_t gMapFires         { 0 };   // slot-36 calls seen for contexts we recorded
static uint32_t gMapLogged        { 0 };
static uint32_t gArmAttempts      { 0 };   // roots that appeared under our hook
static uint32_t gArmed            { 0 };   // arms all six guards permitted
static uint32_t gArmRefused       { 0 };   // arms a guard refused
static uint32_t gArmLastGuard     { 0 };   // the guard number that refused most recently
static uint32_t gArmSkippedCap    { 0 };   // arms declined because the global cap was reached
// 0.0.259: re-adoption of a stale entry, counted apart from a clean arm so a run
// that adopted can never be mistaken for one that armed into a zeroed slot.
static uint32_t gAdopted          { 0 };
static uint32_t gAdoptRefused     { 0 };
static void    *gOrigMapVA        { nullptr };
// G1 is idempotent PER CONTEXT, so without a global bound the arm would fire once for
// every context whose root appears (six or seven per boot in r89/r91). Each write is
// guarded and self-withdrawing, so this is a bound on blast radius, not a guard.
static constexpr unsigned kArmMaxContexts = 8;
// unmapVA is a HOT path, and HWLOG is not cheap: an IOLog per line plus an
// IOSimpleLock taken with interrupts disabled, into a buffer that STOPS
// (rule 27) rather than wrapping. So routine fires are capped - but the teardown
// line below is deliberately NOT, because it is bounded to once per context by
// construction and it is the whole measurement.
//
// 0.0.264: raised 12 -> 64. The site review could not say whether mapVA fires in
// the ~2.0 s window because r98 logged EXACTLY 12 `mapva:` lines - the cap was reached, so
// twelve was a lower bound presented where a total was needed. The ring is now 2 MiB
// (0.0.263), not 512 KiB, so the reason the cap was this tight is gone. The counters are
// ALSO surfaced in an out-param now, because a raised cap is still a cap and only the
// counter is a total.
// 0.0.383 (run `arm10`): raised 64 -> 384. PURE LOG CAP - it gates nothing but HWLOG emission
// (gUnmapLogged / gWithdrawLogged / gRearmLogged / gMapLogged); no counter, no ledger action and no
// control-flow decision reads it. `arm9` EXHAUSTED it at judged frame 18, so the ~5-7 ctx-5 unmaps
// between f18 and the f23 ask were UNOBSERVED and any one of them covering 0x400800000 would have
// defeated the entry with no line to show for it. 384 covers ~f250 at arm9's 1.5 unmapVA/judged-frame
// and costs ~143 KB of streamed log (447 B/line); the ring is 2 MiB and logstream drains it every 250 ms.
static constexpr unsigned kUnmapLogCap = 384;

// The root page's census, read through the MM window. 512 entries = 1024 dwords, and
// navi48_vram_read_mm caps at 64 dwords (rule 81), so this is 16 calls - cheap enough
// ONCE, but ruinous on a hot path, so its caller runs it once per boot and no more.
static void root_page_census(uint64_t rootOff, uint32_t &validOut, uint32_t &nonzeroOut,
                             bool &okOut) {
    validOut = 0; nonzeroOut = 0; okOut = true;
    for (uint32_t i = 0; i < 1024u && okOut; i += 64u) {
        uint32_t w[64] = { 0 };
        if (!navi48_vram_read_mm(rootOff + (uint64_t)i * 4u, w, 64)) { okOut = false; break; }
        for (uint32_t k = 0; k < 64u; k += 2) {
            const uint64_t ent = ((uint64_t)w[k + 1] << 32) | w[k];
            if (ent) nonzeroOut++;
            if (ent & 1ull) validOut++;
        }
    }
}

// M4-DESC-KEXT-PORT (notes/M4-DESC-KEXT-PORT.md): THE DESCRIPTOR-PATH SWITCH, OFF BY DEFAULT, and the epoch that invalidates the
// producer ledger. Defined here, ahead of their first reader (hook_unmapVA); the ledger and the rest of the path sit with the
// decide path (gfxsrc_policy). `accel gfxneuter 10 | M << 8` sets the switch (M 1 on, M 2 off, `10` alone reads it). While it is
// 0 nothing below reads, writes or calls anything the default path did not.
static volatile uint32_t gXdDescPort { 0u };
static volatile uint32_t gXdDpEpoch  { 0u };
// 0.0.380 — THE TWO LEDGER-CORRECTNESS SWITCHES, BOTH OFF BY DEFAULT, so a run can A/B them against today's
// behaviour. They are ONE unit (gfx_desc_port.h): an exact drop without the key keeps the WRONG entry when Apple re-maps a VA
//, and the key without the exact drop has nothing left to answer about (arm9: the ledger is EMPTY, 255 of 256 judged
// frames, because the unmap drops wholesale -). Throwing either moves the epoch, so the ledger starts empty under the new
// rule and no entry recorded under the old one is ever answered under the new one.
//   `accel gfxneuter 17 | M << 8`  M 1 on, M 2 off, `17` alone reads: n48_dl_unmap_rng's `exact` - the unmapVA's OWN range
//                                  against the entry's known extent, by ws_resprov.h's predicate. While 0, `va`/`size` are not
//                                  read by the ledger at all and every entry of the context is dropped, as before.
//   `accel gfxneuter 18 | M << 8`  M 1 on, M 2 off, `18` alone reads: the base-physical-page key. While 0 no page is resolved
//                                  at the ask (no walk is paid) and the answer is the old (ctx, VA, mode) one.
static volatile uint32_t gXdDlExact { 0u };
static volatile uint32_t gXdDlPgKey { 0u };
// 0.0.394 — KEEP ACROSS A COVERING UNMAP, `accel gfxneuter 29 | M << 8` (M 1 on, M 2 off, `29` alone
// reads). OFF BY DEFAULT AND OFF AT BOOT. It is the third ledger-correctness switch and it is meaningful only with 17 on
// (the exact drop gives it a range to keep by) and 18 on (the physical-page key is what decides a kept entry at the ask).
// The ledger reads the flag from `n48_dl.keep` (set from this verb in the branch below), so the locked drop AND the deferred
// drain honour it without a new argument at either call site. While it is 0 nothing in the ledger reads it and the drop and
// the classification are 0.0.393's line for line.
static volatile uint32_t gXdDlKeep { 0u };
// 0.0.382 — THE DEFERRED DRAIN, `accel gfxneuter 21 | M << 8` (M 1 on, M 2 off, `21` alone reads). OFF BY DEFAULT.
//'s two switches are provably useless without it: arm9's own dpled841 column shows the one entry fed at f1 under `ep 2`,
// f15 still `ep 2`, f22 already `ep 4`, and the FIRST ask at f23 - and n48_dl_sync runs at the TOP of gfxsrc_decide_frame,
// before the target walk and before any ask. The epoch therefore clears that entry BEFORE the exact-range rule is ever
// consulted. The epoch moves because gfxsrc_desc_unmap's LOCK-BUSY branch bumps it (arm9: 136 moves against `busy 146`).
// ON, that branch bumps NOTHING: the unmap's own event is already in the clear ring (n48_rp_clr_push is the first,
// unconditional statement of gfxsrc_desc_unmap, before IOLockTryLock and on both branches), and the next frame that holds
// gXdLock drains it per entry. THE DRAIN REPLACES THE BUMP; beside it, it would be worthless.
static volatile uint32_t gXdDlDrain { 0u };
// The clear-ring position the ledger has already absorbed. Read and written ONLY under gXdLock, and re-seated to `now` whenever
// the drain switch is thrown (with the epoch move that verb already makes, so no entry crosses a rule change).
static uint64_t gXdLedClr { 0ull };
static struct { uint64_t drains, wiped, ev, deferred; } gXdDrn {};
static void gfxsrc_desc_unmap(uint32_t ctxSeq, uint64_t va, uint64_t size);
// : THE RESIDENCY-PROVENANCE SWITCH, OFF BY DEFAULT (`accel gfxneuter 11 | M << 8`: M 1 on, M 2 off, `11` alone
// reads). It acts only while gXdDescPort is also on. On, a verified residency copy of the BOUND WindowServer's ADDR_SW_4KB_D_X
// resource is re-tiled to ADDR3_4KB_2D on the way into VRAM and ledgered (ws_resprov.h). While it is 0 nothing reads, writes or
// calls anything the default path did not.
static volatile uint32_t gXdResProv { 0u };
// build 0.0.450 item 1, switch 46, DEFAULT OFF (`accel gfxneuter 46 | M << 8`: M 1 on, M 2 off, `46` alone reads).
// Acts only while gXdResProv is also on (exactly like every other resprov behaviour). While 0, Navi48AccelPeer.cpp's
// residency copy admits only N48_RP_KIND_4KB_D_X_32 through n48_rp_shape_check/n48_rp_retile, unchanged from 0.0.449.
static volatile uint32_t gXdResProvKinds { 0u };
// build 0.0.450 item 3, switch 47, DEFAULT OFF (`accel gfxneuter 47 | M << 8`: M 1 on, M 2 off, `47` alone
// reads). ON, gfxsrc_desc_tiled_ok consults n48_rp_ok_carry (ws_resprov.h; same epoch, not superseded) instead of
// n48_rp_ok, so a residency-provenance entry recorded while DECIDE was the arm level may also answer at COMMIT.
static volatile uint32_t gXdRpOkCarryOn { 0u };
// build 0.0.486, switch 59, DEFAULT OFF (`accel gfxneuter 59 | M << 8`: M 1 on, M 2 off, `59` alone reads).
// an internal design note: ON (and only while gXdResProv is also on - hw_resprov_lin_on()), Navi48AccelPeer.cpp's
// residency copy writes mip 0 of a texture whose SYSTEM-MEMORY backing is LINEAR as gfx12 ADDR3_4KB_2D (ws_resprov.h
// section 6), the descriptor path's ask sees the T# for such an entry (gfxsrc_desc_tiled_okt: the entry must match the T#,
// and OUR placed T# is clamped to mip 0), and a committed colour target overlapping such an entry drops it. OFF, the copy,
// the ledger, every ask and every verdict are exactly today's (the step-0 lines, gated on switch 11 alone, are the only
// difference this build makes).
static volatile uint32_t gXdResProvLin { 0u };
static struct { uint64_t ev[N48_RP_LINEV_N]; uint64_t clamps; } gXdLinS {};
static void gfxsrc_rp_ws_gone();   // with the ledger, below: WindowServer's binding was dropped
// 0.0.362: WindowServer's binding is dropped the moment its bound context's root is freed (unmapVA) or the context
// is released - defined with the identity (ws_ident.h), below the GFX source hook's other state.
static void ws_note_gone(uint32_t seq, void *ctx, const char *where);
static void ws_vmib_line(uint64_t va);   // 0.0.362: `vmib` also resolves the VA through WindowServer's OWN root (by owner)

// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// 0.0.384 — THE KEYSTONE WITHDRAWAL'S IN-FLIGHT DEFERRAL. OFF BY DEFAULT; the rule is gfx_keystone.h's
// n48_ksd_eval, which is pure and host-tested with planted defects. Everything here is storage, plumbing and logging.
//
// `accel gfxneuter 22 | M << 8` — M 1 on, M 2 off, `22` alone reads it. 17/18/19/20/21 are taken, so
// 22 is the next free selector. WHILE IT IS 0 THIS FILE BEHAVES EXACTLY AS 0.0.383 DID: n48_ksd_eval's FIRST clause
// after the null check is `if (!d->on) return N48_KSD_NOW_OFF`, N48_KSD_NOW_OFF is not a deferral, and the withdrawal
// block below runs on precisely the condition it ran on before. An unarmed boot never reaches any of it at all —
// every line is inside `if (e->wrote && !e->withdrawn)` or its return-side partner, and `e->wrote` is 0 until some
// path has actually written root[511] for that context.
static volatile uint32_t gKsDeferOn { 0u };

// THE BOUND ON A DEFERRAL. SUSPECTED and justified from the only measured numbers we have: arm8 and arm9 both saw
// `fence828` match at POLL 1, ~0.3 s after the commit — the one measured commit-to-observed-retirement latency —
// and arm10's `channel 51 GFX is hung!` came at +8 s. 2 s is ~6x the former and ~1/4 of the latter. It is a compile-
// time constant on purpose: a deferral length that the run recipe could change by accident is a safety property that
// the run recipe could change by accident.
static constexpr uint64_t kKsFlightUs = 2000000ull;

// C5 part 1 (an internal design note Q1, gfx_flightring.h) — THE FLIGHT RING, REPLACING THE SINGLE KSTONE
// FLIGHT RECORD (0.0.384-0.0.431's `gKsFlight`/`gKsFlightSaved`). Written ONLY by gfxsrc_commit_try, which PUSHES a
// PENDING entry at the exact instant the COMMIT gate answers N48_CM_OK for a live rewrite (the same instant that
// already stamps gXdShotSpentUs) — BEFORE the keystone runs, preserving KEYSTONE-A-PRIME's "stamp before the marker
// read" order. hook_gfxCommitIB then moves the entry PENDING -> COMMITTED (the keystone proved it) or frees it back
// to FREE (the keystone refused it, item 2: a refusal frees ONLY its own entry — no other entry in the ring is ever
// touched by a refusal, which is what replaces 0.0.431's stash/restore of one shared record). A committed entry that
// the ring-walk exemption then NOPs (its IB never ran) is downgraded COMMITTED -> NOT_RUN. Every judged frame polls
// every COMMITTED entry against its OWN owned-slot fence (gfx_fence828.h's owned slot, by VRAM offset) and retires
// it (-> RETIRED) the instant it reads OURS; hook_unmapVA's deferral defers while ANY entry is still PENDING/
// COMMITTED/NOT_RUN and within its own bound, and may withdraw once every one of them has retired or expired.
static n48_fr_ring gKsRing {};
// build 0.0.522 (switch 76, gfx_spill.h): the spill tier's slice table, beside the flight ring its lifecycle follows (declared
// here so the ring's retirement paths - the judged-frame poll and ks_eop_at_expiry - can hand it their verdicts; the rest of the
// switch lives beside gUnitPool).
static n48_sp_table gSpill {};

// THE MOST RECENT FLIGHT'S OWN IDENTITY, for the readers that only ever needed "which flight is current" rather than
// the whole ring — gfx_fence828.h's committed record (`gXdF828.frame.flight`, set at promotion so a LATER flight's
// refused fence can never be answered by an earlier one's sticky latch) and the `kstone-defer` report lines, which
// named the single flight by its token seq. Never cleared (there is always "a most recent flight" once any commit has
// ever been marked COMMITTED this boot, exactly as `gKsFlight.seq` was never cleared either).
// 0.0.446 ( fix (1)): written ONLY at the COMMIT mark (hook_gfxCommitIB, n48_fr_commit_mark - the keystone
// proved the frame will run), no longer at the push. Through 0.0.445 it was written at the push (PENDING, before the
// keystone), so a keystone-refused frame's seq was named "the newest flight" and's falsifier could fire falsely.
static uint32_t gKsLastFlightSeq { 0u };

// C5 part 2 (an internal design note Q2) — "A FENCE READ CHANGED BUT NOT OURS" (corrupted), for the flight
// ring's own per-entry poll (never the legacy single-record poll, which already has its own `ever`/`revert_poll`
// latch). Counted at the ring poll loop below when a poll reads a NON-ZERO value that does not match the entry's
// own `want` on an entry that has not yet retired - the ring's per-entry state does not keep a sticky "ever
// matched" the way the legacy watch does, so this counts CHANGED-BUT-NOT-OURS only; a value that matched once and
// later reverted (the legacy watch's REVERTED) is not separately distinguished here. Read-only; gates nothing.
static uint64_t gKsFenceCorrupt { 0u };

// The counters this change is measured by. All read-only reporting; none of them gates anything.
static struct {
    uint64_t asks;            // withdrawal requests evaluated by the rule (the switch on or off)
    uint64_t deferrals;       // fires that left root[511] standing
    uint64_t requests;        // DISTINCT deferred withdrawals recorded (a request, not a fire)
    uint64_t applied;         // recorded requests later applied because the window ended
    uint64_t appliedEop, appliedTimeout;
    uint64_t torn;            // fail-closed withdrawals: the record or the clock was not usable
    uint64_t freedUnderDefer; // *** THE HAZARD *** Apple freed the root inside a call we deferred
    uint64_t windows;         // withdrawal windows instrumented (a clear happened and we read the fault status)
    uint64_t latchedInWindow; // windows in which the fault status went from ZERO to non-zero
    uint32_t lines;           // log budget for the per-fire deferral lines
    // C5 part 2 (an internal design note Q2, build 0.0.460) — A WITHDRAWAL THAT HAPPENED WHILE THE FLIGHT
    // RING STILL SHOWED A LIVE ENTRY: `kdArmed && !deferNow` (the withdrawal write below actually ran) with
    // `n48_fr_any_live(&gKsRing)` true at the SAME scan the verdict was computed from, and the verdict itself one
    // of NOW_TIMEOUT/NOW_TORN/NOW_OFF - i.e. we withdrew NOT because the ring was clean (NOW_EOP/NOW_NOT_IN_FLIGHT)
    // but despite it still showing a flight. Read by the continuous build's judged-frame-top comparison
    // (n48_cm_shot_stop_if_rose) against a snapshot taken at the continuous arm; never gates anything itself.
    uint64_t withdrawnWhileLive;
} gKsD {};
static constexpr uint32_t kKsDeferLogCap = 64u;

// Defined far below, with the drain and with the ONE fault-status reader this kext has. Declared here because
// hook_unmapVA sits ~13400 and ~14900 lines above them respectively and this is the only way to reach them.
static uint64_t drain_now_us();
static uint32_t vm_fault_read(uint32_t *lo, uint32_t *hi, uint32_t *alo, uint32_t *ahi);
// C5 part 1 (an internal design note Q1) — hook_unmapVA's OWN "was the committed frame's end of pipe
// observed" question is now the flight ring's (gKsRing, gfx_flightring.h): a RETIRED entry's own fence, not a
// single sticky latch. The old accessor this comment used to declare (`ks_eop_seen`, gXdF828.committed && ever)
// had no caller left once hook_unmapVA, gfxsrc_ts_after_slot and ks_defer_line all moved to the ring, and was
// removed rather than kept dead; gXdF828's own legacy single-record poll (declared with the GFX source hook,
// ~16500 lines below) still runs unchanged for its own "fence828:" report lines.
static void ks_defer_line(const char *how);   // the three-line read-out (below, beside the flight ring)
// build 0.0.473 item 2 — THE CONTINUOUS ARM'S PER-ARM LINE CAPS, REACHED FROM hook_unmapVA. Defined beside
// gXdContLog (~16900 lines below: the shot and the log state live there); declared here because hook_unmapVA's
// APPLYING line (~one per flight) and its withdrawal / re-arm REFUSED lines (one per unmap while the refusal holds)
// are the unmap path's lines that can repeat once per commit or faster under a 60-s continuous arm. Each answers
// true (print) whenever no continuous arm is live - one-shot and DECIDE boots print exactly as 0.0.472.
static bool xd_cont_apply_line();
static bool xd_cont_refusal_line();
// build 0.0.498 — SWITCH 65 (end of pipe asked at the deferral's expiry). The switch and the check are defined
// beside gXdContLog (~17100 lines below: gXdLock, gXdShot and the arm's logging state live there); declared here because
// hook_unmapVA is where the expiry is decided.
static volatile uint32_t gKsEopExpOn { 0u };   // switch 65; OFF at boot
static void ks_eop_at_expiry(const void *self, uint32_t ctxSeq, uint32_t fire, uint32_t *kdv, uint32_t *anyLive,
                             uint64_t *nowUs, uint32_t *nowOk, uint32_t *blkSeq, uint64_t *blkAtUs);

// 0.0.418 (an internal design note, E4) — THE WITHDRAWAL MARKER IS A COUNTER, AND THIS IS ITS DECREMENT.
// hook_unmapVA holds no lock from its clear of root[511], through Apple's unmapVA, to its re-arm, so two overlapping
// unmaps of one context are possible. As a flag (0.0.411), the second call's set was undone by the FIRST call's clear
// and the keystone was let into the second call's window. The counter's increment is one atomic fetch_add at the set
// site; the decrement is this saturating compare-exchange loop, which never goes below zero (n48_ks_withdraw_leave).
// The predicate the keystone refuses on is n48_ks_withdrawing: NON-ZERO, so two overlapping withdrawals both count.
static void ks_withdraw_leave_atomic(uint32_t *p)
{
    uint32_t cur = __atomic_load_n(p, __ATOMIC_SEQ_CST);
    while (cur != 0u &&
           !__atomic_compare_exchange_n(p, &cur, n48_ks_withdraw_leave(cur),
                                        false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        /* `cur` holds the live value on failure; the next iteration leaves one fewer again. */
    }
}

// =====================================================================================================================
// build 0.0.524 (an internal design note items 2-3) — SWITCH 79 (`t0src`, default OFF): THE MAP AND UNMAP RINGS.
// hook_mapVA records one entry AFTER Apple's mapVA returned (C3); hook_unmapVA records one at its ENTRY. Only for contexts we
// recorded (both hooks' scope checks run first, unchanged). READ-ONLY: the two note functions read their arguments, the uptime, the
// judged-frame count and - through kernel-pointer checks on the object, its vtable, its metaclass and the name -
// getMetaClass()->getClassName(), the object's +0xc (Apple reads it at 0xbe12176 `testl $0x10004, 0xc(%r13)`) and, only for
// AMDRadeonX6000_AMDAccelVidMemory, its +0x40. They call nothing else of Apple's, write only gT0Map / gT0Unmap / gT0Cls, and
// change no argument, return value, verdict, rung, gate, ledger or copy-guard state. With 79 OFF each hook adds one load and a branch.
// =====================================================================================================================
static volatile uint32_t gT0On { N48_T0_BOOT_ON };
static n48_t0_mapring gT0Map {};
static n48_t0_unmapring gT0Unmap {};
static n48_t0_cls gT0Cls {};
static uint64_t t0src_judged_now(void);   // defined beside gXdC, below
static uint64_t t0src_up_ms(void) {
    uint64_t t = 0ull, ns = 0ull;
    clock_get_uptime(&t);
    absolutetime_to_nanoseconds(t, &ns);
    return ns / 1000000ull;
}
static __attribute__((noinline)) void t0src_map_note(uint32_t ctxSeq, int pid, uint64_t va, void *mem, uint64_t off, uint64_t size,
                                                     uint64_t flags, uint64_t rc) {
    uint32_t cls = N48_T0_CLS_NONE, m0c = 0u;
    uint64_t mlen = 0ull;
    const uintptr_t mp = reinterpret_cast<uintptr_t>(mem);
    if (mp >= kKernelHalfBase && reinterpret_cast<uintptr_t>(*reinterpret_cast<void *const *>(mem)) >= kKernelHalfBase) {
        const OSMetaClass *mc = static_cast<const OSObject *>(mem)->getMetaClass();
        const char *name = (mc && reinterpret_cast<uintptr_t>(mc) >= kKernelHalfBase) ? mc->getClassName() : nullptr;
        if (name && reinterpret_cast<uintptr_t>(name) >= kKernelHalfBase) {
            cls = n48_t0_intern(&gT0Cls, name);
            m0c = *reinterpret_cast<const volatile uint32_t *>(static_cast<const char *>(mem) + 0xc);
            if (n48_t0_is_vidmem(name)) mlen = *reinterpret_cast<const volatile uint64_t *>(static_cast<const char *>(mem) + 0x40);
        }
    }
    (void)n48_t0_map_note(&gT0Map, t0src_up_ms(), t0src_judged_now(), ctxSeq, pid, va, off, size, (uint64_t)mp, mlen, m0c,
                          (uint32_t)flags, rc, cls);
}
static __attribute__((noinline)) void t0src_unmap_note(uint32_t ctxSeq, uint64_t va, uint64_t size) {
    (void)n48_t0_unmap_note(&gT0Unmap, t0src_up_ms(), ctxSeq, va, size);
}

// =====================================================================================================================
// build 0.0.526 — ITEM 1: THE MARKER WINDOW, TIMED (LOG-ONLY, UNCONDITIONAL), AND SWITCH 81.
// hook_unmapVA claims a slot of gMkh right after its marker fetch_add (kswin_enter: the slot's `holder` field is the thread's
// MARKER-HOLDER FLAG), times its parts into the slot (kswin_mark / kswin_part), clears the flag right before each release of the
// marker (kswin_unhold) and, right after that release, reads and frees the slot and records the window (kswin_end). The MM
// window's switch-37 yield (Navi48Bringup.cpp, the read and write paths) asks hw_mkh_gate whether its caller holds a marker: it
// accounts the spin to the holder's slot, and at switch 81 M4 (item 5) the holder skips the yield. Clock: drain_now_us, the one
// switch 64's wait uses. Nothing here writes a register, a page table, VRAM or anything of Apple's, and no decision reads the
// histograms. Stack: the table and the stats are statics; hook_unmapVA keeps one 32-bit token.
// =====================================================================================================================
static volatile uint32_t gKs81Mode { N48_KS81_OFF };   // switch 81; OFF at boot
static n48_mkh_table gMkh {};
static n48_kw_stats gKw {};
static struct { uint64_t kept, keptOn, noted; } gKs81 {};
static __attribute__((noinline)) uint32_t kswin_enter()
{
    return n48_mkh_enter(&gMkh, reinterpret_cast<uintptr_t>(current_thread()), drain_now_us());
}
static __attribute__((noinline)) void kswin_mark(uint32_t tok)
{
    if (n48_mkh_live(tok)) n48_mkh_mark(&gMkh, tok, drain_now_us());
}
static __attribute__((noinline)) void kswin_part(uint32_t tok, uint32_t part, uint32_t ran)
{
    if (n48_mkh_live(tok)) n48_mkh_part(&gMkh, tok, part, ran, drain_now_us());
}
static __attribute__((noinline)) void kswin_unhold(uint32_t tok) { n48_mkh_unhold(&gMkh, tok); }
// AFTER the release: the window ends HERE (the clock is read after ks_withdraw_leave_atomic returned). Always answers 0, so the
// DEFER path's `kwTok = kswin_end(...)` leaves nothing for the later marks to touch.
static __attribute__((noinline)) uint32_t kswin_end(uint32_t tok, uint32_t ctxSeq, uint32_t fire, uint32_t kdv)
{
    const uint64_t t1 = drain_now_us();
    n48_mkh_snap sn {};
    n48_mkh_end(&gMkh, tok, &sn);
    const uint64_t total = (sn.valid && t1 >= sn.t0) ? t1 - sn.t0 : 0ull;
    uint32_t evNo = 0u;
    if (n48_kw_record(&gKw, &sn, total, &evNo))
        HWLOG(N48_KW_EVENT_FMT, (unsigned long long)total, evNo, ctxSeq, fire, kdv, (unsigned long long)sn.dur[N48_KW_P_DESC],
              (unsigned long long)sn.dur[N48_KW_P_ENTRY], (unsigned long long)sn.dur[N48_KW_P_WD],
              (unsigned long long)sn.dur[N48_KW_P_ORIG], (unsigned long long)sn.dur[N48_KW_P_REARM], sn.mask, sn.yn,
              (unsigned long long)sn.yus, sn.skips, n48_ks81_mode_name(__atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED)));
    return 0u;
}
// The MM window's two questions (Navi48Bringup.cpp, inside switch 37's yield branch only).
uint32_t hw_mkh_gate(uintptr_t caller)
{
    return n48_mkh_gate(&gMkh, caller, n48_ks81_skip_yield(__atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED)));
}
void hw_mkh_spin(uint32_t g, uint64_t us) { n48_mkh_spin(&gMkh, g, us); }
// build 0.0.528 item 4 (measurement only, decision-inert): the marker holder's gVramMmLock wait.
static n48_kwl_stats gKwL {};
uint32_t hw_mkh_holder(uintptr_t caller) { return n48_mkh_holder(&gMkh, caller); }
void hw_mkh_lockwait(uint64_t us) { n48_kwl_note(&gKwL, us); }
// The bare-64 line (item 1): the bound in use is switch 81's (item 3).
static __attribute__((noinline)) void kswin_report_line()
{
    const uint32_t m81 = __atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED);
    HWLOG(N48_KW_REPORT_FMT, N48_KW_REPORT_ARGS(&gKw, n48_ks81_mode_name(m81), n48_ks81_wait_bound_us(m81)));
    // build 0.0.528 items 2 and 4: the second line (the first is full): the holder's gVramMmLock wait and switch 83's counters.
    const n48_tlb83_stats &t = amdgpu::gTlb83S;
    HWLOG(N48_KW2_FMT, n48_kw_c5(gKwL.n), n48_kw_c7(gKwL.sum), n48_kw_c5(gKwL.b[0]), n48_kw_c5(gKwL.b[1]), n48_kw_c5(gKwL.b[2]),
          n48_kw_c5(gKwL.b[3]), n48_kw_c5(gKwL.b[4]), n48_kw_c5(gKwL.b[5]), n48_kw_c5(gKwL.b[6]), n48_kw_c5(gKwL.b[7]),
          n48_kw_c6(gKwL.mx), __atomic_load_n(&amdgpu::gTlb83On, __ATOMIC_RELAXED) == N48_TLB83_ON ? "ON" : "OFF",
          n48_tlb83_c5(t.calls[N48_TLB83_ON]), n48_tlb83_c5(t.rd[0]), n48_tlb83_c5(t.rd[1]), n48_tlb83_c5(t.rd[2]),
          n48_tlb83_c5(t.rd[3]), n48_tlb83_c5(t.rd[4]), n48_tlb83_c5(t.rd[5]), n48_tlb83_c7(t.spinUs), n48_tlb83_c5(t.fell),
          n48_tlb83_c5(t.timeouts[N48_TLB83_ON]), n48_tlb83_c7(t.waitMax[N48_TLB83_ON]), n48_tlb83_c5(t.calls[N48_TLB83_OFF]),
          n48_tlb83_c5(t.timeouts[N48_TLB83_OFF]), n48_tlb83_c7(t.waitMax[N48_TLB83_OFF]));
}
static uint64_t hook_unmapVA(void *self, uint64_t va, uint64_t size) {
    typedef uint64_t (*Fn)(void *, uint64_t, uint64_t);
    // build 0.0.541 (switch 98, gfx_wc98.h): FIRST, for ANY context: a remap is in flight from here to EVERY return (RAII).
    const Wc98Remap<N48_WC_B_UNMAP_IN, N48_WC_B_UNMAP_OUT> wcRemap;

    // build 0.0.527 (an internal design note item 4; gfx_sk82.h): every unmapVA, of ANY context, before the scope check - a
    // switch-82 entry whose VA overlaps [va, va + size) is no longer trusted (size 0 = all). ONE load while 82 was never ON.
    if (gN48Sk82Live) navi48_sk82_ev(N48_SK82_EV_UNMAP, va, size);
    if (gN48D84Live) navi48_d84_unmap(va, size);   // build 0.0.529 (CG84.md item 7): a switch-84 key whose VA overlaps (size 0 = all)
    VmCtxObs *e = vmctx_find(self);
    // SCOPED, and this is the first thing that happens: a context we never recorded
    // at slot 40 is none of our business. unmapVA is a HOT path - every client unmap
    // arrives here - so an unrecorded context must cost one table scan and nothing
    // else: no deref, no MM window, no log, no delay.
    if (!e || e->state != 1)
        return reinterpret_cast<Fn>(gOrigUnmapVA)(self, va, size);

    // 0.0.423 (KEYSTONE-A-PRIME) — THE "AN UNMAP THAT DID NOT DECIDE DEFER" MARKER, SET FIRST.: this
    // call holds no lock from its clear of root[511], through Apple's unmapVA, to its re-arm, so the COMMIT-time
    // keystone on another thread could run inside that window and write our PDE during Apple's unmap. The marker closes
    // that window to the keystone: it is set HERE, before the flight ring is read (below) or anything is decided. A
    // call that decides N48_KSD_DEFER clears nothing, so it releases the marker at once and no longer over-refuses a
    // frame nothing threatens; every other call holds it to the ONE exit below the scope check (the final
    // `return rc`), after the withdraw/re-arm/free/refusal branches have all converged. 0.0.411 held it for every
    // call; the release below (n48_ks_withdraw_hold / `held`) is the whole of option A′.
    // 0.0.418 (E4): IT IS A COUNTER, NOT A FLAG. Two overlapping unmaps of one context are possible on this lock-free
    // span, and as a flag the first call to finish cleared the second call's marker early. The increment is an atomic
    // fetch_add and each release is ks_withdraw_leave_atomic, which never goes below zero.
    // FULL BARRIER: __ATOMIC_SEQ_CST, the same family the file already uses (__atomic_thread_fence with ACQUIRE/RELEASE
    // around the ring's per-entry state, __atomic_fetch_add RELAXED on the descriptor epoch); see the matching loads in
    // commit_keystone_arm. A context we never recorded returns above and has no record to mark - the keystone only
    // consults the BOUND context's record, so that exit is neither marked nor cleared.
    __atomic_fetch_add(&e->ksWithdrawing, 1u, __ATOMIC_SEQ_CST);
    if (gT0On) t0src_unmap_note(e->seq, va, size);   // build 0.0.524 item 3 (switch 79): at ENTRY (after the marker is SET FIRST), read-only
    navi48_c88_unmap(e->seq, va, size);   // build 0.0.546: a clock88w watch on this range dies (log only; one load unset)
    // build 0.0.526 (items 1 and 5): the marker-holder flag SET and the window's clock started, AFTER the fetch_add and
    // before this call's first MM-window access (the deferral's expiry poll, the entry read). Log-only; 0 = the table was full.
    uint32_t kwTok = kswin_enter();

    // ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════
    // 0.0.384 — MAY THIS WITHDRAWAL BE TAKEN NOW, OR IS A COMMITTED FRAME STILL IN FLIGHT?
    // 0.0.423: MOVED HERE, directly after the marker's increment, so a call that decides DEFER can release
    // the marker before it pays the entry sample and the root[511] read below. It reads only `e->wrote`/`withdrawn` and
    // the flight ring (C5 part 1, gKsRing), so it needs nothing computed below it.
    //
    // THE SAFETY ENVELOPE, and it is stated in full in gfx_keystone.h above n48_ksd_eval:
    //   WITHDRAW WHILE A COMMITTED FRAME IS IN FLIGHT => the walker finds root[511] absent, NACKs the NGG position
    //      ring write, and the engine hangs. CONFIRMED twice, bit-identical: arm3 and arm10, GCVM_L2_PROTECTION_
    //      FAULT_STATUS_LO32 0x0024295d (VMID 2, walker error 6 NACK, PERMISSION_FAULTS 0x5 = VALID|WRITE in the
    //      FAILURE set, MAPPING_ERROR, CID 0x14 = PA, WRITE, VA 0x23f0580000 = GE_POS_RING_BASE).
    //   NEVER WITHDRAW => a VALID PDE of ours is left in a page Apple has FREED, and that page is the next client's
    //      leaf page within ~4 s. That is the hazard 0.0.253 wrote this block for and it is not negotiable.
    //   BOUNDED DEFERRAL keeps both. While the frame is in flight nothing is cleared and nothing is invalidated;
    //      the request is RECORDED and the next unmap after the window ends performs the full withdrawal as today.
    //   IF THE TIMEOUT FIRES WITH THE FRAME STILL RUNNING we are back in exactly 0.0.383's position - the same three
    //      operations in the same order on the same entry, just later. SUSPECTED: same hazard, no worse.
    //   THE ONE HAZARD THIS ADDS: if the very call we deferred is the one in which Apple frees the root page, that
    //      page returns to the arena WITH our PDE still in it. We learn it only at the return (ctx+0x98+0x20 reads 0)
    //      and nothing can be written to the page by then. It is counted, logged UNCONDITIONALLY at the return below,
    //      and the record is retired; the residual is the un-cleaned PDE. Bounded by one window per committed frame.
    // FAIL CLOSED: no switch, nothing armed, no flight, a torn flight record, an unusable clock or a zero timeout all
    // answer WITHDRAW NOW. A deferral is a decision to leave a VALID PDE standing and is granted only on evidence.
    // THE HOT-PATH COST, bounded deliberately: unmapVA is every client unmap, so nothing below the `kdArmed` test
    // runs for a context in which we have never written root[511] - which is EVERY context on an unarmed boot. On an
    // armed one the extra work is one uptime read and a scan of the (at most 16-entry) flight ring, against the
    // MM-window reads and the TLB invalidate this path already pays. n48_fr_defer_verdict reads no entry when
    // `kdArmed` is 0, and answers OFF immediately when the switch is 0, so leaving the clock unread decides nothing.
    //
    // C5 part 1 (an internal design note Q1, gfx_flightring.h) — ITEM 4: "DEFERS while ANY entry is live and
    // within its bound; may WITHDRAW only when EVERY entry has retired by its own fence, or on the [per-entry]
    // timeout." n48_fr_defer_verdict asks that of the WHOLE ring and answers one of n48_ksd_eval's own N48_KSD_*
    // verdicts, so every existing reader of `kdv` below (n48_ksd_defer, n48_ksd_name) is unchanged. At exactly one
    // live entry it reduces field for field to n48_ksd_eval's own single-flight answer — the budget-1 identity
    // gfx_flightring_test.cpp proves by driving both on the same fixture.
    const uint32_t kdArmed = (e->wrote && !e->withdrawn) ? 1u : 0u;
    uint32_t kdNowOk = 0u, kdEop = 0u, kdBlockingSeq = 0u;
    uint64_t kdNowUs = 0ull, kdBlockingAtUs = 0ull;
    uint32_t kdv = N48_KSD_NOW_NOTHING;
    // C5 part 2 (an internal design note Q2) — CAPTURED for the continuous build's own "withdrawal inside a
    // flight" stop below; read-only, exactly like every other use of this presence scan on this path (see the
    // comment on n48_fr_any_live's call just below: it is never depended on for the WITHDRAW/DEFER decision
    // itself, only here as a REPORTING signal, same footing as gKsD's other counters).
    uint32_t kdAnyLiveAtScan = 0u;
    // build 0.0.498 — SWITCH 65, LATCHED ONCE FOR THIS CALL (this deferral decision): the expiry check below reads
    // this one value, never the switch's global again.
    const uint32_t ks65 = gKsEopExpOn ? 1u : 0u;
    if (kdArmed) {
        // ONE acquire fence before the ring is read AT ALL - gfx_flightring.h's own comment on n48_fr_entry explains
        // why this single fence, ahead of every scan below, covers every entry's `state` and `at_us` that this call
        // goes on to read (rather than needing one per entry): everything sequenced after it in program order on
        // THIS thread observes at least what the writer thread's own release fence (at the push, and at every later
        // transition) had published by the time this thread's most recent synchronising read happened.
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        // 0.0.444 (an internal review note (B) item 2, Q1 route 1) — THE RING SCAN RUNS BEFORE THE CLOCK IS READ, not
        // after. 0.0.443 read `drain_now_us()` here FIRST and scanned the ring inside n48_fr_defer_verdict SECOND,
        // so a push landing in between (a commit's gate stamp, on the OTHER thread) could hand the verdict a
        // `now_us` OLDER than that brand-new entry's own `at_us` - a future stamp purely from the reading order.
        // n48_fr_any_live is the cheap presence half of "the scan", run first; the clock is then read
        // UNCONDITIONALLY afterward (never skipped - n48_fr_any_live's own answer can go stale the instant it
        // returns, on a ring with no lock across threads, so nothing here may depend on believing it) and handed to
        // n48_fr_defer_verdict's own, authoritative second scan. This narrows, but on a lock-free ring can never
        // fully close, the window a push can land in between the two reads - which is exactly why the SECOND half
        // of this fix matters more: n48_fr_defer_verdict now treats ANY future stamp as age 0 (still-live, not
        // ring-wide TORN), so a residual race here can only ever make this call DEFER a little more readily, never
        // withdraw earlier than a race-free read would have.
        kdAnyLiveAtScan = n48_fr_any_live(&gKsRing);
        kdNowUs = drain_now_us();
        kdNowOk = kdNowUs ? 1u : 0u;
        kdv = n48_fr_defer_verdict(&gKsRing, gKsDeferOn ? 1u : 0u, kdNowOk, kdNowUs, kKsFlightUs,
                                   &kdBlockingSeq, &kdBlockingAtUs);
        // build 0.0.498 — AT THE DEFERRAL'S EXPIRY, ASK THE FENCE FIRST. With switch 65 ON and the
        // verdict NOW_TIMEOUT, ks_eop_at_expiry reads the owned fence slot of every committed entry past its bound (a pure
        // MM-window read) and retires the ones that read OURS through the ring's own n48_fr_poll_entry, under gXdLock
        // (try-locked; busy = nothing read); if any retired it re-runs the scan, the clock and the verdict above into these
        // same locals, so EVERYTHING below - deferNow, the marker's release, APPLYING, withdrawnWhileLive, the withdrawal
        // itself - is decided from the verdict after the poll. Nothing retired: the locals are untouched (today's TIMEOUT).
        if (ks65 && kdv == N48_KSD_NOW_TIMEOUT)
            ks_eop_at_expiry(self, e->seq, e->unmapFires + 1u, &kdv, &kdAnyLiveAtScan, &kdNowUs, &kdNowOk,
                             &kdBlockingSeq, &kdBlockingAtUs);
        kdEop = (kdv == N48_KSD_NOW_EOP) ? 1u : 0u;
    }
    const uint32_t deferNow = n48_ksd_defer(kdv);
    if (kdArmed) gKsD.asks++;
    if (kdv == N48_KSD_NOW_TORN) gKsD.torn++;
    // 0.0.423 (KEYSTONE-A-PRIME) — THE EARLY RELEASE. `n48_ks_withdraw_hold(kdv)` is 0 for the ONE verdict
    // that leaves root[511] standing (N48_KSD_DEFER) and 1 for every other; a deferring call therefore drops the marker
    // HERE, before the entry read and the MM window, instead of holding it to the exit. Every other call is unchanged:
    // `held` is 1 and the single release at the exit below covers it exactly as 0.0.411's did.
    const uint32_t held = n48_ks_withdraw_hold(kdv);
    if (!held) kswin_unhold(kwTok);   // build 0.0.526: the flag cleared RIGHT BEFORE the release
    if (!held) ks_withdraw_leave_atomic(&e->ksWithdrawing);
    if (!held) kwTok = kswin_end(kwTok, e->seq, e->unmapFires + 1u, kdv);   // ... and the window ends RIGHT AFTER it (answers 0)

    e->unmapFires++;
    gUnmapFires++;
    // M4-DESC-KEXT-PORT (switch on only): a surface this context's translated frames wrote may be gone or re-used - the
    // ledger entries keyed by this context are no longer proof of anything.
    kswin_mark(kwTok);   // build 0.0.526 item 1 (D)
    if (gXdDescPort) gfxsrc_desc_unmap(e->seq, va, size);   //: the unmap's own range, not just its context
    kswin_part(kwTok, N48_KW_P_DESC, gXdDescPort ? 1u : 0u);

    // --- ENTRY SAMPLE. Both of these are plain derefs inside the object Apple
    // allocated, behind the identity check rule 35 demands.
    kswin_mark(kwTok);   // build 0.0.526 item 1 (E): the root, its entry count and root[511] through the MM window
    uint64_t rootAtEntry = 0;
    const char *why = "ok";
    const bool rootOk = vmctx_read_root(*e, rootAtEntry, &why);
    uint32_t entryCount = 0;
    if (rootOk)
        entryCount = *reinterpret_cast<volatile uint32_t *>(
            reinterpret_cast<uintptr_t>(self) + kVmCtxVmptCtlOff + kVmptEntryCountOff);
    // THE FALSIFIER, counted: if the field is already 0 when we are called, this hook
    // point is still too late and's caller enumeration is incomplete.
    if (rootOk && rootAtEntry == 0) gUnmapRootZeroAtEntry++;

    // root[511] through the MM window. This is the one expensive read on the path -
    // a blocking IOLock plus three MMIO accesses per dword - and it is EXACTLY what
    // the withdrawal itself will cost, so paying it here measures the real design
    // rather than a cheaper stand-in for it.
    uint64_t fbStart = 0, vramSize = 0;
    const bool haveAperture = navi48_vram_aperture(fbStart, vramSize);
    uint64_t rootOff = 0, slot511 = 0;
    bool offOk = false, slotRead = false;
    if (rootOk && rootAtEntry && haveAperture) {
        rootOff = vmib_to_vram_off(rootAtEntry, fbStart, vramSize, offOk);
        if (offOk) {
            uint32_t d[2] = { 0, 0 };
            if (navi48_vram_read_mm(rootOff + (uint64_t)kRingRootSlot * 8u, d, 2)) {
                slot511 = ((uint64_t)d[1] << 32) | d[0];
                slotRead = true;
            } else {
                gUnmapSlotReadFail++;
            }
        }
    }
    kswin_part(kwTok, N48_KW_P_ENTRY, 1u);

    const bool logThis = (gUnmapLogged < kUnmapLogCap);
    if (logThis) {
        gUnmapLogged++;
        uint32_t nValid = 0, nNonzero = 0;
        bool censusOk = false;
        // 16 MM-window batches. ONCE per boot, on the first fire we log - never per
        // call, which on this path would be ruinous.
        if (offOk && gUnmapLogged == 1)
            root_page_census(rootOff, nValid, nNonzero, censusOk);
        HWLOG("unmapva: ENTRY for ctx %p (create #%u, fire #%u of this context) va %#llx "
              "size %#llx - ctx+0x98+0x20 = %#018llx (%s); ctx+0x98+0x30 root-entry count "
              "= %u; root[511] @ vram+%#llx = %#018llx (%s); first-fire census %s: %u "
              "VALID, %u non-zero of 512. We have written %s for this context. %s",
              self, e->seq, e->unmapFires, (unsigned long long)va,
              (unsigned long long)size, (unsigned long long)rootAtEntry,
              rootOk ? "identity check passed" : why, entryCount,
              (unsigned long long)(rootOff + (uint64_t)kRingRootSlot * 8u),
              (unsigned long long)slot511,
              slotRead ? "read" : "NOT READ - no root, or the MM window refused",
              censusOk ? "read" : "not run", nValid, nNonzero,
              e->wrote ? "an entry" : "NOTHING",
              // 0.0.356: this line used to end "THIS HOOK WRITES NOTHING - 0.0.252 is
              // observation only" unconditionally, true only until 0.0.253 added the withdrawal
              // and re-arm below. An eighth string that lied; it now says what this call will do.
              // 0.0.384: a NINTH string, for the same reason as the eighth. With the in-flight
              // deferral on, "this call WITHDRAWS it below" is FALSE on a deferred fire - and a line that says a
              // write happened when none did is the exact instrument failure the project's rules list.
              // The verdict is computed ABOVE this log for no other reason than to keep this sentence true.
              !(e->wrote && !e->withdrawn)
                  ? "Nothing of ours is armed in this context, so this call writes nothing."
                  : deferNow
                      ? "OUR ENTRY IS ARMED AND THIS CALL WRITES NOTHING: a committed frame is IN FLIGHT, so the "
                        "withdrawal is DEFERRED and root[511] is left standing (see the `kstone-defer:` line)."
                      : "OUR ENTRY IS ARMED: this call WITHDRAWS it below (8-byte clear, G7-checked) and "
                        "re-arms it at the return if the root survives.");
    }

    // The APPLICATION of a recorded request: the window has ended and something of ours is still standing. It is
    // logged with the fire number and the time spent in flight, because those two numbers are what a reviewer needs
    // to tell a deferral that was applied from one that was simply never taken.
    if (kdArmed && !deferNow && e->ksDeferPending) {
        gKsD.applied++;
        if (kdv == N48_KSD_NOW_EOP) gKsD.appliedEop++;
        else if (kdv == N48_KSD_NOW_TIMEOUT) gKsD.appliedTimeout++;
        // NOTE WHAT "APPLYING" IS AND IS NOT. There is no new write here. The withdrawal that runs below is 0.0.253's,
        // byte for byte, on the same guard (rootwrite_withdraw_check) - the only thing the deferral ever did was make
        // an EARLIER call skip it. So "applied" means "the first call after the window took the withdrawal it always
        // would have taken", and a reviewer reading this line is reading a LOG, not a second code path.
        // 0.0.444 (an internal review note (B) item 8) — "THE FLIGHT" IS NAMED BY THE NEWEST PUSH (`gKsLastFlightSeq`),
        // not the oldest. 0.0.443 named this line's flight by `kdBlockingSeq` (the ring's OLDEST still-live entry),
        // which breaks's own falsifier ("must read the LAST committed seq") the instant a second commit is in
        // flight. The oldest blocking entry is kept as a SECOND field (still useful: it is the one actually still
        // running when the window closed).
        // build 0.0.473 item 2: about one per flight, so capped per continuous arm (N48_CM_CONT_LOG_APPLY_LINES);
        // gKsD.applied / appliedEop / appliedTimeout above still count every one, on every read.
        if (xd_cont_apply_line())
        HWLOG("kstone-defer: APPLYING the deferred withdrawal for ctx %p (create #%u, fire #%u) - %s. It was recorded "
              "at fire #%u against commit stamp %llu and %u fire(s) were deferred behind it; the NEWEST flight is "
              "token seq %u; the ring's oldest still-live entry (if any) is token seq %u (%s), %llu of %llu us bound "
              "when the window closed. The withdrawal below is 0.0.253's, unchanged - nothing new is written.",
              self, e->seq, e->unmapFires, n48_ksd_name(kdv), e->ksDeferAtFire,
              (unsigned long long)e->ksDeferAtUs, e->ksDeferFires, gKsLastFlightSeq, kdBlockingSeq,
              e->ksDeferAtUs == kdBlockingAtUs ? "the same frame" : "A DIFFERENT COMMIT - the flight record moved",
              (unsigned long long)(kdBlockingAtUs && kdNowUs >= kdBlockingAtUs ? kdNowUs - kdBlockingAtUs : 0ull),
              (unsigned long long)kKsFlightUs);
        e->ksDeferPending = 0; e->ksDeferFires = 0; e->ksDeferAtFire = 0; e->ksDeferAtUs = 0;
    }
    if (deferNow) {
        gKsD.deferrals++;
        e->ksDeferFires++;
        if (!e->ksDeferPending) {
            gKsD.requests++;
            e->ksDeferPending = 1; e->ksDeferAtFire = e->unmapFires; e->ksDeferAtUs = kdBlockingAtUs;
        }
        if (gKsD.lines < kKsDeferLogCap) {
            gKsD.lines++;
            // 0.0.444 (item 8): the NEWEST flight (gKsLastFlightSeq) is named beside the oldest still-blocking
            // entry (kdBlockingSeq) - see the APPLYING line's comment above for why the oldest alone is wrong.
            HWLOG("kstone-defer: DEFERRED for ctx %p (create #%u, fire #%u) va %#llx size %#llx - %s. root[511] @ "
                  "vram+%#llx is LEFT STANDING at %#018llx: NO clear, NO hdp flush, NO TLB invalidate. Newest flight "
                  "token seq %u, oldest blocking seq %u committed %llu us ago, bound %llu us, end-of-pipe observed "
                  "%u. Apple's original unmapVA still runs immediately below. Deferred fires for this request: %u.",
                  self, e->seq, e->unmapFires, (unsigned long long)va, (unsigned long long)size, n48_ksd_name(kdv),
                  (unsigned long long)(rootOff + (uint64_t)kRingRootSlot * 8u), (unsigned long long)slot511,
                  gKsLastFlightSeq, kdBlockingSeq, (unsigned long long)(kdNowUs - kdBlockingAtUs),
                  (unsigned long long)kKsFlightUs, kdEop, e->ksDeferFires);
        }
    }
    // 0.0.384 — THE IN-WINDOW FAULT-STATUS READ. GCVM_L2_PROTECTION_FAULT_STATUS_LO32 is FIRST-FAULT
    // LATCHED, so a single sample inside the window cannot tell a fault that latched THERE from one latched minutes
    // earlier. Two samples can: `open` is taken immediately after the clear + flush + invalidate, `close` just before
    // the re-arm writes the entry back. A transition from ZERO at `open` to non-zero at `close` is the one log line
    // that settles whether PA's write fell INSIDE a withdrawal window or beside one - no second run required.
    // READ-ONLY: vm_fault_read is the ONE reader this kext has, it writes nothing and clears nothing.
    uint32_t fwOpenLo = 0u, fwOpenOk = 0u, fwOpened = 0u;
    // --- THE WITHDRAWAL (0.0.253), PREDICATE-FREE BY DESIGN.
    //
    // We do not try to guess whether THIS call will free the root. That is decided
    // inside unmapVMPT's recursion at be12481/be12485, after we have already run, and
    // r89 measured the root surviving 10 of 11 unmaps - so a guess would be wrong far
    // more often than right. Instead we take our entry down on ANY unmap of an armed
    // context and put it back at the return if the page survived. That is safe by
    // construction: rootwrite_withdraw_check can only ever authorise zeroing the exact
    // eight bytes we wrote, in the page we wrote them into, while the context still
    // names that page. It can never touch an Apple entry or another client's page.
    //
    // 0.0.384: `&& !deferNow` is the ONLY change to this condition, and with the switch off n48_ksd_eval cannot
    // return N48_KSD_DEFER, so `deferNow` is 0 on every path and this reads exactly as 0.0.383's did.
    // C5 part 2 (an internal design note Q2) — "A WITHDRAWAL INSIDE A FLIGHT". This IS the withdrawal (the
    // block below runs); `deferNow` is false (nothing deferred it) yet the ring's own presence scan, taken at the
    // top of this call, still saw a live entry - so this withdrawal did not happen because the ring was clean
    // (NOW_EOP / NOW_NOT_IN_FLIGHT), it happened DESPITE a flight still showing, on one of the three verdicts that
    // fall back to 0.0.383's unconditional withdraw (NOW_TIMEOUT the bound expired, NOW_TORN the ring could not be
    // trusted, NOW_OFF the switch is off). Counted here, read-only, for the continuous build's judged-frame-top
    // comparison (n48_cm_shot_stop_if_rose); it gates nothing on this path.
    if (kdArmed && !deferNow && kdAnyLiveAtScan &&
        (kdv == N48_KSD_NOW_TIMEOUT || kdv == N48_KSD_NOW_TORN || kdv == N48_KSD_NOW_OFF))
        gKsD.withdrawnWhileLive++;
    kswin_mark(kwTok);   // build 0.0.526 item 1 (W): recorded only when the clear ran (fwOpened)
    if (e->wrote && !e->withdrawn && !deferNow) {
        RootWithdrawInputs wi;
        memset(&wi, 0, sizeof(wi));
        wi.wrote           = e->wrote;
        wi.withdrawn       = e->withdrawn;
        wi.slotRead        = slotRead ? 1u : 0u;
        wi.rootNow         = rootAtEntry;
        wi.rootPageAtWrite = e->rootPageAtWrite;
        wi.slot511         = slot511;
        wi.rootWritten     = e->rootWritten;
        const uint32_t wv = rootwrite_withdraw_check(&wi);
        if (wv == kRootWithdrawOk && offOk) {
            // LOW dword first, so VALID drops before the address does - the exact
            // reverse of the arming order, for the same torn-entry reason.
            const uint32_t zero = 0;
            const uint64_t at = rootOff + (uint64_t)kRingRootSlot * 8u;
            n48_wc_bump(&gN48WcGen, N48_WC_B_KS_WITHDRAW);   // build 0.0.541 (switch 98): the keystone's root[511] clear
            const bool wLo = navi48_vram_write_mm(at, &zero, 1);
            const bool wHi = navi48_vram_write_mm(at + 4, &zero, 1);
            uint32_t b[2] = { 0xffffffffu, 0xffffffffu };
            const bool rb = navi48_vram_read_mm(at, b, 2);
            const uint64_t after = ((uint64_t)b[1] << 32) | b[0];
            const bool hdp = navi48_hdp_flush_now();
            // 0.0.374 — THE INVALIDATE IS FOR THE VMID THIS ENTRY WAS ARMED ON. Until the 2
            // was written into the call, exactly as the arm path's was before threaded it; retired the
            // keystone's VMID-2 narrowing, so an entry armed on a non-2 VMID would have been taken down behind a
            // flush of VMID 2's TLB - the wrong TLB, silently. PROVABLY INERT FOR EVERY OTHER ENTRY: every arm
            // goes through rootwrite_arm_context, which records the VMID it actually invalidated, and that is
            // kRootArmDefaultTlbVmid (2) for all four callers that do not supply one. The zero fallback covers the
            // only other case - an entry recorded but not yet invalidated - with the literal this line has always
            // passed. Same call, same flush type, same position in the sequence.
            const uint32_t wvm = e->tlbVmidAtWrite ? e->tlbVmidAtWrite : 2u;
            const bool tlb = navi48_gmc_flush_tlb_vmid(wvm, 0);
            e->withdrawn = 1;
            // Nothing of ours is standing now, so there is no acknowledged mapping left to claim. The VMID is kept
            // so the re-arm below knows whose TLB to invalidate when it puts the entry back.
            e->tlbAckAtWrite = 0;
            gWithdrawals++;
            if (!tlb) gSlotTlbNoAck++;
            // 0.0.384 — THE WINDOW IS NOW OPEN: root[511] is zero, the HDP is flushed and the armed
            // VMID's TLB has been told. This is the FIRST of the two fault-status samples; the second is taken at
            // the top of the re-arm below, just before the entry goes back. READ-ONLY, nothing cleared.
            fwOpenOk = vm_fault_read(&fwOpenLo, nullptr, nullptr, nullptr);
            fwOpened = 1u;
            gKsD.windows++;
            if (gWithdrawLogged < kUnmapLogCap) {
                gWithdrawLogged++;
                uint32_t gpm = 0, pg = 0;   // 0.0.356: gfx power at THIS write too (read-only)
                (void)rootwrite_read_rlc_power(gpm, pg);
                HWLOG("unmapva: WITHDRAWN for ctx %p (create #%u, fire #%u) - root[511] @ "
                      "vram+%#llx cleared LOW dword first (lo %s, hi %s), reads back %#018llx "
                      "(%s); hdp %s, GFXHUB vmid-%u TLB invalidate %s; RLC_GPM_STAT %#010x RLC_PG_CNTL "
                      "%#010x. Our entry is DOWN before "
                      "Apple's arena return, so if this call frees the page it goes back clean.",
                      self, e->seq, e->unmapFires, (unsigned long long)at,
                      wLo ? "ok" : "FAILED", wHi ? "ok" : "FAILED",
                      (unsigned long long)after,
                      (rb && after == 0) ? "ZERO as intended"
                                         : "NOT ZERO - the clear did not take",
                      hdp ? "ok" : "FAILED", wvm, tlb ? "ok" : "FAILED", gpm, pg);
            }
        } else {
            gWithdrawRefusals++;
            if (xd_cont_refusal_line())   // 0.0.473 item 2: per-arm capped under a continuous arm; counted above
            HWLOG("unmapva: WITHDRAWAL REFUSED for ctx %p (create #%u, fire #%u) - verdict %u "
                  "(1 not armed, 2 slot unread, 3 page moved, 4 G7 the slot is not ours), "
                  "offset resolved %s. root now %#018llx, page we wrote %#018llx, slot511 "
                  "%#018llx, we wrote %#018llx. NOTHING was written - a refusal always leaves "
                  "the page untouched, which is the safe side of this guard.",
                  self, e->seq, e->unmapFires, wv, offOk ? "yes" : "NO",
                  (unsigned long long)rootAtEntry, (unsigned long long)e->rootPageAtWrite,
                  (unsigned long long)slot511, (unsigned long long)e->rootWritten);
        }
    }

    kswin_part(kwTok, N48_KW_P_WD, fwOpened);

    // --- DELEGATE.
    kswin_mark(kwTok);   // build 0.0.526 item 1 (O)
    const uint64_t rc = reinterpret_cast<Fn>(gOrigUnmapVA)(self, va, size);
    kswin_part(kwTok, N48_KW_P_ORIG, 1u);

    // --- RETURN SAMPLE, and this is the measurement. unmapVA does not delete the
    // context (releaseVMContext does, later), so the object is still alive and the
    // identity check still applies. be1252a is what zeroes this field, downstream of
    // the arena return at freeVmBlock 0xbe11874 - so a field that WAS non-zero and
    // now reads 0 is Apple telling us, after the fact, that THIS call freed the root
    // page. That needs no predicate at entry, which is the point.
    uint64_t rootAtReturn = 0;
    const char *why2 = "ok";
    const bool rootOk2 = vmctx_read_root(*e, rootAtReturn, &why2);
    const bool freedByThisCall = rootOk && rootAtEntry && rootOk2 && rootAtReturn == 0;
    if (freedByThisCall) gUnmapRootFreed++;
    if (freedByThisCall) ws_note_gone(e->seq, e->ctx, "unmapVA freed its root");   // 0.0.362: a no-op unless it is WindowServer's
    else if (rootOk2 && rootAtReturn) gUnmapRootSurvived++;

    // --- RE-ARM (0.0.253). r89 measured this as the COMMON case, not a rare
    // correction: the root survived 10 of 11 unmaps. rootAtReturn == 0 is Apple's OWN
    // signal that it freed the page inside this call (be1252a zeroes the field
    // downstream of the arena return at be11874), and in that case we do NOTHING -
    // our entry died with the page, which is precisely the outcome this design wants.
    // We leave the record marked DOWN there, so a later unmap refuses cleanly on
    // "page moved" rather than writing at an address Apple has already reallocated.
    const uint32_t kwRe = (e->wrote && e->withdrawn) ? 1u : 0u;   // build 0.0.526 item 1 (R): the branch below runs
    kswin_mark(kwTok);
    if (e->wrote && e->withdrawn) {
        // 0.0.384 — THE SECOND FAULT-STATUS SAMPLE, CLOSING THE WINDOW THIS CALL OPENED. The register
        // is first-fault LATCHED and nothing here clears it, so ONE sample can never say WHEN a fault latched. The
        // PAIR can: ZERO at the open and non-zero at the close means the fault latched INSIDE the window in which
        // root[511] was absent and the TLB had been told so. That is arm3's and arm10's condition, and this line is
        // the single piece of evidence that decides whether the NACK fell inside a window or beside one.
        if (fwOpened) {
            uint32_t fwLo = 0u, fwHi = 0u, fwALo = 0u, fwAHi = 0u;
            const uint32_t fwOk = vm_fault_read(&fwLo, &fwHi, &fwALo, &fwAHi);
            const bool latched = (fwOpenOk && fwOpenLo == 0u && fwOk && fwLo != 0u);
            if (latched) gKsD.latchedInWindow++;
            // A transition can happen AT MOST ONCE per `accel faultclear` (the latch is never cleared here), so the
            // discovery line is deliberately outside the cap - a cap that could hide it would hide the measurement.
            if (latched || gKsD.lines < kKsDeferLogCap) {
                if (!latched) gKsD.lines++;
                const uint64_t fva = (((uint64_t)(fwAHi & 0xFu) << 32) | fwALo) << 12;
                HWLOG("kstone-window: ctx %p (create #%u, fire #%u) - GCVM_L2_PROTECTION_FAULT_STATUS_LO32 at the "
                      "OPEN of this withdrawal window (after the clear + hdp + vmid-%u invalidate) %#010x (%s), at "
                      "the CLOSE (before the re-arm) %#010x (%s). %s VMID %u, walker error %u, permission %#x, "
                      "mapping %u, CID %#x, %s; FAULT ADDR -> VA %#llx. Windows %llu, latched-in-window %llu.",
                      self, e->seq, e->unmapFires, e->tlbVmidAtWrite ? e->tlbVmidAtWrite : 2u,
                      fwOpenLo, fwOpenOk ? "read" : "NOT READ", fwLo, fwOk ? "read" : "NOT READ",
                      latched ? "*** A FAULT LATCHED INSIDE THIS WINDOW - the mapping was ABSENT when it faulted ***"
                              : (fwOk && fwLo != 0u) ? "(already latched before this window opened - proves nothing "
                                                       "about this window)"
                                                     : "(no fault latched)",
                      (fwLo >> 20) & 0xFu, (fwLo >> 1) & 7u, (fwLo >> 4) & 0xFu, (fwLo >> 8) & 1u,
                      (fwLo >> 9) & 0x1FFu, ((fwLo >> 18) & 1u) ? "write" : "read", (unsigned long long)fva,
                      (unsigned long long)gKsD.windows, (unsigned long long)gKsD.latchedInWindow);
            }
        }
        uint64_t rootOff2 = 0, slotNow = 0;
        bool offOk2 = false, slotRead2 = false;
        if (rootOk2 && rootAtReturn && haveAperture) {
            rootOff2 = vmib_to_vram_off(rootAtReturn, fbStart, vramSize, offOk2);
            if (offOk2) {
                uint32_t d2[2] = { 0, 0 };
                if (navi48_vram_read_mm(rootOff2 + (uint64_t)kRingRootSlot * 8u, d2, 2)) {
                    slotNow = ((uint64_t)d2[1] << 32) | d2[0];
                    slotRead2 = true;
                }
            }
        }
        RootRearmInputs ri;
        memset(&ri, 0, sizeof(ri));
        ri.withdrawn       = e->withdrawn;
        ri.slotRead        = slotRead2 ? 1u : 0u;
        ri.rootAtEntry     = rootAtEntry;
        ri.rootAtReturn    = rootAtReturn;
        ri.rootPageAtWrite = e->rootPageAtWrite;
        ri.slot511         = slotNow;
        const uint32_t rv = rootwrite_rearm_check(&ri);
        if (rv == kRootRearmOk && offOk2) {
            // HIGH dword first, then LOW - the low dword carries VALID, so the entry is
            // never briefly live with a garbage upper half (review.3).
            const uint64_t want = e->rootWritten;
            const uint32_t hiDw = (uint32_t)(want >> 32);
            const uint32_t loDw = (uint32_t)(want & 0xffffffffull);
            const uint64_t at   = rootOff2 + (uint64_t)kRingRootSlot * 8u;
            n48_wc_bump(&gN48WcGen, N48_WC_B_KS_ARM);   // build 0.0.541 (switch 98): the keystone's root[511] re-arm
            const bool wHi = navi48_vram_write_mm(at + 4, &hiDw, 1);
            const bool wLo = navi48_vram_write_mm(at,     &loDw, 1);
            uint32_t b2[2] = { 0, 0 };
            const bool rb = navi48_vram_read_mm(at, b2, 2);
            const uint64_t back = rb ? (((uint64_t)b2[1] << 32) | b2[0]) : 0;
            const bool hdp = navi48_hdp_flush_now();
            // 0.0.374: the same threading as the withdrawal above, and the one that MATTERS most -
            // this call puts the entry BACK, so whatever it leaves recorded is what the keystone's idempotent
            // (ALREADY) path will later be asked to trust. An entry re-armed behind VMID 2's TLB while bound on
            // VMID 3 used to look, to every reader we had, exactly like a correctly re-armed one.
            const uint32_t rvm = e->tlbVmidAtWrite ? e->tlbVmidAtWrite : 2u;
            const bool tlb = navi48_gmc_flush_tlb_vmid(rvm, 0);
            e->withdrawn = 0;
            e->tlbVmidAtWrite = rvm;
            e->tlbAckAtWrite  = tlb ? 1u : 0u;
            gRearms++;
            if (!tlb) gSlotTlbNoAck++;
            if (gRearmLogged < kUnmapLogCap) {
                gRearmLogged++;
                uint32_t gpm = 0, pg = 0;   // 0.0.356: gfx power at THIS write too (read-only)
                (void)rootwrite_read_rlc_power(gpm, pg);
                HWLOG("unmapva: RE-ARMED for ctx %p (create #%u, fire #%u) - the root SURVIVED "
                      "this unmap, so root[511] @ vram+%#llx <- %#018llx (high dword %s, then "
                      "low %s), reads back %#018llx -> %s; hdp %s, vmid-%u tlb %s; RLC_GPM_STAT %#010x "
                      "RLC_PG_CNTL %#010x. Withdrawals %u, re-arms %u.",
                      self, e->seq, e->unmapFires, (unsigned long long)at,
                      (unsigned long long)want, wHi ? "ok" : "FAILED", wLo ? "ok" : "FAILED",
                      (unsigned long long)back,
                      (rb && back == want) ? "MATCHES what we wrote"
                                           : "MISMATCH - treat this boot as void",
                      hdp ? "ok" : "FAILED", rvm, tlb ? "ok" : "FAILED", gpm, pg, gWithdrawals, gRearms);
            }
        } else if (rv == kRootRearmRootFreed) {
            gRearmSkippedFreed++;
            if (gRearmLogged < kUnmapLogCap) {
                gRearmLogged++;
                HWLOG("unmapva: RE-ARM SKIPPED for ctx %p (create #%u) - Apple FREED the root "
                      "inside this call (ctx+0x98+0x20 reads 0), so our entry went with the "
                      "page and there is nothing to put back. THIS IS THE INTENDED TEARDOWN "
                      "OUTCOME: the page returns to Apple's arena clean. Withdrawals %u, "
                      "re-arms %u, skipped-because-freed %u.",
                      self, e->seq, gWithdrawals, gRearms, gRearmSkippedFreed);
            }
        } else {
            gRearmRefusals++;
            if (xd_cont_refusal_line())   // 0.0.473 item 2: per-arm capped under a continuous arm; counted above
            HWLOG("unmapva: RE-ARM REFUSED for ctx %p (create #%u, fire #%u) - verdict %u "
                  "(1 not withdrawn, 3 root moved, 4 slot taken, 5 slot unread), offset "
                  "resolved %s. root at entry %#018llx, at return %#018llx, page we wrote "
                  "%#018llx, slot511 now %#018llx. NOTHING was written; our mapping stays "
                  "DOWN, which is the safe side.",
                  self, e->seq, e->unmapFires, rv, offOk2 ? "yes" : "NO",
                  (unsigned long long)rootAtEntry, (unsigned long long)rootAtReturn,
                  (unsigned long long)e->rootPageAtWrite, (unsigned long long)slotNow);
        }
    }
    kswin_part(kwTok, N48_KW_P_REARM, kwRe);

    // ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════
    // 0.0.384 — THE ONE HAZARD THE DEFERRAL ADDS, AND IT IS REPORTED, NEVER SWALLOWED.
    // We deferred this call's withdrawal and Apple freed the root page INSIDE it. The page has already gone back to
    // Apple's arena with our VALID PDE standing at index 511 and there is nothing left to write to - the withdrawal
    // that would have cleaned it is the one we did not take. UNCONDITIONAL, outside every cap, for the same reason
    // the teardown line below is: a cap that could hide this would hide the one thing a reviewer must see.
    // The record is RETIRED here (`withdrawn = 1` with nothing standing of ours in any page we still own), so no
    // later fire can write into an address Apple has reallocated - which is exactly what 0.0.253's freed branch does.
    if (freedByThisCall && e->ksDeferPending) {
        gKsD.freedUnderDefer++;
        // 0.0.444 (item 8): named by the NEWEST flight (gKsLastFlightSeq), with the oldest still-blocking entry
        // (kdBlockingSeq) as a second field - see the APPLYING line's comment above.
        HWLOG("kstone-defer: *** DEFERRED WITHDRAWAL LOST TO A FREE *** ctx %p (create #%u, fire #%u) - the root page "
              "%#018llx was FREED inside a call whose withdrawal we deferred (recorded at fire #%u, %u fire(s) "
              "deferred). Newest flight token seq %u, oldest blocking seq %u. Our entry %#018llx is STILL IN THAT "
              "PAGE and the page is back in Apple's arena; nothing can clear it now. THIS IS THE HAZARD THE BOUNDED "
              "DEFERRAL TRADES FOR NOT HANGING THE ENGINE - bounded to one window per committed frame, counter: "
              "%llu. The record is retired; no later fire will write at this address. Deferrals %llu over %llu "
              "request(s), applied %llu.",
              self, e->seq, e->unmapFires, (unsigned long long)rootAtEntry, e->ksDeferAtFire, e->ksDeferFires,
              gKsLastFlightSeq, kdBlockingSeq, (unsigned long long)e->rootWritten,
              (unsigned long long)gKsD.freedUnderDefer, (unsigned long long)gKsD.deferrals,
              (unsigned long long)gKsD.requests, (unsigned long long)gKsD.applied);
        e->withdrawn = 1;
        e->tlbAckAtWrite = 0;
        e->ksDeferPending = 0; e->ksDeferFires = 0; e->ksDeferAtFire = 0; e->ksDeferAtUs = 0;
    }

    // The teardown call is the ONE this increment turns on, and it is rare - at most
    // once per context - so it is logged UNCONDITIONALLY, outside the cap that bounds
    // the routine traffic. A cap that could hide this line would hide the entire
    // reason the boot was spent.
    if (freedByThisCall) {
        HWLOG("unmapva: *** ROOT FREED BY THIS CALL *** ctx %p (create #%u, fire #%u) - "
              "ctx+0x98+0x20 was %#018llx at entry (root-entry count %u, root[511] "
              "%#018llx) and reads %#018llx at return. Apple returned the page to its "
              "arena inside this call (unmapVMPT be1251c freeVmBlock, then be1252a zeroes "
              "the field), so THIS call's ENTRY was the last instant the page was ours. "
              "Fires %u, freed %u, survived %u, zero-at-entry %u, slot-read failures %u. "
              "NOTHING was written.",
              self, e->seq, e->unmapFires, (unsigned long long)rootAtEntry, entryCount,
              (unsigned long long)slot511, (unsigned long long)rootAtReturn,
              gUnmapFires, gUnmapRootFreed, gUnmapRootSurvived, gUnmapRootZeroAtEntry,
              gUnmapSlotReadFail);
    } else if (logThis) {
        HWLOG("unmapva: return for ctx %p (create #%u, fire #%u) - ctx+0x98+0x20 = "
              "%#018llx (%s). The root SURVIVED this unmap, so a withdrawal taken at this "
              "call's entry would have to be RE-ARMED here. Fires %u, freed %u, survived "
              "%u, zero-at-entry %u.",
              self, e->seq, e->unmapFires, (unsigned long long)rootAtReturn,
              rootOk2 ? "identity check passed" : why2,
              gUnmapFires, gUnmapRootFreed, gUnmapRootSurvived, gUnmapRootZeroAtEntry);
    }

    // 0.0.423 (KEYSTONE-A-PRIME) — THE MARKER IS RELEASED AT THE ONE EXIT OF THIS HOOK, BUT ONLY WHEN THIS
    // CALL HELD IT. There is exactly ONE exit below the scope check above, this return; the withdrawal branch
    // (cleared/refused), the delegate to Apple, the re-arm branch (re-armed / skipped-because-freed / refused) and the
    // deferred-withdrawal-lost-to-a-free branch ALL converge here. A call that decided DEFER released the marker at its
    // decision (above) and `held` is 0, so it is NOT released a second time. Every other call has `held` 1 and releases
    // it HERE, AFTER those branches, so the keystone is refused for the whole clear -> Apple's unmapVA -> re-arm span
    // and is released only once something of ours is standing again (or nothing ever will be). 0.0.411 released it here
    // for every call; the `held` guard is the other half of option A′. __ATOMIC_SEQ_CST matches the set.
    // 0.0.418 (E4): the decrement is SATURATING — it counts this call out and never goes below zero, so an overlapping
    // unmap that is still inside its window keeps the marker non-zero and the keystone still refused for it.
    if (held) kswin_unhold(kwTok);   // build 0.0.526: the flag cleared RIGHT BEFORE the release
    if (held) ks_withdraw_leave_atomic(&e->ksWithdrawing);
    if (held) (void)kswin_end(kwTok, e->seq, e->unmapFires, kdv);   // ... and the window ends RIGHT AFTER it

    return rc;
}

// ---------------------------------------------------------------------------
// 0.0.257 — AMDHWVMContext slot 36 (mapVA): THE ARM POINT.
//
// r91 proved the arm cannot be placed from a step list. Three requirements
// cannot all hold there: the render translate must precede sdmamap (rule 65), our
// entry must be live before the draw executes (which is after sdmamap), and the root
// page does not EXIST until after sdmamap, because Apple's mapVA and the CONTEXT2
// write that names it both ride the SDMA packets our own takeover releases. r91
// measured the last of those directly - CONTEXT2 read 0 through step 20 and
// 0x3d6c00000 only by step 28 - and also killed the cheap repair: at those moments no
// live context had a root either, so there was nothing to arm by ANY predicate.
//
// So the arm moves onto Apple's own timeline. mapVA is what lazily allocates the root
//, so the instant ctx->0x98+0x20 goes from zero to non-zero is the first moment
// there is anything to arm at all - and it happens inside a call we already own, on a
// vtable we already copy per object.
//
// G1-G6 run UNCHANGED at that instant. The one check that cannot run here is the
// verb's "the object's root agrees with the CONTEXT2 register", because CONTEXT2 is
// routinely still zero at this point. That property is not abandoned: the render
// path's liveness guard (0.0.256) reads CONTEXT2 and requires root[511] to hold our
// PDE before it will drive the rings from our mapping - so agreement is proven by
// OBSERVATION later, rather than assumed now.
static uint64_t hook_mapVA(void *self, uint64_t va, void *mem, uint64_t a, uint64_t b,
                           uint64_t flags) {
    typedef uint64_t (*Fn)(void *, uint64_t, void *, uint64_t, uint64_t, uint64_t);
    // build 0.0.541 (switch 98, gfx_wc98.h): FIRST, for ANY context: a remap is in flight from here to EVERY return (RAII).
    const Wc98Remap<N48_WC_B_MAP_IN, N48_WC_B_MAP_OUT> wcRemap;

    VmCtxObs *e = vmctx_find(self);
    // SCOPED and cheap first, exactly as the unmapVA hook is: a context we never
    // recorded at slot 40 is none of our business, and mapVA is not a cold path.
    if (!e || e->state != 1)
        return reinterpret_cast<Fn>(gOrigMapVA)(self, va, mem, a, b, flags);

    e->mapFires++;
    gMapFires++;

    // Sample the root BEFORE, so the transition can be recognised afterwards.
    uint64_t rootBefore = 0;
    const char *why1 = "ok";
    (void)vmctx_read_root(*e, rootBefore, &why1);

    const uint64_t rc = reinterpret_cast<Fn>(gOrigMapVA)(self, va, mem, a, b, flags);
    if (gT0On) t0src_map_note(e->seq, e->pid, va, mem, a, b, flags, rc);   // build 0.0.524 item 3 (switch 79): AFTER Apple's mapVA

    uint64_t rootAfter = 0;
    const char *why2 = "ok";
    const bool idOk = vmctx_read_root(*e, rootAfter, &why2);

    // 0.0.356 (review change 3): THE BLOCK-CLEAR WITNESS. On the root's zero ->
    // non-zero transition, record the page and what root[0] reads at this instant - BEFORE
    // any arm is attempted, and whatever the arm decides. READ-ONLY: one 8-byte MM-window
    // read, once per root allocation. Apple's clearWithDMA of this page was queued inside
    // the call that just returned and runs later on the SDMA drain, so root[0] is
    // expected to read ZERO here (wsgc1, WindowServer create #7: "root[0] = 0").
    if (idOk && rootBefore == 0 && rootAfter != 0) {
        uint64_t fbS = 0, vrS = 0;
        bool offOk = false;
        uint32_t d0[2] = { 0, 0 };
        const bool ap = navi48_vram_aperture(fbS, vrS);
        const uint64_t ro = ap ? vmib_to_vram_off(rootAfter, fbS, vrS, offOk) : 0ull;
        const bool rd = ap && offOk && navi48_vram_read_mm(ro, d0, 2);
        e->xSeen = 1;
        e->xRoot = rootAfter;
        e->xEnt0 = rd ? (((uint64_t)d0[1] << 32) | d0[0]) : 0ull;
        e->xEnt0Read = rd ? 1u : 0u;
        HWLOG("mapva: TRANSITION WITNESS ctx %p (create #%u, pid %d %s) - root APPEARED %#018llx; "
              "root[0] at this instant %s %#018llx. G5 later requires this to be ZERO and root[0] to be "
              "a live arena PDE at the write: zero-then/live-now means Apple's deferred block-clear of "
              "this page has executed. READ-ONLY.",
              self, e->seq, e->pid, e->pname, (unsigned long long)rootAfter,
              rd ? "reads" : "COULD NOT BE READ (no witness - G5 will refuse)", (unsigned long long)e->xEnt0);
    }

    RootArmTriggerInputs ti;
    memset(&ti, 0, sizeof(ti));
    ti.ctxLive      = (e->state == 1) ? 1u : 0u;
    ti.identityOk   = idOk ? 1u : 0u;
    ti.alreadyWrote = e->wrote;
    ti.rootBefore   = rootBefore;
    ti.rootAfter    = rootAfter;
    const uint32_t tv = rootwrite_arm_trigger(&ti);

    if (gMapLogged < kUnmapLogCap) {
        gMapLogged++;
        HWLOG("mapva: ctx %p (create #%u, fire #%u) va %#llx - ctx+0x98+0x20 %#018llx -> "
              "%#018llx (%s); trigger %u (0 ARM NOW, 1 not ours, 2 already armed, 3 no "
              "transition). We have written %s for this context.",
              self, e->seq, e->mapFires, (unsigned long long)va,
              (unsigned long long)rootBefore, (unsigned long long)rootAfter,
              idOk ? "identity check passed" : why2, tv,
              e->wrote ? "an entry" : "NOTHING");
    }

    // 0.0.257 — A GLOBAL CAP, because G1's idempotence is PER CONTEXT.
    //
    // mapVA fires for every context we record, and r89/r91 saw six or seven created per
    // boot, so without this the arm would fire once per context and our entry would land
    // in several root tables. Each such write is still fully guarded and still withdraws
    // itself through that context's own unmapVA, so this is not a safety hole - but
    // "bounded by however many contexts Apple happens to create" is bounded by luck.
    // We cannot know at mapVA time which context VMID 2 will end up using, so we do not
    // try to pick one; we bound the total and report it.
    if (tv == kRootArmOk && gArmed >= kArmMaxContexts) {
        // COUNTED, not just logged: the driver log stops accepting lines at capacity
        // (rule 27), and a bound that silently declined to arm would otherwise be
        // indistinguishable from a bound that was never reached.
        gArmSkippedCap++;
        HWLOG("mapva: ARM SKIPPED for ctx %p (create #%u) - %u context(s) already armed, at the "
              "cap of %u; skipped %u so far. Nothing was written. The cap exists because G1's "
              "idempotence is per context, not global.",
              self, e->seq, gArmed, kArmMaxContexts, gArmSkippedCap);
    } else if (tv == kRootArmOk) {
        gArmAttempts++;
        // THE ARM: the same G1-G6, against this context, at the instant its root
        // appeared - and the same two-call high-dword-first write, because it is
        // literally the same function the verb calls.
        const uint32_t g = rootwrite_arm_context(e, rootAfter, /*perform=*/true,
                                                 /*fromHook=*/true);
        if (g == kRootWriteOk) gArmed++;
        else { gArmRefused++; gArmLastGuard = g; }
        HWLOG("mapva: *** ARM ATTEMPT *** ctx %p (create #%u) - the root APPEARED inside "
              "this call (%#018llx), which showed is the only moment a step list "
              "cannot reach. Guard verdict %u (%s). Arms so far: %u attempted, %u armed, "
              "%u refused (last refusing guard G%u).",
              self, e->seq, (unsigned long long)rootAfter, g,
              g == kRootWriteOk ? "every guard passed - WRITTEN"
                                : "REFUSED - nothing was written",
              gArmAttempts, gArmed, gArmRefused, gArmLastGuard);
    }

    return rc;
}

// Install our patched AMDHWVMContext vtable on ONE object. Same mechanism, same
// guards and same failure posture as patch_vmm above: verify the geometry against
// two independent anchors first, and on any mismatch patch NOTHING and carry on.
// A refusal here costs the withdrawal, so the root write refuses too (G1 keys on
// our record, and hw_hook_root_write additionally requires the hook to be live).
static bool patch_vmctx(VmCtxObs *e) {
    if (!e || !e->ctx) return false;
    void ***slot = reinterpret_cast<void ***>(e->ctx);
    void  **vt   = *slot;
    if (reinterpret_cast<uintptr_t>(vt) < kKernelHalfBase) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: ctx %p vtable %p is not a kernel pointer - REFUSING",
              e->ctx, vt);
        return false;
    }

    const uintptr_t hk = reinterpret_cast<uintptr_t>(vt[kUnmapVASlot]);
    const uintptr_t an = reinterpret_cast<uintptr_t>(vt[kVmCtxAnchorSlot]);
    const uintptr_t mp = reinterpret_cast<uintptr_t>(vt[kMapVASlot]);
    // 0.0.257: slot 36 is checked on exactly the same terms as 37 and 38 - its own page
    // offset AND its distance to its neighbour. Three mutually-anchored slots, so a
    // vtable that is not this class fails on all three rather than being half-patched.
    if (hk < kKernelHalfBase || an < kKernelHalfBase || mp < kKernelHalfBase ||
        (hk & 0xFFF) != kUnmapVAPageOff || (an & 0xFFF) != kVmCtxAnchorPageOff ||
        (mp & 0xFFF) != kMapVAPageOff ||
        (long)(an - hk) != kVmCtxDeltaAnchorToHook ||
        (long)(hk - mp) != kVmCtxDeltaUnmapToMap) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: ctx %p AMDHWVMContext vtable geometry MISMATCH - mapVA %p "
              "(page offset %#lx, expected %#lx), unmapVA "
              "%p (page offset %#lx, expected %#lx), anchor pageOffPD %p (page offset "
              "%#lx, expected %#lx), deltas %#lx/%#lx expected %#lx/%#lx - REFUSING. The "
              "context keeps Apple's own vtable and nothing of ours runs on it.",
              e->ctx, (void *)mp, (unsigned long)(mp & 0xFFF),
              (unsigned long)kMapVAPageOff,
              (void *)hk, (unsigned long)(hk & 0xFFF),
              (unsigned long)kUnmapVAPageOff, (void *)an,
              (unsigned long)(an & 0xFFF), (unsigned long)kVmCtxAnchorPageOff,
              (long)(an - hk), (long)(hk - mp),
              kVmCtxDeltaAnchorToHook, kVmCtxDeltaUnmapToMap);
        return false;
    }
    if (gOrigMapVA && gOrigMapVA != reinterpret_cast<void *>(mp)) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: ctx %p resolves mapVA to %p but a previous context resolved "
              "it to %p - two different classes, REFUSING", e->ctx, (void *)mp, gOrigMapVA);
        return false;
    }
    // Every AMDHWVMContext shares one class vtable, so the original target must be
    // the same every time. A second, different value would mean we are looking at a
    // different class and the naming is wrong.
    if (gOrigUnmapVA && gOrigUnmapVA != reinterpret_cast<void *>(hk)) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: ctx %p resolves unmapVA to %p but a previous context "
              "resolved it to %p - two different classes, REFUSING",
              e->ctx, (void *)hk, gOrigUnmapVA);
        return false;
    }

    const size_t bytes = (kVmCtxVtableSlots + kVtHeaderWords) * sizeof(void *);
    void **copy = static_cast<void **>(IOMalloc(bytes));
    if (!copy) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: IOMalloc of the AMDHWVMContext vtable copy failed - REFUSING");
        return false;
    }
    // Copy the two header words too (offset-to-top and typeinfo), so RTTI and
    // OSMetaClass see exactly what they saw before.
    memcpy(copy, vt - kVtHeaderWords, bytes);
    gOrigUnmapVA = reinterpret_cast<void *>(hk);
    gOrigMapVA   = reinterpret_cast<void *>(mp);
    copy[kVtHeaderWords + kUnmapVASlot] = reinterpret_cast<void *>(&hook_unmapVA);
    // 0.0.257: slot 36 too, so the ARM happens on Apple's own timeline instead
    // of racing it from a step list.
    copy[kVtHeaderWords + kMapVASlot]   = reinterpret_cast<void *>(&hook_mapVA);

    __asm__ __volatile__("sfence" ::: "memory");
    *slot = copy + kVtHeaderWords;
    e->vtPatched = copy + kVtHeaderWords;
    gVmCtxPatched++;
    HWLOG("vmctx-patch: ctx %p (create #%u) - AMDHWVMContext vtable copied (%u slots) "
          "and slot %u (byte %#x, unmapVA %p) replaced with ours, anchored on slot %u "
          "(pageOffPD %p). PER OBJECT: Apple's shared class vtable is untouched and "
          "every context we did not record runs unmodified. This is what gives "
          "increment (iii) its withdrawal window.",
          e->ctx, e->seq, kVmCtxVtableSlots, kUnmapVASlot, kUnmapVASlot * 8u,
          (void *)hk, kVmCtxAnchorSlot, (void *)an);
    return true;
}

// VMM slot 40. THE CONTEXT LATCH first (latch_gate: while the latch is not open a client waits, then is PARKED), then
// Apple's, then RECORDS. Writes nothing. The latch NEVER returns NULL: M4-BOOT-RACE.md assumed "NULL is a path Apple already
// has", and it is not - AMDAccelTask::init does return false on it (0xbdf5563), but createUserGPUTask then releases a task
// whose IOAccelTask::init never ran, and AMDAccelTask::free reads this->0x10 unconditionally (0xbdf576c `48 8b 47 10`,
// 0xbdf5770 `48 8b b8 58 1a 00 00`): a NULL-pointer read, a kernel panic (M4-CONTEXT-LATCH.md section 3).
static void *hook_createVMContext(void *self, void *task) {
    typedef void *(*Fn)(void *, void *);
    latch_gate(task);   // returns only to call Apple: waits, then PARKS, while the latch is not open - never NULL
    void *ctx = reinterpret_cast<Fn>(gOrigCreateVMContext)(self, task);
    gVmCtxCreates++;
    if (!ctx) {
        HWLOG("vmctx: createVMContext #%u (task %p) returned NULL - nothing recorded",
              gVmCtxCreates, task);
        return ctx;
    }
    uint64_t rootAtCreate = 0;
    if (reinterpret_cast<uintptr_t>(ctx) >= kKernelHalfBase)
        rootAtCreate = *reinterpret_cast<uint64_t *>(reinterpret_cast<uintptr_t>(ctx)
                                                     + kVmCtxVmptCtlOff + kVmptBlockAddrOff);
    if (rootAtCreate) gVmCtxNonZeroAtCreate++;
    // 0.0.249 — the pointer-reuse alarm. Before claiming a slot, see whether we
    // already hold a record at this address; r86 caught Apple handing out the same
    // AMDHWVMContext address to a second client after freeing the first.
    bool ptrReuse = false;
    for (unsigned i = 0; i < kVmCtxSlots; i++)
        if (gVmCtx[i].state != 0 && gVmCtx[i].ctx == ctx) { ptrReuse = true; break; }
    if (ptrReuse) {
        gVmCtxPtrReuse++;
        HWLOG("vmctx: POINTER REUSE - createVMContext #%u returned ctx %p, an address this boot "
              "ALREADY holds a record for. Apple reallocated a freed AMDHWVMContext in place, with "
              "a different AMDAccelTask. Any identity keyed on the pointer ALONE - review guard G1 "
              "included - has to survive this; ours now prefers the LIVE record.",
              gVmCtxCreates, ctx);
    }
    VmCtxObs *e = vmctx_claim();
    if (e) {
        e->ctx = ctx;
        e->vt  = *reinterpret_cast<void **>(ctx);
        e->task = *reinterpret_cast<void **>(reinterpret_cast<uintptr_t>(ctx) + kVmCtxTaskOff);
        e->rootAtCreate = rootAtCreate;
        e->rootAtRelease = 0;
        e->seq = gVmCtxCreates;
        e->state = 1;
        e->relSeq = 0;
        e->createsAtRelease = 0;
        e->vtPatched = nullptr;
        e->rootWritten = 0;
        e->rootPageAtWrite = 0;
        e->wrote = 0;
        e->withdrawn = 0;
        e->unmapFires = 0;
        e->pid = proc_selfpid();
        proc_selfname(e->pname, (int)sizeof(e->pname));
        e->xSeen = 0; e->xEnt0Read = 0; e->xRoot = 0; e->xEnt0 = 0;   // 0.0.356
        e->tlbVmidAtWrite = 0; e->tlbAckAtWrite = 0;                  // 0.0.374: nothing armed, nothing known
        // 0.0.252 — install our patched AMDHWVMContext vtable on THIS object, so that
        // Apple's own teardown call (slot 37, unmapVA) reaches our hook at the last
        // instant the root page is still ours. Per object, never the
        // shared class vtable. A refusal here is logged and costs only the withdrawal:
        // the root write then refuses too, because it requires this hook to be live.
        (void)patch_vmctx(e);
    }
    if (gVmCtxCreates <= kVmCtxLogCap)
        HWLOG("vmctx: createVMContext #%u -> ctx %p (vtable %p), task arg %p, ctx->0x28 task %p; "
              "ROOT AT CREATE (ctx+0x98+0x20) = %#018llx %s. %s",
              gVmCtxCreates, ctx, e ? e->vt : nullptr, task, e ? e->task : nullptr,
              (unsigned long long)rootAtCreate,
              rootAtCreate ? "- NON-ZERO, which FALSIFIES the lazy-allocation reading of "
                             "AMDHWVMContext::init @0xbe11384"
                           : "- ZERO, as AMDHWVMContext::init @0xbe11384 leaves it "
                             "(be11454: movq %rax, 0xb8(%rbx)); the root block is allocated "
                             "lazily at the first mapVA",
              e ? "recorded" : "TABLE FULL - not recorded");
    // 0.0.268 INSTRUMENT: which process asked for this context. createVMContext
    // runs in the client's own thread while its device is set up, so the current proc is the
    // client; logged for every create (bounded by the same cap) and never used for a decision.
    if (gVmCtxCreates <= kVmCtxLogCap) {
        char nm[32] = { 0 };
        proc_selfname(nm, (int)sizeof(nm));
        HWLOG("vmctx: createVMContext #%u -> ctx %p in the context of pid %d (%s)",
              gVmCtxCreates, ctx, proc_selfpid(), nm);
    }
    return ctx;
}

// VMM slot 41. Reads the root ONE LAST TIME before delegating, then calls
// Apple's - which is where the root page is returned to the arena allocator
// (releaseVMContext @0xbe14aaa tail-jumps into ctx->release()). Writes nothing:
// the review's teardown step T1 belongs to increment (iii) and is NOT here.
static uint64_t hook_releaseVMContext(void *self, void *ctx) {
    // build 0.0.541 (switch 98): a context (and its root) goes away. 0.0.542 (the 0.0.541 review's SHOULD-FIX): a
    // BRACKET, not a single bump - the root page returns to the arena INSIDE Apple's releaseVMContext (below), so switch 98 must see
    // a remap in flight from here to EVERY return (RAII), as hook_unmapVA / hook_mapVA do.
    const Wc98Remap<N48_WC_B_CTX_RELEASE, N48_WC_B_CTX_RELEASE> wcRemap;
    gVmCtxReleases++;
    if (gN48Sk82Live) navi48_sk82_ev(N48_SK82_EV_CTX, 0u, 0u);   // build 0.0.527 (SKIP82.md item 4): every switch-82 entry
    if (gN48D84Live) navi48_d84_inval_all();   // build 0.0.529 (CG84.md item 7): a context release - every switch-84 key

    VmCtxObs *e = vmctx_find(ctx);
    uint64_t rootAtRelease = 0;
    const char *why = "no record of this context";
    if (e) {
        (void)vmctx_read_root(*e, rootAtRelease, &why);
        e->rootAtRelease = rootAtRelease;
        // 0.0.356: the review's open question - can our entry DANGLE across a teardown?
        // It can only if the context is released while our entry is still armed (wrote, not
        // withdrawn) and its root is still allocated. OBSERVE and report it; READ-ONLY, the
        // withdrawal is still unmapVA's alone. UNCONDITIONAL (not capped): once per context.
        if (e->wrote) {
            uint64_t slot = 0; bool rd = false;
            uint64_t fbS = 0, vrS = 0; bool offOk = false;
            if (rootAtRelease && navi48_vram_aperture(fbS, vrS)) {
                const uint64_t ro = vmib_to_vram_off(rootAtRelease, fbS, vrS, offOk);
                uint32_t d[2] = { 0, 0 };
                if (offOk && navi48_vram_read_mm(ro + (uint64_t)kRingRootSlot * 8u, d, 2)) {
                    slot = ((uint64_t)d[1] << 32) | d[0]; rd = true;
                }
            }
            HWLOG("vmctx: RELEASE OF AN ARMED CONTEXT - create #%u (pid %d %s): our entry %s; root at release "
                  "%#llx; root[511] there %s %#018llx; page we wrote %#llx -> %s",
                  e->seq, e->pid, e->pname, e->withdrawn ? "WITHDRAWN" : "STILL ARMED",
                  (unsigned long long)rootAtRelease, rd ? "reads" : "not read", (unsigned long long)slot,
                  (unsigned long long)e->rootPageAtWrite,
                  (!e->withdrawn && rootAtRelease && rd && slot == e->rootWritten)
                      ? "*** DANGLING RISK - our PDE is live in a root being released ***"
                      : (rootAtRelease == 0 ? "no root at release: it was freed earlier, under unmapVA's withdrawal"
                                            : "not ours in the slot - nothing of ours left there"));
        }
        e->state = 2;
        ws_note_gone(e->seq, e->ctx, "releaseVMContext");   // 0.0.362: a no-op unless it is WindowServer's binding
        // 0.0.248 — the ORDERING record the two-client boot needs, kept in the table
        // rather than only in the log: how many createVMContext calls had happened
        // when slot 41 finally fired for THIS context. If a client's context is
        // released only once the NEXT client has started allocating, that shows up
        // here as createsAtRelease > the creates that existed while it was in use,
        // and it survives any log cap or log wrap.
        e->relSeq = gVmCtxReleases;
        e->createsAtRelease = gVmCtxCreates;
    }
    if (gVmCtxReleases <= kVmCtxLogCap)
        HWLOG("vmctx: releaseVMContext #%u for ctx %p (create #%u) - ROOT AT RELEASE = %#018llx "
              "(%s), root at create was %#018llx. createVMContext calls so far: %u (the ordering "
              "record - a release that only arrives after a LATER client's creates says what the "
              "trigger is). Delegating to Apple now, which is where the root page goes back to the "
              "arena allocator; THIS HOOK WRITES NOTHING.",
              gVmCtxReleases, ctx, e ? e->seq : 0u, (unsigned long long)rootAtRelease, why,
              (unsigned long long)(e ? e->rootAtCreate : 0ull), gVmCtxCreates);
    typedef uint64_t (*Fn)(void *, void *);
    return reinterpret_cast<Fn>(gOrigReleaseVMContext)(self, ctx);
}

static bool patch_vmm(void *vmm) {
    if (!vmm) return false;
    void ***slot = reinterpret_cast<void ***>(vmm);
    void  **vt   = *slot;
    if (!vt) return false;
    if (gVmmVt && vt == gVmmVt + kVtHeaderWords) return true;   // already ours

    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[kInvalidateSlot]);
    const uintptr_t b = reinterpret_cast<uintptr_t>(vt[kVmmAnchor]);
    if (a < kKernelHalfBase || b < kKernelHalfBase) {
        HWLOG("VM manager vtable slots are not kernel addresses (%p / %p) — REFUSING",
              (void *)a, (void *)b);
        return false;
    }
    if ((long)(a - b) != kVmmDeltaInvToAnchor || (a & 0xFFF) != kInvalidatePageOff) {
        HWLOG("VM manager vtable geometry mismatch: delta=%#lx expected %#lx, page offset %#lx "
              "expected %#lx — REFUSING", (long)(a - b), (long)kVmmDeltaInvToAnchor,
              (unsigned long)(a & 0xFFF), (unsigned long)kInvalidatePageOff);
        return false;
    }
    const size_t bytes = (kVmmVtableSlots + kVtHeaderWords) * sizeof(void *);
    void **copy = static_cast<void **>(IOMalloc(bytes));
    if (!copy) { HWLOG("IOMalloc failed for the VM manager vtable copy"); return false; }
    memcpy(copy, vt - kVtHeaderWords, bytes);
    copy[kVtHeaderWords + kInvalidateSlot] = reinterpret_cast<void *>(&hook_programAndInvalidateVM);

    // 0.0.247 — the OBSERVE-ONLY lifecycle pair, slots 40 and 41, guarded exactly
    // as the invalidate slot above is: both must be kernel addresses, each must
    // carry its own page offset, and the distance between them must be the one
    // measured in the shipping binary (0xbe14aaa - 0xbe14a22 = 0x88). A vtable
    // slot always points at a function ENTRY, so a mid-function resolution means
    // the naming is wrong, not the address.
    //
    // If this geometry check refuses, we patch NEITHER 40 nor 41 and carry on with
    // the invalidate hook alone. That ordering is deliberate: hook_programAndInvalidateVM
    // is what keeps Apple's gfx10 ACK poll from hard-hanging this machine (0.0.52),
    // and a new observe instrument must never be able to cost us it.
    const uintptr_t c = reinterpret_cast<uintptr_t>(vt[kCreateVMContextSlot]);
    const uintptr_t d = reinterpret_cast<uintptr_t>(vt[kReleaseVMContextSlot]);
    if (c < kKernelHalfBase || d < kKernelHalfBase ||
        (c & 0xFFF) != kCreateVMContextPageOff || (d & 0xFFF) != kReleaseVMContextPageOff ||
        (long)(d - c) != kVmmDeltaRelToCreate) {
        gVmCtxGeomBad = true;
        HWLOG("vmctx: VM manager slots 40/41 geometry mismatch - createVMContext %p (page offset "
              "%#lx, expected %#lx), releaseVMContext %p (page offset %#lx, expected %#lx), delta "
              "%#lx expected %#lx - REFUSING the observe hooks. The invalidate hook is UNAFFECTED "
              "and is still installed below.",
              (void *)c, (unsigned long)(c & 0xFFF), (unsigned long)kCreateVMContextPageOff,
              (void *)d, (unsigned long)(d & 0xFFF), (unsigned long)kReleaseVMContextPageOff,
              (long)(d - c), (long)kVmmDeltaRelToCreate);
    } else {
        gOrigCreateVMContext  = reinterpret_cast<void *>(c);
        gOrigReleaseVMContext = reinterpret_cast<void *>(d);
        copy[kVtHeaderWords + kCreateVMContextSlot]  = reinterpret_cast<void *>(&hook_createVMContext);
        copy[kVtHeaderWords + kReleaseVMContextSlot] = reinterpret_cast<void *>(&hook_releaseVMContext);
        gVmCtxHooked = true;
    }

    gVmmVt = copy;
    __asm__ __volatile__("sfence" ::: "memory");
    *slot = copy + kVtHeaderWords;
    HWLOG("VM manager %p hooked: programAndInvalidateVM %p -> ours; observe pair %s "
          "(createVMContext %p, releaseVMContext %p) - OBSERVE ONLY, these write nothing",
          vmm, (void *)a, gVmCtxHooked ? "INSTALLED" : "REFUSED",
          gOrigCreateVMContext, gOrigReleaseVMContext);
    return true;
}

// Replacement for Hardware slot 93. Calls Apple's accessor, then patches the
// object it returns the first time we see one. The VM manager does not exist
// when we install these hooks, so this is how we reach it.
static void *hook_getVmm(void *self) {
    typedef void *(*GetVmmFn)(void *);
    void *vmm = reinterpret_cast<GetVmmFn>(gOrigGetVmm)(self);
    if (vmm) patch_vmm(vmm);
    return vmm;
}

HwHookResult install_hardware_hooks(void *hardware) {
    gHardware = hardware;
    HwHookResult r;
    if (!hardware) { r.why = "null hardware pointer"; return r; }

    void ***slot = reinterpret_cast<void ***>(hardware);
    void  **vt   = *slot;
    if (!vt) { r.why = "hardware instance has a null vtable pointer"; HWLOG("%s", r.why); return r; }
    if (gHwVt && vt == gHwVt + kVtHeaderWords) {
        r.installed = true; r.why = "already hooked"; return r;
    }

    const uintptr_t f = reinterpret_cast<uintptr_t>(vt[kFlushHdpSlot]);
    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[kHwAnchorA]);
    const uintptr_t b = reinterpret_cast<uintptr_t>(vt[kHwAnchorB]);
    if (f < kKernelHalfBase || a < kKernelHalfBase || b < kKernelHalfBase) {
        r.why = "hardware vtable slots are not kernel addresses";
        HWLOG("%s (62=%p 88=%p 84=%p) — REFUSING", r.why, (void *)f, (void *)a, (void *)b);
        return r;
    }
    if ((long)(f - a) != kHwDeltaFlushToA || (long)(f - b) != kHwDeltaFlushToB) {
        r.why = "hardware vtable geometry does not match the measured binary";
        HWLOG("%s: delta(62,88)=%#lx expected %#lx; delta(62,84)=%#lx expected %#lx — REFUSING",
              r.why, (long)(f - a), (long)kHwDeltaFlushToA, (long)(f - b), (long)kHwDeltaFlushToB);
        return r;
    }
    if ((f & 0xFFF) != kFlushHdpPageOff) {
        r.why = "flushHDPCache has the wrong page offset";
        HWLOG("%s (%#lx, expected %#lx) — REFUSING", r.why,
              (unsigned long)(f & 0xFFF), (unsigned long)kFlushHdpPageOff);
        return r;
    }

    const size_t bytes = (kHwVtableSlots + kVtHeaderWords) * sizeof(void *);
    void **copy = static_cast<void **>(IOMalloc(bytes));
    if (!copy) { r.why = "IOMalloc failed for the hardware vtable copy"; HWLOG("%s", r.why); return r; }
    memcpy(copy, vt - kVtHeaderWords, bytes);

    // setVMRegisters has to pass the same kind of check before we touch it.
    const uintptr_t v = reinterpret_cast<uintptr_t>(vt[kSetVmRegsSlot]);
    const bool vmRegsOk = v >= kKernelHalfBase &&
                          (long)(v - b) == kHwDeltaVmRegsToB &&
                          (v & 0xFFF) == kSetVmRegsPageOff;
    if (!vmRegsOk)
        HWLOG("WARNING: setVMRegisters (slot %u) failed verification (delta %#lx expected %#lx, "
              "page %#lx expected %#lx) - leaving Apple's in place, which CAN HANG THE MACHINE",
              kSetVmRegsSlot, (long)(v - b), (long)kHwDeltaVmRegsToB,
              (unsigned long)(v & 0xFFF), (unsigned long)kSetVmRegsPageOff);

    const uintptr_t ar = reinterpret_cast<uintptr_t>(vt[kAllocHwRegsSlot]);
    const bool allocRegsOk = ar >= kKernelHalfBase &&
                             (long)(ar - b) == kHwDeltaAllocRegsToB &&
                             (ar & 0xFFF) == kAllocHwRegsPageOff;
    if (!allocRegsOk)
        HWLOG("WARNING: allocateAMDHWRegisters (slot %u) failed verification - the register-write "
              "choke point will NOT be installed, so Apple can still write hardware directly",
              kAllocHwRegsSlot);

    gOrigGetVmm   = vt[kGetVmmSlot];
    gOrigNewGcHub = vt[kNewGcHubSlot];
    gOrigNewMmHub = vt[kNewMmHubSlot];
    copy[kVtHeaderWords + kFlushHdpSlot] = reinterpret_cast<void *>(&hook_flushHDPCache);
    copy[kVtHeaderWords + kGetVmmSlot]   = reinterpret_cast<void *>(&hook_getVmm);
    copy[kVtHeaderWords + kNewGcHubSlot] = reinterpret_cast<void *>(&hook_newGCHub);
    copy[kVtHeaderWords + kNewMmHubSlot] = reinterpret_cast<void *>(&hook_newMMHub);
    if (vmRegsOk)
        copy[kVtHeaderWords + kSetVmRegsSlot] = reinterpret_cast<void *>(&hook_setVMRegisters);
    if (allocRegsOk) {
        gOrigAllocRegs = vt[kAllocHwRegsSlot];
        copy[kVtHeaderWords + kAllocHwRegsSlot] = reinterpret_cast<void *>(&hook_allocHwRegisters);
    }
    // registerChannel: the enable has to happen inside the 11 ms window.
    const uintptr_t rc  = reinterpret_cast<uintptr_t>(vt[kRegisterChannelSlot]);
    const uintptr_t rca = reinterpret_cast<uintptr_t>(vt[kRegChanAnchorSlot]);
    const bool regChanOk = rc >= kKernelHalfBase && rca >= kKernelHalfBase &&
                           (long)(rc - rca) == kRegChanDeltaToAnchor &&
                           (rc & 0xFFF) == kRegChanPageOff;
    if (regChanOk) {
        gOrigRegisterChannel = vt[kRegisterChannelSlot];
        copy[kVtHeaderWords + kRegisterChannelSlot] =
            reinterpret_cast<void *>(&hook_registerChannel);
    } else {
        HWLOG("WARNING: registerChannel (slot %u) failed verification (delta %#lx expected %#lx, "
              "page %#lx expected %#lx) - rings will NOT be enabled inside the submit window",
              kRegisterChannelSlot, (long)(rc - rca), kRegChanDeltaToAnchor,
              (unsigned long)(rc & 0xFFF), (unsigned long)kRegChanPageOff);
    }

    gHwVt = copy;

    __asm__ __volatile__("sfence" ::: "memory");
    *slot = copy + kVtHeaderWords;

    r.installed = true;
    r.why       = "ok";
    HWLOG("hardware %p hooked: vtable verified (delta(62,88)=%#lx, delta(62,84)=%#lx, page %#lx)",
          hardware, (long)(f - a), (long)(f - b), (unsigned long)(f & 0xFFF));
    HWLOG("  slot 62 flushHDPCache  %p -> ours", (void *)f);
    HWLOG("  slot 93 getVMM         %p -> ours (patches the VM manager when it appears)", gOrigGetVmm);
    HWLOG("  slot 191 setVMRegisters %s", vmRegsOk ? "-> ours" : "LEFT ALONE (verification failed)");
    HWLOG("  slot 247 newGCHub      %p -> ours (patches GCHub::init)", gOrigNewGcHub);
    HWLOG("  slot 248 newMMHub      %p -> ours (patches MMHub::init)", gOrigNewMmHub);
    HWLOG("  slot 187 allocRegisters %s", allocRegsOk
          ? "-> ours (patches AMDHWRegisters::write: EVERY MMIO write is blocked and logged)"
          : "LEFT ALONE (verification failed) - Apple CAN still write registers");
    HWLOG("  slot 102 registerChannel %s", regChanOk
          ? "-> ours (SDMA rings are enabled as their channels register, inside the submit window)"
          : "LEFT ALONE (verification failed)");
    HWLOG("Apple can no longer write GFX10 memory-controller registers on this gfx12 part");

    // Enable the SDMA rings NOW, not from the registerChannel hook.
    //
    // 0.0.87 hooked registerChannel and the hook never fired, even though it
    // installed cleanly (the log says "slot 102 registerChannel -> ours") and the
    // dispatch offset is right (`callq *0x330(%rax)`, 12 sites). The reason is
    // ordering, the same shape as the slot-187 failure in: all 25 channels
    // are registered BEFORE install_hardware_hooks runs, so the hook goes in
    // after the traffic it was meant to catch.
    //
    // That is also the fix. If registration has already happened, then
    // Hardware->0x408[] is already populated right here -- and this point is
    // still ~7.5 ms ahead of the first submitCommandBuffer, which is what
    // actually matters. The registerChannel hook stays installed for any channel
    // registered later; enable() is idempotent, so both paths firing is harmless.
    //
    // Every safety gate still applies: a ring that is not ready yet fails the
    // size/tailWb/geometry checks and is refused rather than called.
    {
        const uint32_t n = enable_all_rings(true);
        HWLOG("install: enabled %u SDMA ring(s) at hook-install time "
              "(before Apple's first submitCommandBuffer)", n);
    }

    // NOTE: the GART mirror used to be installed here. It cannot be — measured
    //: Hardware+0x378 (the AMDHWGart) is still NULL at
    // install_hardware_hooks time, so the hook refused ("not an AMDHWGart (0)").
    // Apple creates the AMDHWGart later, during the powerUp/enable cascade, so
    // the mirror is now installed from the accelerator-started path in
    // Navi48AccelPeer, right after hw_hook_set_virtual_space_ready(true) — which
    // is itself proof that 0x378 is populated, since it dispatches through it.
    return r;
}


// AMDHardware::setMemoryAllocationsEnabled(bool) — vtable slot 78 (byte 0x270),
// the same slot on AMDHardware and AMDGFX10Hardware, so the subclass does not
// override it.
//
// WHY THIS EXISTS
// ---------------
// Forcing the accelerator's fEnabled bit (Navi48AccelPeer) let Metal past its
// allocation wait, and it went on to submit a command buffer — then faulted in
// AMDHWVMM::endVMPTUpdate because `vmm->0x28` was NULL.
//
// `vmm->0x28` is established by AMDHWVMM::setMemoryAllocationsEnabled(true) and
// cleared by acceleratorWillStop(). That method is virtual and implemented right
// across the hardware layer — Hardware, HWVMM, HWGart, HWMemory,
// GFX10PM4Engine — so it is a cascade: enabling it on the Hardware enables it on
// everything underneath.
//
// Poking the fEnabled bit skipped that cascade entirely. This drives it, which
// is closer to what the real enable path does than a bare bit-set was.
// AMDRTHardware::setVirtualSpaceReady(bool) — vtable slot 77 (byte 0x268),
// the slot immediately BEFORE setMemoryAllocationsEnabled, and the same slot on
// every Hardware subclass Apple ships (RT, GFX10, Navi10/12/14/21/23 all put
// AMDRTHardware's implementation there).
//
// WHY THIS EXISTS
// ---------------
// Driving setMemoryAllocationsEnabled(true) on its own was not enough, and the
// reason was measured with DTrace on an earlier run rather than guessed:
//
//   AMDHWVMM::setMemoryAllocationsEnabled(1)
//     AMDHWHandler::createVidMemoryWithPhysicalAddress(physAddr = 0x0,
//                                                      size = 0x4400000)
//       AMDHWMemory::reserve(addr = 0x0, size = 0x4400000)  -> false
//     ...and it returns leaving vmm->0x58, ->0x78 and ->0x80 all NULL.
//
// That physAddr is vmm->0x50, and vmm->0x50 is written in exactly one place:
//
//   AMDHWVMM::setVirtualSpaceReady(true):
//       off = hw->appendToReservedVRAMOffset(type 1, 0x4400000, align 0x1000)
//       if (off == -1) return;              // 0x50 left at 0
//       this->0x50 = vramBase() + off;
//
// So the real sequence is setVirtualSpaceReady FIRST, which carves the 68 MiB
// page-table region out of reserved VRAM and records where it landed, and
// setMemoryAllocationsEnabled SECOND, which reserves that address and builds
// the page-table block allocators on top of it. We were only ever calling the
// second half, so it asked to reserve VRAM at physical address 0 and was
// refused — and every consequence followed from there:
//
// AND IT HAS TO BE CALLED WITH false FIRST
// ----------------------------------------
// Adding the true call alone still failed, and the trace said why:
// appendToReservedVRAMOffset(type 1, 0x4400000, align 0x1000) returned -1. That
// function is a pair of descending watermarks in the Hardware object —
//
//   type 0:  if (this->0x340 <= size) return -1;
//            this->0x340 -= round_up(size); return this->0x340;
//   type 1:  if (this->0x350 <= visibleSize + size) return -1;  ...same shape
//
// — and BOTH watermarks are seeded in exactly one place: the `false` branch of
// RTHardware::setVirtualSpaceReady, which sets 0x340 and 0x350 from the memory
// manager's two size getters and zeroes the running totals at 0x348/0x358.
// Enable never seeds them. On Apple's own hardware the disable runs first as
// part of the reset sequence; here nothing had ever called it, so both
// watermarks were 0 and every request was refused by the very first bounds
// test. Hence reset-then-enable, which is what a real start does anyway.
//
// The consequences that followed from the missing setup:
//
//   allocVMBlock()   false, because its first test is `if (!this->0x78)`
//   mapVA()          false
//   commitIntoGPUPageTable()                       false
//   BatchPrepare / SegmentResourceList::prepare()  false, three times
//   IOAccelCommandQueue::coalesceSegment           kIOReturnNoMemory
//
// which is why every HWChannel "Commands Submitted" counter read zero. Nothing
// was wrong with submission: no resource could be made resident, so there was
// never anything legal to submit.
// AMDHWMemory::enableAllocations() — the one call that hands the two VRAM arenas
// to the memory manager's allocators.
//
// WHY IT HAS TO BE CALLED BY HAND
// ------------------------------
// Traced across an entire accelerator start: it is never called once. Its only
// caller is AMDGraphicsAccelerator::powerUpHW(), which is itself never called on
// this path — and powerUpHW() cannot simply be invoked, because it goes
//
//   powerUpHW -> Navi21Hardware::powerUp -> AMDHardware::powerUp
//             -> GFX10Hardware::setupInternalSpace
//             -> GFX10Hardware::initializeVmHardware
//
// and initializeVmHardware programs the GFX10 memory-controller registers
// through Hardware+0x368 — the register block our own allocRegisters hook
// deliberately withholds, because those offsets are wrong on gfx12. Calling
// powerUpHW() panics there with CR2 = 0 (measured.
//
// enableAllocations() itself touches no registers on this path: with a VRAM base
// of 0 it adds the two arenas to the allocators and skips the block guarded by
// `if (this->0x50)`. So it is the surgical half of powerUpHW worth taking.
static void   **gGartVt { nullptr };
static void    *gOrigGartAdd { nullptr };
static uint32_t gGartMirrored { 0 };
static uint32_t gGartMirrorFailed { 0 };

// AMDHWGart::add(IOMemoryDescriptor*, uint64* outGartAddr, uint32, originator,
//                type, bool, bool) -> bool
//
// UNTESTED ON HARDWARE as of 0.0.79 — written while the PC was unavailable, and
// gated off by default (boot-arg navi48-mirror-gart=1). Do not assume it works.
typedef uint8_t (*GartAddFn)(void *, IOMemoryDescriptor *, uint64_t *, uint32_t,
                             uint32_t, uint32_t, uint8_t, uint8_t);

static void    *gOrigGartUpdatePT { nullptr };
static uint32_t gUptMirrored { 0 };
static uint32_t gUptFailed { 0 };

// updatePageTable(self, IOAccelSysMemory* sysmem, uint64 gpuAddr, bool, bool) -> bool.
// Apple's real GART-mapping path for IOAccelSysMemory (the user-queue ring and
// command buffers). We let Apple run, then re-walk the SAME sysmem with its own
// getLength / getPhysicalSegment accessors — the ABI taken verbatim from Apple's
// updatePageTable — and mirror each physical segment into our GFX12 page table at
// the same GART address. gpuAddr is an absolute GART MC address (bounds-checked
// by the original against gart_start/size), which is exactly what
// navi48_gart_bind_at expects.
typedef uint8_t  (*GartUpdatePTFn)(void *, void *, uint64_t, uint8_t, uint8_t);
typedef uint64_t (*SysMemLenFn)(void *);
typedef uint64_t (*SysMemSegFn)(void *, uint64_t, uint64_t *);

static uint8_t hook_gart_update_page_table(void *self, void *sysmem, uint64_t gpuAddr,
                                           uint8_t b1, uint8_t b2) {
    const uint8_t ok = reinterpret_cast<GartUpdatePTFn>(gOrigGartUpdatePT)(
        self, sysmem, gpuAddr, b1, b2);
    if (!ok || !sysmem || !gpuAddr) return ok;

    void **svt = *reinterpret_cast<void ***>(sysmem);
    if (!svt) return ok;
    void *lenFn = svt[kSysMemGetLengthSlot];
    void *segFn = svt[kSysMemGetSegSlot];
    if (reinterpret_cast<uintptr_t>(lenFn) < kKernelHalfBase ||
        reinterpret_cast<uintptr_t>(segFn) < kKernelHalfBase) {
        if (gUptFailed++ < 4)
            HWLOG("gart-mirror(upt): sysmem accessors not kernel addrs — skipping");
        return ok;
    }

    const uint64_t len = reinterpret_cast<SysMemLenFn>(lenFn)(sysmem);
    uint64_t off = 0;
    uint32_t segs = 0;
    bool allOk = (len != 0);
    // Cap iterations: a 64 KiB ring is 16 pages; even a large buffer is bounded.
    while (off < len && segs < 0x100000) {
        uint64_t segLen = 0;
        uint64_t pa = reinterpret_cast<SysMemSegFn>(segFn)(sysmem, off, &segLen);
        if (pa == 0 || segLen == 0) { allOk = false; break; }
        if (!navi48_gart_bind_at(gpuAddr + off, pa, segLen)) allOk = false;
        off += segLen;
        segs++;
    }
    if (allOk) gUptMirrored++; else gUptFailed++;

    if ((gUptMirrored + gUptFailed) <= 12 || (gUptMirrored % 64) == 0)
        HWLOG("gart-mirror(upt): gpu=%#llx len=%#llx segs=%u -> %s (ok %u, failed %u)",
              (unsigned long long)gpuAddr, (unsigned long long)len, segs,
              allOk ? "mirrored" : "INCOMPLETE", gUptMirrored, gUptFailed);
    return ok;
}

static uint8_t hook_gart_add(void *self, IOMemoryDescriptor *md, uint64_t *outAddr,
                             uint32_t a3, uint32_t orig, uint32_t type,
                             uint8_t b1, uint8_t b2) {
    const uint8_t ok = reinterpret_cast<GartAddFn>(gOrigGartAdd)(
        self, md, outAddr, a3, orig, type, b1, b2);
    if (!ok || !md || !outAddr || !*outAddr) return ok;

    // Walk the descriptor's physical segments and write the same mapping into
    // the page table the GPU is really walking, in GFX12 PTE format.
    const uint64_t gartAddr = *outAddr;
    const IOByteCount len   = md->getLength();
    IOByteCount off = 0;
    uint32_t segs = 0;
    bool allOk = true;
    while (off < len) {
        IOByteCount segLen = 0;
        addr64_t pa = md->getPhysicalSegment(off, &segLen, kIOMemoryMapperNone);
        if (pa == 0 || segLen == 0) { allOk = false; break; }
        if (!navi48_gart_bind_at(gartAddr + off, (uint64_t)pa, (uint64_t)segLen))
            allOk = false;
        off += segLen;
        segs++;
    }
    if (allOk) gGartMirrored++; else gGartMirrorFailed++;

    if ((gGartMirrored + gGartMirrorFailed) <= 8 || (gGartMirrored % 64) == 0)
        HWLOG("gart-mirror: gart=%#llx len=%#llx segs=%u -> %s (ok %u, failed %u)",
              (unsigned long long)gartAddr, (unsigned long long)len, segs,
              allOk ? "mirrored" : "INCOMPLETE", gGartMirrored, gGartMirrorFailed);
    return ok;
}

// Install the mirror. Opt-in: boot-arg navi48-mirror-gart=1.
bool hw_hook_mirror_apple_gart() {
    uint32_t want = 0;
    if (!PE_parse_boot_argn("navi48-mirror-gart", &want, sizeof(want)) || !want)
        return false;
    if (!gHardware) { HWLOG("gart-mirror: no Hardware pointer"); return false; }
    if (gGartVt) return true;                    // already installed

    void *gart = *reinterpret_cast<void **>(
        reinterpret_cast<char *>(gHardware) + kHardwareGartOff);
    if (!gart || reinterpret_cast<uintptr_t>(gart) < kKernelHalfBase) {
        HWLOG("gart-mirror: Hardware+%#lx is not an AMDHWGart (%p) — REFUSING",
              (unsigned long)kHardwareGartOff, gart);
        return false;
    }
    void ***slot = reinterpret_cast<void ***>(gart);
    void  **vt   = *slot;
    if (!vt) { HWLOG("gart-mirror: AMDHWGart has no vtable"); return false; }

    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[kGartAddSlot]);
    const uintptr_t c = reinterpret_cast<uintptr_t>(vt[kGartAnchorSlot]);
    if (a < kKernelHalfBase || c < kKernelHalfBase) {
        HWLOG("gart-mirror: slots 40/39 are not kernel addresses (%p / %p) — REFUSING",
              (void *)a, (void *)c);
        return false;
    }
    if ((long)(a - c) != kGartAddDelta ||
        (a & 0xFFF) != kGartAddPageOff || (c & 0xFFF) != kGartClearPageOff) {
        HWLOG("gart-mirror: geometry mismatch (delta %#lx expected %#lx, pages "
              "%#lx/%#lx expected %#lx/%#lx) — REFUSING", (long)(a - c), kGartAddDelta,
              (unsigned long)(a & 0xFFF), (unsigned long)(c & 0xFFF),
              (unsigned long)kGartAddPageOff, (unsigned long)kGartClearPageOff);
        return false;
    }
    const uintptr_t u = reinterpret_cast<uintptr_t>(vt[kGartUpdatePTSlot]);
    if (u < kKernelHalfBase ||
        (long)(u - c) != kGartUpdatePTDelta || (u & 0xFFF) != kGartUpdatePTPageOff) {
        HWLOG("gart-mirror: updatePageTable geometry mismatch (delta %#lx expected "
              "%#lx, page %#lx expected %#lx) — REFUSING", (long)(u - c),
              kGartUpdatePTDelta, (unsigned long)(u & 0xFFF),
              (unsigned long)kGartUpdatePTPageOff);
        return false;
    }

    const size_t bytes = (kGartVtableSlots + kVtHeaderWords) * sizeof(void *);
    void **copy = static_cast<void **>(IOMalloc(bytes));
    if (!copy) { HWLOG("gart-mirror: IOMalloc(%lu) failed", (unsigned long)bytes); return false; }
    memcpy(copy, vt - kVtHeaderWords, bytes);
    gOrigGartAdd = vt[kGartAddSlot];
    gOrigGartUpdatePT = vt[kGartUpdatePTSlot];
    copy[kVtHeaderWords + kGartAddSlot] = reinterpret_cast<void *>(&hook_gart_add);
    copy[kVtHeaderWords + kGartUpdatePTSlot] = reinterpret_cast<void *>(&hook_gart_update_page_table);
    gGartVt = copy;
    __asm__ __volatile__("sfence" ::: "memory");
    *slot = copy + kVtHeaderWords;

    HWLOG("gart-mirror: AMDHWGart at %p — add() (slot %u) and updatePageTable() "
          "(slot %u) now ours. Every GART mapping Apple makes — including the "
          "IOAccelSysMemory user-queue ring via updatePageTable — is mirrored into "
          "OUR page table in GFX12 PTE format.", gart, kGartAddSlot, kGartUpdatePTSlot);
    return true;
}

// hw_hook_sync_apple_gart — option 2: instead of intercepting
// Apple's GART-mapping calls (which are direct, not virtual, so a vtable hook
// cannot catch them —), read the CPU-side PTE array Apple has ALREADY built
// at AMDHWGart+0x50 and reformat every valid entry into our GFX12 page table.
//
// Confirmed on hardware: +0x50[0x220] (the SDMA ring page) and +0x50[0x820]
// (an IB page) hold valid GFX10 PTEs whose physical frame extracts with
// (pte & 0xFFFFFFF000). Apple's GART base (+0x20) equals our gart_start, so
// Apple's array index i == our page-table index i, and each page maps at
// gart_start + i*4KB. One pass, on a trigger — no interception, no kernel-text
// patching. Reuses the proven navi48_gart_bind_at write path (bounds-checked,
// refuses anything below our own bump region).
uint32_t hw_hook_sync_apple_gart() {
    if (!gHardware) { HWLOG("gart-sync: no Hardware pointer"); return 0; }
    void *gart = *reinterpret_cast<void **>(
        reinterpret_cast<char *>(gHardware) + kHardwareGartOff);
    if (!gart || reinterpret_cast<uintptr_t>(gart) < kKernelHalfBase) {
        HWLOG("gart-sync: Hardware+%#lx is not an AMDHWGart (%p)",
              (unsigned long)kHardwareGartOff, gart); return 0;
    }
    const uint32_t count = *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(gart) + 0x38);
    const uint32_t alloc = *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(gart) + 0x3c);
    const uint64_t dflt  = *reinterpret_cast<uint64_t *>(reinterpret_cast<char *>(gart) + 0x40);
    const uint64_t base  = *reinterpret_cast<uint64_t *>(reinterpret_cast<char *>(gart) + 0x20);
    uint64_t *arr = *reinterpret_cast<uint64_t **>(reinterpret_cast<char *>(gart) + 0x50);
    if (!arr || reinterpret_cast<uintptr_t>(arr) < kKernelHalfBase) {
        HWLOG("gart-sync: +0x50 array is not a kernel pointer (%p)", arr); return 0;
    }
    // Bound the walk by the smaller of the two counts, and hard-cap it.
    uint32_t n = count < alloc ? count : alloc;
    if (n == 0 || n > 0x100000) {
        HWLOG("gart-sync: implausible entry count (count=%#x alloc=%#x) — REFUSING", count, alloc);
        return 0;
    }
    HWLOG("gart-sync: AMDHWGart %p, base=%#llx, %u entries at %p (dflt=%#llx) — "
          "reformatting valid PTEs into our GFX12 table", gart,
          (unsigned long long)base, n, arr, (unsigned long long)dflt);
    uint32_t synced = 0, refused = 0;
    uint32_t maxPage = 0, firstRefused = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        const uint64_t ape = arr[i];
        if (ape == dflt || !(ape & 1)) continue;          // invalid / unmapped
        const uint64_t phys = ape & 0xFFFFFFF000ULL;
        // The log MUST report the outcome, not the intent. It used to sit outside
        // this branch and printed "page N -> gart X phys Y" for binds that were
        // REFUSED — which is how the page-0 collision stayed invisible for
        // so long: every later reading was interpreted against a mapping that did
        // not exist.
        const bool bound =
            navi48_gart_bind_at(base + (uint64_t)i * 0x1000ULL, phys, 0x1000ULL);
        if (i > maxPage) maxPage = i;
        if (bound) {
            synced++;
            if (synced <= 8)
                HWLOG("gart-sync:   page %#x -> gart %#llx phys %#llx BOUND", i,
                      (unsigned long long)(base + (uint64_t)i * 0x1000ULL),
                      (unsigned long long)phys);
        } else {
            refused++;
            if (firstRefused == 0xFFFFFFFFu) firstRefused = i;
            if (refused <= 8)
                HWLOG("gart-sync:   page %#x -> gart %#llx phys %#llx *** REFUSED — "
                      "NOT MAPPED ***", i,
                      (unsigned long long)(base + (uint64_t)i * 0x1000ULL),
                      (unsigned long long)phys);
        }
    }
    if (refused == 0)
        HWLOG("gart-sync: done — %u bound, 0 REFUSED, highest valid Apple page %#x",
              synced, maxPage);
    else
        HWLOG("gart-sync: done — %u bound, %u REFUSED (first refused page %#x), "
              "highest valid Apple page %#x", synced, refused, firstRefused, maxPage);
    return synced;
}

bool hw_hook_enable_vram_allocations() {
    if (!gHardware) { HWLOG("enableAllocations: no Hardware pointer"); return false; }
    void *mm = *reinterpret_cast<void **>(reinterpret_cast<char *>(gHardware) + kHardwareMemMgrOff);
    if (!mm || reinterpret_cast<uintptr_t>(mm) < kKernelHalfBase) {
        HWLOG("enableAllocations: Hardware+%#lx is not a memory manager (%p) — REFUSING",
              (unsigned long)kHardwareMemMgrOff, mm);
        return false;
    }
    void **vt = *reinterpret_cast<void ***>(mm);
    if (!vt) { HWLOG("enableAllocations: memory manager has no vtable"); return false; }

    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[kEnableAllocationsSlot]);
    const uintptr_t b = reinterpret_cast<uintptr_t>(vt[kDisableAllocationsSlot]);
    if (a < kKernelHalfBase || b < kKernelHalfBase) {
        HWLOG("enableAllocations: slots 35/36 are not kernel addresses (%p / %p) — REFUSING",
              (void *)a, (void *)b);
        return false;
    }
    if ((long)(b - a) != kEnableAllocationsDelta ||
        (a & 0xFFF) != kEnableAllocationsPageOff ||
        (b & 0xFFF) != kDisableAllocationsPageOff) {
        HWLOG("enableAllocations: geometry mismatch (delta %#lx expected %#lx, pages "
              "%#lx/%#lx expected %#lx/%#lx) — REFUSING", (long)(b - a), kEnableAllocationsDelta,
              (unsigned long)(a & 0xFFF), (unsigned long)(b & 0xFFF),
              (unsigned long)kEnableAllocationsPageOff, (unsigned long)kDisableAllocationsPageOff);
        return false;
    }

    typedef uint8_t (*Fn)(void *);
    const uint8_t ok = reinterpret_cast<Fn>(vt[kEnableAllocationsSlot])(mm);
    HWLOG("enableAllocations() on memory manager %p -> %u (hands the two VRAM arenas "
          "to the allocators; without it every AMDHWMemory::reserve fails no matter "
          "how correct its arguments are)", mm, (unsigned)ok);
    return ok != 0;
}


bool hw_hook_set_virtual_space_ready(bool ready) {
    if (!gHardware) { HWLOG("setVirtualSpaceReady: no Hardware pointer"); return false; }
    void **vt = *reinterpret_cast<void ***>(gHardware);
    if (!vt) { HWLOG("setVirtualSpaceReady: Hardware has no vtable"); return false; }

    // Same discipline as every other hook here: prove the layout before calling
    // through it. Slot 78 is already known-good (the memory-allocations hook
    // uses it), so slot 77 is checked against it by the fixed distance between
    // the two implementations, plus both page offsets.
    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[kSetVirtualSpaceReadySlot]);
    const uintptr_t b = reinterpret_cast<uintptr_t>(vt[kSetMemAllocEnabledSlot]);
    if (a < kKernelHalfBase || b < kKernelHalfBase) {
        HWLOG("setVirtualSpaceReady: slots 77/78 are not kernel addresses (%p / %p) — REFUSING",
              (void *)a, (void *)b);
        return false;
    }
    if ((long)(b - a) != kSetVirtualSpaceReadyDelta ||
        (a & 0xFFF) != kSetVirtualSpaceReadyPageOff ||
        (b & 0xFFF) != kSetMemAllocEnabledPageOff) {
        HWLOG("setVirtualSpaceReady: geometry mismatch (delta %#lx expected %#lx, "
              "pages %#lx/%#lx expected %#lx/%#lx) — REFUSING",
              (long)(b - a), kSetVirtualSpaceReadyDelta,
              (unsigned long)(a & 0xFFF), (unsigned long)(b & 0xFFF),
              (unsigned long)kSetVirtualSpaceReadyPageOff,
              (unsigned long)kSetMemAllocEnabledPageOff);
        return false;
    }

    typedef uint64_t (*Fn)(void *, bool);
    Fn fn = reinterpret_cast<Fn>(vt[kSetVirtualSpaceReadySlot]);
    const uint64_t r = fn(gHardware, ready);
    HWLOG("setVirtualSpaceReady(%d) on Hardware %p -> %#llx (carves the 68 MiB "
          "page-table region out of reserved VRAM and sets vmm->0x50; without it "
          "setMemoryAllocationsEnabled reserves at address 0 and is refused)",
          (int)ready, gHardware, (unsigned long long)r);
    return true;
}


bool hw_hook_enable_memory_allocations(bool enable) {
    if (!gHardware) { HWLOG("setMemoryAllocationsEnabled: no Hardware pointer"); return false; }
    void **vt = *reinterpret_cast<void ***>(gHardware);
    if (!vt) { HWLOG("setMemoryAllocationsEnabled: Hardware has no vtable"); return false; }
    typedef uint64_t (*Fn)(void *, bool);
    Fn fn = reinterpret_cast<Fn>(vt[kSetMemAllocEnabledSlot]);
    if (reinterpret_cast<uintptr_t>(fn) < kKernelHalfBase) {
        HWLOG("setMemoryAllocationsEnabled: slot %u is not a kernel address (%p) — REFUSING",
              kSetMemAllocEnabledSlot, (void *)fn);
        return false;
    }
    const uint64_t r = fn(gHardware, enable);
    HWLOG("setMemoryAllocationsEnabled(%d) on Hardware %p -> %#llx "
          "(cascades to VMM/GART/Memory/PM4Engine; this is what populates vmm->0x28)",
          (int)enable, gHardware, (unsigned long long)r);
    return true;
}


// --- Apple's channel table, and enabling the SDMA rings -------------------
//
// AMDHardware::getHWChannel(int id) @0xbe2c810 is a pure array read with no
// side effects, so we read the array rather than calling it:
//     movslq %esi,%rax ; movq 0x408(%rdi,%rax,8),%rax ; retq
// AMDHardware::registerChannel @0xbe2c822 caps the id at 0x1f and keeps the
// count at 0x508.
// powerUp() state, and the engine array. AMDHardware::powerUp() @0xbe2bff8 is
// the ONLY caller of startHWEngines (slot 195), which is the only caller of
// SDMAEngine::start(), which is the only caller of ring enable(). It opens with
//     testb $0x1, 0x30f(%rbx) ; jne -> already powered, bail before everything
// and ends, on success, with
//     movb $0x1, 0x30c(%rbx) ; movb $0x1, 0x30f(%rbx)
// so 0x30f bit0 tells us directly whether powerUp ran to completion. Reading it
// is worth more than an fbt count: dtrace -Z silently permits probes that match
// nothing, so a zero from a -Z run cannot distinguish "never called" from "no
// such probe". This cannot be fooled that way.
static constexpr uintptr_t kHardwarePowered30cOff = 0x30c;
static constexpr uintptr_t kHardwarePowered30fOff = 0x30f;
// powerUpHWEngines walks 0x3b0[0..10]; startHWEngines walks 0x3b8[i] == 0x3b0[i+1].
static constexpr uintptr_t kHardwareEnginesOff   = 0x3b0;
static constexpr unsigned  kHardwareEngineSlots  = 11;
static constexpr uintptr_t kHardwareChannelsOff  = 0x408;
static constexpr uintptr_t kHardwareChanCountOff = 0x508;
static constexpr unsigned  kMaxChannels          = 32;

// AMDHWChannel::init(id, interface, engine, ring, name) @0xbe07bbe stores:
//     channel->0x0c = id   0x20 = interface   0x28 = engine   0x30 = ring
// The 0x30 offset is corroborated by submitCommandBuffer's gate, which reads
// `this->0x30 /*ring*/ ->vtbl[0x140]()`.
static constexpr uintptr_t kChannelIdOff   = 0x0c;
// AMDHWChannel::init stores the IAMDHWInterface* here, and
// AMDHWChannel::init dispatches registerChannel through it:
//   movq 0x20(%rbx),%rdi ; movq (%rdi),%rax ; callq *0x330(%rax)
// If this is not our patched Hardware instance, our slot-102 patch is inert.
static constexpr uintptr_t kChannelIfaceOff = 0x20;

// AMDGFX10SDMAChannel vtable: 113 slots, 0xbf35c28..0xbf35fc0.
//   slot 49 (byte 0x188) AMDDMAHWChannel::submitCommandBuffer      @0xbe0c248
//   slot 48 (byte 0x180) AMDHWChannel::initializeSubmitCommandBufferInfo @0xbe0836c
//
// WHY THE ENABLE HAPPENS HERE. registerChannel fires at the right time but
// ring->0x30 (the ring size) is still 0 then, so the divide-by-zero guard
// refuses -- enable() does `movl 0x30(%rbx),%ecx ... divq %rcx`. The size is
// filled in later. submitCommandBuffer is the correct moment by definition: the
// ring has to be enabled exactly when Apple tries to submit, and by then it is
// sized. patch_one's geometry check is also the filter that keeps this off PM4
// and every other channel class -- theirs fail it and are refused.
static constexpr unsigned  kChanVtableSlots     = 113;
static constexpr unsigned  kSubmitSlot          = 49;
static constexpr unsigned  kSubmitAnchorSlot    = 48;
static constexpr long      kSubmitDeltaToAnchor = 0x3edc;
static constexpr uintptr_t kSubmitPageOff       = 0x248;
static constexpr uintptr_t kChannelRingOff = 0x30;

// AMDRTRing fields. The first two are not diagnostics — enable() will fault on
// them, so they are checked before it is called:
//   0x30 ring size   `movl 0x30(%rbx),%ecx ... divq %rcx`   -> #DE if zero
//   0xc8 tail wb     `movq 0xc8(%rbx),%rax ; movq %rsi,(%rax)` -> deref
static constexpr uintptr_t kRingSizeOff    = 0x30;
static constexpr uintptr_t kRingEnabledOff = 0xa8;
static constexpr uintptr_t kRingTailWbOff  = 0xc8;
// The AMDHWRegisters object this ring writes through. Confirmed from
// programReadAndWritePointers, which reaches it as `movq 0x68(%rdi),%rdi`
// before every `callq *0x120(%rax)` / `*0x118(%rax)`.
// AMDCommandRing::writeData @0xbdef6fe proves the CPU-side ring buffer base:
//     movl 0x54(%rdi),%edi ; shlq $0x2,%rdi ; addq 0x40(%rbx),%rdi ; memcpy
// so ring->0x40 is the CPU VA and ring->0x30 is the size in DWORDS (it is the
// wrap divisor), i.e. 0x10000 dwords = 256 KiB, matching the 0x40000 that
// startEngineQueue receives in its IN params.
static constexpr uintptr_t kRingGpuVaOff   = 0x48;  // ring GPU VA (= startEngineQueue IN+0x08)

// AMDGFX10SDMARing vtable: 0xbf33628..0xbf33820 = 61 slots. proved all three
// of these are reached ONLY through the vtable (no direct callers), unlike
// AMDHWGart::updatePageTable (150 direct calls, hook never fired) -- so a
// vtable hook here WILL fire.
//   slot 43 (0x158) submit    @0xbe1bc14 page 0xc14
//   slot 45 (0x168) getHead   @0xbe1bc5c page 0xc5c
//   slot 47 (0x178) writeTail @0xbe1bb5c page 0xb5c
// The SDMA subclass does not override them; all three hold AMDRTRing's.
static constexpr unsigned  kRingVtableSlots   = 61;
static constexpr unsigned  kRingSubmitSlot    = 43;
static constexpr unsigned  kRingGetHeadSlot   = 45;
static constexpr unsigned  kRingWriteTailSlot = 47;
static constexpr long      kRingSubmitMinusGetHead = -0x48;  // submit - getHead
static constexpr uintptr_t kRingSubmitPageOff = 0xc14;
static constexpr uintptr_t kRingCpuBufOff  = 0x40;
static constexpr uintptr_t kRingRegsOff    = 0x68;
// AMDRTRing::writeTail @0xbe1bb5c, doorbell path (ring->0xa4 & 2):
//     movq 0xc8(%r14),%rax ; movq %rbx,(%rax)   tail writeback
//     movq 0xc0(%r14),%rax ; movq %rbx,(%rax)   <-- faults if 0xc0 is NULL
// 0xc0 is filled by SDMAEngine::start() from the queue-manager out-param
// (movq -0x40(%rbp),%rax ; movq %rax,0xc0(%r13)). start() never runs, so it is
// NULL -- and RTRing::submit is gated on 0xa8, the very flag we set, then calls
// writeTail. Setting 0xa8 without 0xc0 therefore guarantees a panic on the first
// submit. Measured on 0.0.91: CR2=0, writeTail+0x6c.
static constexpr uintptr_t kRingDoorbellOff = 0xc0;
static constexpr uintptr_t kRingFlagsOff    = 0xa4;

// AMDHardware::startHWEngines, vtable slot 195 (byte 0x618), anchored on
// stopHWEngines at slot 196 (delta 0xb6). Confirmed present at the same slots in
// the live Navi21Hardware table, and within our 265-slot gHwVt copy.
static constexpr unsigned  kStartHwEnginesSlot  = 195;
static constexpr unsigned  kStopHwEnginesSlot   = 196;
static constexpr long      kStartEnginesDelta   = 0xb6;
static constexpr uintptr_t kStartEnginesPageOff = 0xe18;
static constexpr uintptr_t kRingRptrLoOff  = 0x8c;
static constexpr uintptr_t kRingRptrHiOff  = 0x90;
static constexpr uintptr_t kRingWptrLoOff  = 0x94;
static constexpr uintptr_t kRingWptrHiOff  = 0x98;
// ring->0x9c is the rptr shift. The disassembly at the top of this file records
// the contract in BOTH directions: writes store `value << shift`, and the reader
// composes lo|hi<<32 then `>>= shift`. So the register domain is BYTES and the
// ring domain is DWORDS -- measured on chan 14: tailWb 0xa00 == (wptr << 2).
static constexpr uintptr_t kRingRptrShiftOff = 0x9c;

// AMDGFX10SDMARing vtable: slot 38 (byte 0x130) is enable() @0xbe1d458, slot 40
// (byte 0x140) the isEnabled gate @0xbe1d4b6. Checking the pair pins the class
// exactly, which is what keeps this off PM4 and any other ring: their enable()
// lives elsewhere, so they fail the check and are skipped rather than having an
// unrelated slot 38 called on them.
static constexpr unsigned  kRingEnableSlot      = 38;
static constexpr unsigned  kRingGateSlot        = 40;
static constexpr long      kRingGateMinusEnable = 0x5e;
static constexpr uintptr_t kRingEnablePageOff   = 0x458;

// Enable ONE ring, with every gate that stands between us and a panic.
//
// `verbose` is the difference between the on-demand walk and the registerChannel
// hook. The hook runs once per registration (25 times), and a full detail line
// per channel would be ~450 lines into a 1 MiB buffer -- the same flood that
// destroyed the hook-install records once already. Quiet mode therefore
// logs only state transitions and refusals that indicate a real problem.
static bool enable_one_ring(void *ring, unsigned id, uint32_t chanId, bool verbose) {
    if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
        if (verbose) HWLOG("enable-rings: slot %u (chan id %u) ring = %p - SKIPPING", id, chanId, ring);
        return false;
    }
    void **rvt = *reinterpret_cast<void ***>(ring);
    if (reinterpret_cast<uintptr_t>(rvt) < kKernelHalfBase) {
        if (verbose) HWLOG("enable-rings: slot %u (chan id %u) vtable %p - SKIPPING", id, chanId, rvt);
        return false;
    }
    const uintptr_t en   = reinterpret_cast<uintptr_t>(rvt[kRingEnableSlot]);
    const uintptr_t gate = reinterpret_cast<uintptr_t>(rvt[kRingGateSlot]);
    if (en < kKernelHalfBase || gate < kKernelHalfBase) {
        if (verbose) HWLOG("enable-rings: slot %u (chan id %u) vtable slots not kernel addresses "
                           "(%p / %p) - SKIPPING", id, chanId, (void *)en, (void *)gate);
        return false;
    }
    // This is also what keeps us off PM4 and every other ring class: theirs fail
    // the check and are skipped rather than having an unrelated slot 38 called.
    if ((long)(gate - en) != kRingGateMinusEnable || (en & 0xFFF) != kRingEnablePageOff) {
        if (verbose) HWLOG("enable-rings: slot %u (chan id %u) is not an AMDGFX10SDMARing "
                           "(delta %#lx expected %#lx, page %#lx expected %#lx) - SKIPPING",
                           id, chanId, (long)(gate - en), kRingGateMinusEnable,
                           (unsigned long)(en & 0xFFF), (unsigned long)kRingEnablePageOff);
        return false;
    }

    char *r = reinterpret_cast<char *>(ring);
    const uint32_t size   = *reinterpret_cast<uint32_t *>(r + kRingSizeOff);
    void    *tailWb       = *reinterpret_cast<void **>(r + kRingTailWbOff);
    const uint8_t wasOn   = *reinterpret_cast<uint8_t *>(r + kRingEnabledOff);
    const uint32_t rptrLo = *reinterpret_cast<uint32_t *>(r + kRingRptrLoOff);
    const uint32_t rptrHi = *reinterpret_cast<uint32_t *>(r + kRingRptrHiOff);
    const uint32_t wptrLo = *reinterpret_cast<uint32_t *>(r + kRingWptrLoOff);
    const uint32_t wptrHi = *reinterpret_cast<uint32_t *>(r + kRingWptrHiOff);

    if (wasOn & 1) return true;                 // enable() is idempotent; say so cheaply

    if (verbose)
        HWLOG("enable-rings: slot %u chan id %u ring %p: size 0x%x tailWb %p enabled %u "
              "regs rptr 0x%05x/0x%05x wptr 0x%05x/0x%05x",
              id, chanId, ring, size, tailWb, wasOn, rptrLo, rptrHi, wptrLo, wptrHi);

    // enable() faults on these two before it reaches anything we control:
    //   movl 0x30(%rbx),%ecx ... divq %rcx        -> #DE if the size is 0
    //   movq 0xc8(%rbx),%rax ; movq %rsi,(%rax)   -> NULL deref on the tail wb
    if (size == 0) {
        HWLOG("enable-rings: slot %u ring size is 0; enable() does `divq` by it "
              "- REFUSING to call", id);
        return false;
    }
    if (!tailWb || reinterpret_cast<uintptr_t>(tailWb) < kKernelHalfBase) {
        HWLOG("enable-rings: slot %u tail writeback is %p; enable() dereferences it "
              "- REFUSING to call", id, tailWb);
        return false;
    }

    // writeTail will dereference the doorbell pointer the moment Apple submits.
    void *doorbell = *reinterpret_cast<void **>(r + kRingDoorbellOff);
    if (!doorbell || reinterpret_cast<uintptr_t>(doorbell) < kKernelHalfBase) {
        HWLOG("enable-rings: slot %u doorbell ring->0xc0 = %p (flags 0xa4=%#x); "
              "AMDRTRing::writeTail dereferences it on the first submit - REFUSING to enable",
              id, doorbell, *reinterpret_cast<uint32_t *>(r + kRingFlagsOff));
        return false;
    }

    // Patch THIS ring's registers object first. Without it the writes below are
    // not intercepted at all and reach real silicon at Navi21 SDMA offsets on a
    // gfx12 part -- the 0.0.52 hang class. The slot-187 factory hook never fires
    //, so this is the only thing that arms the block.
    void *regs = *reinterpret_cast<void **>(r + kRingRegsOff);
    if (!ensure_regs_hooked(regs, "from ring->0x68")) {
        HWLOG("enable-rings: slot %u regs %p NOT hooked; enable() would write "
              "0x%05x-0x%05x to real hardware - REFUSING to call", id, regs, rptrLo, wptrHi);
        return false;
    }

    // Arm the shadow BEFORE calling: programReadAndWritePointers writes these
    // four and reads them straight back, and the readback has to match or
    // enable() returns false at its second gate.
    shadow_arm(rptrLo, "rptr lo");
    shadow_arm(rptrHi, "rptr hi");
    shadow_arm(wptrLo, "wptr lo");
    shadow_arm(wptrHi, "wptr hi");

    typedef uint64_t (*EnableFn)(void *);
    const uint64_t rv = reinterpret_cast<EnableFn>(rvt[kRingEnableSlot])(ring);
    const uint8_t nowOn = *reinterpret_cast<uint8_t *>(r + kRingEnabledOff);
    // Transitions are logged even in quiet mode: this is the evidence.
    HWLOG("enable-rings: slot %u chan id %u enable() returned %llu, ring->0xa8 %u -> %u",
          id, chanId, (unsigned long long)rv, wasOn, nowOn);
    return (nowOn & 1) != 0;
}

// Walk Apple's channel array and enable every SDMA ring in it.
static uint32_t enable_all_rings(bool verbose) {
    if (!gHardware) { if (verbose) HWLOG("enable-rings: no Hardware pointer"); return 0; }

    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    if (verbose) {
        const uint32_t registered = *reinterpret_cast<uint32_t *>(hw + kHardwareChanCountOff);
        HWLOG("enable-rings: Hardware %p, %u channel(s) registered", gHardware, registered);
        // Did Apple's own power-up path run? Print the values; judge afterwards.
        HWLOG("enable-rings: powerUp state: 0x30c=%u 0x30f=%u",
              *reinterpret_cast<uint8_t *>(hw + kHardwarePowered30cOff),
              *reinterpret_cast<uint8_t *>(hw + kHardwarePowered30fOff));

        // IDENTITY CHECK. The registerChannel hook installed cleanly and never
        // fired, while the channels demonstrably landed in this object's
        // 0x408[]. registerChannel is dispatched virtually through
        // channel->0x20, so if that pointer is not the instance whose vtable we
        // patched, the patch is inert. Print the values; judge afterwards.
        HWLOG("enable-rings: identity: gHardware=%p liveVt=%p ourVt=%p %s",
              gHardware, *reinterpret_cast<void **>(hw),
              gHwVt ? (void *)(gHwVt + kVtHeaderWords) : nullptr,
              (gHwVt && *reinterpret_cast<void **>(hw) == (void *)(gHwVt + kVtHeaderWords))
                  ? "(our vtable IS installed)" : "(MISMATCH - our vtable is NOT installed)");
        void **engines = reinterpret_cast<void **>(hw + kHardwareEnginesOff);
        for (unsigned e = 0; e < kHardwareEngineSlots; e++)
            if (engines[e])
                HWLOG("enable-rings: engine 0x3b0[%u] = %p%s", e, engines[e],
                      e == 0 ? "" : "  (startHWEngines walks these from index 1)");
    }

    uint32_t enabled = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan) continue;
        if (reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) {
            if (verbose) HWLOG("enable-rings: slot %u holds %p, not a kernel address - SKIPPING", id, chan);
            continue;
        }
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (verbose && ring) {
            void *iface = *reinterpret_cast<void **>(c + kChannelIfaceOff);
            void *ifaceVt = (iface && reinterpret_cast<uintptr_t>(iface) >= kKernelHalfBase)
                          ? *reinterpret_cast<void **>(iface) : nullptr;
            HWLOG("enable-rings: chan id %u iface=%p %s  ifaceVt=%p %s",
                  chanId, iface, iface == gHardware ? "(== gHardware)" : "(!= gHardware)",
                  ifaceVt,
                  (gHwVt && ifaceVt == (void *)(gHwVt + kVtHeaderWords))
                      ? "(ours)" : "(NOT ours - slot 102 patch is inert for this object)");
        }
        if (enable_one_ring(ring, id, chanId, verbose)) enabled++;
    }

    if (verbose)
        HWLOG("enable-rings: %u ring(s) enabled; shadow armed for %u register(s), %u read(s) served",
              enabled, gShadowArmed, gShadowHits);
    return enabled;
}

uint32_t hw_hook_enable_sdma_rings() { return enable_all_rings(true); }

// Run Apple's own engine-start path instead of calling enable() ourselves.
//
// 0.0.91 proved that enabling the ring is enough to make Apple's whole submit
// path execute -- submitCommandBuffer stopped bailing and ran through
// commitIndirectCommandBuffer -> RTRing::submit -> RTRing::writeTail, the three
// functions measured at 0 calls. It then panicked in writeTail on a NULL
// ring->0xc0, because that field is filled by SDMAEngine::start(), which is what
// we bypassed.
//
// startHWEngines walks Hardware->0x3b8[i] calling engine->vtbl[0x148]
// (= SDMAEngine::start), which does the queue-manager allocation, stores the
// result in ring->0xc0, and only then calls enable(). That is the whole sequence
// we have been approximating, so run it rather than reimplement it.
// Read-only: is Apple actually FILLING the rings?
//
// The decisive evidence needs no GART dumper. AMDRTRing::writeTail stores the
// shifted wptr into the doorbell word we handed out in startEngineQueue:
//     movq 0xc8(%r14),%rax ; movq %rbx,(%rax)    tail writeback
//     movq 0xc0(%r14),%rax ; movq %rbx,(%rax)    the doorbell
// so a NON-ZERO doorbell word is direct proof that submit -> writeTail ran and
// Apple advanced the ring. ring->0x58 is the wptr, 0x54/0x50 its wrapped forms,
// and 0xd8 the last value submit() published.
//
// This reads and reports only. Nothing here enables, writes a register, or
// touches the GPU -- it is safe to run repeatedly at any point.
// How far into Apple's ring every scanner looks.
//
// This was hardcoded as 512 in FIVE functions (dump_rings, dump_indirect_buffers,
// rebase_ib_fills, open_cond_exec_gate, dump_ring_refs). With wptr = 640 that hid
// submission 5 completely: it was never dumped, never decoded, its COND_EXE gate
// was never opened and its IB was never rebased -- yet the doorbell was kicked at
// 640, past everything that had been verified.
//
// 2048 dwords = 16 submissions of 128, with headroom. Scanning is cheap; only
// PRINTING is expensive, so dump_rings bounds its output separately.
static constexpr uint32_t kRingScanDwords  = 2048;
// 0.0.212 (review report 7): every takeover instrument used to drop Apple SDMA IBs over 1024
// dwords with no log line, and ringib listed only IBs <= 2048 while printing "N of N decoded". The tri
// submission's page-map batch is 2240 dwords (r40 frame 6, IB 0x8400801880), so xlatregs/neuterpoll left its
// PTEPDEs gfx10-encoded. One cap for every site, heap buffers sized to it, every IB over it logged by size, and
// each verb's closing line adds its counts up (rule 25).
static constexpr uint32_t kSdmaIbMaxDwords = 65536;    // 256 KiB (0.0.217, : was 16384; the GE ring's 10.5 MiB
                                                        // host mapping multiplies Apple's page-map batch); measured max 2240 dw
enum : unsigned { kIbSlotDumpib = 0, kIbSlotXlat, kIbSlotXlatBack, kIbSlotRebase, kIbSlotRebaseBack,
                  kIbSlotNeuter, kIbSlotNeuterBack, kIbSlotRingib, kIbSlotCollect, kIbSlotRoots,
                  kIbSlotRootWrite,   // 0.0.250: guard G5's read-only pending-PTEPDE scan
                  kIbSlotCount };
static uint32_t *sdma_ib_scratch(unsigned slot) {
    static uint32_t *gScratch[kIbSlotCount] = { nullptr };
    if (slot >= kIbSlotCount) return nullptr;
    if (!gScratch[slot])
        gScratch[slot] = static_cast<uint32_t *>(IOMalloc((vm_size_t)kSdmaIbMaxDwords * sizeof(uint32_t)));
    return gScratch[slot];
}
// 0.0.217: the takeover verbs' Apple SDMA ring scan, bounded by what was written (wptr) and by the
// ring's own size (ring+0x30, the value enable() divides by) instead of a silent 2048 dwords. A scan that still stops before
// wptr is logged SHORT; renderxlat refuses on it, because an IB it never saw would run untranslated after sdmamap.
static constexpr uint32_t kRingScanDwordsTakeover = 65536;
static uint32_t apple_ring_scan_len(const char *r, uint64_t wptr, const char *who, uint32_t chanId, bool &shortScan) {
    const uint32_t size = *reinterpret_cast<const uint32_t *>(r + kRingSizeOff);
    uint64_t n = wptr;
    if (size && n > size) n = size;
    if (n > kRingScanDwordsTakeover) n = kRingScanDwordsTakeover;
    shortScan = n < wptr;
    if (shortScan || wptr > kRingScanDwords)
        HWLOG("%s: chan %u ring wptr %llu dwords, ring size %u: scanning %llu dwords%s", who, chanId,
              (unsigned long long)wptr, size, (unsigned long long)n,
              shortScan ? " - SHORT, entries beyond NOT seen" : " (beyond the pre-0.0.217 2048-dword scan)");
    return (uint32_t)n;
}
static constexpr uint32_t kRingPrintDwords = 640;   // keep the log ring usable

uint32_t hw_hook_report_ring_state() {
    if (!gHardware) { HWLOG("ring-state: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t active = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) continue;
        char *r = reinterpret_cast<char *>(ring);

        const uint8_t  on   = *reinterpret_cast<uint8_t  *>(r + kRingEnabledOff);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        const uint32_t w54  = *reinterpret_cast<uint32_t *>(r + 0x54);
        const uint32_t w50  = *reinterpret_cast<uint32_t *>(r + 0x50);
        const uint32_t d8   = *reinterpret_cast<uint32_t *>(r + 0xd8);
        void    *db   = *reinterpret_cast<void **>(r + kRingDoorbellOff);
        void    *twb  = *reinterpret_cast<void **>(r + kRingTailWbOff);
        uint64_t dbv = 0, twbv = 0;
        if (db  && reinterpret_cast<uintptr_t>(db)  >= kKernelHalfBase)
            dbv  = *reinterpret_cast<volatile uint64_t *>(db);
        if (twb && reinterpret_cast<uintptr_t>(twb) >= kKernelHalfBase)
            twbv = *reinterpret_cast<volatile uint64_t *>(twb);

        if (wptr || dbv || twbv || d8) active++;
        HWLOG("ring-state: chan id %u enabled=%u wptr 0x58=0x%llx 0x54=0x%x 0x50=0x%x "
              "lastSubmit 0xd8=0x%x | doorbell %p = 0x%llx | tailWb %p = 0x%llx",
              *reinterpret_cast<uint32_t *>(c + kChannelIdOff), on,
              (unsigned long long)wptr, w54, w50, d8,
              db, (unsigned long long)dbv, twb, (unsigned long long)twbv);
        //: ring+0xa4 bit 1 selects how AMDRTRing::writeTail commits the wptr.
        // Set = memory writeback to *(+0xc0)/*(+0xc8); clear = an MMIO write to the
        // register indices at +0x94/+0x98 -- the write our hook blocks. enable-rings
        // has printed this word since 0.0.92, but ONLY on its refusal path, so it has
        // never been read on a ring that actually enabled. That bit decides whether
        // translating Navi21 offsets onto gfx12 is the right mechanism at all.
        const uint32_t flags  = *reinterpret_cast<uint32_t *>(r + kRingFlagsOff);
        const uint32_t rptrIx = *reinterpret_cast<uint32_t *>(r + kRingRptrLoOff);
        const uint32_t wptrIx = *reinterpret_cast<uint32_t *>(r + kRingWptrLoOff);
        HWLOG("ring-state: chan id %u flags 0xa4=%#010x bit1=%u -> wptr via %s ; "
              "regIdx rptr=%#06x wptr=%#06x",
              *reinterpret_cast<uint32_t *>(c + kChannelIdOff), flags, (flags >> 1) & 1u,
              ((flags >> 1) & 1u) ? "WRITEBACK(+0xc8) *AND* DOORBELL(+0xc0) - both stores"
                                  : "MMIO write(ring[0x94]/[0x98]) - the path our hook blocks",
              rptrIx, wptrIx);
    }
    HWLOG("ring-state: %u ring(s) show a non-zero wptr/doorbell/writeback "
          "(non-zero = Apple's writeTail ran and the ring is being filled)", active);
    return active;
}

// Read-only: dump what Apple actually wrote into its rings.
//
// is explicit that this comes BEFORE anything is allowed to fetch: the
// packets must be decoded and every address inside them verified to lie within
// the GART, because a wrong or stale address means the engine DMAs into host RAM.
// This only reads CPU memory -- it programs nothing and rings no doorbell.
//
// Output is 8-hex-digit dwords so tools/sdma-decode.py can parse the log directly.
uint32_t hw_hook_dump_rings() {
    if (!gHardware) { HWLOG("ring-dump: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t dumped = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) continue;
        char *r = reinterpret_cast<char *>(ring);

        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);   // dwords
        if (!wptr) continue;                       // nothing written to this ring
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        if (!cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("ring-dump: chan id %u has wptr 0x%llx but ring->0x40 = %p - cannot read",
                  chanId, (unsigned long long)wptr, cpu);
            continue;
        }

        // Bound it: we only ever need what was written, and the log is shared.
        uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;
        HWLOG("ring-dump: chan id %u ring %p cpu %p wptr %llu dwords (%llu bytes) "
              "- dumping %u dwords", chanId, ring, cpu,
              (unsigned long long)wptr, (unsigned long long)(wptr * 4), n);
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        // Scan far, PRINT bounded. kRingScanDwords is 2048 so the walkers can
        // see every submission, but 2048 dwords is 256 log lines and the driver
        // log ring is the only way to read this driver - flooding it
        // destroys the evidence being collected.
        const uint32_t printMax = (n > kRingPrintDwords) ? kRingPrintDwords : n;
        for (uint32_t i = 0; i < printMax; i += 8) {
            const uint32_t k = (n - i) < 8 ? (n - i) : 8;
            uint32_t w[8] = {0,0,0,0,0,0,0,0};
            for (uint32_t j = 0; j < k; j++) w[j] = d[i + j];
            HWLOG("ring-dump: [%04x] %08x %08x %08x %08x %08x %08x %08x %08x",
                  i, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        }
        // step 2: RESIDENCY, not just range. Check the ring's own page and
        // every GART address embedded in what Apple wrote. The scan looks for
        // (lo,hi) dword pairs whose high half is 0x84 -- the GART aperture's top
        // dword -- which deliberately over-checks: it catches every address in
        // the stream (IB, fence, cond-exec) without needing a packet parser in
        // the kernel, and a false positive costs one extra PTE read.
        {
            uint64_t seen[24]; unsigned nseen = 0;
            const uint64_t ringVa = *reinterpret_cast<uint64_t *>(r + kRingGpuVaOff);
            if (ringVa) { seen[nseen++] = ringVa & ~0xFFFULL; }
            for (uint32_t i = 0; i + 1 < n && nseen < 24; i++) {
                if (d[i + 1] != 0x84) continue;                 // high dword of a GART VA
                const uint64_t va = ((uint64_t)d[i + 1] << 32) | d[i];
                const uint64_t pg = va & ~0xFFFULL;
                bool dup = false;
                for (unsigned k = 0; k < nseen; k++) if (seen[k] == pg) { dup = true; break; }
                if (!dup) seen[nseen++] = pg;
            }
            uint32_t resident = 0;
            for (unsigned k = 0; k < nseen; k++) {
                uint64_t pte = 0;
                if (!navi48_gart_read_pte(seen[k], pte)) {
                    HWLOG("ring-dump:   page %#llx -> PTE UNREADABLE (outside our GART, or "
                          "the table is not up) - NOT SAFE TO FETCH",
                          (unsigned long long)seen[k]);
                    continue;
                }
                // GFX12 needs BOTH: VALID (bit 0) and IS_PTE (bit 63).
                const bool ok = (pte & 1ULL) && (pte & (1ULL << 63));
                if (ok) resident++;
                HWLOG("ring-dump:   page %#llx -> PTE %#llx phys %#llx %s",
                      (unsigned long long)seen[k], (unsigned long long)pte,
                      (unsigned long long)(pte & 0xFFFFFFF000ULL),
                      ok ? "RESIDENT" : "*** NOT RESIDENT - NOT SAFE TO FETCH ***");
            }
            HWLOG("ring-dump: chan id %u: %u of %u GART page(s) resident in our table",
                  chanId, resident, nseen);
        }

        dumped++;
    }
    HWLOG("ring-dump: %u ring(s) had content. Decode with tools/sdma-decode.py and "
          "verify EVERY embedded address is inside the GART before programming a queue.",
          dumped);
    return dumped;
}

// step 3, in its SAFE form: point SDMA1 QUEUE1 at Apple's ring, but do not
// let the engine fetch. Read-only with respect to the GPU's data path -- it
// writes queue registers with RB_ENABLE=0 and rings no doorbell.
//
// Every precondition is re-checked here rather than assumed from an earlier run,
// because the last time residency was assumed it was wrong (: two of three
// pages were NOT mapped).
//: follow the ring's INDIRECT packets and dump the buffers they point at.
//
// The engine will execute these 85 dwords once enabled, and they are where the
// real work lives — the ring is mostly a wrapper. Any address inside (a COPY's
// src/dst, say) is one the engine will DMA to or from, so it has to be decoded
// and range-checked exactly like the ring was. Read-only; programs nothing.
uint32_t hw_hook_dump_indirect_buffers() {
    if (!gHardware) { HWLOG("ib-dump: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t dumped = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) continue;
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        if (!wptr) continue;
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) continue;
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        // Find INDIRECT (op 4) headers and follow them.
        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 4) continue;                  // not INDIRECT
            const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t szDw = d[i + 3];
            if (ib == 0 || szDw == 0) continue;
            if (szDw > kSdmaIbMaxDwords) {
                HWLOG("ib-dump: chan id %u IB %#llx is %u dwords, over the %u-dword IB cap - SKIPPED",
                      chanId, (unsigned long long)ib, szDw, kSdmaIbMaxDwords);
                continue;
            }
            const uint32_t bytes = szDw * 4u;
            if (bytes > 8192) {
                HWLOG("ib-dump: chan id %u IB %#llx is %u dwords (>8 KiB) - "
                      "dumping the first 8 KiB only", chanId,
                      (unsigned long long)ib, szDw);
            }
            const uint32_t want = bytes > 8192 ? 8192u : bytes;
            static uint32_t buf[2048];
            // Range, not page. Apple's IB at 0x8400800f20 is 768 dwords starting
            // at page offset 0xf20, so it ends at 0x1b20 - inside the NEXT page.
            // The single-page helper refuses that, which is why the rebase walker
            // could read and rebase this IB while dumpib could not show it
            //. Fixing one caller of a helper does not fix its others.
            if (!navi48_gart_read_range(ib, buf, want)) {
                HWLOG("ib-dump: chan id %u could not read IB %#llx (%u bytes)",
                      chanId, (unsigned long long)ib, want);
                continue;
            }
            HWLOG("ib-dump: chan id %u IB %#llx, %u dwords — contents follow",
                  chanId, (unsigned long long)ib, want / 4);
            for (uint32_t k = 0; k < want / 4; k += 8) {
                const uint32_t m = (want / 4 - k) < 8 ? (want / 4 - k) : 8;
                uint32_t w[8] = {0,0,0,0,0,0,0,0};
                for (uint32_t j = 0; j < m; j++) w[j] = buf[k + j];
                HWLOG("ib-dump: [%04x] %08x %08x %08x %08x %08x %08x %08x %08x",
                      k, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
            }
            dumped++;
        }
    }
    HWLOG("ib-dump: %u indirect buffer(s) dumped. Decode with "
          "tools/sdma-decode.py and residency-check EVERY address inside before "
          "RB_ENABLE=1.", dumped);
    return dumped;
}

// — rebase every Apple-VM-context destination in Apple's indirect buffers.
//
// THE PROBLEM. Apple's submissions write to its 68 MiB page-table arena using
// addresses with NO MC prefix (0x3d6c00000 and up). fb_start is 0x8000000000
// (read from MMHUB), so on gfx12 those route through the page tables as
// system addresses, hit nothing, and VM-fault. Submission 1 zeroes the arena with
// CONST_FILLs; submissions 2+ populate it with PTEPDE + POLL_REGMEM.
//
// THE RULE, and why it is safer than special-casing each opcode:
// rebase ONLY addresses that fall inside Apple's arena. That leaves the FENCE
// (0x8400000180) and the INDIRECT (0x8400800000) untouched because they are
// already GART-prefixed, and — critically — it never touches PTEPDE's dwords
// [5][6], because a PTE VALUE like 0x7131c5000 is not in the arena. Destination
// only, by construction rather than by a table of exceptions.
//
// Strides are the reference's own emitters (ref/linux-amdgpu/sdma_v7_0.c), each
// cross-checked against real data: PTEPDE(10) + POLL_REGMEM(6) = 16, exactly the
// observed repeat, and 864/16 = 54 pairs.
//
// ANY opcode not in the table refuses the whole IB. Walking with a wrong stride
// misparses everything downstream, so an unknown packet is a stop, not a skip.
// Apple's page-table arena size. This is MEASURED behaviour, not a value we
// control: AMDHWVMM::setVirtualSpaceReady asks appendToReservedVRAMOffset for
// 0x4400000, and the 17 CONST_FILLs cover exactly that. It is deliberately
// NOT in amdgpu_gmc.h, because that header holds reserves WE choose.
static constexpr uint64_t kAppleArenaSize = 0x4400000ull;   // 68 MiB, measured

// ---------------------------------------------------------------------------
// 0.0.269: the PTEPDE entry encoding (0.0.193,) - kPteHi*, kAppleMtypeToGfx12, XlatPteStats and
// ptepde_to_gfx12() - MOVED verbatim to sdma_drain_xlat.h, shared with the drain.

struct SdmaStride { uint8_t op; uint8_t dwords; bool hasAddr; };
static constexpr SdmaStride kSdmaStrides[] = {
    { 0,  1,  false },   // NOP
    { 5,  4,  true  },   // FENCE        [1][2] addr
    { 6,  1,  false },   // TRAP
    { 8,  6,  true  },   // POLL_REGMEM  [1][2] addr
    { 11, 5,  true  },   // CONST_FILL   [1][2] dst
    { 12, 10, true  },   // PTEPDE       [1][2] dst  ([5][6] is the VALUE - never touch)
    { 14, 3,  false },   // REG_WRITE (SDMA_OP_SRBM_WRITE): header, reg, value.
                         // hasAddr=false DELIBERATELY. [1] is a register index and
                         // [2] is DATA. Apple writes 0x3d6c00000 here as a lo/hi
                         // pair, which the arena rule would happily "rebase" -
                         // corrupting a VM register instead of misaiming a fill.
                         // Never touch it as an address.
                         //
                         // CORRECTION: [1] is a DWORD INDEX, not a byte
                         // offset. Apple's operands (0x2885..0x290c) only cohere
                         // as dword indices - 0x28cb as a byte offset is dword
                         // 0xa32.75, non-integral. The register-form POLL_REGMEM
                         // is the one that carries reg<<2 (0xa25c -> 0x2897).
};

// POLL_REGMEM (op 8) has TWO forms and only one carries an address:
//   MEM_POLL set   (0x80.. header) - [1][2] are a memory address
//   MEM_POLL clear (0x30.. header) - emit_reg_wait: [1] is reg<<2, [2] is zero pad
// The stride is 6 either way, but treating the register form's operand as an
// address is simply wrong, so the walker must check the header bit.
static inline bool sdma_poll_is_memory(uint32_t header) {
    return (header >> 31) & 1u;
}

static const SdmaStride *sdma_stride_for(uint32_t op) {
    for (const auto &e : kSdmaStrides) if (e.op == op) return &e;
    return nullptr;
}

// ---------------------------------------------------------------------------
// 0.0.196 — ONE packet decoder for every Apple SDMA ring.
//
// kSdmaStrides above is deliberately NARROW: it is the table the WRITERS
// (xlat-regs, ib-rebase, poll-neuter) walk with, and an opcode missing from it
// refuses the buffer rather than guessing a stride. The READERS need the whole
// vocabulary, because chan 13's frames have never been decoded and the point of
// `ringib` is to find out what is in them.
//
// Strides from the reference's own emitters (ref/linux-amdgpu/sdma_v7_0.c):
// COND_EXE 5 (:148-156), INDIRECT 6 (:285-292), FENCE 4, TRAP 1,
// WRITE(LINEAR) 4 + (count+1) (:944-949), REG_WRITE 3 (:1203-1211),
// COPY_LINEAR 7 + the trailing CPV byte-dword when header bit 28 is set
// (sdma_copy_linear_test's "DW7 = 0 (CPV byte)"). An opcode with no known
// stride returns 0, which every caller treats as "stop, do not guess".
static const char *sdma_opname(uint32_t op) {
    switch (op) {
        case 0:  return "NOP";
        case 1:  return "COPY";
        case 2:  return "WRITE";
        case 4:  return "INDIRECT_BUFFER";
        case 5:  return "FENCE";
        case 6:  return "TRAP";
        case 8:  return "POLL_REGMEM";
        case 9:  return "COND_EXE";
        case 11: return "CONST_FILL";
        case 12: return "PTEPDE";
        case 13: return "TIMESTAMP";
        case 14: return "REG_WRITE";
        case 16: return "GPUVM_INV";   // 0.0.357: named, from the drain's table (writeVMInvalidateCommand)
        default: return "?";
    }
}

// `dw3` is the packet's dword 3 and `haveDw3` says whether it was in range —
// only WRITE(LINEAR) needs it, and a truncated WRITE has no stride at all.
static uint32_t sdma_pkt_stride(uint32_t header, uint32_t dw3, bool haveDw3) {
    const uint32_t op = header & 0xFFu;
    switch (op) {
        case 0:  return 1u + ((header >> 16) & 0x3FFFu);   // NOP carries a count
        case 6:  return 1;
        case 14: return 3;
        case 5:  return 4;
        case 9:  return 5;
        case 11: return 5;
        case 8:  return 6;
        case 4:  return 6;
        case 12: return 10;
        // 0.0.357: TIMESTAMP and GPUVM_INV from APPLE'S OWN EMITTERS, the table the drain walks every Apple SDMA IB
        // with (sdma_drain_xlat.h:145/:149: writeGetGlobalTimestampCommand @0xbe236cc `movl $0x20d` ... `movl $0x3,%eax`;
        // writeVMInvalidateCommand @0xbe234d8 `movl $0x10` ... @0xbe2350c `movl $0x4,%r15d`). This reader said 4 for every
        // TIMESTAMP - wrong for Apple's GET_GLOBAL form, so every walk past one was DESYNCED - and had no stride for opcode 16
        // at all, so `rw1`'s G5 scan stopped in 110 of 201 IBs, every stop on header 0x00000010. Only the exact forms
        // Apple emits are given a stride; any other sub-op still stops, named, rather than being guessed.
        case 13: return header == 0x0000020Du ? 3u : 0u;
        case 16: return header == 0x00000010u ? 4u : 0u;
        case 1:  return 7u + ((header >> 28) & 1u);
        case 2:  return haveDw3 ? (4u + dw3 + 1u) : 0u;
        default: return 0;
    }
}
static inline uint32_t sdma_pkt_stride_buf(const uint32_t *d, uint32_t i, uint32_t n) {
    return sdma_pkt_stride(d[i], (i + 3 < n) ? d[i + 3] : 0u, i + 3 < n);
}

// 0.0.196: every Apple SDMA ring, identified by the slot-36 record. Defined with
// the takeover further down; forward-declared here because `xlat-regs` and
// `poll-neuter` now walk ALL of them instead of chan 14 alone, and a walker that
// guessed which channels were SDMA would sooner or later walk Apple's PM4 GFX
// ring with an SDMA stride table.
struct AppleSdmaChan {
    uint32_t chanId { 0 };
    void    *chan   { nullptr };
    void    *ring   { nullptr };
    uint32_t queue  { 0 };      // Apple's queue TYPE, from the record
    uint32_t inst   { 0 };
    uint64_t ringGpu{ 0 };
    uint64_t wptr   { 0 };
};
static uint32_t sdma_enumerate_apple_rings(AppleSdmaChan *out, uint32_t max,
                                           const char *tag);

// ---------------------------------------------------------------------------
//: Apple emits GCVM register numbers from the gfx10.3 layout. gfx12's
// GCVM block sits 0x28 dwords HIGHER, so every GCVM access Apple makes through
// the SDMA stream lands 0x28 low -- on a VALID register, which is why nothing
// faults and nothing looks wrong, but never the intended one.
//
// Submission 5 writes CONTEXT2's page-table base/start/end and INVALIDATE_ENG6's
// REQ (VMID 2), then polls ENG6_ACK for bit 2. Mis-numbered, the ACK it polls
// belongs to an engine whose REQ it never wrote, so the poll never completes and
// the queue wedges with RPTR frozen.
//
// This is deliberately NOT part of hw_hook_rebase_ib_fills' pass 2: REG_WRITE is
// marked hasAddr=false so the ADDRESS rule can never reach it, and operand
// [2] there is DATA -- Apple writes 0x3d6c00000 as a lo/hi pair. Only operand
// [1] is ever touched here.
//
// GUARD, both sides -- a target-only whitelist is NOT safe:
//   (a) target = src + 0x28 must land in the gfx12 GCVM context/invalidate
//       cluster, and
//   (b) src must not be one of the 8 GCMC_VM aperture registers. Their targets
//       ARE legitimately whitelisted (they shift onto INVALIDATE_ENG*_SEM), but
//       redirecting a live memory-controller aperture write is what hard-hung
//       this machine on 0.0.52. Verified: with (b) in place, 0 GCMC,
//       0 SDMA and 0 non-GCVM sources are accepted, across every register in
//       gc_12_0_0_offset.h, with zero disagreement against the full 202-member
//       whitelist.
// M4-WS-VMID-VALID: GCVM page-table-base writes xlatregs converted this boot. The drain's race record cannot see them, so the
// VALID-bit write refuses (writer unknown) if this is ever non-zero. Counting only: xlatregs' output is unchanged.
static volatile uint64_t gXlatRegsPtBaseWrites { 0 };
// 0.0.269: kGcvmShift, the GCVM target/source ranges, kGcvmCtx2PtBaseLo and gcvm_translatable() MOVED
// verbatim to sdma_drain_xlat.h, shared with the drain.

// Idempotency. Translated and untranslated operands are BOTH in range --
// the cluster is 0xca wide and the shift only 0x28 -- so membership can never
// distinguish them and a second run would double-shift. rebaseib's "already
// rebased" test works only because arena and arena+fb_start are disjoint; there
// is no disjointness here, so an explicit per-boot record is required.
static constexpr unsigned kXlatMax = 256;  // 0.0.196: up to 8 rings' worth of IBs (0.0.212: was 64)
static struct { uint64_t ib; bool used; } gXlatDone[kXlatMax];
static uint32_t gXlatCount { 0 };
static bool xlat_seen(uint64_t ib) {
    for (uint32_t i = 0; i < gXlatCount; i++)
        if (gXlatDone[i].used && gXlatDone[i].ib == ib) return true;
    return false;
}

uint32_t hw_hook_translate_gcvm_regs() {
    if (!gHardware) { HWLOG("xlat-regs: no Hardware pointer"); return 0; }
    const uint32_t gcBase = navi48_gc_base();
    if (gcBase == 0) { HWLOG("xlat-regs: GC base unresolved - REFUSING"); return 0; }
    HWLOG("xlat-regs: GC base %#06x; shift +%#x; target [%#06x..%#06x]+[%#06x..%#06x]; "
          "source exclusion [%#06x..%#06x]",
          gcBase, kGcvmShift, kGcvmT0Lo, kGcvmT0Hi, kGcvmT1Lo, kGcvmT1Hi, kGcmcXLo, kGcmcXHi);

    // 0.0.193: the PTEPDE pass needs the arena bounds, derived exactly the way
    // ib-rebase derives them, so "is this dword a page-table entry of Apple's"
    // is answered by the same measured range and never by a literal.
    uint64_t fbStart = 0, vramSize = 0;
    if (!navi48_vram_aperture(fbStart, vramSize)) {
        HWLOG("xlat-regs: VRAM aperture unknown - REFUSING (nothing written)");
        return 0;
    }
    const uint64_t arenaTop = vramSize - amdgpu::kVramHiTailReserve;
    const uint64_t arenaBot = arenaTop - kAppleArenaSize;
    HWLOG("xlat-regs: Apple page-table arena [%#llx..%#llx); PTEPDE entries whose "
          "destination lands inside it are re-encoded gfx10 -> gfx12 "
          "(root PDE hi %#010x -> %#010x, TF pointer hi %#010x -> 0, leaf hi |= "
          "%#010x with MTYPE moved to 55:54)",
          (unsigned long long)arenaBot, (unsigned long long)arenaTop,
          kPteHiRootG10, kPteHiRootG12, kPteHiTfG10, kPteHiIsPte);

    uint32_t total = 0, ibsDone = 0, ibsSkipped = 0, excluded = 0, basesValidated = 0;
    uint32_t ibsSeen = 0, ibsOverCap = 0, ibsUnreadable = 0;
    uint32_t ibsRefused = 0, ringsWalked = 0;
    XlatPteStats pst {};
    uint32_t pteBit58 = 0;   // D3 (0.0.417, ): translated leaves whose source entry bit 58 was set

    // 0.0.196: EVERY Apple SDMA ring, not chan 14 alone. Idempotent per IB
    // (gXlatDone, keyed by IB address), so re-running after another ring fills
    // is safe and cheap.
    AppleSdmaChan rings[8] {};
    const uint32_t nRings = sdma_enumerate_apple_rings(rings, 8, "xlat-regs");
    if (nRings == 0) { HWLOG("xlat-regs: no Apple SDMA ring - REFUSING"); return 0; }

    for (uint32_t ri = 0; ri < nRings; ri++) {
        void *chan = rings[ri].chan;
        void *ring = rings[ri].ring;
        const uint32_t chanId = rings[ri].chanId;
        (void)chan;
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<volatile uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void *volatile *>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("xlat-regs: chan %u ring empty or unmapped - skipping", chanId);
            continue;
        }
        ringsWalked++;
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        bool ringShort = false;   // 0.0.217: logged by the helper; renderxlat refuses on the same condition
        const uint32_t n = apple_ring_scan_len(r, wptr, "xlat-regs", chanId, ringShort);

        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 4) continue;                    // INDIRECT
            const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t szDw = d[i + 3];
            if (ib == 0 || szDw == 0) continue;
            ibsSeen++;
            if (szDw > kSdmaIbMaxDwords) {
                ibsOverCap++;
                HWLOG("xlat-regs: chan %u IB %#llx is %u dwords, over the %u-dword IB cap - SKIPPED, NOT translated",
                      chanId, (unsigned long long)ib, szDw, kSdmaIbMaxDwords);
                continue;
            }
            if (xlat_seen(ib)) { ibsSkipped++; continue; }       // idempotency

            uint32_t *buf = sdma_ib_scratch(kIbSlotXlat);
            if (!buf) { HWLOG("xlat-regs: IOMalloc of the %u-dword IB buffer failed - REFUSING", kSdmaIbMaxDwords); return 0; }
            const uint32_t bytes = szDw * 4u;
            if (!navi48_gart_read_range(ib, buf, bytes)) {
                ibsUnreadable++;
                HWLOG("xlat-regs: cannot read IB %#llx (%u dw) - SKIPPING",
                      (unsigned long long)ib, szDw);
                continue;
            }

            uint32_t hits = 0;
            bool bad = false;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) {
                    // 0.0.196: refuse THIS IB, not the whole run. Nothing has
                    // been written back yet (buf is ours), and abandoning every
                    // other ring because one IB carries an opcode the WRITER's
                    // table does not know would be a worse trade. `ringib`
                    // decodes such a buffer read-only.
                    HWLOG("xlat-regs: chan %u IB %#llx dw %u unknown op %#x (%s) - "
                          "REFUSING THIS IB (nothing written to it)",
                          chanId, (unsigned long long)ib, k, op, sdma_opname(op));
                    bad = true; break;
                }
                if (k + st->dwords > szDw) {
                    HWLOG("xlat-regs: chan %u IB %#llx dw %u runs past the end - "
                          "REFUSING THIS IB", chanId, (unsigned long long)ib, k);
                    bad = true; break;
                }
                if (op == 14) {                       // REG_WRITE: [1] is a DWORD INDEX (Apple form)
                    // 0.0.192: SDMA 7 silently ignores Apple's SRBM_WRITE form
                    // (header 0xf000000e + dword index). The form the engine honours is
                    // Linux's v7 register write: header 0x0000000e + BYTE offset. Convert
                    // exactly the packets whose register we translate; every other
                    // Apple-form write stays the harmless no-op it is today. A header of
                    // 0x0000000e means already converted (idempotent).
                    if (buf[k] != 0x0000000eu) {
                        const uint32_t abs = buf[k + 1];
                        if (abs > gcBase) {
                            const uint32_t ip = abs - gcBase;
                            if (gcvm_translatable(ip)) {
                                buf[k]     = 0x0000000eu;
                                buf[k + 1] = (abs + kGcvmShift) << 2;
                                // 0.0.193: bit 0 of GCVM_CONTEXT*_PAGE_TABLE_BASE_-
                                // ADDR_LO32 is the context's VALID bit — upstream
                                // amdgpu_gmc_pd_addr ORs AMDGPU_PTE_VALID into the
                                // PD base, and our own CONTEXT0 carries it
                                // (0x00f80001,). Apple writes the bare base
                                // (0xd6c00000, r21), which is a page-directory
                                // pointer the walker is told is not there.
                                if (ip + kGcvmShift >= kGcvmCtxPtBaseLo0 && ip + kGcvmShift < kGcvmCtxPtBaseLo0 + 32u)
                                    gXlatRegsPtBaseWrites++;   // M4-WS-VMID-VALID: a base writer outside the drain's race record
                                if (ip + kGcvmShift == kGcvmCtx2PtBaseLo &&
                                    (buf[k + 2] & 1u) == 0) {
                                    buf[k + 2] |= 1u;
                                    basesValidated++;
                                }
                                hits++;
                            }
                            else if (ip >= kGcmcXLo && ip <= kGcmcXHi) excluded++;
                        }
                    }
                } else if (op == 12) {
                    // 0.0.193: Apple's page-table ENTRIES, gfx10 -> gfx12.
                    if (ptepde_to_gfx12(&buf[k], arenaBot, arenaTop, pst, &pteBit58)) hits++;
                } else if (op == 8 && !sdma_poll_is_memory(buf[k])) {
                    const uint32_t abs = buf[k + 1] >> 2;         // POLL_REGMEM: [1] is reg<<2
                    if (abs > gcBase) {
                        const uint32_t ip = abs - gcBase;
                        if (gcvm_translatable(ip)) {
                            buf[k + 1] = (abs + kGcvmShift) << 2; hits++;
                        } else if (ip >= kGcmcXLo && ip <= kGcmcXHi) excluded++;
                    }
                }
                k += st->dwords;
            }

            if (bad) { ibsRefused++; continue; }
            if (hits == 0) { ibsSkipped++; continue; }

            if (!navi48_gart_write_range(ib, buf, bytes)) {
                HWLOG("xlat-regs: write-back to IB %#llx FAILED - it may now be PARTIALLY "
                      "modified; do NOT enable the queue", (unsigned long long)ib);
                return 0;
            }
            uint32_t *back = sdma_ib_scratch(kIbSlotXlatBack);
            if (!back) { HWLOG("xlat-regs: IOMalloc of the read-back buffer failed - do NOT enable the queue"); return 0; }
            if (!navi48_gart_read_range(ib, back, bytes)) {
                HWLOG("xlat-regs: read-back of %#llx FAILED - do NOT enable the queue",
                      (unsigned long long)ib);
                return 0;
            }
            uint32_t good = 0;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = back[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) break;
                uint32_t abs = 0; bool have = false;
                if (op == 14)                                   { abs = (back[k] == 0x0000000eu) ? (back[k + 1] >> 2) : back[k + 1]; have = true; }
                else if (op == 8 && !sdma_poll_is_memory(back[k])) { abs = back[k+1] >> 2; have = true; }
                else if (op == 12) {
                    // A PTEPDE is verified by re-reading the flags the engine
                    // will actually consume: a converted entry is either a leaf
                    // with P set, the gfx12 root PDE, or a bare-VALID pointer.
                    const uint64_t pdst = ((uint64_t)back[k + 2] << 32) | back[k + 1];
                    const uint32_t flo = back[k + 3], fhi = back[k + 4];
                    if (pdst >= arenaBot && pdst < arenaTop &&
                        ((fhi & kPteHiIsPte) || fhi == kPteHiRootG12 ||
                         (flo == 1 && fhi == 0) || (flo == 0 && fhi == 0)))
                        good++;
                }
                if (have && abs > gcBase) {
                    const uint32_t t = abs - gcBase;
                    if ((t >= kGcvmT0Lo && t <= kGcvmT0Hi) || (t >= kGcvmT1Lo && t <= kGcvmT1Hi)) good++;
                }
                k += st->dwords;
            }
            if (gXlatCount < kXlatMax) gXlatDone[gXlatCount++] = { ib, true };
            HWLOG("xlat-regs: chan %u IB %#llx (%u dw): %u operand(s) translated, %u "
                  "now land in the gfx12 GCVM cluster or read back as gfx12 "
                  "page-table entries", chanId, (unsigned long long)ib, szDw, hits, good);
            total += hits; ibsDone++;
        }
    }

    HWLOG("xlat-regs: %u Apple SDMA ring(s) walked — %u IB(s) translated, %u skipped "
          "(already done or nothing to do), %u refused (unknown opcode), "
          "%u operand(s) moved, %u MC-aperture source(s) deliberately left alone, "
          "%u CONTEXT2 page-table base(s) given the VALID bit",
          ringsWalked, ibsDone, ibsSkipped, ibsRefused, total, excluded, basesValidated);
    HWLOG("xlat-regs: IB count check (0.0.212): %u INDIRECT(s) seen = %u translated + %u skipped + %u refused + "
          "%u unreadable + %u over the %u-dword cap -> %s", ibsSeen, ibsDone, ibsSkipped, ibsRefused, ibsUnreadable,
          ibsOverCap, kSdmaIbMaxDwords,
          (ibsDone + ibsSkipped + ibsRefused + ibsUnreadable + ibsOverCap == ibsSeen) ? "adds up" : "DOES NOT ADD UP");
    HWLOG("xlat-regs: PTEPDE entries re-encoded — %u root PDE(s), %u sub-table "
          "pointer(s), %u leaf/leaves, bit58 %u (D3: gfx12 PTE DCC, report only); "
          "left alone: %u already gfx12, %u unmap(s), "
          "%u outside the arena, %u unclassified. Apple MTYPE histogram "
          "NC=%u/1=%u/2=%u/UC=%u (gfx10 UC 3 -> gfx12 MTYPE 2, this driver's "
          "proven MTYPE_GFX12_UC)",
          pst.roots, pst.l1ptrs, pst.leaves, pteBit58, pst.already, pst.unmaps,
          pst.foreign, pst.unknown,
          pst.mtype[0], pst.mtype[1], pst.mtype[2], pst.mtype[3]);
    return total;
}

uint32_t hw_hook_rebase_ib_fills() {
    if (!gHardware) { HWLOG("ib-rebase: no Hardware pointer"); return 0; }

    uint64_t fbStart = 0, vramSize = 0;
    if (!navi48_vram_aperture(fbStart, vramSize)) {
        HWLOG("ib-rebase: VRAM aperture unknown - REFUSING");
        return 0;
    }
    const uint64_t arenaTop = vramSize - amdgpu::kVramHiTailReserve;
    const uint64_t arenaBot = arenaTop - kAppleArenaSize;
    HWLOG("ib-rebase: fb_start %#llx; Apple arena [%#llx..%#llx)",
          (unsigned long long)fbStart,
          (unsigned long long)arenaBot, (unsigned long long)arenaTop);

    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t totalRebased = 0, ibsDone = 0, ibsSkipped = 0, ibsUnreadable = 0;

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("ib-rebase: chan id 14 has no ring - REFUSING"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("ib-rebase: ring empty or unmapped - REFUSING"); return 0;
        }
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        // EVERY INDIRECT, not just the first.
        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 4) continue;                    // INDIRECT
            const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t szDw = d[i + 3];
            if (ib == 0 || szDw == 0) continue;
            if (szDw > kSdmaIbMaxDwords) {
                HWLOG("ib-rebase: IB %#llx is %u dwords, over the %u-dword IB cap - counted UNREADABLE",
                      (unsigned long long)ib, szDw, kSdmaIbMaxDwords);
                ibsUnreadable++;
                continue;
            }

            uint32_t *buf = sdma_ib_scratch(kIbSlotRebase);
            if (!buf) { HWLOG("ib-rebase: IOMalloc of the IB buffer failed - REFUSING"); return 0; }
            const uint32_t bytes = szDw * 4u;
            if (!navi48_gart_read_range(ib, buf, bytes)) {
                HWLOG("ib-rebase: cannot read IB %#llx (%u dw) - SKIPPING this IB "
                      "(the others are still processed)",
                      (unsigned long long)ib, szDw);
                ibsUnreadable++;
                continue;
            }

            // ---- pass 1: walk by stride, classify, verify ----
            uint32_t candidates = 0, already = 0, pkts = 0;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) {
                    HWLOG("ib-rebase: IB %#llx packet at dw %u has unknown op %#x "
                          "- REFUSING (nothing written)",
                          (unsigned long long)ib, k, op);
                    return 0;
                }
                if (k + st->dwords > szDw) {
                    HWLOG("ib-rebase: IB %#llx packet at dw %u (op %#x, %u dw) runs "
                          "past the end - REFUSING (nothing written)",
                          (unsigned long long)ib, k, op, st->dwords);
                    return 0;
                }
                const bool addrHere = st->hasAddr &&
                                      (op != 8 || sdma_poll_is_memory(buf[k]));
                if (addrHere) {
                    const uint64_t a = ((uint64_t)buf[k + 2] << 32) | buf[k + 1];
                    if (a >= arenaBot && a < arenaTop)      candidates++;
                    else if (a >= fbStart + arenaBot && a < fbStart + arenaTop) already++;
                }
                pkts++;
                k += st->dwords;
            }

            if (candidates == 0) {
                HWLOG("ib-rebase: IB %#llx (%u dw, %u packet(s)): nothing to rebase "
                      "(%u already rebased) - skipping",
                      (unsigned long long)ib, szDw, pkts, already);
                ibsSkipped++;
                continue;                                  // defect 1: skip, do not refuse
            }

            HWLOG("ib-rebase: IB %#llx (%u dw, %u packet(s)) verified: %u "
                  "destination(s) inside Apple's arena, %u already rebased",
                  (unsigned long long)ib, szDw, pkts, candidates, already);

            // ---- pass 2: rebase destinations only ----
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (st->hasAddr && (op != 8 || sdma_poll_is_memory(buf[k]))) {
                    const uint64_t a = ((uint64_t)buf[k + 2] << 32) | buf[k + 1];
                    if (a >= arenaBot && a < arenaTop)
                        buf[k + 2] = (uint32_t)((a + fbStart) >> 32);
                }
                k += st->dwords;
            }

            if (!navi48_gart_write_range(ib, buf, bytes)) {
                HWLOG("ib-rebase: write-back to IB %#llx FAILED - it may now be "
                      "PARTIALLY modified; do NOT enable the queue",
                      (unsigned long long)ib);
                return 0;
            }

            // ---- pass 3: read back and confirm ----
            uint32_t *back = sdma_ib_scratch(kIbSlotRebaseBack);
            if (!back) { HWLOG("ib-rebase: IOMalloc of the read-back buffer failed - do NOT enable the queue"); return 0; }
            if (!navi48_gart_read_range(ib, back, bytes)) {
                HWLOG("ib-rebase: read-back of %#llx failed - do NOT enable the queue",
                      (unsigned long long)ib);
                return 0;
            }
            uint32_t good = 0;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = back[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) break;
                if (st->hasAddr && (op != 8 || sdma_poll_is_memory(back[k]))) {
                    const uint64_t a = ((uint64_t)back[k + 2] << 32) | back[k + 1];
                    if (a >= fbStart && a < fbStart + vramSize) good++;
                }
                k += st->dwords;
            }
            HWLOG("ib-rebase: IB %#llx now has %u address(es) in the FB aperture "
                  "(first dst %#llx)", (unsigned long long)ib, good,
                  (unsigned long long)(((uint64_t)back[2] << 32) | back[1]));
            totalRebased += candidates;
            ibsDone++;
        }

        HWLOG("ib-rebase: %u IB(s) rebased, %u skipped, %u unreadable, %u "
              "destination(s) moved into the FB aperture",
              ibsDone, ibsSkipped, ibsUnreadable, totalRebased);
        if (ibsUnreadable) {
            HWLOG("ib-rebase: %u IB(s) COULD NOT BE READ — do NOT kick; an IB with "
                  "un-rebased destinations will fault", ibsUnreadable);
            return 0;
        }
        return (ibsDone || ibsSkipped) ? (totalRebased ? totalRebased : 1u) : 0u;
    }
    HWLOG("ib-rebase: no chan id 14 found");
    return 0;
}

// final step: ring the QUEUE1 doorbell with Apple's own wptr.
//
// `enablequeue` arms the engine but leaves WPTR=0, so the ring reads empty and
// nothing is fetched. This hands the engine the wptr Apple already wrote into
// ring+0x58, which is what makes it walk the ring: COND_EXE, then INDIRECT into
// the IB (17 rebased CONST_FILLs), then FENCE.
//
// Run `accel rebaseib` FIRST. Without it the fills still carry no MC prefix and
// the engine faults on every one of them.
// Read the dwords Apple's ring GATES ON and WRITES TO. Read-only.
//
// After the first successful kick RPTR advanced 0 -> 0x200, i.e. the
// engine consumed all 128 dwords — but nothing else moved: no new interrupts,
// Commands Completed still 0, ext_wb_rptr still 0. "Consumed" and "executed" are
// different claims, and the ring itself explains why they can differ:
//
//   [0x00] COND_EXE  addr=0x840000019c ref=1 exec_count=0x7b (123 dwords)
//   [0x0a] INDIRECT  ib=0x8400800000 size=0x55
//   [0x2b] FENCE     addr=0x8400000180 data=1
//   [0x2f] TRAP
//
// The COND_EXE packet is 5 dwords and gates the NEXT 123 — dwords 5..127, which
// covers the INDIRECT, the FENCE and the TRAP. So it gates everything. If the
// dword at 0x840000019c is not 1, the engine skips all of it and STILL advances
// RPTR to WPTR, producing exactly the signature observed.
//
// Layouts are the reference's own, not inferred (ref/linux-amdgpu/sdma_v7_0.c):
//   COND_EXE (sdma_v7_0_ring_init_cond_exec): op, addr_lo, addr_hi, 1, exec_count
//   FENCE    (sdma_v7_0_ring_emit_fence):     op|MTYPE(3), addr_lo, addr_hi, seq
//
// Both witnesses live in GART page 0x8400000000, already proven resident, so one
// pass answers both: is the gate open, and did the fence fire?
// Open the COND_EXE gate ourselves, then the ring can actually execute.
//
// measured the gate at 0x840000019c as 0 against a reference of 1, so the
// engine skips all 123 gated dwords — the INDIRECT, the FENCE and the TRAP — and
// still advances RPTR to WPTR. Everything mechanical works; Apple simply never
// commits the submission (plausibly theb AMDSWScheduler deadlock: nothing
// completes, so nothing is ever marked ready).
//
// This writes the reference value into the gate so the next kick executes the
// stream. It is deliberately forging a word Apple left clear, and that is only
// defensible because the packets behind the gate have all been decoded and
// range-checked already: 17 CONST_FILLs into VRAM proven clear of the
// PSP TMR, the IP discovery table and our own allocator, a FENCE to a resident
// GART page, and a TRAP. Nothing behind this gate can reach anything unverified.
//
// Read-modify-verify: refuses if the gate is unreadable, reports and does nothing
// if it is already open, and reads back to confirm the write landed.
// — neuter the ONE register poll that can never satisfy.
//
// Apple's submission 5 is a VM flush: nine REG_WRITEs, then
//     POLL_REGMEM  REG=0x2897  ref=0x4  mask=0x4  retry=0xfff
// It waits for bit 2 of that register. Measured directly, `reg[0x2897] = 0` and
// stays 0, because hook_setVMRegisters returns success WITHOUT writing
// so Apple's VM engine was never programmed and can never acknowledge. The engine
// waits, RPTR parks 16 dwords into submission 5, Apple asks for
// reset-hardware-and-replay (SpecialAMDKey 0x17), we decline, and Apple stops
// accepting submissions.
//
// Every OTHER poll Apple emits is ref=0, mask=0 -- (x & 0) == 0, always true
//. This rewrites the outlier into that same always-true form.
//
// WHY THIS IS BOUNDED: the nine REG_WRITEs have already executed by the time the
// poll runs, so the flush has been issued; we only decline to WAIT for an ack that
// provably cannot arrive. The poll is the last meaningful packet in its IB
// (everything after dword 0x27 is zero), and established there is no COPY
// packet anywhere, so no further Apple work is queued behind it. The ring drains.
//
// Only register-mode polls with a non-zero mask are touched. Memory-mode polls
// (0x80.. header) are left alone entirely.
// — dump what Apple's scheduler actually POLLS for completion.
//
// AMDHWChannel::timestampUpdated -> AMDSWScheduler::timestampUpdated does
// `movl (%rax),%edx`: it polls a MEMORY DWORD at channel+0xc0, the per-channel
// writeback frame, set in AMDHWChannel::init from
// getChannelWriteBackFrameGPUAddr = (*(Hardware+0x518))[0x128]() + idx*0x40.
// Completion is polled memory, NOT an interrupt.
//
// The suspicion this exists to test: our ring's FENCE writes 0x8400000180, and
// 0x180 / 0x40 = 6 -- channel index SIX's slot. If Apple polls chan 14's slot
// instead, it is watching a dword the executed FENCE never touched, which would
// explain a fully drained ring that Apple never notices.
//
// chan+0xc0 is printed both ways because the evidence is ambiguous: the setter is
// named ...GPUAddr, but `movl (%rax)` dereferences directly, which implies a CPU
// pointer. Read-only either way.
// — write the completion value Apple is waiting for, and learn two things.
//
// left one question: the GPU wrote 5 to the FENCE target (read via GART) while
// Apple's polled dword at chan+0xc0 reads 0. Coherency is ruled out -- every
// channel's tailWb lives at its completion slot +0x10 and reads correct live values
// through that same CPU mapping. So either the two are one frame and something else
// is wrong, or they are two different buffers sharing the offset 0x180.
//
// Rather than resolve VA->PA, answer it directly: write through the CPU pointer and
// read back through GART.
//     appears via GART  -> one frame
//     does not appear   -> two distinct buffers, and the FENCE writes somewhere
//                          Apple never polls
//
// The value written is the one the ring's own FENCE carries, derived by walking the
// ring -- not hardcoded, because these addresses shift every boot. So if they ARE
// separate buffers, this hands Apple exactly the completion it never received, and
// whether AMDSWScheduler then proceeds says whether is only this missing write.
//
// Safe to attempt: Apple is already wedged ("further submissions will not be
// accepted") by the time this is useful, and nothing here persists across a reboot.
uint32_t hw_hook_poke_completion() {
    if (!gHardware) { HWLOG("poke-completion: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;

        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("poke-completion: chan id 14 has no ring - REFUSING"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!wptr || !cpu) { HWLOG("poke-completion: ring empty - REFUSING"); return 0; }
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        // Walk for the LAST FENCE: its target is the completion address and its
        // data is the value the scheduler expects.
        uint64_t fenceAddr = 0; uint32_t fenceVal = 0;
        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 5) continue;
            const uint64_t a = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            if (a < 0x8400000000ULL || a >= 0x8410000000ULL) continue;
            fenceAddr = a; fenceVal = d[i + 3];
        }
        if (!fenceAddr) {
            HWLOG("poke-completion: no FENCE found in the ring - REFUSING"); return 0;
        }

        uint32_t viaGart = 0;
        const bool gartOk = navi48_gart_read_page(fenceAddr, &viaGart, sizeof(viaGart));

        const uint64_t wb = *reinterpret_cast<uint64_t *>(c + 0xc0);
        if (wb < kKernelHalfBase) {
            HWLOG("poke-completion: chan+0xc0 = %#llx is not a kernel pointer - REFUSING",
                  (unsigned long long)wb);
            return 0;
        }
        volatile uint32_t *slot = reinterpret_cast<volatile uint32_t *>(wb);
        const uint32_t before = *slot;

        HWLOG("poke-completion: FENCE @%#llx expects %#x; via GART reads %s%#010x%s; "
              "chan+0xc0 = %#llx reads %#010x",
              (unsigned long long)fenceAddr, fenceVal,
              gartOk ? "" : "<unreadable ", gartOk ? viaGart : 0u, gartOk ? "" : ">",
              (unsigned long long)wb, before);

        // THE TEST: write a probe value through the CPU pointer, read back via GART.
        const uint32_t probe = 0xC0FFEE00u | (fenceVal & 0xFF);
        *slot = probe;
        __asm__ __volatile__("mfence" ::: "memory");

        uint32_t gartAfter = 0;
        const bool ok2 = navi48_gart_read_page(fenceAddr, &gartAfter, sizeof(gartAfter));
        const uint32_t cpuAfter = *slot;

        HWLOG("poke-completion: wrote %#010x via CPU ptr -> CPU reads %#010x, "
              "GART reads %s%#010x%s => %s",
              probe, cpuAfter, ok2 ? "" : "<unreadable ", ok2 ? gartAfter : 0u,
              ok2 ? "" : ">",
              (ok2 && gartAfter == probe) ? "SAME MEMORY (one frame)"
                                          : "DIFFERENT BUFFERS (FENCE writes where Apple never polls)");

        // Now hand Apple the completion it never saw, and let the scheduler run.
        *slot = fenceVal;
        __asm__ __volatile__("mfence" ::: "memory");
        HWLOG("poke-completion: completion dword set to %#x — if AMDSWScheduler was "
              "only waiting on this, it should now advance", fenceVal);
        return 1;
    }
    HWLOG("poke-completion: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_dump_channel_completion() {
    if (!gHardware) { HWLOG("chan-state: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t shown = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring) continue;

        const uint64_t wb = *reinterpret_cast<uint64_t *>(c + 0xc0);
        if (wb == 0) {
            HWLOG("chan-state: chan id %u (slot %u): completion word at chan+0xc0 is 0",
                  chanId, id);
            shown++;
            continue;
        }

        if (wb >= kKernelHalfBase) {
            // CPU pointer into the writeback frame.
            const uint32_t v = *reinterpret_cast<volatile uint32_t *>(wb);
            HWLOG("chan-state: chan id %u (slot %u): chan+0xc0 = %#llx (CPU ptr) -> "
                  "completion dword = %#010x", chanId, id,
                  (unsigned long long)wb, v);
        } else {
            // Looks like a GPU/GART address.
            uint32_t v = 0;
            const bool ok = navi48_gart_read_page(wb, &v, sizeof(v));
            HWLOG("chan-state: chan id %u (slot %u): chan+0xc0 = %#llx (GPU addr) -> "
                  "completion dword = %s%#010x%s  [idx*0x40 would put slot %llu here]",
                  chanId, id, (unsigned long long)wb,
                  ok ? "" : "<unreadable ", ok ? v : 0u, ok ? "" : ">",
                  (unsigned long long)((wb & 0xFFFF) / 0x40));
        }
        shown++;
    }
    HWLOG("chan-state: %u channel(s) reported (read-only)", shown);
    return shown;
}

uint32_t hw_hook_neuter_register_polls() {
    if (!gHardware) { HWLOG("poll-neuter: no Hardware pointer"); return 0; }

    uint32_t totalNeutered = 0, ibsTouched = 0, ibsRefused = 0, ringsWalked = 0;
    uint32_t ibsSeen = 0, ibsOverCap = 0, ibsUnreadable = 0, ibsNoPoll = 0;

    // 0.0.196: EVERY Apple SDMA ring. Idempotent by construction — a candidate
    // needs mask != 0, and a neutered poll has mask 0, so a second pass finds
    // nothing to do and writes nothing.
    AppleSdmaChan rings[8] {};
    const uint32_t nRings = sdma_enumerate_apple_rings(rings, 8, "poll-neuter");
    if (nRings == 0) { HWLOG("poll-neuter: no Apple SDMA ring - REFUSING"); return 0; }

    for (uint32_t ri = 0; ri < nRings; ri++) {
        void *ring = rings[ri].ring;
        const uint32_t chanId = rings[ri].chanId;
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<volatile uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void *volatile *>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("poll-neuter: chan %u ring empty or unmapped - skipping", chanId);
            continue;
        }
        ringsWalked++;
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        bool ringShort = false;   // 0.0.217: logged by the helper
        const uint32_t n = apple_ring_scan_len(r, wptr, "poll-neuter", chanId, ringShort);

        for (uint32_t i = 0; i + 3 < n; i++) {
            if ((d[i] & 0xFF) != 4) continue;                   // INDIRECT
            const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t szDw = d[i + 3];
            if (ib == 0 || szDw == 0) continue;
            ibsSeen++;
            if (szDw > kSdmaIbMaxDwords) {
                ibsOverCap++;
                HWLOG("poll-neuter: chan %u IB %#llx is %u dwords, over the %u-dword IB cap - SKIPPED, polls NOT neutered",
                      chanId, (unsigned long long)ib, szDw, kSdmaIbMaxDwords);
                continue;
            }

            uint32_t *buf = sdma_ib_scratch(kIbSlotNeuter);
            if (!buf) { HWLOG("poll-neuter: IOMalloc of the IB buffer failed - REFUSING"); return 0; }
            const uint32_t bytes = szDw * 4u;
            if (!navi48_gart_read_range(ib, buf, bytes)) {
                ibsUnreadable++;
                HWLOG("poll-neuter: cannot read IB %#llx - skipping",
                      (unsigned long long)ib);
                continue;
            }

            // ---- pass 1: verify the whole IB parses, count candidates ----
            uint32_t candidates = 0;
            bool bad = false;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) {
                    HWLOG("poll-neuter: chan %u IB %#llx dw %u unknown op %#x (%s) - "
                          "REFUSING THIS IB (nothing written to it)", chanId,
                          (unsigned long long)ib, k, op, sdma_opname(op));
                    bad = true; break;
                }
                if (k + st->dwords > szDw) {
                    HWLOG("poll-neuter: chan %u IB %#llx dw %u runs past the end - "
                          "REFUSING THIS IB", chanId, (unsigned long long)ib, k);
                    bad = true; break;
                }
                if (op == 8 && !sdma_poll_is_memory(buf[k]) && buf[k + 4] != 0)
                    candidates++;
                k += st->dwords;
            }
            if (bad) { ibsRefused++; continue; }
            if (candidates == 0) { ibsNoPoll++; continue; }

            // ---- pass 2: ref=0, mask=0 on those polls only ----
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = buf[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (op == 8 && !sdma_poll_is_memory(buf[k]) && buf[k + 4] != 0) {
                    HWLOG("poll-neuter: IB %#llx dw %u: REG=%#x ref %#x->0 mask %#x->0",
                          (unsigned long long)ib, k, buf[k + 1] >> 2,
                          buf[k + 3], buf[k + 4]);
                    buf[k + 3] = 0;      // ref
                    buf[k + 4] = 0;      // mask
                }
                k += st->dwords;
            }

            if (!navi48_gart_write_range(ib, buf, bytes)) {
                HWLOG("poll-neuter: write-back to %#llx FAILED - do NOT kick",
                      (unsigned long long)ib);
                return 0;
            }

            // ---- pass 3: read back and confirm ----
            uint32_t *back = sdma_ib_scratch(kIbSlotNeuterBack);
            if (!back) { HWLOG("poll-neuter: IOMalloc of the read-back buffer failed - do NOT kick"); return 0; }
            if (!navi48_gart_read_range(ib, back, bytes)) {
                HWLOG("poll-neuter: read-back of %#llx failed - do NOT kick",
                      (unsigned long long)ib);
                return 0;
            }
            uint32_t stillArmed = 0;
            for (uint32_t k = 0; k < szDw; ) {
                const uint32_t op = back[k] & 0xFF;
                const SdmaStride *st = sdma_stride_for(op);
                if (!st) break;
                if (op == 8 && !sdma_poll_is_memory(back[k]) && back[k + 4] != 0)
                    stillArmed++;
                k += st->dwords;
            }
            HWLOG("poll-neuter: chan %u IB %#llx - %u poll(s) neutered, %u still armed",
                  chanId, (unsigned long long)ib, candidates, stillArmed);
            if (stillArmed) return 0;
            totalNeutered += candidates;
            ibsTouched++;
        }
    }

    HWLOG("poll-neuter: %u Apple SDMA ring(s) walked — %u IB(s) touched, %u refused "
          "(unknown opcode), %u register poll(s) made always-true",
          ringsWalked, ibsTouched, ibsRefused, totalNeutered);
    HWLOG("poll-neuter: IB count check (0.0.212): %u INDIRECT(s) seen = %u touched + %u with no armed poll + %u refused + "
          "%u unreadable + %u over the %u-dword cap -> %s", ibsSeen, ibsTouched, ibsNoPoll, ibsRefused, ibsUnreadable,
          ibsOverCap, kSdmaIbMaxDwords,
          (ibsTouched + ibsNoPoll + ibsRefused + ibsUnreadable + ibsOverCap == ibsSeen) ? "adds up" : "DOES NOT ADD UP");
    return totalNeutered;
}

uint32_t hw_hook_open_cond_exec_gate() {
    if (!gHardware) { HWLOG("open-gate: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("open-gate: chan id 14 has no ring - REFUSING"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("open-gate: ring empty or unmapped - REFUSING"); return 0;
        }
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        for (uint32_t i = 0; i + 4 < n; i++) {
            if ((d[i] & 0xFF) != 9) continue;                 // COND_EXE
            const uint64_t a2  = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            const uint32_t ref = d[i + 3];
            const uint32_t cnt = d[i + 4];
            if (a2 == 0) continue;

            uint32_t cur = 0;
            if (!navi48_gart_read_page(a2, &cur, sizeof(cur))) {
                HWLOG("open-gate: gate @%#llx unreadable - REFUSING",
                      (unsigned long long)a2);
                return 0;
            }
            if (cur == ref) {
                HWLOG("open-gate: gate @%#llx already reads %#010x (== ref) — "
                      "nothing to do", (unsigned long long)a2, cur);
                return 1;
            }
            HWLOG("open-gate: gate @%#llx = %#010x, ref = %#010x, gates %u dwords "
                  "— writing ref so the next kick EXECUTES",
                  (unsigned long long)a2, cur, ref, cnt);

            if (!navi48_gart_write_page(a2, &ref, sizeof(ref))) {
                HWLOG("open-gate: write to %#llx FAILED",
                      (unsigned long long)a2);
                return 0;
            }
            uint32_t back = 0;
            if (!navi48_gart_read_page(a2, &back, sizeof(back)) || back != ref) {
                HWLOG("open-gate: read-back %#010x != ref %#010x — do NOT kick",
                      back, ref);
                return 0;
            }
            HWLOG("open-gate: gate @%#llx now reads %#010x — OPEN",
                  (unsigned long long)a2, back);
            return 1;
        }
        HWLOG("open-gate: chan id 14 has no COND_EXE packet - REFUSING");
        return 0;
    }
    HWLOG("open-gate: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_dump_ring_refs() {
    if (!gHardware) { HWLOG("ring-refs: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    uint32_t found = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("ring-refs: chan id 14 has no ring"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
        if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
            HWLOG("ring-refs: ring empty or unmapped"); return 0;
        }
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        const uint32_t n = (wptr > kRingScanDwords) ? kRingScanDwords : (uint32_t)wptr;

        for (uint32_t i = 0; i + 4 < n; i++) {
            const uint32_t op = d[i] & 0xFF;
            if (op != 9 && op != 5) continue;
            const uint64_t a = ((uint64_t)d[i + 2] << 32) | d[i + 1];
            if (a == 0) continue;
            uint32_t val = 0;
            const bool ok = navi48_gart_read_page(a, &val, sizeof(val));
            if (op == 9) {
                const uint32_t ref = d[i + 3], cnt = d[i + 4];
                HWLOG("ring-refs: [%04x] COND_EXE gate @%#llx = %s%#010x%s "
                      "(ref=%#x, gates %u dwords) -> %s", i,
                      (unsigned long long)a, ok ? "" : "<unreadable ",
                      ok ? val : 0u, ok ? "" : ">", ref, cnt,
                      !ok ? "UNKNOWN" : (val == ref ? "GATE OPEN - the IB runs"
                                                    : "GATE CLOSED - everything skipped"));
            } else {
                HWLOG("ring-refs: [%04x] FENCE target @%#llx = %s%#010x%s "
                      "(expects %#x) -> %s", i,
                      (unsigned long long)a, ok ? "" : "<unreadable ",
                      ok ? val : 0u, ok ? "" : ">", d[i + 3],
                      !ok ? "UNKNOWN" : (val == d[i + 3] ? "FENCE FIRED - stream reached the end"
                                                         : "not fired"));
            }
            found++;
        }
        HWLOG("ring-refs: %u reference(s) read (read-only; nothing written)", found);
        return found;
    }
    HWLOG("ring-refs: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_kick_apple_queue() {
    if (!gHardware) { HWLOG("ext-kick: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("ext-kick: chan id 14 has no ring - REFUSING"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t wptr   = *reinterpret_cast<uint64_t *>(r + 0x58);
        const uint32_t dwords = *reinterpret_cast<uint32_t *>(r + kRingSizeOff);

        if (wptr == 0) {
            HWLOG("ext-kick: chan id 14 wptr is 0 — Apple has written nothing "
                  "- REFUSING"); return 0;
        }
        if (dwords == 0 || wptr > dwords) {
            HWLOG("ext-kick: wptr %#llx is outside the ring (%u dwords) "
                  "- REFUSING", (unsigned long long)wptr, dwords);
            return 0;
        }

        HWLOG("ext-kick: chan id 14 wptr %#llx dwords (byte %#llx) — ringing "
              "doorbell %#x. THE ENGINE WILL NOW FETCH AND EXECUTE.",
              (unsigned long long)wptr, (unsigned long long)(wptr << 2),
              0x10B << 1);

        const bool ok = navi48_sdma_kick_external_doorbell((uint32_t)wptr,
                                                           0x10B << 1);
        HWLOG("ext-kick: %s", ok ? "doorbell rung" : "FAILED");
        return ok ? 1u : 0u;
    }
    HWLOG("ext-kick: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_program_apple_queue(bool enableRing) {
    if (!gHardware) { HWLOG("ext-queue: no Hardware pointer"); return 0; }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);

    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        if (chanId != 14) continue;                 // Apple's "14 (SDMA1.1)"
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("ext-queue: chan id 14 has no ring"); return 0;
        }
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t ringVa = *reinterpret_cast<uint64_t *>(r + kRingGpuVaOff);
        const uint32_t dwords = *reinterpret_cast<uint32_t *>(r + kRingSizeOff);
        const uint64_t wptr   = *reinterpret_cast<uint64_t *>(r + 0x58);

        HWLOG("ext-queue: chan id 14 ring %p gpuVa %#llx size %u dwords wptr %#llx",
              ring, (unsigned long long)ringVa, dwords, (unsigned long long)wptr);

        if (ringVa == 0 || (ringVa & 0xFF) != 0) {
            HWLOG("ext-queue: ring gpuVa %#llx is 0 or not 256-byte aligned "
                  "(RB_BASE is gpuVa>>8) - REFUSING", (unsigned long long)ringVa);
            return 0;
        }
        if (dwords == 0 || (dwords & (dwords - 1))) {
            HWLOG("ext-queue: ring size %u dwords is 0 or not a power of two "
                  "(RB_SIZE is log2) - REFUSING", dwords);
            return 0;
        }

        // Re-verify residency NOW.: the ring page was NOT mapped before the
        // GART sync ran, and an unmapped ring is exactly what must never be
        // handed to an engine.
        uint64_t pte = 0;
        if (!navi48_gart_read_pte(ringVa & ~0xFFFULL, pte)) {
            HWLOG("ext-queue: cannot read the PTE for ring page %#llx - REFUSING",
                  (unsigned long long)(ringVa & ~0xFFFULL));
            return 0;
        }
        if (!(pte & 1ULL) || !(pte & (1ULL << 63))) {
            HWLOG("ext-queue: ring page %#llx PTE %#llx is NOT RESIDENT "
                  "(needs VALID|IS_PTE) - run `accel synctables` first - REFUSING",
                  (unsigned long long)(ringVa & ~0xFFFULL), (unsigned long long)pte);
            return 0;
        }
        HWLOG("ext-queue: ring page %#llx PTE %#llx phys %#llx RESIDENT",
              (unsigned long long)(ringVa & ~0xFFFULL), (unsigned long long)pte,
              (unsigned long long)(pte & 0xFFFFFFF000ULL));

        // 0x10B is free per; << 1 because doorbell_index is in qword units.
        const uint32_t doorbell = 0x10B << 1;   // 0x216
        const bool ok = navi48_sdma_program_external_queue(ringVa, dwords,
                                                           doorbell, enableRing);
        if (enableRing) {
            HWLOG("ext-queue: program %s — RB_ENABLE=1. The engine WILL fetch from "
                  "this ring. No doorbell is rung here; the engine picks up the "
                  "wptr Apple already wrote.", ok ? "OK" : "FAILED");
        } else {
            HWLOG("ext-queue: program %s — RB_ENABLE=0, no doorbell rung. The engine "
                  "fetches NOTHING until that is deliberately changed.",
                  ok ? "OK" : "FAILED");
        }
        return ok ? 1u : 0u;
    }
    HWLOG("ext-queue: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_start_hw_engines() {
    if (!gHardware) { HWLOG("start-engines: no Hardware pointer"); return 0; }
    void **vt = *reinterpret_cast<void ***>(gHardware);
    if (!vt || reinterpret_cast<uintptr_t>(vt) < kKernelHalfBase) {
        HWLOG("start-engines: bad vtable %p - REFUSING", vt); return 0;
    }
    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[kStartHwEnginesSlot]);
    const uintptr_t b = reinterpret_cast<uintptr_t>(vt[kStopHwEnginesSlot]);
    if (a < kKernelHalfBase || b < kKernelHalfBase ||
        (long)(b - a) != kStartEnginesDelta || (a & 0xFFF) != kStartEnginesPageOff) {
        HWLOG("start-engines: geometry mismatch (delta %#lx expected %#lx, page %#lx "
              "expected %#lx) - REFUSING", (long)(b - a), kStartEnginesDelta,
              (unsigned long)(a & 0xFFF), (unsigned long)kStartEnginesPageOff);
        return 0;
    }

    char *hw = reinterpret_cast<char *>(gHardware);

    // PRE-ARM the register shadow for every SDMA ring before Apple starts them.
    //
    // Apple's SDMAEngine::start() calls ring enable() DIRECTLY, not through our
    // enable_one_ring, so nothing else arms the shadow -- and without it
    // programReadAndWritePointers writes the ring pointer registers (our hook
    // blocks them) and reads them straight back from real hardware, so the
    // readback cannot match and enable() returns false at its second gate.
    // Measured on 0.0.93: startHWEngines succeeded and handed out 9 doorbells,
    // but only 4 rings reached 0xa8=1 for exactly this reason. The 4 that worked
    // are the ones whose registers happened to read back the zeros Apple had just
    // written -- luck, not correctness, the same trap called out.
    //
    // Only rings passing the AMDGFX10SDMARing geometry check are armed, so PM4
    // and every other ring class is left completely alone.
    {
        void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
        uint32_t armed = 0;
        for (unsigned id = 0; id < kMaxChannels; id++) {
            void *chan = channels[id];
            if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
            void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(chan) + kChannelRingOff);
            if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) continue;
            void **rvt = *reinterpret_cast<void ***>(ring);
            if (reinterpret_cast<uintptr_t>(rvt) < kKernelHalfBase) continue;
            const uintptr_t en   = reinterpret_cast<uintptr_t>(rvt[kRingEnableSlot]);
            const uintptr_t gate = reinterpret_cast<uintptr_t>(rvt[kRingGateSlot]);
            if (en < kKernelHalfBase || gate < kKernelHalfBase) continue;
            if ((long)(gate - en) != kRingGateMinusEnable || (en & 0xFFF) != kRingEnablePageOff)
                continue;                                  // not an SDMA ring
            char *r = reinterpret_cast<char *>(ring);
            if (!ensure_regs_hooked(*reinterpret_cast<void **>(r + kRingRegsOff),
                                    "from ring->0x68 (pre-start)"))
                continue;
            shadow_arm(*reinterpret_cast<uint32_t *>(r + kRingRptrLoOff), "rptr lo");
            shadow_arm(*reinterpret_cast<uint32_t *>(r + kRingRptrHiOff), "rptr hi");
            shadow_arm(*reinterpret_cast<uint32_t *>(r + kRingWptrLoOff), "wptr lo");
            shadow_arm(*reinterpret_cast<uint32_t *>(r + kRingWptrHiOff), "wptr hi");
            armed++;
        }
        HWLOG("start-engines: pre-armed the register shadow for %u SDMA ring(s) "
              "(%u register(s) total) so Apple's own enable() can pass its readback",
              armed, gShadowArmed);
    }

    HWLOG("start-engines: calling AMDHardware::startHWEngines (slot %u) on %p; "
          "0x30c=%u 0x30f=%u before", kStartHwEnginesSlot, gHardware,
          *reinterpret_cast<uint8_t *>(hw + kHardwarePowered30cOff),
          *reinterpret_cast<uint8_t *>(hw + kHardwarePowered30fOff));

    typedef uint64_t (*Fn)(void *);
    const uint64_t rv = reinterpret_cast<Fn>(vt[kStartHwEnginesSlot])(gHardware);
    HWLOG("start-engines: startHWEngines returned %llu", (unsigned long long)rv);

    // Report what it actually changed: print the values, judge afterwards.
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
    uint32_t withDoorbell = 0, enabled = 0;
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(chan) + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) continue;
        char *r = reinterpret_cast<char *>(ring);
        void *db = *reinterpret_cast<void **>(r + kRingDoorbellOff);
        const uint8_t on = *reinterpret_cast<uint8_t *>(r + kRingEnabledOff);
        if (db) withDoorbell++;
        if (on & 1) enabled++;
        HWLOG("start-engines: chan id %u ring %p doorbell 0xc0=%p enabled 0xa8=%u",
              *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(chan) + kChannelIdOff),
              ring, db, on);
    }
    HWLOG("start-engines: %u ring(s) now have a doorbell, %u enabled", withDoorbell, enabled);
    return withDoorbell;
}

// AMDHardware::registerChannel(IAMDHWChannel*) — where the enable finally lands
// early enough to matter.
//
// measured the window: all 25 channels register at 9661 ms and the one and
// only submitCommandBuffer arrives at 9694 ms. Enabling on demand at ~43 s is
// ~33 s too late, so the submit has always already bailed on ring->0xa8 == 0.
//
// The original runs FIRST, so the channel is in Hardware->0x408[] before we walk.
// We then re-walk every channel rather than only this one: enable() is idempotent
// and the walk is 32 pointer reads, and it does not depend on the ring already
// being attached at registration time -- which is not verified and not worth
// betting on.
static void   **gRingVt          { nullptr };
static void    *gOrigRingSubmit  { nullptr };
static void    *gOrigRingGetHead { nullptr };
static void    *gOrigRingWriteTail { nullptr };
static uint32_t gRingSubmits     { 0 };
static uint32_t gRingGetHeads    { 0 };
static uint32_t gRingWriteTails  { 0 };

// OBSERVATION ONLY. Each of these calls Apple's original and logs; none
// substitutes our QUEUE1 rptr and none rings a doorbell. That is deliberate:
// routing writeTail to a doorbell kick would leave us one RB_ENABLE=1 away from
// the GPU fetching, and both say install the hooks first and allow the
// kick afterwards, as a separate decision. This step changes Apple's behaviour
// not at all -- it only proves the hooks fire and shows what values it passes.
static uint32_t gRingGetHeadSubs { 0 };

// MILESTONE 3 step 3, Phase B: hook_ringWriteTail below notes every submission so
// the takeover can fire from the event it has always waited for. The definition
// lives at the end of this file with the rest of the boot chain, so it needs a
// forward declaration here.
static void boot_chain_note_submission();

// 0.0.269: THE DRAIN. Defined with the boot chain at the end of this file. When it is armed and
// `self` is one of the eight Apple SDMA rings it recorded, it translates the ring range Apple added since the last
// call, calls Apple's original writeTail (which rings the doorbell) under the same lock, stores the result in `rv`
// and returns true. Otherwise it returns false and writeTail behaves exactly as 0.0.268 did.
static bool drain_write_tail(void *self, uint64_t &rv);
// Apple's AMDGFX10SDMARing vtable pointer exactly as chan 14's ring held it before patch_one replaced it: the
// drain hooks the other seven rings only if they carry this SAME vtable (same class, same geometry patch_one checked).
static void **gAppleSdmaRingVt { nullptr };
// sdmamap's two drain-mode switches (set only by the drain's arm, under its lock): no re-ring of Apple's wptr
// (the drain kicks each ring with the wptr it has TRANSLATED), and no in-sdmamap root re-arm (a render-path step
// whose 1500 ms bounded poll must not run while Apple's submitters wait on the drain lock).
static bool gSdmaMapNoRering { false };
static bool gSdmaMapNoRearm  { false };

static uint64_t hook_ringSubmit(void *self) {
    gRingSubmits++;
    if (gRingSubmits <= 8)
        HWLOG("ring-hook: AMDRTRing::submit #%u (ring %p)", gRingSubmits, self);
    if (!gOrigRingSubmit) return 0;
    typedef uint64_t (*Fn)(void *);
    return reinterpret_cast<Fn>(gOrigRingSubmit)(self);
}

//. Apple asks this how far the GPU has consumed its ring, and our own
// register shadow answers 0 forever because it replays the value Apple WROTE. The
// engine has really reached QUEUE1's RB_RPTR, so return that instead.
//
// Domain, MEASURED not inferred: a one-shot sentinel of 0x400 in the shadow
// made Apple's own getHead return 0x100, so getHead shifts the register right by
// ring->0x9c. The value it wants back is therefore DWORDS, not bytes -- returning
// the raw byte value would claim the GPU ran four times past the end of the ring.
//
// This cannot over-report. RB_BASE of the queue we read is 0x84002200, i.e.
// Apple's own ring at 0x8400220000, so the pointer cannot exceed what the engine
// actually reached. If our kick lags Apple's wptr the value is merely conservative
// and Apple waits, which is the safe direction.
static uint64_t hook_ringGetHead(void *self) {
    typedef uint64_t (*Fn)(void *);
    const uint64_t r = gOrigRingGetHead
                     ? reinterpret_cast<Fn>(gOrigRingGetHead)(self) : 0;
    gRingGetHeads++;

    char *rg = reinterpret_cast<char *>(self);
    const uint32_t shift = *reinterpret_cast<uint32_t *>(rg + kRingRptrShiftOff);
    const uint32_t size  = *reinterpret_cast<uint32_t *>(rg + kRingSizeOff);

    uint32_t liveReg = 0, liveWb = 0;
    uint64_t sub = r;
    bool substituted = false;
    if (navi48_sdma_read_external_rptr(&liveReg, &liveWb) && shift < 32 && size) {
        sub         = (uint64_t)((liveReg >> shift) % size);
        substituted = true;
        gRingGetHeadSubs++;
    }

    if (gRingGetHeads <= 8) {
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(rg + 0x58);
        HWLOG("ring-hook: AMDRTRing::getHead #%u: Apple said %llu, we return %llu%s "
              "(ring %p caller %p) | shift=%u size=%u dw wptr=%#llx | "
              "QUEUE1 RPTR=%#x wb=%#x",
              gRingGetHeads, (unsigned long long)r, (unsigned long long)sub,
              substituted ? "" : " [NOT substituted - bridge unavailable]",
              self, __builtin_return_address(0), shift, size,
              (unsigned long long)wptr, liveReg, liveWb);
    }
    return sub;
}

// MILESTONE 3 (0.0.241) — the Phase B TRIGGER CURVE. Logging only.
//
// notes/M3-PHASEB-AND-PAIRING.md recommends against Phase B as built, partly on
// the ground that at the first writeTail after the chain completes the ring
// holds ~256 dwords where the working takeover walks 3072. Both halves of that
// rest on a log that stops at EIGHT writeTail lines, so the curve past #8 has
// never been seen. This raises the cap and prints, per call, the two numbers a
// content predicate would actually be built from: the ring wptr, and how many
// INDIRECT packets in the ring point at an IB that xlatregs has NOT translated.
//
// It changes NO behaviour. Phase B remains gated on boot-chain bit 1 exactly as
// before; boot_chain_note_submission() below is called identically.
//
// It never DEREFERENCES an IB address. A torn read across a 4-dword INDIRECT
// packet while Apple appends yields a bogus address, and the hazard the review
// names is writing through such an address — so this compares against
// gXlatDone and stops there. The scan is capped so a 64 Ki-dword ring can never
// turn one submission into an unbounded walk on Apple's own thread.
static constexpr uint32_t kWriteTailLogCap  = 64;
static constexpr uint32_t kWriteTailScanCap = 16384;   // dwords

static void ring_count_untranslated(char *r, uint64_t wptr, uint32_t &ibs,
                                    uint32_t &untranslated, bool &shortScan) {
    ibs = 0; untranslated = 0; shortScan = false;
    void *cpu = *reinterpret_cast<void *volatile *>(r + kRingCpuBufOff);
    if (!wptr || !cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) return;
    const uint32_t size = *reinterpret_cast<const uint32_t *>(r + kRingSizeOff);
    uint64_t n = wptr;
    if (size && n > size) n = size;
    if (n > kWriteTailScanCap) { n = kWriteTailScanCap; shortScan = true; }
    const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
    const uint32_t lim = (uint32_t)n;
    for (uint32_t i = 0; i + 3 < lim; i++) {
        if ((d[i] & 0xFF) != 4) continue;                       // INDIRECT
        const uint64_t ib = ((uint64_t)d[i + 2] << 32) | d[i + 1];
        if (ib == 0 || d[i + 3] == 0) continue;
        ibs++;
        if (!xlat_seen(ib)) untranslated++;
    }
}

static uint64_t hook_ringWriteTail(void *self) {
    gRingWriteTails++;
    // build 0.0.527 (SKIP82.md item 4, the unknown-write rule): an Apple SDMA ring submission (every ring drain_write_tail
    // takes routes here) writes destinations switch 82 does not enumerate: every entry. BEFORE Apple's original rings the doorbell.
    if (gN48Sk82Live) navi48_sk82_ev(N48_SK82_EV_SDMA, 0u, 0u);
    if (gN48D84Live) navi48_d84_unknown();   // build 0.0.529 fix pass MF-1/S3: an Apple SDMA submission (ON: every key; SHADOW: counted)
    {
        uint64_t drv = 0;
        if (drain_write_tail(self, drv)) return drv;   // 0.0.269: translated, then Apple's original rang
    }
    if (gRingWriteTails <= kWriteTailLogCap) {
        char *r = reinterpret_cast<char *>(self);
        const uint64_t wptr = *reinterpret_cast<uint64_t *>(r + 0x58);
        uint32_t ibs = 0, untx = 0;
        bool shortScan = false;
        ring_count_untranslated(r, wptr, ibs, untx, shortScan);
        HWLOG("ring-hook: AMDRTRing::writeTail #%u wptr 0x58=0x%llx (%llu dw) 0x54=0x%x "
              "| INDIRECT %u seen, %u NOT yet translated%s "
              "(ring %p) [no doorbell kick — observation only]",
              gRingWriteTails, (unsigned long long)wptr, (unsigned long long)wptr,
              *reinterpret_cast<uint32_t *>(r + 0x54), ibs, untx,
              shortScan ? " [SHORT scan - entries beyond the cap NOT seen]" : "", self);
    }
    // MILESTONE 3 step 3, Phase B (0.0.237): a submission is the event the
    // takeover has always waited for — the scripted sequence runs it ~3 s after
    // the client's `committed` precisely because the frames it rewrites do not
    // exist until then (rule 19, rule 62). This only notes the event and latches;
    // the work happens on its own thread so Apple's submitting thread is never
    // held while we walk its rings. Inert unless boot-chain bit 1 is set AND
    // Phase A has completed.
    boot_chain_note_submission();
    if (!gOrigRingWriteTail) return 0;
    typedef uint64_t (*Fn)(void *);
    return reinterpret_cast<Fn>(gOrigRingWriteTail)(self);
}

// Install the three ring hooks on Apple's chan id 14 ring. Inert by design.
// — invoke the reader Apple never invokes.
//
// got the GPU's FENCE to write the completion dword at chan+0xc0, and
// showed that is INERT: AMDSWScheduler::timestampUpdated does `movl (%rax),%edx`
// through a pointer it is handed, so a correct value sits unread until someone
// calls it. Our kext owns the interrupt controller, so the five TRAPs land on our
// IH and `timeStampInterruptCallback` never runs.
//
// AMDRadeonX6000_AMDHWChannel::timestampUpdated @0xbe08502 is that invoker. Its
// signature is confirmed by two independent sources: the disassembly reads only
// %rdi, and the symbol's mangled suffix is `Ev` = (void). It reads chan+0xc0
// itself and tail-calls the scheduler, so one call with the channel is the whole
// bridge -- no argument has to be synthesised.
//
// The address is derived from a slide taken off a pointer we already captured
// (AMDRTRing::getHead, static VA known), and BOTH ends are geometry-checked the
// way patch_one checks a vtable before trusting it: the slide source must carry
// getHead's page offset, the slide must be page-aligned, and the computed target
// must carry timestampUpdated's page offset. Any mismatch refuses rather than
// calling into an unverified kernel address.
static constexpr uintptr_t kVaRingGetHead      = 0x0be1bc5cULL;
static constexpr uintptr_t kVaChanTimestampUpd = 0x0be08502ULL;

// — register chan 14 with the scheduler so timestampUpdated takes PATH A.
//
// measured the bridge firing path B: chan+0xe0 is -1, so the channel caches the
// completion stamp at 0x84 and tail-calls vtbl[0x230] instead of reaching
// AMDSWScheduler::timestampUpdated and its retire loop.
//
// AMDHWChannel::init sets 0xe0 only after a successful registration:
//     sched = chan->0x20->vtbl[0x3b0]()
//     if (AMDSWScheduler::addHWChannel(sched, chan, chan->0x0c)) chan->0xe0 = id;
// Three predicates gate it in init and at least one was false for chan 14.
//
// Replaying it post-hoc is safe because addHWChannel guards itself: NULL channel,
// id >= 32, and slot-already-occupied each return 0 having written nothing. We only
// write chan+0xe0 when it returns success, exactly as init does. Setting 0xe0
// WITHOUT the registration would be the dangerous move -- the retire loop stores
// through pointers taken from a slot that was never initialised.
static constexpr uintptr_t kVaAddHWChannel  = 0x0be171d6ULL;
static constexpr unsigned  kIfaceSchedSlot  = 944 / 8;    // vtbl[0x3b0]
static constexpr uintptr_t kChanIfaceOff    = 0x20;
static constexpr uintptr_t kChanQueueIdxOff = 0xe0;

// — read the scheduler's HW-channel slot instead of theorising about it.
//
// checkTimestamps() walks sched+0x58 and, per slot: if produced != completed it
// calls the channel's timestampUpdated to retire; if they are EQUAL it marks the
// slot ready at +0x71. advance() then calls advance(HwChannelCtx&) for the ready
// slots, which submits and raises produced. The cycle is self-priming, so the
// question is which of those numbers is not what the cycle expects.
//
// The slot is located with Apple's own accessor rather than our arithmetic:
//     AMDSWScheduler::getTimestampStat(unsigned long id) const  @0xbe1878a
//         cmpq $31,%rsi ; ja -> 0            bounds-checked
//         sched+0x58 + id*152 + 0x88         the returned pointer
//         slot+0x08 (channel) NULL -> returns NULL
// so a NULL return is itself the answer to "is chan 14 registered at all?".
// Read-only: this calls one const accessor and dereferences nothing it did not
// hand back.
static constexpr uintptr_t kVaGetTimestampStat = 0x0be1878aULL;
static constexpr uintptr_t kSlotStatOff        = 0x88;

// — dump the stamp array the Metal client actually waits on.
//
// decoded AMDAccelEventMachine::waitForStamp: it resolves against
// accel+0x1f30 + index*64, returns at once when the current value already meets the
// target, and bounds the index against accel+0x1e78. measured the scheduler
// completing (produced == completed == 5 on BOTH tables) while blit2 stayed
// Scheduled, so this array is the next thing that either moves or does not.
//
// Apple instantiates a per-ASIC SUBCLASS of AMDGraphicsAccelerator, so an exact
// class-name match finds nothing -- metaCast is required (the same lesson
// Navi48AccelPeer records at its own lookup). Read-only throughout.
static constexpr uintptr_t kAccelStampArrayOff = 0x1f30;   // 7984
static constexpr uintptr_t kAccelStampBoundOff = 0x1e78;   // 7800
static constexpr uintptr_t kStampStride        = 64;       // getStampOffset: idx << 6

// — write the stamp the Metal client is actually waiting on.
//
// measured every stamp at accel+0x1f30 reading ZERO through a kick that fired
// its FENCE, while the scheduler beneath completed fully. found why:
// AMDHWHandler::signalChannelStamp is the sole writer, it lives at AMDHWHandler
// vtable slot 0x230, and AMDHWChannel::timestampUpdated reaches it ONLY on path B
// (chan+0xe0 == -1). This machine has chan+0xe0 == 14, so it takes path A, which
// retires the scheduler and never writes a stamp.
//
// Rather than flip chan+0xe0 -- which indexes the scheduler table whose slot the
// retire loop stores through -- call the writer directly with the object path
// B would have used: chan+0x38, chan+0x0c as the index, and the completion dword at
// chan+0xc0 as the value.
//
// The hypothesis that chan+0x38 is an AMDHWHandler is NOT established statically:
// AMDHardware vtbl[0x2c8] resolves to an unexported local. So this verifies it at
// RUNTIME by vtable identity against __ZTV27AMDRadeonX6000_AMDHWHandler and refuses
// on mismatch -- a wrong guess then costs a log line, not a panic.
static constexpr uintptr_t kVaHWHandlerVtable = 0x0bf2c698ULL;  // __ZTV27..AMDHWHandler
static constexpr uintptr_t kHandlerStampSlot  = 0x230 / 8;      // signalChannelStamp
static constexpr uintptr_t kChanHandlerOff    = 0x38;

uint32_t hw_hook_signal_stamp() {
    if (!gHardware)        { HWLOG("signal-stamp: no Hardware pointer"); return 0; }
    if (!gOrigRingGetHead) { HWLOG("signal-stamp: ring hooks not installed - no slide"); return 0; }
    const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
    if ((gh & 0xFFFULL) != (kVaRingGetHead & 0xFFFULL)) {
        HWLOG("signal-stamp: slide source page offset wrong - REFUSING"); return 0;
    }
    const uintptr_t slide = gh - kVaRingGetHead;
    if (slide & 0xFFFULL) { HWLOG("signal-stamp: slide not page aligned - REFUSING"); return 0; }

    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        if (chanId != 14) continue;

        void *obj = *reinterpret_cast<void **>(c + kChanHandlerOff);
        if (!obj || reinterpret_cast<uintptr_t>(obj) < kKernelHalfBase) {
            HWLOG("signal-stamp: chan+0x38 is not a kernel pointer (%p) - REFUSING", obj);
            return 0;
        }
        void **objVt = *reinterpret_cast<void ***>(obj);
        // An object's vtable pointer points at the __ZTV symbol PLUS the two header
        // words, which is why the expected value carries +16.
        const uintptr_t expect = kVaHWHandlerVtable + slide + 16;
        HWLOG("signal-stamp: chan 14 chan+0x38=%p vtable=%p expected AMDHWHandler=%p "
              "(slide %#llx)", obj, objVt, (void *)expect, (unsigned long long)slide);
        if (reinterpret_cast<uintptr_t>(objVt) != expect) {
            HWLOG("signal-stamp: chan+0x38 is NOT an AMDHWHandler - the "
                  "hypothesis is WRONG. Nothing called, nothing written.");
            return 0;
        }

        const uint64_t wbPtr = *reinterpret_cast<uint64_t *>(c + 0xc0);
        if (wbPtr < kKernelHalfBase) {
            HWLOG("signal-stamp: chan+0xc0 unusable - REFUSING"); return 0;
        }
        const uint32_t value = *reinterpret_cast<volatile uint32_t *>(wbPtr);
        void *fn = objVt[kHandlerStampSlot];
        if (!fn || reinterpret_cast<uintptr_t>(fn) < kKernelHalfBase) {
            HWLOG("signal-stamp: vtable slot 0x230 is not a kernel address - REFUSING");
            return 0;
        }
        HWLOG("signal-stamp: calling signalChannelStamp(%p, id=%u, value=%u) at %p",
              obj, chanId, value, fn);
        typedef void (*StampFn)(void *, int, unsigned int);
        reinterpret_cast<StampFn>(fn)(obj, (int)chanId, value);
        HWLOG("signal-stamp: RETURNED - run `accel stampstate` to see if the array moved");
        return 1;
    }
    HWLOG("signal-stamp: no chan id 14 found");
    return 0;
}

uint32_t hw_hook_stamp_state() {
    IOService *accel = nullptr;
    if (IORegistryIterator *ri = IORegistryIterator::iterateOver(
            gIOServicePlane, kIORegistryIterateRecursively)) {
        while (IORegistryEntry *e = ri->getNextObject()) {
            if (e->metaCast("AMDRadeonX6000_AMDGraphicsAccelerator")) {
                accel = OSDynamicCast(IOService, e);
                if (accel) break;
            }
        }
        ri->release();
    }
    if (!accel) { HWLOG("stamp-state: no AMDGraphicsAccelerator subclass found"); return 0; }

    char *a = reinterpret_cast<char *>(accel);
    const uint32_t bound = *reinterpret_cast<uint32_t *>(a + kAccelStampBoundOff);
    char *arr = *reinterpret_cast<char **>(a + kAccelStampArrayOff);
    HWLOG("stamp-state: accel=%p class=%s  stampArray(+0x1f30)=%p bound(+0x1e78)=%u",
          accel, accel->getMetaClass()->getClassName(), arr, bound);
    if (!arr || reinterpret_cast<uintptr_t>(arr) < kKernelHalfBase) {
        HWLOG("stamp-state: stamp array is not a kernel pointer - REFUSING to read");
        return 0;
    }
    if (bound == 0 || bound > 256) {
        HWLOG("stamp-state: implausible bound %u - REFUSING", bound);
        return 0;
    }
    uint32_t shown = 0;
    for (uint32_t i = 0; i < bound && shown < 24; i++) {
        const uint32_t v = *reinterpret_cast<volatile uint32_t *>(arr + (uint64_t)i * kStampStride);
        if (v == 0) continue;                       // never used
        HWLOG("stamp-state: stamp[%2u] @ +%#06llx = %u", i,
              (unsigned long long)((uint64_t)i * kStampStride), v);
        shown++;
    }
    if (!shown) HWLOG("stamp-state: every stamp in 0..%u reads ZERO - nothing has "
                      "advanced this array", bound - 1);
    return 1;
}

//: measure the gap between Apple's stamp TARGET and the HARDWARE stamp.
// Strictly read-only. Geometry:
//   accel + 0x1a78 + idx*8 -> AMDAccelChannel
//   chan  + 0x20           -> the stamp index      chan + 0x1b0 -> &stampArray[idx]
//   chan  + 0x18 -> +0x380 -> the event machine
//   em    + idx*24 + 0xfc  -> TARGET   +0xf8 cached HW   +0x104 submitted
//   em    + 0x20/0x28/0x30 -> base / pointer array / count
// — invoke AMDSWScheduler::checkTimestamps() once.
// measured that this function has seven callers and every one is a WAIT path;
// blit2's AMDUserQueue::waitForCompletion is not among them. So with the completion
// dword written and chan+0x84 still 0, the retire pass simply never runs. This calls
// Apple's own retire entry point - it fabricates nothing.
// — invoke AMDSWScheduler::advance() once: Apple's own retry entry point,
// exactly what AMDSWScheduler::timerCallback tail-calls. It walks slots
// 0..maxId and services every slot whose ready byte is set. measured SWQ 26
// blocked on a dependency that is now MET with its cursor never advanced, and
// advance()'s dependency bail sets that context's ready byte - so if the retry
// simply never runs, this releases it. Fabricates nothing.
// — un-pause the SW scheduler by calling Apple's own resume().
//
// One blit pauses the scheduler permanently: eventTimeout -> resetHardwareAndReplay
// -> pause() at +0x7f (sched+0x70 = 1), then resetHardware() FAILS and sets its own
// give-up latch (hw+0x205e4, measured 0 -> 0x4000 across a single blit,), and
// the failure exit at 0xbdc89c6 returns before EITHER resume() call site (+0x19b and
// +0x28d,). Nothing in Apple's code ever clears the flag again.
//
// While it is set, advance() clears each ready byte and immediately restores it,
// dispatching nothing (measured: SWQ 26's cursor stayed at 0 with its
// dependency MET). So this is the one lever between a fully satisfied accounting
// layer and a Metal client that never wakes.
//
// Apple's resume() is called, NOT a byte poke. measured its store as
// `mov byte [rbx+0x70], 0`, but the function is 60 bytes -- whatever else it does is
// exactly what a poke would omit.
//
// Deliberately does NOT call advance() afterwards: keeping the two separate means a
// failure localises to one of them. The flag is printed before and after so a no-op
// is visible rather than inferred.
uint32_t hw_hook_resume_scheduler() {
    if (!gHardware)        { HWLOG("resume: no Hardware pointer"); return 0; }
    if (!gOrigRingGetHead) { HWLOG("resume: ring hooks not installed - no slide"); return 0; }
    const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
    if ((gh & 0xFFFULL) != (kVaRingGetHead & 0xFFFULL)) {
        HWLOG("resume: slide source page offset wrong - REFUSING"); return 0;
    }
    const uintptr_t slide = gh - kVaRingGetHead;
    if (slide & 0xFFFULL) { HWLOG("resume: slide not page aligned - REFUSING"); return 0; }

    static constexpr uintptr_t kVaResume = 0x0be184aaULL;   // AMDSWScheduler::resume()
    const uintptr_t fn = kVaResume + slide;
    if (fn < kKernelHalfBase || (fn & 0xFFFULL) != (kVaResume & 0xFFFULL)) {
        HWLOG("resume: computed resume() %p fails geometry - REFUSING", (void *)fn); return 0;
    }

    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        if (*reinterpret_cast<uint32_t *>(c + kChannelIdOff) != 14) continue;

        void *iface = *reinterpret_cast<void **>(c + kChanIfaceOff);
        if (!iface || reinterpret_cast<uintptr_t>(iface) < kKernelHalfBase) {
            HWLOG("resume: iface not a kernel pointer - REFUSING"); return 0;
        }
        void **ivt = *reinterpret_cast<void ***>(iface);
        if (!ivt || reinterpret_cast<uintptr_t>(ivt) < kKernelHalfBase) {
            HWLOG("resume: iface has no vtable - REFUSING"); return 0;
        }
        typedef void *(*GetSchedFn)(void *);
        void *getSched = ivt[kIfaceSchedSlot];
        if (reinterpret_cast<uintptr_t>(getSched) < kKernelHalfBase) {
            HWLOG("resume: iface vtbl[0x3b0] not a kernel address - REFUSING"); return 0;
        }
        void *sched = reinterpret_cast<GetSchedFn>(getSched)(iface);
        if (!sched || reinterpret_cast<uintptr_t>(sched) < kKernelHalfBase) {
            HWLOG("resume: scheduler %p unusable - REFUSING", sched); return 0;
        }

        volatile uint8_t *flag = reinterpret_cast<volatile uint8_t *>(
            reinterpret_cast<char *>(sched) + 0x70);
        const uint8_t before = *flag;
        HWLOG("resume: sched=%p  sched+0x70 BEFORE = %u (%s); calling resume() at %p "
              "(slide %p)", sched, before,
              (before & 1) ? "PAUSED" : "already running", (void *)fn, (void *)slide);

        typedef void (*ResumeFn)(void *);
        reinterpret_cast<ResumeFn>(fn)(sched);

        const uint8_t after = *flag;
        HWLOG("resume: sched+0x70 AFTER = %u -> %s", after,
              (after & 1) ? "*** STILL PAUSED - resume() did not clear it ***"
                          : "RUNNING - the scheduler is un-paused");
        return (after & 1) ? 0u : 1u;
    }
    HWLOG("resume: no chan id 14 found");
    return 0;
}

// 283: the surgical fix for the 09:47 panic. established the chain:
// hw+0x20548 bit 6 is CLEAR -> powerUpHW bails -> AMDHardware::powerUp never runs
// -> powerUpHWEngines never walks 0x3b0[0..10] -> GFX10PM4Engine::powerUp never
// runs -> doStart never stores engine+0x340 -> verifyThreadsActive calls
// preempt(NULL) -> panic.
//
// Rather than force the gate (which would run powerUp's other six slots, and
// whose descendants dereference hw+0x20838 - NULL because OUR setVMRegisters
// no-op is its only writer; that is the real cause of the 0.0.74 CR2=0 panic),
// call the one thing that fills the field: GFX10PM4Engine::powerUp, which is a
// 14-byte thunk tail-calling vtbl[0x148] -> doStart(false).
//
// The guard is an EXACT address match: the slot must resolve to 0xbe24038 after
// removing the slide, so this can only ever land on that function.
//: initComputeMQD(4) fails its second gate because AMDHWMemory+0x98
// bit 0 is clear. The ONLY writer is setVirtualSpace(IOMemoryDescriptor*)
// @0xbe0ec26, which sets +0xa8 = md AND +0x98 = 1 TOGETHER - which is exactly why
// the bit must never be poked directly (mapOffset dereferences +0xa8).
//
// setVirtualSpace has no direct callers in ANY generation (X4000/X5000/X6000), so
// no shipping driver can show us the intended descriptor; we supply one and justify
// its shape from the consumer contract, with that contract VERIFIED, not assumed.
uint32_t hw_hook_set_virtual_space() {
    n48dcn::FmAdmission admission;
    if (!admission) return 0;
    if (!gHardware)        { HWLOG("setvspace: no Hardware pointer"); return 0; }
    if (!gOrigRingGetHead) { HWLOG("setvspace: ring hooks not installed - no slide"); return 0; }
    const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
    if ((gh & 0xFFFULL) != (kVaRingGetHead & 0xFFFULL)) {
        HWLOG("setvspace: slide source page offset wrong - REFUSING"); return 0;
    }
    const uintptr_t slide = gh - kVaRingGetHead;
    if (slide & 0xFFFULL) { HWLOG("setvspace: slide not page aligned - REFUSING"); return 0; }

    static constexpr uintptr_t kVaSetVirtualSpace   = 0x0be0ec26ULL;
    static constexpr unsigned  kSetVirtualSpaceSlot = 37;   // byte 0x128, measured

    char *hw   = reinterpret_cast<char *>(gHardware);
    void *mem  = *reinterpret_cast<void **>(hw + kHardwareMemMgrOff);
    if (!mem || reinterpret_cast<uintptr_t>(mem) < kKernelHalfBase) {
        HWLOG("setvspace: hw+0x370 is not a memory manager (%p) - REFUSING", mem); return 0;
    }
    void **mvt = *reinterpret_cast<void ***>(mem);
    if (!mvt || reinterpret_cast<uintptr_t>(mvt) < kKernelHalfBase) {
        HWLOG("setvspace: memory manager has no vtable - REFUSING"); return 0;
    }
    void *fn = mvt[kSetVirtualSpaceSlot];
    const uintptr_t st = reinterpret_cast<uintptr_t>(fn) - slide;
    if (st != kVaSetVirtualSpace) {
        HWLOG("setvspace: slot %u resolves to 0x%llx, not setVirtualSpace (0x%llx) - REFUSING",
              kSetVirtualSpaceSlot, (unsigned long long)st,
              (unsigned long long)kVaSetVirtualSpace);
        return 0;
    }

    volatile uint8_t *f98 = reinterpret_cast<volatile uint8_t *>(
        reinterpret_cast<char *>(mem) + 0x98);
    const uint8_t before98 = *f98;
    if (before98 & 1) {
        // An already published descriptor is just as unrevocable as a new one.
        navi48_note_external_vram_mapping();
        HWLOG("setvspace: mem+0x98 already set - nothing to do"); return 1;
    }

    uint64_t phys = 0, size = 0;
    if (!navi48_bar0_aperture(phys, size) || !phys || !size) {
        HWLOG("setvspace: BAR0 aperture unknown - REFUSING"); return 0;
    }
    IOMemoryDescriptor *md = IOMemoryDescriptor::withPhysicalAddress(
        (IOPhysicalAddress)phys, (IOByteCount)size, kIODirectionInOut);
    if (!md) {
        HWLOG("setvspace: withPhysicalAddress(%#llx, %#llx) failed",
              (unsigned long long)phys, (unsigned long long)size); return 0;
    }
    // Conservative even if the later contract check refuses: record before
    // Apple's memory manager can retain or map the entire writable BAR.
    navi48_note_external_vram_mapping();

    // POSITIVE CONTROL. mapOffset bounds offset+length against
    // descriptor->vtbl[0x1c8](). That looks like a length, but the SAME byte offset
    // is !vtbl[0x140]() on the channel classes, so verify it against a
    // value we already know before installing anything into Apple's manager.
    const IOByteCount realLen = md->getLength();
    void **dvt = *reinterpret_cast<void ***>(md);
    bool contractOk = false;
    if (dvt && reinterpret_cast<uintptr_t>(dvt) >= kKernelHalfBase) {
        void *lenFn = dvt[0x1c8 / 8];
        if (reinterpret_cast<uintptr_t>(lenFn) >= kKernelHalfBase) {
            typedef uint64_t (*LenFn)(void *);
            const uint64_t viaSlot = reinterpret_cast<LenFn>(lenFn)(md);
            contractOk = (viaSlot == (uint64_t)realLen);
            HWLOG("setvspace: contract check - getLength()=0x%llx vtbl[0x1c8]()=0x%llx -> %s",
                  (unsigned long long)realLen, (unsigned long long)viaSlot,
                  contractOk ? "MATCH - 0x1c8 IS the length accessor"
                             : "*** MISMATCH - 0x1c8 is NOT getLength - REFUSING ***");
        } else {
            HWLOG("setvspace: descriptor vtbl[0x1c8] not a kernel address - REFUSING");
        }
    }
    if (!contractOk) { md->release(); return 0; }

    HWLOG("setvspace: installing descriptor %p (phys %#llx, %llu MiB) through slot %u",
          md, (unsigned long long)phys, (unsigned long long)(size >> 20),
          kSetVirtualSpaceSlot);
    typedef void (*SetVSFn)(void *, void *);
    reinterpret_cast<SetVSFn>(fn)(mem, md);

    const uint8_t after98 = *f98;
    HWLOG("setvspace: mem+0x98 %u -> %u ; mem+0xa8 = 0x%llx ; mem+0xb0 = 0x%llx -> %s",
          before98, after98,
          (unsigned long long)*reinterpret_cast<volatile uint64_t *>(
              reinterpret_cast<char *>(mem) + 0xa8),
          (unsigned long long)*reinterpret_cast<volatile uint64_t *>(
              reinterpret_cast<char *>(mem) + 0xb0),
          (after98 & 1) ? "*** INSTALLED - gate 2 should now pass ***"
                        : "still clear - setVirtualSpace refused it");
    // Apple stores md at mem+0xa8 and never releases it (teardown releases only
    // +0xb0, the map). So we must NOT release it either: a deliberately retained
    // reference. An instrument, not a fix.
    return (after98 & 1) ? 1u : 0u;
}

//: enable the KIQ ring. MEASURED, not assumed:
//   live vtable 0xbf33348 = "vtable for AMDGFX10ComputeRing + 0x10" -> the KIQ ring
//   IS a GFX10ComputeRing (AMDCommandRing is a base further down, which is why
//   getRingBlock/commitBlock also work on it).
//   slot 0x130 = 0xbe1d120 = GFX10ComputeRing::enable()
//   slot 0x140 = mov al,[rdi+0xa8] ; and al,1 ; ret  -> the exact predicate
//                submitKIQFrame gates on ("KIQ ring is disabled",)
// enable() is 70 bytes, has no divq and no virtual calls, and dereferences ONLY
// +0xb0 (rptr wb) and +0xc8 (tail wb) - never +0xc0 - so's NULL-doorbell
// panic cannot fire inside it. But writeTail DOES dereference +0xc0 on the first
// submit, so refuse unless the doorbell is already set, which only a prior
// doStart/startKIQ provides.
// enable_one_ring is deliberately NOT reused: its class guard correctly rejects
// this ring as "not an AMDGFX10SDMARing", and calling slot 38 blind across class
// families is exactly what that guard exists to prevent.
uint32_t hw_hook_kiq_enable() {
    if (!gHardware)        { HWLOG("kiq-enable: no Hardware pointer"); return 0; }
    if (!gOrigRingGetHead) { HWLOG("kiq-enable: ring hooks not installed - no slide"); return 0; }
    const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
    if ((gh & 0xFFFULL) != (kVaRingGetHead & 0xFFFULL)) {
        HWLOG("kiq-enable: slide source page offset wrong - REFUSING"); return 0;
    }
    const uintptr_t slide = gh - kVaRingGetHead;
    if (slide & 0xFFFULL) { HWLOG("kiq-enable: slide not page aligned - REFUSING"); return 0; }

    static constexpr uintptr_t kVaComputeRingEnable = 0x0be1d120ULL;

    char  *hw   = reinterpret_cast<char *>(gHardware);
    void **engs = reinterpret_cast<void **>(hw + kHardwareEnginesOff);
    for (unsigned e = 0; e < kHardwareEngineSlots; e++) {
        void *eng = engs[e];
        if (!eng || reinterpret_cast<uintptr_t>(eng) < kKernelHalfBase) continue;
        char *pe = reinterpret_cast<char *>(eng);
        if (*reinterpret_cast<volatile uint32_t *>(pe + 0x348) != 5) continue;   // the PM4 engine

        void *kiq = *reinterpret_cast<void **>(pe + 0xe0);
        if (!kiq || reinterpret_cast<uintptr_t>(kiq) < kKernelHalfBase) {
            HWLOG("kiq-enable: engine+0xe0 is %p - REFUSING", kiq); return 0;
        }
        void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(kiq) + 0x30);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
            HWLOG("kiq-enable: KIQ chan+0x30 is %p - REFUSING", ring); return 0;
        }
        void **rvt = *reinterpret_cast<void ***>(ring);
        if (!rvt || reinterpret_cast<uintptr_t>(rvt) < kKernelHalfBase) {
            HWLOG("kiq-enable: KIQ ring has no vtable - REFUSING"); return 0;
        }
        void *fn = rvt[0x130 / 8];
        const uintptr_t st = reinterpret_cast<uintptr_t>(fn) - slide;
        if (st != kVaComputeRingEnable) {
            HWLOG("kiq-enable: slot 0x130 is 0x%llx, not GFX10ComputeRing::enable (0x%llx)"
                  " - REFUSING", (unsigned long long)st,
                  (unsigned long long)kVaComputeRingEnable);
            return 0;
        }

        char *r = reinterpret_cast<char *>(ring);
        void *rptrWb  = *reinterpret_cast<void **>(r + 0xb0);
        void *tailWb  = *reinterpret_cast<void **>(r + kRingTailWbOff);
        void *doorbell= *reinterpret_cast<void **>(r + kRingDoorbellOff);
        const uint8_t before = *reinterpret_cast<volatile uint8_t *>(r + kRingEnabledOff);
        HWLOG("kiq-enable: ring=%p enabled=%u rptrWb(0xb0)=%p tailWb(0xc8)=%p doorbell(0xc0)=%p",
              ring, before, rptrWb, tailWb, doorbell);
        if (before & 1) { HWLOG("kiq-enable: already enabled - nothing to do"); return 1; }
        if (!rptrWb || reinterpret_cast<uintptr_t>(rptrWb) < kKernelHalfBase) {
            HWLOG("kiq-enable: +0xb0 NULL; enable() writes through it - REFUSING"); return 0;
        }
        if (!tailWb || reinterpret_cast<uintptr_t>(tailWb) < kKernelHalfBase) {
            HWLOG("kiq-enable: +0xc8 NULL; enable() writes through it - REFUSING"); return 0;
        }
        if (!doorbell || reinterpret_cast<uintptr_t>(doorbell) < kKernelHalfBase) {
            HWLOG("kiq-enable: +0xc0 NULL; writeTail dereferences it on the first submit "
                  "( panicked exactly there) - REFUSING. Run pm4powerup first so "
                  "startKIQ stores a doorbell."); return 0;
        }

        typedef uint64_t (*EnableFn)(void *);
        const uint64_t rv = reinterpret_cast<EnableFn>(fn)(ring);
        const uint8_t after = *reinterpret_cast<volatile uint8_t *>(r + kRingEnabledOff);
        HWLOG("kiq-enable: enable() returned %llu ; ring->0xa8 %u -> %u -> %s",
              (unsigned long long)rv, before, after,
              (after & 1) ? "*** KIQ RING ENABLED - submitKIQFrame should stop refusing ***"
                          : "still disabled");
        return (after & 1) ? 1u : 0u;
    }
    HWLOG("kiq-enable: no PM4 engine (no slot with +0x348 == 5)");
    return 0;
}

#include "ahh_kiq_gfx_sdma_rings.inc"   // route 1 (KIQ stamp), gfxmap / gfxstate, sdmamap / sdmastate, ringib and the SDMA ring-side wrapper

#include "ahh_carve_fill.inc"   // the pre-arm carve fill (switch 23) and the GFX neuter helpers that follow it

#include "ahh_renderxlat.inc"   // renderxlat (action 48)

#include "ahh_perf540.inc"   // the perf540 instrument (switch 96) and its readout

#include "ahh_frame_gates.inc"   // heapgen, the live-age / LR107 / LI111 / AD112 gates and the stale-input gate (switch 103)

#include "ahh_census_lut.inc"   // the MIB-0 census, the identity LUT, the switch 79 probe and the R3 hazard-hit instrument

#include "ahh_armed_path.inc"   // gap 1 on the armed path, the immediate-action verbs and the arm3 ordering fix

#include "ahh_gfx_neuter.inc"   // hw_hook_gfx_neuter (action 62, the GFX neuter entry point) and the code after it
