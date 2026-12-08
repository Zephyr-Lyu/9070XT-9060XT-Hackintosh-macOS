//
//  n48accel_pure.h - the pure (no IOKit, no kernel) decisions of the Navi48Accel aux kext (route A, milestone #9). Compiled into the kext AND into
//  tests/host_test.cpp, which drives these very functions (with planted breaks: tests/plant.sh). Design: an internal design note.
//
//  THIN BY DESIGN (K3: every rebuild of this kext requires a security approval (Allow click) from the user): only the safety gates, the fixed class graph and the
//  fail-closed defaults live here. All values, stamp / task / config / factory decisions and logging live in the bring-up kext behind
//  Navi48MetalOps.h. What stays here and why: kill switch (must work with the bring-up kext absent or broken), the layout gate (it inspects THIS
//  binary's vtables), the event-machine init ORDER (a structural call sequence into the family), the class graph, and "no ops => refuse".
//
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "Navi48MetalOps.h"
#include "Navi48DisplayOps.h"   // aux 0.0.4 (M5): the framebuffer's snapshot / ops table (byte-identical copy of the bring-up kext's)

namespace n48accel {

// ---- kill switch (MUST-FIX 5) --------------------------------------------------------------------------------------------------------------
// boot-arg navi48-aux=0 disables EVERYTHING this kext does. Absent or any other value: enabled. Every probe/start/factory begins with this test
// (the N48_AUX_ENTER guard in Navi48Accel.cpp, pinned by tests/host_test.cpp's source scan: it must be the first statement of each entry point).
inline bool aux_enabled(bool argPresent, uint32_t argValue) { return !(argPresent && argValue == 0u); }
// 0.0.14 / 0.0.15: the accelerator's link under the GPU's IOPCIDevice (DaVinci Resolve's GPU detection). boot-arg navi48-pcilink:
//   absent or >= 2 -> 2: linked AND the IOPCIDevice made the FIRST parent (the nub second): what Resolve's matching needs (0.0.15 default)
//   1              -> 1: linked as the second parent only (the 0.0.14 behaviour)
//   0              -> 0: no link at all (0.0.13)
inline unsigned pcilink_mode(bool argPresent, uint32_t argValue) { return !argPresent ? 2u : argValue == 0u ? 0u : argValue == 1u ? 1u : 2u; }

// ---- the ops table -----------------------------------------------------------------------------------------------------------------------
enum OpsVerdict : uint32_t { kOpsOk = 0, kOpsNull = 1, kOpsMagic = 2, kOpsAbi = 3, kOpsSize = 4, kOpsMissing = 5 };
// Required hooks of ABI 1 present? Optional ones are never checked here. An ABI-1 table stays valid after ABI 2 (it means "display off", see disp_enabled).
inline OpsVerdict ops_check(const N48MetalOps *o, uint32_t mySize = N48_METAL_OPS_MIN) {
    if (!o) return kOpsNull;
    if (o->magic != N48_METAL_OPS_MAGIC) return kOpsMagic;
    if (o->abi < N48_METAL_ABI_MIN) return kOpsAbi;             // append-only table: ABI 1 (0.0.612) and every newer abi are accepted (unknown members ignored)
    if (o->size < mySize) return kOpsSize;
    if (!o->device_open || !o->device_close || !o->populate_config || !o->stamp_memory || !o->stamp_va || !o->task_window) return kOpsMissing;
    return kOpsOk;
}
// populateAccelConfig fail-closed default. Without a good hook result the aux kext does NOT blank the name (a NULL name is dereferenced by
// IOAccelDevice2::get_name, and the family's validateConfigStructure is never called in start): it leaves the config as the family defaults (non-zero IOSurface
// limits) with its own static non-NULL name, tears the device down (stamp VA and ctx cleared) so the event machine init fails and the family's start aborts.
inline bool config_keep(bool opsOk, int rc) { return opsOk && rc == 0; }
// A hook is usable only when its capability bit is set (and the table is big enough to contain it: ops_check guarantees size >= N48_METAL_OPS_MIN).
inline bool cap_has(const N48MetalOps *o, uint64_t bit) { return o && (o->caps & bit) != 0u; }
// Optional factories: only with a good ops table AND the bit set by the bring-up kext.
inline bool factory_allowed(bool opsOk, uint32_t mask, uint32_t bit) { return opsOk && (mask & bit) != 0u; }
// mm_hook fail-closed default: absent hook or non-zero result => the memory map operation returns false.
inline bool mm_result(bool opsOk, bool haveHook, int rc) { return opsOk && haveHook && rc == 0; }

// ---- the runtime vtable/layout gate (MUST-FIX 3) -------------------------------------------------------------------------------------------
// For each class we build: OUR linked vtable must equal the family's __ZTV<Parent> slot for slot, except the slots we implement (overrides:
// dtors, getMetaClass, the pure virtuals, our probe/start/free, the forwarders), which must point INTO our own kext's text and must not equal the
// family's slot. Both tables must be n slots long; ours must be zero-terminated. Fails closed: the first mismatch is remembered and every later
// probe refuses.
enum GateVerdict : uint32_t { kGateOk = 0, kGateNull = 1, kGateSlotDiffers = 2, kGateOverrideOutside = 3, kGateNoTerminator = 4, kGateFamilyNull = 5, kGateEmpty = 6, kGateOverrideIsFamily = 7, kGateFamilyLonger = 8 };
struct GateResult { GateVerdict v; uint32_t slot; uint64_t ours, fam; uint32_t compared; };
inline bool in_list(const uint16_t *l, uint32_t n, uint32_t i) { for (uint32_t k = 0; k < n; ++k) if (l[k] == i) return true; return false; }
inline GateResult gate_compare(const uintptr_t *ours, const uintptr_t *fam, uint32_t nslots, const uint16_t *ovr, uint32_t novr, uintptr_t textLo, uintptr_t textHi) {
    GateResult r = { kGateOk, 0, 0, 0, 0 };
    if (!ours || !fam) { r.v = kGateNull; return r; }
    if (nslots == 0) { r.v = kGateEmpty; return r; }
    for (uint32_t i = 0; i < nslots; ++i) {
        r.compared = i + 1;
        if (fam[i] == 0) { r.v = kGateFamilyNull; r.slot = i; return r; }
        if (in_list(ovr, novr, i)) {
            if (ours[i] < textLo || ours[i] >= textHi) { r.v = kGateOverrideOutside; r.slot = i; r.ours = ours[i]; r.fam = fam[i]; return r; }
            if (ours[i] == fam[i]) { r.v = kGateOverrideIsFamily; r.slot = i; r.ours = ours[i]; r.fam = fam[i]; return r; }
        } else if (ours[i] != fam[i]) { r.v = kGateSlotDiffers; r.slot = i; r.ours = ours[i]; r.fam = fam[i]; return r; }
    }
    if (ours[nslots] != 0) { r.v = kGateNoTerminator; r.slot = nslots; r.ours = ours[nslots]; return r; }
    if (fam[nslots] != 0) { r.v = kGateFamilyLonger; r.slot = nslots; r.fam = fam[nslots]; return r; }   // the family's vtable is longer than the header says
    return r;
}
// The text window our override slots must lie in: the kext's own [kmod_info.address, +size) when that range is filled in and contains one of our functions (the anchor);
// otherwise (a KC that leaves kmod_info unrelocated) +-4 MiB around the anchor. Returns true when the kmod_info range was used.
inline bool text_window(uintptr_t anchor, uintptr_t kaddr, uintptr_t ksize, uintptr_t *lo, uintptr_t *hi) {
    if (kaddr != 0 && ksize != 0 && anchor >= kaddr && anchor - kaddr < ksize) { *lo = kaddr; *hi = kaddr + ksize; return true; }
    *lo = anchor - 0x400000u; *hi = anchor + 0x400000u; return false;
}
inline bool size_ok(uint32_t have, uint32_t want) { return have == want; }

// ---- event machine init order (MUST-FIX 2) ------------------------------------------------------------------------------------------------
// Fast2::init FIRST; only if it returned true, setStampBaseAddress(the device's stamp VA) -- and only with a stamp VA. Returns whether the
// machine may be used. (AppleParavirtEventMachine::init at 0x142b6b66: Fast2::init, `testb %al`, getStampBaseAddress, setStampBaseAddress.)
enum EmStep : uint8_t { kEmInitSuper = 1, kEmSetStamp = 2 };
struct EmPlan { bool ok; uint8_t steps[2]; uint8_t nsteps; };
inline EmPlan em_init_plan(bool superInitOk, bool haveStampVA) {
    EmPlan p = { false, { 0, 0 }, 0 };
    p.steps[p.nsteps++] = kEmInitSuper;
    if (!superInitOk) return p;
    if (!haveStampVA) return p;
    p.steps[p.nsteps++] = kEmSetStamp;
    p.ok = true;
    return p;
}

// ---- the display pipe (ABI 2, aux 0.0.3; an internal design note section 3.4 and the "11h.1 RE facts" section) ---------------------------------
// Display is ON only with a table of abi >= 2 whose OWN size covers the ABI-2 members, the ON flag set by the bring-up kext (boot-arg navi48-metal-disp=1
// latched), and the hook present. The order of the tests matters: nothing past byte 120 is read unless the table says it has it. OFF (an ABI-1 table from the
// 0.0.612 bring-up kext, a short table, flag 0, no hook, no table) = every display entry point behaves exactly as aux 0.0.2 did: the family's own display pipe,
// the family's own display-machine start with the provider it was given, the family's own pipe slots.
inline bool disp_enabled(const N48MetalOps *o) {
    return o && o->abi >= 2u && o->size >= N48_METAL_OPS_V2 && (o->disp_flags & N48_DISP_F_ON) != 0u && o->disp_hook != nullptr;
}
// Navi48DisplayMachine::start: the provider the family's framebuffer walk starts from. The walk (IOAccelDisplayMachine::start, M11H section 3.2) looks only at
// the children and clients of its argument; our argument is the nub, which has no framebuffer below it (RDNA4FB hangs off the GPU's PCI device). So with display
// on, a nub argument and a PCI device from the bring-up kext, the walk starts at the PCI device; in every other case at what the family passed (0.0.2 behaviour).
inline void *dm_walk_provider(bool dispOn, bool providerIsNub, void *provider, void *pci) { return (dispOn && providerIsNub && pci) ? pci : provider; }
// Navi48Accelerator::newDisplayPipe: our subclass only with display on AND a successful allocation; otherwise the family's own allocation. Never NULL from us
// (11h.1 correction 4: found_framebuffer stores the pipe without a NULL check).
enum PipeChoice : uint32_t { kPipeOurs = 1, kPipeFamily = 2 };
inline PipeChoice pipe_choice(bool dispOn, bool allocated) { return (dispOn && allocated) ? kPipeOurs : kPipeFamily; }

// ---- the 'N48N' user client on the accelerator (aux 0.0.5, G6; an internal design note "G6 design", section 2) ---------------------------------------------------------------------------------------------
// Navi48Accelerator overrides IOGraphicsAccelerator2::newUserClient (slot 239, the 4-argument form). A sandboxed application may open any user client on a service that conforms to IOAccelerator; this is how it reaches the
// bring-up kext's native client. The decision for one open is nuc_plan:
//   * type != 'N48N'                         -> kNucFamily: the family's own newUserClient, untouched (its per-PID limits and bookkeeping are the family's);
//   * type == 'N48N', everything usable      -> kNucNative: the ops table's native_open (ABI 3, capability N48_CAP_NATIVE_OPEN), whose IOReturn is returned UNCHANGED;
//   * type == 'N48N', anything else          -> kNucUnsupported (kIOReturnUnsupported): kill switch off, layout gate not passed, no ops table, an ABI < 3 / short table, the capability bit clear, no hook, no device.
//     It NEVER falls through to the family: the family hands every unknown type to newContext (slot 331) and would give the caller a generic IOAccelContext2 (design section 2, CONFIRMED in the disassembly).
enum NucPlan : uint32_t { kNucFamily = 1, kNucNative = 2, kNucUnsupported = 3 };
inline bool native_open_usable(const N48MetalOps *o) {
    return o && o->abi >= 3u && o->size >= N48_METAL_OPS_V3 && cap_has(o, N48_CAP_NATIVE_OPEN) && o->native_open != nullptr;
}
inline NucPlan nuc_plan(uint32_t type, bool auxOn, bool gatePass, const N48MetalOps *o, bool haveDevice) {
    if (type != N48_METAL_UC_N48N) return kNucFamily;
    if (!auxOn || !gatePass || !haveDevice || !native_open_usable(o)) return kNucUnsupported;
    return kNucNative;
}
// The hook's answer is an IOReturn, passed through as is (kIOReturnSuccess = 0). A non-zero value is a refusal, a zero with no client object is an internal error: a "1 = handled" reading is wrong here.
constexpr int32_t kIoSuccess = 0, kIoInternalError = (int32_t)0xE00002C9, kIoUnsupported = (int32_t)0xE00002C7, kIoBadArgument = (int32_t)0xE00002C2;
inline int32_t nuc_result(int32_t rc, bool haveClient) { return rc != kIoSuccess ? rc : (haveClient ? kIoSuccess : kIoInternalError); }

// ---- the monitor B framebuffer (aux 0.0.4, milestone M5; an internal design note "M5 build spec: Navi48Framebuffer for the monitor B", section 2) ----------------------------------------------------------------
// Navi48Framebuffer answers IOFramebuffer's questions from the IMMUTABLE N48DispSnap the bring-up kext took at `fbpublish 2` (Navi48DisplayOps.h). Every answer below is a pure function of the snapshot, host-tested; the class in
// Navi48Accel.cpp only copies the results into IOKit structures. No register is read or written, nothing is looked up at run time. The shared validators (n48disp_ops_check, n48disp_snap_valid) are in Navi48DisplayOps.h.

// start: refuse unless EVERYTHING holds, in this order: the kill switch (navi48-aux=0), boot-arg navi48-metal-ws present (any value: that boot gives the DP to the GPU desktop, the monitor B would race it), the provider is a
// Navi48DisplayNub, the RUNTIME LAYOUT GATE passed (all 13 classes, IOFramebuffer's 350 slots included: on an fb2 boot no accelerator is probed, so the framebuffer must run the gate itself), the ops table is good (magic / ABI / size /
// hooks), the snapshot hook answered (rc 0) and the snapshot is valid. Only then does the class call IOFramebuffer::start.
enum FbStart : uint32_t { kFbStartOk = 0, kFbStartAuxOff = 1, kFbStartMetalWs = 2, kFbStartNotNub = 3, kFbStartOps = 4, kFbStartSnapshot = 5, kFbStartLayout = 6 };
// 0.0.7 (M6 Stage 1a, R1): boot-arg navi48-m6 == 1 (present AND exactly 1) lifts the framebuffers' refusal to start beside navi48-metal-ws: under that latch the GPU desktop composites EVERY display through its own IOPresentment pipe (the
// bring-up kext's routing guard keeps a monitor B frame off the DP). Without it (the default, and any other value) the refusal is exactly aux 0.0.6's. The verdict function below is unchanged: start() passes it
// fb_metal_ws_blocks(), which is "navi48-metal-ws present" with the latch OFF and false with it ON.
constexpr bool m6_on(bool present, uint32_t value) { return present && value == 1u; }
constexpr bool fb_metal_ws_blocks(bool metalWsPresent, bool m6On) { return metalWsPresent && !m6On; }
inline FbStart fb_start_verdict(bool auxOn, bool metalWsPresent, bool providerIsNub, bool layoutOk, uint32_t opsVerdict, int snapRc, uint32_t snapVerdict) {
    if (!auxOn) return kFbStartAuxOff;
    if (metalWsPresent) return kFbStartMetalWs;
    if (!providerIsNub) return kFbStartNotNub;
    if (!layoutOk) return kFbStartLayout;
    if (opsVerdict != N48_DOV_OK) return kFbStartOps;
    if (snapRc != 0 || snapVerdict != N48_DSV_OK) return kFbStartSnapshot;
    return kFbStartOk;
}

// 0.0.6 (ABI 2, the monitor A): ONE class, TWO personalities (Navi48DisplayIndex 1 = the monitor B, 2 = the monitor A). The provider's index property decides which geometry the snapshot MUST carry: the ops table is checked FOR THAT INDEX
// (n48disp_ops_check_for: index 2 needs an ABI-2 table, so an ABI-1 bring-up kext is refused cleanly) and the snapshot must be valid for its own index (n48disp_snap_valid: the per-index geometry table of Navi48DisplayOps.h)
// AND carry exactly the index of the nub it was fetched from. Nothing is hard-wired to the monitor B's resolution here: the mode, the pixel format, the aperture and the EDID all come from the snapshot.
inline uint32_t fb_provider_index(bool haveNumber, uint64_t value) { return (haveNumber && (value == N48_DISP_INDEX || value == N48_DISPA_INDEX)) ? (uint32_t)value : 0u; }
inline uint32_t fb_snap_for_index(const N48DispSnap *s, uint32_t providerIndex) {
    const uint32_t v = n48disp_snap_valid(s);
    if (v != N48_DSV_OK) return v;
    return s->index == providerIndex ? (uint32_t)N48_DSV_OK : (uint32_t)N48_DSV_INDEX;
}

// The snapshot's display mode: id 1, depth 0 (the monitor B: its 1080p60 DTD; the monitor A: 1920x1080 @ 60 Hz), from the snapshot; maxDepthIndex 0; Valid | Safe | Default.
// aux 0.0.8 (ABI 3): `modeset` = n48disp_set_mode_hook(dops) != NULL, i.e. the bring-up kext advertises a qualified transition backend. Without it (every bring-up build so far) the list is
// mode 1 alone and every answer below is the 0.0.7 one. With it, the qualified rows of n48disp_mode_for_id whose exact DTD the snapshot's EDID carries are appended (ids 2..4), Valid only:
// never Safe, never Default, so macOS keeps booting into mode 1. The refresh of a row comes from its own pixel clock and totals, never from a constant.
constexpr uint32_t kFbModeId = 1u;
struct FbModes { uint32_t n; uint32_t ids[N48_DISP_MODE_MAX]; };
inline FbModes fb_modes(const N48DispSnap *s, uint32_t modeset) {
    FbModes r = { 0u, { 0u } };
    if (!s) return r;
    r.ids[r.n++] = kFbModeId;
    if (!modeset) return r;
    for (uint32_t id = N48_DISP_MODE_FIRST_X; id <= N48_DISP_MODE_MAX; id++) {
        if ((modeset & N48_DISP_FLAG_TRIAL144) && id != 3u) continue;
        if ((modeset & N48_DISP_FLAG_TRIAL165) && (id != 4u || !n48disp_sink165(s->edid,s->edidLen))) continue;
        N48DispMode m;
        if (n48disp_mode_for_id(s->index, id, &m) && m.w == s->w && m.h == s->h && n48disp_edid_has_mode(s->edid, s->edidLen, &m)) r.ids[r.n++] = id;
    }
    return r;
}
inline uint32_t fb_mode_count(const N48DispSnap *s, uint32_t modeset) { return fb_modes(s, modeset).n; }
inline bool fb_mode_listed(const N48DispSnap *s, uint32_t modeset, uint32_t mode) {
    const FbModes l = fb_modes(s, modeset);
    for (uint32_t i = 0; i < l.n; i++) if (l.ids[i] == mode) return true;
    return false;
}
// 0.0.7's only accepted pair, still what getCurrentDisplayMode / getStartupDisplayMode answer at start (the base startup getter would return 0xE00002C7).
constexpr bool fb_mode_ok(uint32_t mode, uint32_t depth) { return mode == kFbModeId && depth == 0u; }
struct FbModeInfo { uint32_t w, h, refresh1616, maxDepthIndex; bool valid, safe, isDefault; };
inline bool fb_mode_info(const N48DispSnap *s, uint32_t mode, FbModeInfo *o, uint32_t modeset = false) {
    if (!s || !o || !fb_mode_listed(s, modeset, mode)) return false;
    if (mode == kFbModeId) {
        o->w = s->w; o->h = s->h; o->refresh1616 = s->refresh1616; o->maxDepthIndex = 0u; o->valid = true; o->safe = true; o->isDefault = true;
        return true;
    }
    N48DispMode m;
    if (!n48disp_mode_for_id(s->index, mode, &m)) return false;
    o->w = m.w; o->h = m.h; o->refresh1616 = m.refresh1616; o->maxDepthIndex = 0u; o->valid = true; o->safe = false; o->isDefault = false;
    return true;
}
// setDisplayMode: the verdict for (mode, depth) given the mode now scanning (`cur`). Only an offered mode can be switched to, and only through the hook; the class records the new current
// mode ONLY after the hook answered 0 (its contract: non-zero = refused and still on the old mode). With no backend this accepts exactly 0.0.7's (1, 0).
inline uint32_t fb_setmode_verdict(const N48DispSnap *s, uint32_t modeset, uint32_t cur, uint32_t mode, int64_t depth) {
    if (depth != 0) return N48_DSM_BAD_DEPTH;
    if (!fb_mode_listed(s, modeset, mode)) return N48_DSM_NOT_OFFERED;
    if (mode == cur) return N48_DSM_CURRENT;
    return N48_DSM_SWITCH;          // reachable only with a backend: without one the list is mode 1 alone; the class still refuses a NULL hook
}
// After the hook answered: the mode the class records is the one the backend VERIFIED, never a cached guess. An answer that contradicts itself
// (OK for another mode, REFUSED with a moved mode, RESTORED to a mode we do not offer, an unknown code) is treated as an unknown state: latch.
struct FbSetResult { bool ok; uint32_t cur; bool failed; };
inline FbSetResult fb_setmode_after(const N48DispSnap *s, uint32_t modeset, uint32_t requested, uint32_t prevCur, int rc, uint32_t modeNow) {
    if (rc == (int)N48_SMR_OK && modeNow == requested && fb_mode_listed(s, modeset, requested)) return { true, requested, false };
    if ((rc == (int)N48_SMR_REFUSED || rc == (int)N48_SMR_BUSY) && modeNow == prevCur) return { false, prevCur, false };
    if (rc == (int)N48_SMR_RESTORED && modeNow != 0u && fb_mode_listed(s, modeset, modeNow)) return { false, modeNow, false };
    return { false, 0u, true };
}
// getCurrentDisplayMode with a mode_state hook: the backend's watchdog may have restored the saved mode after a committed switch. False = the state is
// unknown (hook refused, FAILED flag, mode 0 or a mode we do not offer): the class answers NotReady instead of a stale mode.
inline bool fb_current_from_state(const N48DispSnap *s, uint32_t modeset, int rc, uint32_t modeNow, uint32_t flags, uint32_t *cur) {
    if (!cur || rc != 0 || (flags & N48_MST_FAILED) != 0u || modeNow == 0u || !fb_mode_listed(s, modeset, modeNow)) return false;
    *cur = modeNow;
    return true;
}

// The pixel format, matching SURFACE_CONFIG 8 and the kext's 0xFFRRGGBB fill: 32 bpp direct RGB, 3 x 8 bits, masks R 0xFF0000 / G 0xFF00 / B 0xFF, "--------RRRRRRRRGGGGGGGGBBBBBBBB" (the same bytes RDNA4FB's channel map 0 answers).
struct FbPixel { uint32_t bytesPerRow, bitsPerPixel, componentCount, bitsPerComponent, masks[3], w, h; char format[33]; };
// Every offered mode scans the same buffer (same size, pitch and format: only the timing differs), so the answer is the snapshot's for each of them.
inline bool fb_pixel_info(const N48DispSnap *s, uint32_t mode, uint32_t depth, bool systemAperture, FbPixel *o, uint32_t modeset = false) {
    if (!s || !o || depth != 0u || !fb_mode_listed(s, modeset, mode) || !systemAperture) return false;
    o->bytesPerRow = s->pitchBytes; o->bitsPerPixel = 32u; o->componentCount = 3u; o->bitsPerComponent = 8u;
    o->masks[0] = 0x00FF0000u; o->masks[1] = 0x0000FF00u; o->masks[2] = 0x000000FFu;
    o->w = s->w; o->h = s->h;
    static const char fmt[] = "--------RRRRRRRRGGGGGGGGBBBBBBBB";
    for (unsigned i = 0; i < sizeof(fmt); i++) o->format[i] = fmt[i];
    return true;
}
// The aperture: the system aperture (and getVRAMRange) is buffer A as the CPU sees it, 14,745,600 bytes at BAR0 + off[0]; any other aperture has no range.
inline bool fb_aperture(const N48DispSnap *s, bool systemAperture, uint64_t *phys, uint64_t *len) {
    if (!s || !phys || !len || !systemAperture || s->aperPhys == 0u || s->aperLen == 0u) return false;
    *phys = s->aperPhys; *len = s->aperLen;
    return true;
}
// Connection attributes (RDNA4FB framebuffer.cpp:2385-2417): Enable 1, CheckEnable 1, Flags 0, SupportsHLDDCSense = success (no value) when an EDID is cached; anything else goes to super (kFbRcSuper).
constexpr uint32_t fb_fourcc(char a, char b, char c, char d) { return ((uint32_t)(uint8_t)a << 24) | ((uint32_t)(uint8_t)b << 16) | ((uint32_t)(uint8_t)c << 8) | (uint32_t)(uint8_t)d; }
constexpr uint32_t kFbAttrEnable = fb_fourcc('e', 'n', 'a', 'b'), kFbAttrCheckEnable = fb_fourcc('c', 'e', 'n', 'a'), kFbAttrFlags = fb_fourcc('f', 'l', 'g', 's'), kFbAttrHlDdc = fb_fourcc('h', 'd', 'd', 'c');
constexpr uint32_t kFbAttrPower = fb_fourcc('p', 'o', 'w', 'r'), kFbAttrCursor = fb_fourcc('c', 'r', 's', 'r');     // kConnectionPower / kIOPowerAttribute are 'powr'; kIOHardwareCursorAttribute is 'crsr'
enum FbRc : uint32_t { kFbRcSuccess = 0, kFbRcUnsupported = 1, kFbRcSuper = 2 };
struct FbAttr { FbRc rc; bool hasValue; uintptr_t value; };
inline FbAttr fb_connection_attr(const N48DispSnap *s, uint32_t attribute) {
    FbAttr r = { kFbRcSuper, false, 0u };
    if (attribute == kFbAttrEnable || attribute == kFbAttrCheckEnable) { r.rc = kFbRcSuccess; r.hasValue = true; r.value = 1u; }
    else if (attribute == kFbAttrFlags) { r.rc = kFbRcSuccess; r.hasValue = true; r.value = 0u; }
    else if (attribute == kFbAttrHlDdc) r.rc = (s && s->edidLen != 0u) ? kFbRcSuccess : kFbRcUnsupported;
    return r;
}
// getAttribute: the hardware cursor attribute answers 0 (software cursor, no 'vbl ' timer, no hardware plane); everything else is super's.
inline FbAttr fb_attr(uint32_t attribute) {
    FbAttr r = { kFbRcSuper, false, 0u };
    if (attribute == kFbAttrCursor) { r.rc = kFbRcSuccess; r.hasValue = true; r.value = 0u; }
    return r;
}
// setAttribute(kIOPowerAttribute) / setAttributeForConnection(kConnectionPower): record the value and succeed; NO hardware action in M5. Others are super's.
constexpr bool fb_power_attr(uint32_t attribute) { return attribute == kFbAttrPower; }

// DDC: one connection (index 0); blocks are 1-based (1 = base EDID, 2 = the CTA extension) over the cached 256 bytes; only the EDID block type. Same answers as RDNA4FB's.
constexpr uint32_t kFbDdcBlock = 128u;
enum FbDdc : uint32_t { kFbDdcOk = 0, kFbDdcUnsupported = 1, kFbDdcNotFound = 2 };
inline bool fb_has_ddc(const N48DispSnap *s, int32_t connect) { return s && connect == 0 && s->edidLen != 0u; }
inline FbDdc fb_ddc_block(const N48DispSnap *s, int32_t connect, uint32_t blockNumber, bool typeIsEdid, bool haveOut, uint64_t outCap, const uint8_t **src, uint64_t *n) {
    if (!s || connect != 0 || !typeIsEdid || !haveOut || !src || !n) return kFbDdcUnsupported;
    if (blockNumber < 1u || (uint64_t)blockNumber * kFbDdcBlock > s->edidLen) return kFbDdcNotFound;
    *src = s->edid + (uint64_t)(blockNumber - 1u) * kFbDdcBlock;
    *n = outCap < kFbDdcBlock ? outCap : kFbDdcBlock;
    return kFbDdcOk;
}

// ---- aux 0.0.10 (ABI 4, Navi48DisplayOps.h): the framebuffer of a nub that answers "n48.disp.ops4" ------------------------------------------------------------------------------------------------
// Nothing about the display is compiled in: the snapshot is judged by bounds, the mode list is asked from the bring-up kext ONCE at start (fb4_collect) and kept; every answer below is a pure
// function of the snapshot and that list. A list whose first row is not the snapshot's own mode is not trusted at all: the framebuffer then offers the snapshot's mode alone (id 1), as 0.0.7 did.
inline uint32_t fb_provider_index4(bool haveNumber, uint64_t value) { return (haveNumber && value >= 1u && value <= N48_DISP_INDEX4_MAX) ? (uint32_t)value : 0u; }
inline uint32_t fb_snap_for_index4(const N48DispSnap *s, uint32_t providerIndex) {
    const uint32_t v = n48disp_snap_valid4(s);
    if (v != N48_DSV_OK) return v;
    return s->index == providerIndex ? (uint32_t)N48_DSV_OK : (uint32_t)N48_DSV_INDEX;
}
// ---- aux 0.0.11 (roadmap-4k160, 12 Nov 2026): what the framebuffer of the SECOND display lacked beside the main one's (RDNA4FB) ----------------------------------------------------------
// (1) THE PHYSICAL IMAGE SIZE. getInformationForDisplayMode left imageWidth / imageHeight at 0, so macOS assumed 72 dpi (a 27" 3840x2160 panel was "1355 x 762 mm") and started the display
//     unscaled. The rule is RDNA4FB's (edidmonitor.hpp rdna4_edid_image_mm): the base block's size in cm, refined to the preferred timing's mm when the two agree within a centimetre.
inline bool fb_image_mm(const uint8_t *e, uint32_t length, uint32_t *width, uint32_t *height) {
    if (!e || !width || !height || length < 128u) return false;
    unsigned sum = 0;
    for (unsigned i = 0; i < 128u; ++i) sum += e[i];
    if ((sum & 0xffu) || e[0] != 0x00 || e[1] != 0xff || e[7] != 0x00) return false;
    const unsigned cmW = e[21], cmH = e[22];
    if (!cmW || !cmH) return false;                              // a projector / unknown size
    unsigned w = cmW * 10u, h = cmH * 10u;
    const uint8_t *d = e + 54;                                   // the first descriptor = the preferred detailed timing
    if (d[0] | d[1]) {
        const unsigned dw = d[12] | ((unsigned)(d[14] >> 4) << 8), dh = d[13] | ((unsigned)(d[14] & 15u) << 8);
        const unsigned ew = w > dw ? w - dw : dw - w, eh = h > dh ? h - dh : dh - h;
        if (dw && dh && ew <= 10u && eh <= 10u) { w = dw; h = dh; }
    }
    if (w < 100u || h < 60u || w > 3000u || h > 2000u) return false;   // 10 cm .. 3 m
    *width = w; *height = h;
    return true;
}
// (2) DRAWING SIZES LARGER THAN THE PLANE (the HiDPI steps macOS offers on a dense panel). The bring-up kext may list rows whose size is larger than the plane the
//     snapshot describes; macOS then draws that many pixels and the presentation path brings them down to the plane (the Metal bundle's rule: the plane's aspect ratio, strictly larger,
//     at most twice as wide, rows of exactly 4 bytes per pixel). Such a row does not fit the snapshot's aperture (buffer A): the framebuffer then answers getApertureRange with a buffer
//     of its own, as RDNA4FB does (0.0.14). A row is taken when it is an ordinary one (n48disp_mode4_ok) or such a drawing size of at most kFb4DrawCap bytes.
constexpr uint64_t kFb4DrawCap = 128ull << 20;                   // above every size the bounds allow at twice a plane
inline bool fb4_is_draw_row(const N48DispSnap *s, const N48DispMode4 *m) {
    return s && m && m->w > s->w && m->h > s->h && m->w <= s->w * 2u && (uint64_t)m->w * s->h == (uint64_t)m->h * s->w && m->pitchBytes == m->w * 4u;
}
inline bool fb4_row_ok(const N48DispSnap *s, const N48DispMode4 *m) {
    if (n48disp_mode4_ok(s, m)) return true;
    if (!s || !m || m->id == 0u || m->id > 0x7FFFFFFFu || !(m->flags & N48_DM4_VALID) || !fb4_is_draw_row(s, m)) return false;
    if (m->w > 7680u || m->h > 4320u || m->refresh1616 < (10u << 16) || m->refresh1616 > (500u << 16)) return false;
    return (uint64_t)m->pitchBytes * m->h <= kFb4DrawCap;
}
struct Fb4List { uint32_t n; N48DispMode4 m[N48_DISP_MODES4_MAX]; };
inline void fb4_single(const N48DispSnap *s, Fb4List *l) {
    l->n = 1u;
    l->m[0].id = N48_DISP_MODE_LIVE; l->m[0].w = s->w; l->m[0].h = s->h; l->m[0].pitchBytes = s->pitchBytes; l->m[0].refresh1616 = s->refresh1616;
    l->m[0].flags = N48_DM4_VALID | N48_DM4_SAFE | N48_DM4_DEFAULT; l->m[0].htotal = 0u; l->m[0].vtotal = 0u; l->m[0].pixHz = s->pixHz;
}
typedef int (*fb4_mode_at_fn)(void *nub, uint32_t ordinal, N48DispMode4 *out);
inline bool fb4_has_hdr(const Fb4List *l) { for (uint32_t i = 0; l && i < l->n && i < N48_DISP_MODES4_MAX; i++) if (l->m[i].flags & N48_DM4_HDR) return true; return false; }
// Returns the number of rows the hook offered that were NOT taken (invalid or a repeated id): 0 for a clean list. Row 0 not being the snapshot = the single-mode list and 0xFFFFFFFF.
inline uint32_t fb4_collect(const N48DispSnap *s, fb4_mode_at_fn at, void *nub, Fb4List *l) {
    fb4_single(s, l);
    if (!at) return 0xFFFFFFFFu;
    N48DispMode4 r; uint32_t dropped = 0u;
    for (unsigned i = 0; i < sizeof(r); i++) ((uint8_t *)&r)[i] = 0;
    if (at(nub, 0u, &r) != 0 || !n48disp_mode4_is_live(s, &r)) return 0xFFFFFFFFu;
    l->m[0].htotal = r.htotal; l->m[0].vtotal = r.vtotal;                       // row 0 stays Valid | Safe | Default whatever the hook says
    for (uint32_t ord = 1u; ord < N48_DISP_MODES4_MAX && l->n < N48_DISP_MODES4_MAX; ord++) {
        for (unsigned i = 0; i < sizeof(r); i++) ((uint8_t *)&r)[i] = 0;
        if (at(nub, ord, &r) != 0) break;
        bool dup = false;
        for (uint32_t k = 0; k < l->n; k++) if (l->m[k].id == r.id) dup = true;
        if (dup || !fb4_row_ok(s, &r)) { dropped++; continue; }      // 0.0.11: also a drawing size larger than the plane
        r.flags &= (N48_DM4_VALID | N48_DM4_VRR | N48_DM4_HDR | 0x00ff0000u);          // never Safe, never Default: macOS keeps starting in id 1 (0.0.24: the Variable / HDR10 marks stay, see below)
        l->m[l->n++] = r;
    }
    // aux 0.0.24: the marks are used only when the bring-up kext lists HDR10 twins (it does so only for an aux that asked, N48_DTR_AUX_HDR). A list without one is
    // answered exactly as aux 0.0.23 did: every extra row a plain row (Valid alone).
    if (!fb4_has_hdr(l)) for (uint32_t i = 1u; i < l->n && i < N48_DISP_MODES4_MAX; i++) l->m[i].flags &= N48_DM4_VALID;
    return dropped;
}
// 0.0.11: does this row need the framebuffer's own aperture (its buffer is larger than the snapshot's)?
inline bool fb4_row_needs_draw(const N48DispSnap *s, const N48DispMode4 *m) { return s && m && (uint64_t)m->pitchBytes * m->h > s->aperLen; }
// the size of that aperture: the largest such row's buffer, 0 = no row needs one
inline uint64_t fb4_draw_bytes(const N48DispSnap *s, const Fb4List *l) {
    uint64_t b = 0u;
    for (uint32_t i = 0; l && i < l->n && i < N48_DISP_MODES4_MAX; i++) if (fb4_row_needs_draw(s, &l->m[i])) { const uint64_t x = (uint64_t)l->m[i].pitchBytes * l->m[i].h; if (x > b) b = x; }
    return b;
}
// no aperture of our own (the allocation failed): every row that needs it leaves the list (row 0 never needs it: it IS the snapshot)
inline uint32_t fb4_drop_draw_rows(const N48DispSnap *s, Fb4List *l) {
    uint32_t kept = 0u, dropped = 0u;
    for (uint32_t i = 0; l && i < l->n && i < N48_DISP_MODES4_MAX; i++) { if (i != 0u && fb4_row_needs_draw(s, &l->m[i])) { dropped++; continue; } l->m[kept++] = l->m[i]; }
    if (l) l->n = kept;
    return dropped;
}
inline const N48DispMode4 *fb4_find(const Fb4List *l, uint32_t mode) {
    if (!l) return nullptr;
    for (uint32_t i = 0; i < l->n && i < N48_DISP_MODES4_MAX; i++) if (l->m[i].id == mode) return &l->m[i];
    return nullptr;
}
inline bool fb4_mode_info(const Fb4List *l, uint32_t mode, FbModeInfo *o) {
    const N48DispMode4 *m = fb4_find(l, mode);
    if (!m || !o) return false;
    o->w = m->w; o->h = m->h; o->refresh1616 = m->refresh1616; o->maxDepthIndex = 0u;
    o->valid = (m->flags & N48_DM4_VALID) != 0u; o->safe = (m->flags & N48_DM4_SAFE) != 0u; o->isDefault = (m->flags & N48_DM4_DEFAULT) != 0u;
    return true;
}
inline bool fb4_pixel_info(const Fb4List *l, uint32_t mode, uint32_t depth, bool systemAperture, FbPixel *o) {
    const N48DispMode4 *m = fb4_find(l, mode);
    if (!m || !o || depth != 0u || !systemAperture) return false;
    o->bytesPerRow = m->pitchBytes; o->bitsPerPixel = 32u; o->componentCount = 3u; o->bitsPerComponent = 8u;
    o->masks[0] = 0x00FF0000u; o->masks[1] = 0x0000FF00u; o->masks[2] = 0x000000FFu;
    o->w = m->w; o->h = m->h;
    static const char fmt[] = "--------RRRRRRRRGGGGGGGGBBBBBBBB";
    for (unsigned i = 0; i < sizeof(fmt); i++) o->format[i] = fmt[i];
    return true;
}
inline uint32_t fb4_setmode_verdict(const Fb4List *l, uint32_t cur, uint32_t mode, int64_t depth) {
    if (depth != 0) return N48_DSM_BAD_DEPTH;
    if (!fb4_find(l, mode)) return N48_DSM_NOT_OFFERED;
    return mode == cur ? N48_DSM_CURRENT : N48_DSM_SWITCH;
}
inline FbSetResult fb4_setmode_after(const Fb4List *l, uint32_t requested, uint32_t prevCur, int rc, uint32_t modeNow) {
    if (rc == (int)N48_SMR_OK && modeNow == requested && fb4_find(l, requested)) return { true, requested, false };
    if ((rc == (int)N48_SMR_REFUSED || rc == (int)N48_SMR_BUSY) && modeNow == prevCur) return { false, prevCur, false };
    if (rc == (int)N48_SMR_RESTORED && modeNow != 0u && fb4_find(l, modeNow)) return { false, modeNow, false };
    return { false, 0u, true };
}
inline bool fb4_current_from_state(const Fb4List *l, int rc, uint32_t modeNow, uint32_t flags, uint32_t *cur) {
    if (!cur || rc != 0 || (flags & N48_MST_FAILED) != 0u || modeNow == 0u || !fb4_find(l, modeNow)) return false;
    *cur = modeNow;
    return true;
}
// DDC of an ABI-4 framebuffer: blocks 1..(edidLen / 128) from the snapshot; a later block (1-based `blockNumber` > that) is the hook's, when there is one.
enum Fb4Ddc : uint32_t { kFb4DdcSnap = 0, kFb4DdcHook = 1, kFb4DdcUnsupported = 2, kFb4DdcNotFound = 3 };
inline Fb4Ddc fb4_ddc_plan(const N48DispSnap *s, int32_t connect, uint32_t blockNumber, bool typeIsEdid, bool haveOut, bool haveHook) {
    if (!s || connect != 0 || !typeIsEdid || !haveOut) return kFb4DdcUnsupported;
    if (blockNumber < 1u || blockNumber > 255u) return kFb4DdcNotFound;
    if ((uint64_t)blockNumber * kFbDdcBlock <= s->edidLen) return kFb4DdcSnap;
    return (haveHook && blockNumber <= (uint32_t)s->edid[126] + 1u) ? kFb4DdcHook : kFb4DdcNotFound;      // only blocks the base block announces
}

// ---- aux 0.0.13 (ABI 5, roadmap-4k160 L2): the display behind the nub CHANGES while macOS runs ------------------------------------------------------------------------------------
// The bring-up kext tells (through the watcher the framebuffer registered) that the generation moved; the framebuffer raises IOFramebuffer's connect-change interrupt and
// IOGraphics asks kConnectionChanged, then kConnectionCheckEnable, under its own lock. THERE the framebuffer asks the snapshot and the mode list again (fb5_snap_verdict
// judges the new snapshot) and answers "enabled" from N48_DCS_ONLINE. The plane never changes: a snapshot of another plane is refused and the old answers stay.
constexpr uint32_t kFbAttrChanged = fb_fourcc('c', 'h', 'n', 'g');                  // kConnectionChanged
constexpr uint32_t kFbIntConnect = fb_fourcc('d', 'c', 'i', ' ');                   // kIOFBConnectInterruptType
constexpr uint32_t kFbConnRegistered = 1u, kFbConnEnabled = 2u;                     // the state of IOFramebuffer's connect-change registration
inline FbAttr fb5_connection_attr(const N48DispSnap *s, uint32_t attribute, bool online) {
    FbAttr r = fb_connection_attr(s, attribute);
    if ((attribute == kFbAttrEnable || attribute == kFbAttrCheckEnable) && !online) r.value = 0u;      // no display on the link: IOGraphics takes the display offline
    return r;
}
enum Fb5Take : uint32_t { kFb5Taken = 0, kFb5NoAnswer = 1, kFb5Invalid = 2, kFb5OtherPlane = 3 };
// rc: the snapshot hook's answer (non-zero also while the bring-up kext is still changing it: nothing is taken, its next notification brings the framebuffer back)
inline Fb5Take fb5_snap_verdict(const N48DispSnap *old, const N48DispSnap *now, int rc, uint32_t providerIndex) {
    if (rc != 0 || !old || !now) return kFb5NoAnswer;
    if (fb_snap_for_index4(now, providerIndex) != N48_DSV_OK) return kFb5Invalid;
    return n48disp_snap_same_plane(old, now) ? kFb5Taken : kFb5OtherPlane;
}
// may the registered procedure be called? (registered AND enabled, with a procedure)
constexpr bool fb5_may_raise(uint32_t state, bool haveProc) { return haveProc && (state & (kFbConnRegistered | kFbConnEnabled)) == (kFbConnRegistered | kFbConnEnabled); }
// the registration state after setInterruptState (0 = disabled, anything else = enabled); an unregistered source keeps 0
constexpr uint32_t fb5_set_state(uint32_t state, uint32_t wanted) { return (state & kFbConnRegistered) ? (kFbConnRegistered | (wanted ? kFbConnEnabled : 0u)) : 0u; }
// the trace word of N48_DTR_CONNECT: a = generation (bit 63: the new snapshot / list was not taken), b = flags | rows << 8 | verdict << 32
constexpr uint64_t fb5_trace_a(uint32_t gen, Fb5Take v) { return (uint64_t)gen | (v == kFb5Taken ? 0ull : 1ull << 63); }
constexpr uint64_t fb5_trace_b(uint32_t flags, uint32_t rows, Fb5Take v) { return (uint64_t)(flags & 0xffu) | ((uint64_t)(rows & 0xffffu) << 8) | ((uint64_t)v << 32); }

// ---- task window (only the shape check; the values come from the bring-up kext) ------------------------------------------------------------
constexpr uint64_t kPage = 0x1000ull;
inline bool task_window_ok(uint64_t size, uint64_t reserve) { return size >= 0x100000ull && (size & (kPage - 1)) == 0 && reserve < size && (reserve & (kPage - 1)) == 0; }

} // namespace n48accel
