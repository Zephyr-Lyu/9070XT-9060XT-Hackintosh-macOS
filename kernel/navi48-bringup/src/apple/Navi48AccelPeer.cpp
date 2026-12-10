//
//  Navi48AccelPeer.cpp — see the header.
//
#include "Navi48AccelPeer.hpp"
#include "../amd/n48log.h"
#include <IOKit/IOLib.h>
#include <IOKit/IORegistryEntry.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include "AppleHardwareHook.hpp"
#include "Navi48Ttl.hpp"
#include "shadercache.h"
#include "gfx_subst_caps.h"   // (GLASS.md Q2 K1) kScMaxSubstBytes, with the recognition side's K2
#include "gfx_rv92.h"         // (switch 92) which RectPosTexFast_VS image the residency copy writes
#include "pairing_policy.h"
#include "sc_census.h"
#include <sys/proc.h>
#include <IOKit/IOKitKeys.h>
#include <pexpert/pexpert.h>
#include <kern/clock.h>
#include <kern/thread.h>          // current_thread() keys the in-copy substitution slot
#include <IOKit/IOUserClient.h>
#include "scanout_copy.h"
#include "fastcopy.h"         // Switch 63, the residency copy through SDMA (chunk plan, result word)
#include "hybrid_policy.h"    // (HYBRID.md H1) switch 68, who may open the accelerator (slot 239)
#include <sys/kauth.h>        // kauth_getuid, the caller's uid for the hybrid policy
#include <kern/task.h>        // current_task, compared with newUserClient's owner (counted only)

#define PEERLOG(fmt, ...) ::amdgpu::n48_logf("Navi48AccelPeer: " fmt "\n", ##__VA_ARGS__)

OSDefineMetaClassAndStructors(Navi48AccelPeer, IOService)

// The live peer, so the patch can be driven from the TTL rather than from a
// SpecialAMDKey request the accelerator never makes.
static Navi48AccelPeer *gPeer { nullptr };

// The display-pairing stamp is OPT-IN. The decision is taken
// once per boot at kReqAccelStarted from the boot-arg and the `pairing` verb's request
// (pairing_policy.h); these record it for the verb to report and to refuse late enables.
static IOLock   *gPairingLock      { nullptr };
static uint32_t  gPairingRequest   { kPairingReqNone };
static bool      gPairingDecided   { false };
static uint32_t  gPairingSource    { kPairingSrcDefaultOff };
static bool      gPairingWithdrawn { false };

void Navi48AccelPeer_TryPatchAcceleratorStop() {
    if (gPeer) gPeer->tryPatchAcceleratorStop();
}

// _eAMDAccelIOFBRequestType, from the accelerator's 23 call sites.
enum : uint32_t {
    // Sent from GraphicsAccelerator::start() itself, at 0xbdbe363, as the LAST
    // thing before it decides whether it started:
    //
    //   requestType = 0; param2 = the accelerator itself; waitForFunction = 0
    //   ret = peer->callPlatformFunction(SpecialAMDKey, 0, &requestType, this, 0, 0)
    //   r13 = (ret == kIOReturnSuccess) & r15
    //
    // So a non-success return here fails start() outright, whatever else went
    // right. It reads as the accelerator announcing itself to the framebuffer —
    // param2 is its own `this` and nothing is asked of us — so success is the
    // answer. We hold no display state that needs updating; RDNA4FB owns scanout.
    kReqAccelStarted     = 0x00,
    kReqIOSurface        = 0x01,  // AccelResource::initIOSurfaceRef / configureAllocationOptions
    kReqVcnStartQueue    = 0x08,  // VCNHWEngine::startQueue
    kReqGfxOff           = 0x12,  // RTHardware enable/disable/isEnabled/querySupported
    kReqVcnSuspendResume = 0x13,  // VCNHWEngine::setSuspendResumeState
    kReqIsDeviceValid    = 0x14,  // Hardware::isDeviceValid
    kReqResetAndReplay   = 0x17,  // AccelChannel::resetHardwareAndReplay
    kReqScanoutDcc       = 0x1a,  // AccelResourceAddr2::shouldAllocScanoutDcc
    kReqDfCstate         = 0x1d,  // GFX10Hardware enable/disable/isEnabled/querySupported
};

// RULE E1's ring-generation evidence - every reset-and-replay bracket Apple opened this boot.
// See Navi48AccelPeer.hpp for why this is the sound reading of "the ring has been through a reset since boot".
static volatile uint64_t gPeerResetReplayKeys = 0;
uint64_t navi48_peer_reset_replay_keys(void) { return gPeerResetReplayKeys; }

static const char *req_name(uint32_t t) {
    switch (t) {
    case kReqAccelStarted:     return "accelerator-started";
    case kReqIOSurface:        return "IOSurface/allocation-options";
    case kReqVcnStartQueue:    return "VCN start-queue";
    case kReqGfxOff:           return "GFXOFF";
    case kReqVcnSuspendResume: return "VCN suspend/resume";
    case kReqIsDeviceValid:    return "isDeviceValid";
    case kReqResetAndReplay:   return "reset-hardware-and-replay";
    case kReqScanoutDcc:       return "should-alloc-scanout-DCC";
    case kReqDfCstate:         return "DF C-state";
    default:                   return "unknown";
    }
}

IOService *Navi48AccelPeer::probe(IOService *provider, SInt32 *score) {
    // Same gate as the rest of the Phase 4 work: without the boot-arg this
    // object must not exist, or it would claim the ATIFramebuffer category on
    // every boot for no reason.
    uint32_t on = 0;
    if (!PE_parse_boot_argn("navi48-accel-experiment", &on, sizeof(on)) || on == 0) return nullptr;
    return super::probe(provider, score);
}

bool Navi48AccelPeer::start(IOService *provider) {
    gPeer = this;
    if (!super::start(provider)) return false;
    // Serialises the pairing decision/stamp (Apple's accelerator-start
    // thread) against the `pairing` verb (a user-client thread). Allocated once and never
    // freed: the verb may be running when stop() is, and a freed lock would be worse than
    // a few bytes kept for the life of the kernel.
    if (!gPairingLock) gPairingLock = IOLockAlloc();
    mKey = OSSymbol::withCString("SpecialAMDKey");
    // initLinkToPeer matches on this property, so it must be present and exact.
    setProperty("IOMatchCategory", "ATIFramebuffer");
    setProperty("Navi48,AccelPeer", "claiming ATIFramebuffer for SpecialAMDKey");
    registerService();
    PEERLOG("started: claiming IOMatchCategory=ATIFramebuffer so Apple's accelerator asks US "
            "for SpecialAMDKey instead of hanging on RDNA4FB");
    return true;
}

void Navi48AccelPeer::stop(IOService *provider) {
    if (gPeer == this) gPeer = nullptr;
    if (mKey) { mKey->release(); mKey = nullptr; }
    super::stop(provider);
}

IOReturn Navi48AccelPeer::callPlatformFunction(const OSSymbol *functionName, bool waitForFunction,
                                               void *param1, void *param2, void *param3,
                                               void *param4) {
    if (functionName && mKey && functionName->isEqualTo(mKey)) {
        mRequests++;
        const uint32_t type = param1 ? *reinterpret_cast<uint32_t *>(param1) : 0xFFFFFFFFu;
        // PEER LOG THROTTLE: Apple's recovery path polls isDeviceValid
        // (0x14) tens of thousands of times - one interval went from request
        // #3461 to #49411 - and each poll wrote two lines. That refills the
        // 512 KiB driver log faster than any measurement can be read back, which
        // is why the pm4-powerup outcome kept vanishing even after a logreset
        // immediately before it. Log every request that is NOT the poll, the
        // first few polls, and then only every 4096th.
        {
            const bool poll = (type == kReqIsDeviceValid);
            if (!poll || mRequests <= 4 || (mRequests & 0xFFF) == 0)
                PEERLOG("SpecialAMDKey #%u: type=0x%02x (%s) wait=%d p2=%p p3=%p p4=%p",
                        mRequests, type, req_name(type), waitForFunction ? 1 : 0,
                        param2, param3, param4);
        }
        tryPatchAcceleratorStop();
        return handleSpecialAMDKey(type, param2, param3, param4);
    }
    return super::callPlatformFunction(functionName, waitForFunction, param1, param2, param3, param4);
}

// ---------------------------------------------------------------------------
// Neutralising Apple's error-path panic
// ---------------------------------------------------------------------------
//
// Geometry recovered from the shipping AMDRadeonX6000 (Tahoe 26.6.2 x86_64),
// __ZTV37AMDRadeonX6000_AMDGraphicsAccelerator @ 0xbf14be0, which runs to the
// next vtable symbol at 0xbf15760 — 0xb80 bytes, 368 pointers, 366 slots after
// the two header words.
//
//   slot 184  AMDGraphicsAccelerator::start(IOService*)   0x0bdbddc2   <- anchor
//   slot 185  AMDGraphicsAccelerator::stop(IOService*)    0x0bdbf024   <- patched
//
// The call site in start() is `callq *0x5c8(%rax)`, and 0x5c8 / 8 = 185, which
// is how the slot was identified rather than guessed.
static constexpr unsigned  kVtHeader          = 2;
static constexpr unsigned  kAccelVtableSlots  = 366;
static constexpr unsigned  kAccelStopSlot     = 185;
static constexpr unsigned  kAccelAnchorSlot   = 184;   // start()
static constexpr long      kAccelStopDelta    = 0x1262; // stop - start
static constexpr uintptr_t kAccelStopPageOff  = 0x024;
static constexpr uintptr_t kKernelHalfBase    = 0xffffff7000000000ULL;

// Instrument: skip the resource paging copy.
//
// AMDRadeonX6000_AMDAccelResource::pageTexture(bool, IOAccelMemoryMap*,
// IOAccelMemoryMap*) is slot 103 (byte 0x338) of every AMDAccelResource
// subclass — the same implementation address in all of them, so the check is
// simply that the slot's target has pageTexture's page offset.
//
// WHY THIS EXISTS
// ---------------
// The copy fails, and it fails for a reason we cannot reach yet: Apple's blit
// manager never builds its engine, because the UBM factory returns NULL even
// though the ASIC identity gate it guards (family 0xd, chip 0x8f) passes on this
// card — measured. That library is statically linked into AMDRadeonX6000 with no
// symbols, so there is nothing left to trace by name.
//
// pageon() turns that failure into `this->0x210 |= 4`, prepare() sees the bit and
// returns false, BatchPrepare returns false, and coalesceSegment reports
// kIOReturnNoMemory. So one failing memcpy masks the entire rest of the path.
//
// This makes pageTexture claim success WITHOUT copying anything, purely to find
// out whether everything downstream of residency works. The blit's DATA will be
// wrong — that is expected and is not the point. What it answers is whether the
// command actually reaches the hardware once residency stops failing.
static constexpr unsigned  kResPageTextureSlot = 103;      // byte 0x338
static constexpr uintptr_t kResPageTexturePageOff = 0xdf6;
static constexpr unsigned  kResVtableSlots    = 111;
static constexpr unsigned  kAccelNewResourceSlot = 334;    // byte 0xa70

static void   **gAccelVt { nullptr };
static void    *gAccelObj { nullptr };   // The accelerator gAccelVt belongs to
static uint32_t gStopCalls { 0 };

// The replacement. stop() returns void.
static void hook_accel_stop(void * /*self*/, void * /*provider*/) {
    gStopCalls++;
    PEERLOG("AMDGraphicsAccelerator::stop() #%u SUPPRESSED — start() failed and "
            "Apple's cleanup would NULL the event logs its own epilogue then "
            "dereferences. Leaking instead so the machine survives and the log "
            "can be read.", gStopCalls);
}

static bool     gSkipPageCopy { false };   // set by boot-arg navi48-skip-pagecopy=1
static uint32_t gSkippedCopies { 0 };
static uint32_t gInspectedCopies { 0 };    // The observer's own budget
static void   **gResOrigVt { nullptr };
static void   **gResCopyVt { nullptr };
typedef void *(*NewResourceFn)(void *);
static NewResourceFn gOrigNewResource { nullptr };

// Residency observation only (0.0.199-0.0.201). pageon supplies two live
// IOAccelMemoryMaps; IOAccelMemoryMap::getLength / getGPUVirtualAddress prove +0x18
// is their memory object, and IOAccelMemory::getLength reads memory+0x40. Inspect
// only the measured linear blit-library resource (0x1a000 bytes) while Apple still
// owns the maps. Never retain their pointers or repair residency here.
//
// Destination: memory->vtable[0x158] is AMDRadeonX6000_AMDAccelVidMemory::
// getPhysicalSegment (0xbdf6c3e, exact-address guard), which returns a 0-based VRAM
// address (: offset 0xfb00 -> 0x1000fb00, span 0xa500). Source: not
// IOAccelSysMemory::getPhysicalSegment, whose DMA walk failed in upload-03 and
// handed back its 0xAAAA... sentinel, but the backing's own
// IOMemoryDescriptor (backing_descriptor below).
static constexpr uintptr_t kStaticPageTexture = 0xbdd5df6ULL;   // AMDRadeonX6000_AMDAccelResource::pageTexture
static constexpr uintptr_t kStaticVidSegment  = 0xbdf6c3eULL;   // AMDRadeonX6000_AMDAccelVidMemory::getPhysicalSegment
typedef uint64_t (*PhysSegmentFn)(void *, uint64_t, uint64_t *);

// X6000's slide from pageTexture's live address (the vtable newResource captured);
// 0 if not captured yet or not page-aligned.
static uintptr_t x6000_slide_from_page_texture() {
    if (!gResOrigVt) return 0;
    const uintptr_t slide = reinterpret_cast<uintptr_t>(gResOrigVt[kResPageTextureSlot]) - kStaticPageTexture;
    return (slide & 0xfff) ? 0 : slide;
}

// The VidMemory accessor, only when it is exactly AMDAccelVidMemory::getPhysicalSegment.
static PhysSegmentFn vid_segment_fn(void *mem, uintptr_t *seen) {
    *seen = 0;
    const uintptr_t slide = x6000_slide_from_page_texture();
    void **vt = *reinterpret_cast<void ***>(mem);
    if (!slide || reinterpret_cast<uintptr_t>(vt) < kKernelHalfBase) return nullptr;
    const uintptr_t fn = reinterpret_cast<uintptr_t>(vt[0x158 / 8]);
    *seen = fn;
    return fn == slide + kStaticVidSegment ? reinterpret_cast<PhysSegmentFn>(fn) : nullptr;
}

// The backing's IOMemoryDescriptor. IOAccelSysMemory keeps it at +0xd0:
// withMemoryDescriptor stores its argument there (0x145d6a3b), wire() hands it to the
// DMA command it takes from IOGraphicsAccelerator2::getDMACommand (0x145d703a..
// 0x145d705e), and getPhysicalSegment falls back to its vtable 0x138 when there is no
// DMA command (0x145d6dc2..0x145d6dd9). OSDynamicCast proves the type; callers then
// require getPreparationID() != kIOPreparationIDUnprepared (the memory is wired, so
// readBytes can walk its physical segments) before reading. Nothing is retained.
static IOMemoryDescriptor *backing_descriptor(void *srcMem, uint64_t *prepOut) {
    *prepOut = kIOPreparationIDUnprepared;
    OSObject *o = *reinterpret_cast<OSObject *const *>(static_cast<const char *>(srcMem) + 0xd0);
    if (reinterpret_cast<uintptr_t>(o) < kKernelHalfBase) return nullptr;
    IOMemoryDescriptor *md = OSDynamicCast(IOMemoryDescriptor, o);
    if (md) *prepOut = md->getPreparationID();
    return md;
}

static void inspect_pagecopy(void *self, void *dst, void *src) {
    if (!self || !dst || !src) return;
    const char *r = static_cast<const char *>(self);
    const uint64_t bytes = *reinterpret_cast<const uint64_t *>(r + 0x230);
    const uint64_t backingOffset = *reinterpret_cast<const uint64_t *>(r + 0xf8);
    PEERLOG("pagecopy-observe: resource=%p type=%#x bytes=%#llx backingOffset=%#llx",
            self, (unsigned)*reinterpret_cast<const uint8_t *>(r + 0x14),
            (unsigned long long)bytes, (unsigned long long)backingOffset);
    void *maps[2] = {dst, src};
    void *mems[2] = {nullptr, nullptr};
    const char *names[2] = {nullptr, nullptr};
    for (unsigned j = 0; j < 2; j++) {
        if (reinterpret_cast<uintptr_t>(maps[j]) < kKernelHalfBase) return;
        const char *m = static_cast<const char *>(maps[j]);
        mems[j] = *reinterpret_cast<void *const *>(m + 0x18);
        if (reinterpret_cast<uintptr_t>(mems[j]) < kKernelHalfBase) return;
        const OSMetaClass *meta = static_cast<OSObject *>(mems[j])->getMetaClass();
        if (!meta) return;
        names[j] = meta->getClassName();
        PEERLOG("pagecopy-observe: %s map=%p flags=%#x cachedVA=%#llx memory=%p class=%s length=%#llx",
                j ? "source" : "destination", maps[j],
                *reinterpret_cast<const uint32_t *>(m + 0x10),
                (unsigned long long)*reinterpret_cast<const uint64_t *>(m + 0x98),
                mems[j], names[j],
                (unsigned long long)*reinterpret_cast<const uint64_t *>(static_cast<const char *>(mems[j]) + 0x40));
    }
    if (bytes != 0x1a000 || backingOffset != 0 || !names[0] || !names[1] ||
        strcmp(names[0], "AMDRadeonX6000_AMDAccelVidMemory") ||
        (strcmp(names[1], "IOAccelSysMemory") &&
         strcmp(names[1], "AMDRadeonX6000_AMDAccelSysMemory"))) {
        PEERLOG("pagecopy-observe: sample refused (resource shape or memory class differs)");
        return;
    }
    const uint64_t sampleOffset = 0xfb00; // shader VA minus destination VA in upload-01
    uintptr_t seen = 0;
    const PhysSegmentFn dSeg = vid_segment_fn(mems[0], &seen);
    const uint64_t dLen = *reinterpret_cast<const uint64_t *>(static_cast<const char *>(mems[0]) + 0x40);
    if (!dSeg || dLen < sampleOffset + 64) {
        PEERLOG("pagecopy-observe: destination physical-segment entry guard refused (%p)", (void *)seen);
        return;
    }
    uint64_t dSpan = 0;
    const uint64_t dPhys = dSeg(mems[0], sampleOffset, &dSpan);
    PEERLOG("pagecopy-observe: destination offset=%#llx physical=%#llx span=%#llx",
            (unsigned long long)sampleOffset, (unsigned long long)dPhys, (unsigned long long)dSpan);
    if (!dPhys || (dPhys & 3) || dSpan < 64) {
        PEERLOG("pagecopy-observe: destination segment unusable - sample refused");
        return;
    }
    uint64_t prep = 0;
    IOMemoryDescriptor *md = backing_descriptor(mems[1], &prep);
    if (!md) {
        PEERLOG("pagecopy-observe: source+0xd0 is not an IOMemoryDescriptor - sample refused");
        return;
    }
    const uint64_t mdLen = md->getLength();
    PEERLOG("pagecopy-observe: source descriptor=%p class=%s length=%#llx preparationID=%#llx%s",
            md, md->getMetaClass()->getClassName(), (unsigned long long)mdLen,
            (unsigned long long)prep, prep == kIOPreparationIDUnprepared ? " (UNPREPARED - not read)" : "");
    if (prep == kIOPreparationIDUnprepared || mdLen < bytes) return;
    uint32_t head[16] = {}, source[16] = {}, destination[16] = {};
    const IOByteCount gotHead = md->readBytes(0, head, sizeof(head));
    const IOByteCount gotSource = md->readBytes(sampleOffset, source, sizeof(source));
    uint64_t readDwords = 0, nonzero = 0;
    uint32_t chunk[64];
    for (uint64_t o = 0; o + sizeof(chunk) <= bytes; o += sizeof(chunk)) {
        if (md->readBytes(o, chunk, sizeof(chunk)) != sizeof(chunk)) break;
        readDwords += 64;
        for (unsigned i = 0; i < 64; i++) if (chunk[i]) nonzero++;
    }
    const bool gotVram = navi48_vram_read_mm(dPhys, destination, 16);
    PEERLOG("pagecopy-observe: source readBytes head %llu/64 sample %llu/64; VRAM sample %s",
            (unsigned long long)gotHead, (unsigned long long)gotSource, gotVram ? "read" : "NOT read");
    if (gotHead == sizeof(head))
        for (unsigned j = 0; j < 16; j += 8)
            PEERLOG("pagecopy-observe: +%#x SOURCE %08x %08x %08x %08x %08x %08x %08x %08x",
                    j * 4, head[j], head[j+1], head[j+2], head[j+3], head[j+4], head[j+5], head[j+6], head[j+7]);
    if (gotSource == sizeof(source) && gotVram)
        for (unsigned j = 0; j < 16; j += 4)
            PEERLOG("pagecopy-observe: +%#x SOURCE %08x %08x %08x %08x ; VRAM %08x %08x %08x %08x",
                    (unsigned)sampleOffset + j * 4, source[j], source[j+1], source[j+2], source[j+3],
                    destination[j], destination[j+1], destination[j+2], destination[j+3]);
    PEERLOG("pagecopy-observe: source census: %llu of %llu dword(s) nonzero (resource %#llx bytes)",
            (unsigned long long)nonzero, (unsigned long long)readDwords, (unsigned long long)bytes);
}

#include "Navi48AccelPeerResidency.inc"

// ---------------------------------------------------------------------------
// Marking the accelerator "enabled"
// ---------------------------------------------------------------------------
//
// Every resource allocation Metal makes goes through
//
//   IOAccelSharedUserClient2::new_resource
//     IOGraphicsAccelerator2::acceleratorWaitEnabled()
//       loop { if (this->0xc78 & 2) break; waiting_for_fEnabled(lock, this); }
//
// and `waiting_for_fEnabled` is IOLockSleep(accel->0x88, accel, THREAD_UNINT) —
// uninterruptible, no timeout. Which is why the probe process could not even be
// killed.
//
// Bit 1 of 0xc78 is set by exactly one function, IOGraphicsAccelerator2::
// enableAccelerator(), and that has exactly two callers in the entire kext:
//
//   IOAccelDisplayMachine::display_mode_did_change(unsigned int)
//   IOAccelLegacyDisplayMachine::display_mode_did_change(unsigned int)
//
// **Apple's accelerator enables itself when a DISPLAY reports a mode change.**
// Nothing reports one here: RDNA4FB owns scanout and is not an Apple AMD
// framebuffer, and this peer deliberately drives no display. So fEnabled is
// never set and Metal blocks forever on its first allocation.
//
// The real path does, from display_mode_did_change:
//
//   accel->enableAccelerator();                     ; orb $0x2, 0xc78
//   IOLockWakeup(accel->0x88, /*event=*/accel, 0);
//
// which is reproduced here. enableAccelerator() also starts a hardware-progress
// timer when !(0xc92 & 8); that is skipped, and skipping it is if anything the
// safer half — it is the GPU-hang watchdog and we are not submitting work yet.
//
// THIS IS AN INSTRUMENT, like the stop() suppression. It tells the accelerator a
// display came up when none did, to find out what the next wall is. It must not
// survive into anything resembling a real driver; the honest fix is to give the
// accelerator a display machine that genuinely reports a mode.
static constexpr uintptr_t kAccelFlagsOff  = 0xc78;   // u32; bit 1 = fEnabled
static constexpr uintptr_t kAccelLockOff   = 0x88;    // IOLock*
static constexpr uint32_t  kAccelFEnabled  = 0x2;

static uint32_t gForcedEnables { 0 };

static void force_accelerator_enabled(void *accel) {
    if (!accel) return;
    auto *flags = reinterpret_cast<volatile uint32_t *>(
        reinterpret_cast<uint8_t *>(accel) + kAccelFlagsOff);
    IOLock *lock = *reinterpret_cast<IOLock **>(
        reinterpret_cast<uint8_t *>(accel) + kAccelLockOff);

    const uint32_t before = *flags;
    if (before & kAccelFEnabled) {
        PEERLOG("force-enable: accelerator already reports fEnabled (0xc78=%#x)", before);
        return;
    }
    *flags = before | kAccelFEnabled;
    __asm__ __volatile__("sfence" ::: "memory");
    gForcedEnables++;
    if (lock) {
        IOLockWakeup(lock, accel, /*oneThread=*/false);
        PEERLOG("force-enable #%u: 0xc78 %#x -> %#x, woke sleepers on lock %p "
                "(NO display reported a mode — this is an instrument)",
                gForcedEnables, before, *flags, lock);
    } else {
        PEERLOG("force-enable #%u: 0xc78 %#x -> %#x, but accel->0x88 is NULL so "
                "nothing could be woken", gForcedEnables, before, *flags);
    }
}

// Replicating the safe tail of AMDGraphicsAccelerator::powerUpHW()
// -----------------------------------------------------------------
// powerUpHW() is the one routine that arms Apple's memory system, and it is
// never called on this path. It cannot simply be called either: its third step
// is `hw->vtbl[0x208]()` — Navi21Hardware::powerUp — which descends to
// GFX10Hardware::initializeVmHardware and page-faults at CR2 = 0 on the register
// block our allocRegisters hook withholds, because those GFX10 memory-controller
// offsets are wrong on gfx12. Build 0.0.74 panicked exactly there, at
// powerUpHW+0x252, which is the instruction after that call.
//
// Everything AFTER that call is software, and that is what we replicate, in
// powerUpHW's own order:
//
//     hw->vtbl[0x208]()   powerUp                      <- SKIPPED (panics)
//     hw->vtbl[0x250]()   gate
//     memmgr->enableAllocations()                      hw_hook_enable_vram_allocations
//     reserveNDRVSpace()                               here
//     hw->vtbl[0x270]()   setMemoryAllocationsEnabled  hw_hook_enable_memory_allocations
//     createBltMgr()                                   here
//     ... 0x568 / 0x570 / 0x578, reduceVRAM()
//
// These two are NOT virtual, so there is no vtable slot to verify. The safety is
// the slide, which is derived from a function pointer Apple handed us in TTL
// initialize() rather than guessed, plus a kernel-range check.
static constexpr uint64_t kStaticReserveNDRVSpace = 0xbdc1810ULL;
static constexpr uint64_t kStaticCreateBltMgr     = 0xbdc19bcULL;

static uint8_t call_accel_fn(const char *what, uint64_t staticAddr, void *accel) {
    if (!accel) { PEERLOG("%s: no accelerator", what); return 0; }
    const uint64_t slide = gNavi48Ttl.x6000Slide();
    if (!slide) {
        PEERLOG("%s: AMDRadeonX6000 slide not known yet — SKIPPING", what);
        return 0;
    }
    const uint64_t addr = staticAddr + slide;
    if (addr < kKernelHalfBase) {
        PEERLOG("%s: computed address %#llx is not in the kernel half — REFUSING",
                what, (unsigned long long)addr);
        return 0;
    }
    typedef uint8_t (*Fn)(void *);
    const uint8_t r = reinterpret_cast<Fn>(addr)(accel);
    PEERLOG("%s() at %p (0x%llx + slide %#llx) -> %u", what, (void *)addr,
            (unsigned long long)staticAddr, (unsigned long long)slide, (unsigned)r);
    return r;
}

// ---------------------------------------------------------------------------
// MILESTONE 3 — the display-pairing keys
// ---------------------------------------------------------------------------
//
// IOKit's IOAccelFindAccelerator(framebuffer, &accel, &index) is what pairs a
// display's framebuffer with an accelerator, and run r40 measured it FAILING
// here with 0xe00002bc while both nodes sat on the same PCI function.
//
// That is not a policy refusal. CONFIRMED by disassembling
// _IOAccelFindAccelerator @ IOKit 0x7ff806c8c4ee (re/m3b/IOKit, extracted from
// the x86_64 dyld cache; nm -n names the symbol at exactly that address):
//
//   7ff806c8c53a  callq _IORegistryEntryCreateCFProperties  ; the FRAMEBUFFER's props
//   7ff806c8c571  leaq 0x39a31ae8(%rip),%rsi  ## 0x7ff8406be060 -> CFSTR("IOAccelTypes")
//   7ff806c8c57d  movl $0xe00002bc,%r15d      ; the value returned when that key is ABSENT
//   7ff806c8c586  je   0x7ff806c8c546         ; -> bail out with 0xe00002bc
//   7ff806c8c593  callq <CFStringGetCStringPtr>  ; the value is a C STRING
//   7ff806c8c5a6  callq _IORegistryEntryFromPath ; ... used as a REGISTRY PATH
//   7ff806c8c5b6  leaq 0x8f33d(%rip),%rsi     ## 0x7ff806d1b8fa = "IOAccelerator"
//   7ff806c8c5bf  callq _IOObjectConformsTo   ; the entry must BE an IOAccelerator
//   7ff806c8c5d0  leaq 0x39a31aa9(%rip),%rsi  ## 0x7ff8406be080 -> CFSTR("IOAccelIndex")
//   7ff806c8c5e4  movl $0x3,%esi              ; kCFNumberSInt32Type
//   7ff806c8c5f0  callq <CFNumberGetValue>    ; -> *pFramebufferIndex
//
// The two CFString constants were READ, not guessed: each __cfstring record's
// +0x10 word is its backing cstring pointer (chained fixup, target = raw &
// 0x3FFFFFFF, rebased onto the image), and both are 12 bytes long —
//   0x7ff8406be060 +0x10 -> 0x7ff806d1b8ed = "IOAccelTypes"
//   0x7ff8406be080 +0x10 -> 0x7ff806d1b908 = "IOAccelIndex"
// So r40's failure is a MISSING DICTIONARY KEY on the framebuffer, nothing more,
// and IOFBDependentID (which notes/MILESTONE3-DESIGN.md named) is not read here
// at all.
//
// Who normally writes those keys is NOT the framebuffer driver. CONFIRMED in
// IOAcceleratorFamily2: IOAccelDisplayPipe::init(IOGraphicsAccelerator2*,
// IOAccelDisplayMachine*, IOFramebuffer*, unsigned) @ 0x145cb2ac — the mangled
// symbol itself names the IOFramebuffer* argument, so the target is read rather
// than inferred — stamps all three onto that argument:
//
//   145cb2c7  movq %rcx,%r15       ; arg4 = the IOFramebuffer*
//   145cb328  movq %r15,%r12       ; ...which is what every setProperty targets
//   145cb4d5  callq *0x3d8(%rax)   ; a getPath-shaped call into a 0x200 buffer
//   145cb4e3  leaq ## 0x145e28c3 = "IOAccelTypes" ; %rdx = -0x230(%rbp), that buffer
//   145cb4f4  callq *0x270(%rax)   ; setProperty(key, const char *path)
//   145cb4fe  leaq ## 0x145e28d0 = "IOAccelIndex" ; %rdx = the pipe's index argument
//   145cb510  callq *0x280(%rax)   ; setProperty(key, value, 32 bits)
//   145cb51a  leaq ## 0x145e13bd = "IOAccelRevision" ; %edx = 2
//   145cb52e  callq *0x280(%rax)   ; setProperty(key, 2, 32 bits)
//
// Each of those three string addresses was read out of __TEXT,__cstring. The
// negative control is clean: Apple's own AMDRadeonX6000Framebuffer binary
// contains NONE of the three strings, while it does contain IOFBDependentID and
// IOFBDependentIndex — so these keys are never baked into a framebuffer driver;
// the accelerator's display pipe stamps them at pairing time. Our framebuffer
// has none because Apple's IOAccelDisplayMachine never claimed it.
//
// So this publishes what Apple's display pipe would have published.
// IOAccelRevision is included because Apple's code does set it, to 2, and the
// live accelerator nub already carries IOAccelRevision = 2 itself (r40).
//
// ORDERING, and it is the whole safety argument. Section 333 measured that on an
// armed boot every Metal client blocks in uninterruptible wait; a SUCCESSFUL
// pairing on such a boot is strictly WORSE than a failed one, because it would
// route the compositor onto an accelerator that cannot run its shaders. Doing
// this from kReqAccelStarted gives the right ordering by construction: Apple's
// accelerator cannot start, and so cannot announce itself here, until the
// exposure gate has published LoadAccelerator.
//
// OPT-IN. found WindowServer consults this lookup only when
// a WindowServer process initialises its displays, and P1 measured that login and logout do
// not restart it. So the stamp is inert on a normal boot and dangerous exactly when
// WindowServer crashes or is killed on an armed boot: the new process would put its own
// compositing, login window included, on a GPU that cannot run it. Default OFF; stamped only
// with navi48-display-pairing=1 or `accel pairing 1` sent before `fire`.
bool Navi48AccelPeer::publishDisplayPairingKeys() {
    if (!gPairingLock) {
        PEERLOG("pairing: no pairing lock (IOLockAlloc failed at start) — REFUSING (nothing written)");
        setProperty("Navi48,DisplayPairing", "refused: no pairing lock");
        return false;
    }
    IOLockLock(gPairingLock);
    const bool ok = publishDisplayPairingKeysLocked();
    IOLockUnlock(gPairingLock);
    return ok;
}

bool Navi48AccelPeer::publishDisplayPairingKeysLocked() {
    if (mPairingPublished) return true;

    if (!gPairingDecided) {
        uint32_t bootArg = 0;
        const bool present = PE_parse_boot_argn("navi48-display-pairing", &bootArg, sizeof(bootArg));
        gPairingSource  = n48_pairing_source(present ? 1 : 0, bootArg, gPairingRequest);
        gPairingDecided = true;
        PEERLOG("pairing: decision taken at accelerator start — %s (boot-arg %s%u, verb request %u)",
                n48_pairing_source_name(gPairingSource), present ? "present, value " : "absent ",
                present ? bootArg : 0, gPairingRequest);
    }
    if (!n48_pairing_source_stamps(gPairingSource)) {
        PEERLOG("pairing: NOT stamping — %s. The framebuffer keeps no IOAccelTypes, so "
                "IOAccelFindAccelerator returns 0xe00002bc (the r40 control) and a WindowServer "
                "that restarts on this armed boot cannot pair the display with this accelerator.",
                n48_pairing_source_name(gPairingSource));
        setProperty("Navi48,DisplayPairing", gPairingSource == kPairingSrcDefaultOff
                    ? "off: default (0.0.267 opt-in; navi48-display-pairing=1 or `accel pairing 1` before fire)"
                    : "off: disabled by boot-arg or verb");
        return false;
    }

    IOService *pci = getProvider();
    if (!pci) {
        PEERLOG("pairing: no provider — REFUSING (nothing written)");
        setProperty("Navi48,DisplayPairing", "refused: no provider");
        return false;
    }

    // The framebuffer is a DIRECT child of our own PCI function in the IOService
    // plane: r40 measured RDNA4FB's parent[0] as the IOPCIDevice regID
    // 0x1000002d5 that the accelerator also hangs off. Bounding the search to
    // our own provider is what keeps this from ever stamping some other GPU's
    // framebuffer. metaCast, never a class-name compare (the lesson the
    // accelerator search below already paid for).
    IOService *fb = nullptr;
    if (OSIterator *it = pci->getChildIterator(gIOServicePlane)) {
        while (OSObject *o = it->getNextObject()) {
            IOService *svc = OSDynamicCast(IOService, o);
            if (svc && svc->metaCast("IOFramebuffer")) { fb = svc; break; }
        }
        it->release();
    }
    if (!fb) {
        PEERLOG("pairing: no IOFramebuffer under our PCI function — REFUSING (nothing written)");
        setProperty("Navi48,DisplayPairing", "refused: no framebuffer under our PCI device");
        return false;
    }

    // The accelerator nub. serviceMatching() would only find REGISTERED
    // services and Apple's accelerator is still inside its own start() at this
    // moment, so walk the plane by class exactly as tryPatchAcceleratorStop
    // does. The class asked for is the one the CONSUMER checks — IOAccelerator,
    // per IOObjectConformsTo at 0x7ff806c8c5bf — not the AMD subclass, because
    // conforming to IOAccelerator is the actual precondition of the lookup.
    // It must also be OUR accelerator: the parent walk bounds it to this PCI
    // function, so a second GPU's nub could never be published here.
    IOService *accel = nullptr;
    if (IORegistryIterator *ri = IORegistryIterator::iterateOver(
            gIOServicePlane, kIORegistryIterateRecursively)) {
        while (IORegistryEntry *e = ri->getNextObject()) {
            if (!e->metaCast("IOAccelerator")) continue;
            IOService *svc = OSDynamicCast(IOService, e);
            if (!svc) continue;
            IORegistryEntry *p = svc->getParentEntry(gIOServicePlane);
            for (int hop = 0; p && hop < 8; hop++) {
                if (p == pci) { accel = svc; break; }
                p = p->getParentEntry(gIOServicePlane);
            }
            if (accel) break;
        }
        ri->release();
    }
    if (!accel) {
        PEERLOG("pairing: no IOAccelerator under our PCI function — nothing written. That is "
                "EXPECTED and correct on a boot whose exposure gate stayed shut.");
        setProperty("Navi48,DisplayPairing", "deferred: no accelerator nub under our PCI device");
        return false;
    }

    // The VALUE is a path computed now, never a registry ID: the accelerator
    // nub's ID changes every boot (0x1000006b3 on disp1, 0x1000006a3 on r40),
    // which is exactly why Apple's own code calls getPath here too.
    char path[512];
    int  len = (int)sizeof(path);
    if (!accel->getPath(path, &len, gIOServicePlane)) {
        PEERLOG("pairing: getPath failed for accelerator %p — REFUSING (nothing written)", accel);
        setProperty("Navi48,DisplayPairing", "refused: getPath failed");
        return false;
    }

    fb->setProperty("IOAccelTypes",    path);
    fb->setProperty("IOAccelIndex",    (unsigned long long)0, 32);
    fb->setProperty("IOAccelRevision", (unsigned long long)2, 32);

    // Read the string back off the node we just wrote, so the log records what
    // the registry HOLDS and not merely what we passed (rule 41).
    const char *back = nullptr;
    if (OSString *s = OSDynamicCast(OSString, fb->getProperty("IOAccelTypes")))
        back = s->getCStringNoCopy();
    const bool ok = back && strncmp(back, path, sizeof(path)) == 0;

    mPairingPublished = true;
    // Remember exactly what we wrote, so `pairing 2` withdraws only OUR keys (identity check
    // on the path read back) and never a value some other writer put there since.
    if (mPairedFb) mPairedFb->release();
    fb->retain();
    mPairedFb = fb;
    strlcpy(mPairedPath, path, sizeof(mPairedPath));
    PEERLOG("pairing: STAMPED framebuffer %s (class %s) with IOAccelTypes=\"%s\", "
            "IOAccelIndex=0, IOAccelRevision=2 — the three properties "
            "IOAccelFindAccelerator reads (IOKit 0x7ff806c8c4ee). Accelerator %p class %s. "
            "Read-back %s. r40 measured this same lookup returning 0xe00002bc with "
            "IOAccelTypes absent.",
            fb->getName(), fb->getMetaClass()->getClassName(), path,
            accel, accel->getMetaClass()->getClassName(),
            ok ? "MATCHES" : (back ? "DIFFERS - the registry holds something else" : "MISSING"));
    setProperty("Navi48,DisplayPairing", ok
                ? "stamped: IOAccelTypes/IOAccelIndex/IOAccelRevision on the framebuffer, read back"
                : "stamped: read-back did NOT match");
    return ok;
}

// Remove the three keys we stamped, under the pairing lock. Returns 0
// when they are gone and read back absent, else a reason: 1 nothing of ours is stamped,
// 2 IOAccelTypes on the node no longer equals the path we wrote (not ours to remove —
// REFUSED, nothing removed), 3 a key is still present after removal. Registry edits only:
// no hardware, no Apple object. It cannot un-pair a WindowServer that already paired (:
// the choice is stored per display at WindowServer's display initialisation); it stops the
// NEXT WindowServer process from pairing.
uint32_t Navi48AccelPeer::withdrawDisplayPairingKeysLocked() {
    if (!mPairingPublished || !mPairedFb) return 1;
    OSString *cur = OSDynamicCast(OSString, mPairedFb->getProperty("IOAccelTypes"));
    if (!cur || strncmp(cur->getCStringNoCopy(), mPairedPath, sizeof(mPairedPath)) != 0) {
        PEERLOG("pairing: withdraw REFUSED — %s's IOAccelTypes is %s, not the path we stamped "
                "(\"%s\"); removing nothing", mPairedFb->getName(),
                cur ? "a DIFFERENT value" : "ABSENT", mPairedPath);
        return 2;
    }
    mPairedFb->removeProperty("IOAccelTypes");
    mPairedFb->removeProperty("IOAccelIndex");
    mPairedFb->removeProperty("IOAccelRevision");
    const bool gone = !mPairedFb->getProperty("IOAccelTypes") &&
                      !mPairedFb->getProperty("IOAccelIndex") &&
                      !mPairedFb->getProperty("IOAccelRevision");
    PEERLOG("pairing: WITHDRAWN from %s — IOAccelTypes/IOAccelIndex/IOAccelRevision removed; "
            "read-back %s. A WindowServer that already paired keeps its choice; the next "
            "one to initialise its displays will not find this accelerator.",
            mPairedFb->getName(), gone ? "ALL ABSENT" : "a key is STILL PRESENT");
    if (!gone) return 3;
    gPairingWithdrawn = true;
    mPairedFb->release();
    mPairedFb = nullptr;
    setProperty("Navi48,DisplayPairing", "withdrawn: keys removed by `accel pairing 2`, read back absent");
    return 0;
}

// 0.0.267, action 57 `pairing [1|2]`. See the declaration in Navi48Ttl.hpp.
uint32_t navi48_pairing_control(uint64_t arg, uint64_t *out, unsigned count) {
    if (gPairingLock) IOLockLock(gPairingLock);
    Navi48AccelPeer *peer = gPeer;
    const bool stamped = peer && peer->pairingStamped();
    const uint32_t verdict = n48_pairing_verb_verdict(arg, gPairingDecided ? 1 : 0,
                                                      stamped ? 1 : 0, gPairingWithdrawn ? 1 : 0);
    uint32_t withdrawReason = 0;
    switch (verdict) {
    case kPairingVerdictEnabled:  gPairingRequest = kPairingReqEnable;  break;
    case kPairingVerdictDisabled: gPairingRequest = kPairingReqDisable; break;
    case kPairingVerdictWithdraw:
        withdrawReason = peer->withdrawDisplayPairingKeysLocked();
        if (withdrawReason == 0) gPairingRequest = kPairingReqDisable;
        break;
    default: break;
    }
    uint32_t bootArg = 0;
    const bool present = PE_parse_boot_argn("navi48-display-pairing", &bootArg, sizeof(bootArg));
    uint64_t v[10] = {
        verdict, gPairingRequest, present ? 1u : 0u, present ? bootArg : 0u,
        gPairingDecided ? 1u : 0u, gPairingSource,
        (peer && peer->pairingStamped()) ? 1u : 0u, gPairingWithdrawn ? 1u : 0u,
        withdrawReason, peer ? 1u : 0u,
    };
    if (gPairingLock) IOLockUnlock(gPairingLock);
    if (out)
        for (unsigned i = 0; i < count && i < 10; i++) out[i] = v[i];
    return verdict;
}

IOReturn Navi48AccelPeer::handleSpecialAMDKey(uint32_t type, void *p2, void *p3, void *p4) {
    switch (type) {

    // GraphicsAccelerator::start()'s final gate. See kReqAccelStarted.
    case kReqAccelStarted:
        PEERLOG("  -> accelerator announcing itself (accel=%p); returning SUCCESS "
                "— this is the gate start() gives up on", p2);
        // p2 IS the accelerator (it passes its own `this`), and start() is
        // finished by the time it asks. Exactly the moment to mark it enabled.
        force_accelerator_enabled(p2);
        // Forcing the bit is not the whole of what the real enable path does.
        // It also has to turn memory allocations on across the hardware layer,
        // which is what populates AMDHWVMM::0x28 — without it the first command
        // buffer faults in endVMPTUpdate.
        // Order matters, and it is not arbitrary: setVirtualSpaceReady() carves
        // the 68 MiB page-table region out of reserved VRAM and writes where it
        // landed into AMDHWVMM::0x50; setMemoryAllocationsEnabled() then reserves
        // that address and builds the page-table block allocators on top of it.
        // Calling only the second one asks to reserve VRAM at address 0, which is
        // refused — measured with DTrace, see AppleHardwareHook.cpp.
        // Apple does all of this in ONE function, and measurement showed that
        // function never runs here:
        //
        //   AMDGraphicsAccelerator::powerUpHW()      (non-virtual, 0xbdc132a)
        //       ... "Virtual space is ready" ...
        //       if (!hw->vtbl[0x208]()) fail
        //       if (!hw->vtbl[0x250]()) fail
        //       if (!memoryManager->enableAllocations()) fail    <-- accel->0x1a48
        //       if (!reserveNDRVSpace()) fail
        //       hw->setVirtualSpaceReady(1) / setMemoryAllocationsEnabled(1) ...
        //
        // enableAllocations() is what hands the two VRAM arenas to the memory
        // manager's allocators. Traced across an entire accelerator start, it is
        // never called once — so every AMDHWMemory::reserve() fails no matter how
        // correct its arguments are, which is exactly what we measured after
        // fixing the arena tops and the page-table base.
        //
        // So stop reimplementing the tail of powerUpHW() one vtable poke at a
        // time and call it. It is not virtual, so it is reached through the
        // AMDRadeonX6000 load slide we already recover from a callback pointer
        // Apple hands us in TTL initialize().
        // The order is Apple's own, taken from powerUpHW(). See the note above
        // call_accel_fn for why each piece is done separately.
        n48::hw_hook_enable_vram_allocations();         // arenas -> allocators
        call_accel_fn("reserveNDRVSpace", kStaticReserveNDRVSpace, p2);
        n48::hw_hook_set_virtual_space_ready(false);    // seeds the VRAM watermarks
        n48::hw_hook_set_virtual_space_ready(true);     // carves the 68 MiB page tables
        n48::hw_hook_enable_memory_allocations(true);   // builds the VM block allocators
        // The AMDHWGart (Hardware+0x378) exists only after the cascade above —
        // set_virtual_space_ready dispatches through it, so by here it is live.
        // Installing the GART mirror at install_hardware_hooks was too early
        // (0x378 was NULL and the hook refused). Opt-in, navi48-mirror-gart=1.
        n48::hw_hook_mirror_apple_gart();               // mirror Apple's GART -> our PTEs
        // createBltMgr() sets accel->0x1a60. Without it AMDAccelResource::pageon
        // dereferences NULL at +0x133 the moment anything is made resident —
        // measured, 0.0.75 panicked exactly there.
        call_accel_fn("createBltMgr", kStaticCreateBltMgr, p2);
        // MILESTONE 3 step 3: this callback is Apple's own "I have
        // started" announcement, sent from GraphicsAccelerator::start() as the
        // last thing before it decides whether it started - which is exactly the
        // TTL plateau rule 15 says to wait for, and therefore the right moment to
        // run the accelerator-start sequence ourselves. It starts a kernel thread
        // and returns immediately: pm4powerup blocks for 5 s and must never stall
        // a callback Apple is waiting on. Inert unless navi48-boot-chain bit 0.
        // MILESTONE 3: the display-pairing keys. This callback is the
        // first moment the accelerator nub exists, and it can only be reached
        // behind the exposure gate — see publishDisplayPairingKeys() for why
        // that ordering is the whole safety argument. Done BEFORE arming the
        // boot chain so it cannot be affected by the chain's own thread.
        publishDisplayPairingKeys();
        n48::hw_hook_boot_chain_arm();
        return kIOReturnSuccess;

    // Hardware::isDeviceValid(). param2 points at an int the caller zeroed.
    //
    // ANSWERING 0 HERE IS FATAL, and not in an obvious way: on return the
    // accelerator does
    //     if (handled || *param2 == 0) this->invalidateDevice();
    // so leaving the int at 0 tears the device down. The caller's own fallback
    // path (used when the platform function FAILS) sets it to 1 after confirming
    // the PCI vendor ID reads back, which is what 1 means: the device is there.
    case kReqIsDeviceValid:
        if (p2) *reinterpret_cast<uint32_t *>(p2) = 1;
        // PEER REPLY THROTTLE: this reply line was 10,839 of the log's
        // 10,880 lines. 0.0.173 throttled the REQUEST line and missed this one,
        // so the 512 KiB buffer still hit capacity mid-powerUp and dropped the
        // pm4-powerup outcome - four runs in a row. Gate it on the same counter
        // so request and reply stay in step.
        if (mRequests <= 4 || (mRequests & 0xFFF) == 0)
            PEERLOG("  -> device is valid (*p2 = 1)");
        return kIOReturnSuccess;

    // Power features we do control, but through our own bring-up kext rather
    // than through Apple's framebuffer. Report "not supported" for now so the
    // accelerator does not try to drive them; wiring them to the real SMU path
    // is a later step once the start sequence completes.
    //: AccelChannel::resetHardwareAndReplay() brackets a GPU reset with
    // this request - *p2 = 1 on entry, 0 in the shared tail. Apple never TESTS our
    // return value (: no test follows either sendRequestToController call), so
    // answering success is not by itself the fix; the reset outcome is decided by
    // AMDHardware::resetHardware() reached through iface vtbl[0x3a8]. But leaving a
    // request Apple explicitly brackets falling through to "unhandled" is wrong on
    // its face, and it muddies every log we read. Acknowledge it.
    case kReqResetAndReplay:
        // RULE E1's reset evidence. Counted BEFORE the log line so a truncated or dropped log
        // line cannot lose the count - the twelfth of our own strings to mislead was a truncated verdict.
        gPeerResetReplayKeys++;
        PEERLOG("  -> reset-hardware-and-replay bracket (*p2=%u); acknowledging. "
                "NOTE: the reset outcome is decided by AMDHardware::resetHardware(), "
                "not by this reply",
                p2 ? *reinterpret_cast<uint32_t *>(p2) : 0u);
        return kIOReturnSuccess;

    case kReqGfxOff:
    case kReqDfCstate:
        PEERLOG("  -> reporting unsupported (we manage this in the bring-up kext)");
        return kIOReturnUnsupported;

    default:
        PEERLOG("  -> unhandled request type; returning unsupported");
        return kIOReturnUnsupported;
    }
}

// =====================================================================================================
// MILESTONE 4 ROUTE c' WALL 3: the per-surface externalMethod hook.
//
// Apple's AMD surface does not override externalMethod: AMD surface vtable slot 0x850 holds raw
// 0x400000545b8822 = IOAccelSurface::externalMethod 0x145b8822, whose selector-10 arm returns success having
// done nothing for any surface that is not an IOAccelLegacySurface (145b8964: 0f 84 c7 01 00 00 -> 145b8b31).
// So the hook goes on the SURFACE, per instance, installed where the accelerator mints one:
// AMDRadeonX6000_AMDGraphicsAccelerator::newSurface (accelerator slot 0xa30 = 326, 0xbdc22b6: `new` 0x1358 bytes,
// C1 constructor, no argument). The accelerator already runs on our per-instance vtable copy (gAccelVt, the stop()
// patch), so installing is one slot store into our own table.
//
// Guards, all from live memory minus the slide (rule 54), the slide itself taken from TWO anchors of the
// accelerator's own table: slot 184 = start 0xbdbddc2 must give a page-aligned slide, and slot 326 must then read
// exactly newSurface 0xbdc22b6. The first surface minted must carry, minus that SAME slide, AMD surface D1 0xbde0b02
// at slot 0, IOAccelSurface::externalMethod 0x145b8822 at slot 266 and IOAccelSurface::set_id_mode 0x145b7816 at
// slot 321 - the last two are IOAcceleratorFamily2 addresses, so this also proves the two kexts share one slide
// before anything of ours runs on a surface. Every surface after it is patched only if its vtable pointer is that
// same class table; anything else is counted and left alone. ONE shared copy of the 330-slot table (no per-surface
// allocation, nothing to free).
//
// The hook calls Apple's externalMethod unchanged for every selector and returns its result. Mode 1 (log-only)
// reads fields; mode 3 additionally, after a successful selector 10, copies the flushed surface's buffer into the
// scanout through navi48_scanout_copy_vram, which refuses until the positive control passed.
// =====================================================================================================
static constexpr uintptr_t kStaticAccelStart     = 0x0bdbddc2ULL;  // accelerator slot 184 (tryPatchAcceleratorStop)
static constexpr uintptr_t kStaticNewSurface     = 0x0bdc22b6ULL;  // accelerator slot 326 (byte 0xa30)
static constexpr unsigned  kAccelNewSurfaceSlot  = 326;
static constexpr unsigned  kAccelStartSlot       = 184;
static constexpr uintptr_t kStaticSurfD1         = 0x0bde0b02ULL;  // AMD surface slot 0
static constexpr uintptr_t kStaticSurfExtMethod  = 0x145b8822ULL;  // IOAccelSurface::externalMethod, slot 266
static constexpr uintptr_t kStaticSurfSetIdMode  = 0x145b7816ULL;  // IOAccelSurface::set_id_mode, slot 321
static constexpr unsigned  kSurfVtableSlots      = 330;            // __ZTV30...AMDAccelSurface 0xbf1b260..0xbf1bcc0
static constexpr unsigned  kSurfExtMethodSlot    = 266;
static constexpr unsigned  kSurfSetIdModeSlot    = 321;
// WHOLE FRAMES at (0,0), clipped by the plan to the scanout; flush4's band was rows 300-427. Surfaces
// smaller than 640x480 are not copied (a cursor-sized surface over the top-left corner would say nothing about the frame).
static constexpr uint32_t  kFlushCopyDstY        = 0;
static constexpr uint32_t  kFlushCopyRows        = 1080;   // 0.0.514 B4: the FALLBACK; the live Console,Height clamps first
static constexpr uint32_t  kFlushCopyMinW        = 640, kFlushCopyMinH = 480;
static constexpr uint32_t  kFlushCopyLogBudget   = 12, kFlushCopyFailLogBudget = 24, kFlushSel10Budget = 8;

typedef void    *(*NewSurfaceFn)(void *);
typedef IOReturn (*SurfExtFn)(void *, uint32_t, IOExternalMethodArguments *, IOExternalMethodDispatch *, OSObject *, void *);

static IOLock      *gFlushLock { nullptr };
static uint32_t     gFlushMode { 0 };          // bit0 log, bit1 copy
static uint32_t     gFlushInstalled { 0 };     // 1 once newSurface is ours
static uintptr_t    gFlushSlide { 0 };
static NewSurfaceFn gOrigNewSurface { nullptr };
static void       **gSurfOrigVt { nullptr };
static void       **gSurfCopyVt { nullptr };
static SurfExtFn    gOrigSurfExt { nullptr };
static uint32_t     gSurfMinted { 0 }, gSurfPatched { 0 }, gSurfForeign { 0 }, gSurfGuardRefused { 0 };
static uint32_t     gSel7 { 0 }, gSel7Bad { 0 }, gSelShape { 0 }, gSelLock { 0 }, gSelUnlock { 0 };
static uint32_t     gFlushCalls { 0 }, gFlushBad { 0 }, gFlushCopyOk { 0 }, gFlushCopyRefused { 0 };
static uint32_t     gFlushLastCopySt { 0 }, gFlushLastPlan { 0 }, gFlushLastId { 0 }, gFlushLastFbCount { 0 };
static uint32_t     gFlushLogLines { 0 }, gFlushDetailLines { 0 }, gFlushLogDropped { 0 };
static uint32_t     gFlushCopyLogs { 0 }, gFlushCopyFailLogs { 0 }, gFlushCopySmall { 0 }, gFlushSel10Lines { 0 };   // 0.0.278
// Set by the 2D-context method stubs below; once WindowServer's sync has returned, its next surface calls
// are logged whatever the shared budget, so the report can say what the present does after the sync.
static uint64_t     g2dWsFinishReturns { 0 };
static uint32_t     g2dPostFinishSurfaceLines { 0 };
static constexpr uint32_t k2dPostFinishSurfaceBudget = 48;
static constexpr uint32_t kFlushLogBudget = 64, kFlushDetailBudget = 8;

static bool flush_kptr(const void *p) { return reinterpret_cast<uintptr_t>(p) >= kKernelHalfBase; }

static const char *flush_class(const void *obj) {
    if (!flush_kptr(obj)) return "(not a kernel pointer)";
    const OSMetaClass *m = static_cast<const OSObject *>(obj)->getMetaClass();
    const char *n = m ? m->getClassName() : nullptr;
    return n ? n : "(no class)";
}

static const char *flush_selector_name(uint32_t sel) {
    switch (sel) {
    case 0: return "ReadLockWithOptions"; case 1: return "ReadUnlockWithOptions";
    case 3: return "WriteLockWithOptions"; case 4: return "WriteUnlockWithOptions";
    case 5: return "ReadSurface"; case 7: return "create/set_id_mode"; case 8: return "SetSurfaceScale";
    case 9: return "SetSurfaceFramebufferShape"; case 10: return "FlushSurfaceOnFramebuffers";
    case 11: return "QueryLock"; case 12: return "ReadLock"; case 13: return "ReadUnlock";
    case 14: return "WriteLock"; case 15: return "WriteUnlock"; case 16: return "SurfaceControl";
    case 17: return "SetSurfaceFramebufferShapeWithBacking"; default: return "?";
    }
}

// Everything the flush can tell us about the surface, its buffers and the adopted framebuffers. Reads only.
// Returns the VidMemory physical offset and length of buffer 0 through the out-params when it is resolvable.
static bool flush_describe(void *surf, bool log, uint64_t *physOut, uint64_t *lenOut, uint32_t *wOut, uint32_t *hOut,
                           IOMemoryDescriptor **backingOut) {
    *physOut = 0; *lenOut = 0; *wOut = 0; *hOut = 0; *backingOut = nullptr;
    const char *s = static_cast<const char *>(surf);
    void *accel = *reinterpret_cast<void *const *>(s + 0x12c8);
    const uint32_t id = *reinterpret_cast<const uint32_t *>(s + 0x1168);
    const uint64_t mode = *reinterpret_cast<const uint64_t *>(s + 0x11b0);
    gFlushLastId = id;
    if (log)
        PEERLOG("flush-hook: surface %p class %s id %#x mode %#llx accelerator %p (%s)", surf, flush_class(surf), id,
                (unsigned long long)mode, accel, accel == gAccelObj ? "OURS" : "NOT the patched accelerator");
    if (accel != gAccelObj) return false;
    // The adopted framebuffers: accel+0x378 display machine, dm+0x108 count, dm+0x88[i] pipe, pipe+0x98 fb
    // (IOAccelDisplayMachine::getFramebufferCount 0x1458fe92, getIOFramebuffer 0x1458ffc6, pipe getFramebuffer
    // 0x145cc078), accel+0x180/+0x188/+0x190 the VRAM descriptor, map and kernel VA (find_vram_descriptor).
    {
        const char *a = static_cast<const char *>(accel);
        void *dm = *reinterpret_cast<void *const *>(a + 0x378);
        uint32_t n = flush_kptr(dm) ? *reinterpret_cast<const uint32_t *>(static_cast<const char *>(dm) + 0x108) : 0;
        gFlushLastFbCount = n;
        if (log) {
            PEERLOG("flush-hook: accelerator display machine %p (%s) holds %u framebuffer(s); VRAM descriptor %p (%s) map %p "
                    "kernel VA %#llx", dm, flush_class(dm), n, *reinterpret_cast<void *const *>(a + 0x180),
                    flush_class(*reinterpret_cast<void *const *>(a + 0x180)), *reinterpret_cast<void *const *>(a + 0x188),
                    (unsigned long long)*reinterpret_cast<const uint64_t *>(a + 0x190));
            for (uint32_t i = 0; flush_kptr(dm) && i < n && i < 4; i++) {
                void *pipe = *reinterpret_cast<void *const *>(static_cast<const char *>(dm) + 0x88 + 8 * i);
                void *fb = flush_kptr(pipe) ? *reinterpret_cast<void *const *>(static_cast<const char *>(pipe) + 0x98) : nullptr;
                PEERLOG("flush-hook:   framebuffer[%u] pipe %p (%s) framebuffer %p (%s)", i, pipe, flush_class(pipe), fb,
                        flush_class(fb));
            }
        }
    }
    bool resolved = false;
    for (unsigned idx = 0; idx < 13; idx++) {
        void *res = *reinterpret_cast<void *const *>(s + 0x11c0 + 8 * idx);
        if (!res) continue;
        if (!flush_kptr(res)) { if (log) PEERLOG("flush-hook:   buffer[%u] %p is not a kernel pointer", idx, res); continue; }
        const char *r = static_cast<const char *>(res);
        const uint32_t w = *reinterpret_cast<const uint16_t *>(r + 0xb0), h = *reinterpret_cast<const uint16_t *>(r + 0xb2);
        void *mem = *reinterpret_cast<void *const *>(r + 0x88);
        uint64_t phys = 0, span = 0, mlen = 0;
        const char *mcls = flush_class(mem);
        bool physOk = false;
        if (flush_kptr(mem) && !strcmp(mcls, "AMDRadeonX6000_AMDAccelVidMemory")) {
            mlen = *reinterpret_cast<const uint64_t *>(static_cast<const char *>(mem) + 0x40);
            void **mvt = *reinterpret_cast<void ***>(mem);
            const uintptr_t fn = flush_kptr(mvt) ? reinterpret_cast<uintptr_t>(mvt[0x158 / 8]) : 0;
            if (gFlushSlide && fn == gFlushSlide + kStaticVidSegment) {
                phys = reinterpret_cast<PhysSegmentFn>(fn)(mem, 0, &span);
                physOk = phys != 0 && span >= mlen;
            } else if (log) {
                PEERLOG("flush-hook:   buffer[%u] VidMemory getPhysicalSegment slot %p is not 0xbdf6c3e + slide %#lx - "
                        "NOT called", idx, (void *)fn, (unsigned long)gFlushSlide);
            }
        }
        if (log)
            PEERLOG("flush-hook:   buffer[%u] %p class %s flags+0xe %#x type+0x14 %#x %ux%u gpuOffset+0xf8 %#llx bytes+0x230 "
                    "%#llx memory %p class %s length %#llx VRAM offset %#llx span %#llx%s", idx, res, flush_class(res),
                    *reinterpret_cast<const uint8_t *>(r + 0xe), *reinterpret_cast<const uint8_t *>(r + 0x14), w, h,
                    (unsigned long long)*reinterpret_cast<const uint64_t *>(r + 0xf8),
                    (unsigned long long)*reinterpret_cast<const uint64_t *>(r + 0x230), mem, mcls,
                    (unsigned long long)mlen, (unsigned long long)phys, (unsigned long long)span,
                    physOk ? "" : " (no contiguous VRAM segment resolved)");
        if (idx == 0) { *wOut = w; *hOut = h; }
        if (idx == 0 && physOk) { *physOut = phys; *lenOut = mlen; resolved = true; }
        // The system-memory backing, +0x80 (IOAccelResource2::lockForCPUAccess maps it,
        // 0x145a81ef: movq 0x80(%rbx),%rdi -> IOAccelSysMemory::lockForCPUAccess), and its descriptor at +0xd0.
        if (idx == 0) {
            void *sm = *reinterpret_cast<void *const *>(r + 0x80);
            const char *scls = flush_class(sm);
            uint64_t prep = kIOPreparationIDUnprepared;
            IOMemoryDescriptor *md = nullptr;
            if (flush_kptr(sm) && (!strcmp(scls, "IOAccelSysMemory") || !strcmp(scls, "AMDRadeonX6000_AMDAccelSysMemory")))
                md = backing_descriptor(sm, &prep);
            // An unprepared backing is used too; the staged copy prepares and completes it.
            if (md) *backingOut = md;
            if (log)
                PEERLOG("flush-hook:   buffer[0] backing +0x80 %p class %s descriptor %p (%s) length %#llx preparationID %#llx%s",
                        sm, scls, md, md ? md->getMetaClass()->getClassName() : "none",
                        (unsigned long long)(md ? md->getLength() : 0), (unsigned long long)prep,
                        md && prep == kIOPreparationIDUnprepared ? " (unprepared: the staged copy will prepare it)" : "");
        }
    }
    return resolved;
}

// Every refused surface create (selector 7) and shape (9, 17) is counted by its FIRST failing check,
// replicated from the bytes, and logged with the process and the three properties CoreDisplay's mapped-display surfaces
// carry (rule 90) - id < 256, mode bits 0x400/0x800, shape option 0x4000 - so the prediction is settled live.
// set_id_mode 0x145b7816 order: bad bits 0xff8073c0 (145b7824), both 0x400 and 0x800 (145b7939), windowed 0x20 (145b79a4),
// id > 0xff (145b79ef); anything else is lock/already-has-id/incompatible. set_shape_backing_length_ext 0x145b8b6c: frame
// buffer index < count (145b8bad), windowed bit (145b8e46), option 0x4000 or surface mode 0xc00 (145b8f4b-145b8f71).
static uint32_t gRej7 { 0 }, gRej7BadBits { 0 }, gRej7FrontBack { 0 }, gRej7NoWin { 0 }, gRej7IdLow { 0 }, gRej7Other { 0 };
static uint32_t gRejShape { 0 }, gRejShapeFb { 0 }, gRejShapeNoWin { 0 }, gRejShape4000 { 0 }, gRejShapeForce { 0 },
                gRejShapeOther { 0 };
static uint32_t gSel7OkWs { 0 }, gRejWs { 0 }, gRejLines { 0 };
static constexpr uint32_t kRejLogBudget = 32, kRejSampleEvery = 64;

static void flush_note_rejection(void *self, uint32_t selector, IOExternalMethodArguments *args, IOReturn kr) {
    char nm[32] = { 0 };
    proc_selfname(nm, (int)sizeof(nm));
    const bool ws = !strncmp(nm, "WindowServer", sizeof(nm));
    uint64_t s0 = 0, s1 = 0;
    const uint32_t nsc = args ? args->scalarInputCount : 0;
    if (nsc > 0) s0 = args->scalarInput[0];
    if (nsc > 1) s1 = args->scalarInput[1];
    const char *s = static_cast<const char *>(self);
    const char *why = "other";
    uint64_t id = 0, mode = 0, opts = 0, fbi = 0;
    uint32_t fbCount = 0;
    uint32_t n = 0;
    if (selector == 7) {
        id = s0; mode = s1;
        n = ++gRej7;
        if (mode & 0xff8073c0ull) { why = "mode has bad bits (mask 0xff8073c0)"; gRej7BadBits++; }
        else if ((mode & 0xc00ull) == 0xc00ull) { why = "mode forces front AND back (0xc00)"; gRej7FrontBack++; }
        else if (!(mode & 0x20ull)) { why = "mode lacks the windowed bit 0x20"; gRej7NoWin++; }
        else if (id <= 0xffull) { why = "id < 256 (assembly surfaces for display updates not supported)"; gRej7IdLow++; }
        else { gRej7Other++; }
    } else {
        opts = s0; fbi = s1;
        id = *reinterpret_cast<const uint32_t *>(s + 0x1168);
        mode = *reinterpret_cast<const uint32_t *>(s + 0x11b0);
        void *dm = *reinterpret_cast<void *const *>(s + 0x12d0);
        fbCount = flush_kptr(dm) ? *reinterpret_cast<const uint32_t *>(static_cast<const char *>(dm) + 0x108) : 0;
        n = ++gRejShape;
        if (fbi >= fbCount) { why = "framebuffer index >= display machine count"; gRejShapeFb++; }
        else if (!(mode & 0x20ull)) { why = "surface mode lacks the windowed bit"; gRejShapeNoWin++; }
        else if (opts & 0x4000ull) { why = "shape option 0x4000"; gRejShape4000++; }
        else if (mode & 0xc00ull) { why = "surface mode forces front/back (0x400/0x800)"; gRejShapeForce++; }
        else { gRejShapeOther++; }
    }
    if (ws) gRejWs++;
    const uint32_t total = gRej7 + gRejShape;
    if (gRejLines < kRejLogBudget || (total % kRejSampleEvery) == 0) {
        gRejLines++;
        PEERLOG("flush-hook: REFUSED%s selector %u (%s) #%u from pid %d (%s)%s: kr %#x, first failing check: %s | id %#llx (%s 256), "
                "mode %#llx (0x400 %s, 0x800 %s, 0x8000 %s), shape options %#llx (0x4000 %s), fb index %llu of %u",
                gRejLines > kRejLogBudget ? " (SAMPLE)" : "", selector, flush_selector_name(selector), n, proc_selfpid(), nm,
                ws ? " [WS]" : "", kr, why, (unsigned long long)id, id <= 0xff ? "BELOW" : "at or above",
                (unsigned long long)mode, (mode & 0x400) ? "SET" : "clear", (mode & 0x800) ? "SET" : "clear",
                (mode & 0x8000) ? "SET" : "clear", (unsigned long long)opts, (opts & 0x4000) ? "SET" : "clear",
                (unsigned long long)fbi, fbCount);
    }
}

static IOReturn hook_surface_ext(void *self, uint32_t selector, IOExternalMethodArguments *args,
                                 IOExternalMethodDispatch *disp, OSObject *target, void *ref) {
    const uint32_t mode = gFlushMode;
    const bool log = (mode & 1u) != 0;
    uint64_t s0 = 0, s1 = 0;
    uint32_t nsc = 0;
    if (args) { nsc = args->scalarInputCount; if (nsc > 0) s0 = args->scalarInput[0]; if (nsc > 1) s1 = args->scalarInput[1]; }
    const bool interesting = selector == 7 || selector == 9 || selector == 17 || selector == 10 ||
                             selector == 0 || selector == 3 || selector == 12 || selector == 14 ||
                             selector == 1 || selector == 4 || selector == 13 || selector == 15;
    IOReturn kr = gOrigSurfExt ? gOrigSurfExt(self, selector, args, disp, target, ref) : kIOReturnUnsupported;
    switch (selector) {
    case 7: {
        gSel7++;
        if (kr) gSel7Bad++;
        if (!kr) { char pn[32] = { 0 }; proc_selfname(pn, (int)sizeof(pn)); if (!strncmp(pn, "WindowServer", sizeof(pn))) gSel7OkWs++; }
        break;
    }
    case 9: case 17: gSelShape++; break;
    case 0: case 3: case 12: case 14: gSelLock++; break;
    case 1: case 4: case 13: case 15: gSelUnlock++; break;
    case 10: gFlushCalls++; if (kr) gFlushBad++; break;
    default: break;
    }
    if (kr != kIOReturnSuccess && (selector == 7 || selector == 9 || selector == 17)) flush_note_rejection(self, selector, args, kr);
    // The first flushes are logged whatever the shared budget, which creates and locks can spend first.
    if (g2dWsFinishReturns && g2dPostFinishSurfaceLines < k2dPostFinishSurfaceBudget) {
        char pn[32] = { 0 };
        proc_selfname(pn, (int)sizeof(pn));
        if (!strncmp(pn, "WindowServer", sizeof(pn))) {
            g2dPostFinishSurfaceLines++;
            PEERLOG("flush-hook: AFTER A SYNC RETURNED (%u of %u): surface %p selector %u (%s) from WindowServer pid %d: scalars %u [%#llx, %#llx] -> kr %#x",
                    g2dPostFinishSurfaceLines, k2dPostFinishSurfaceBudget, self, selector, flush_selector_name(selector), proc_selfpid(), nsc,
                    (unsigned long long)s0, (unsigned long long)s1, kr);
        }
    }
    const bool sel10Line = log && selector == 10 && gFlushSel10Lines < kFlushSel10Budget && gFlushLogLines >= kFlushLogBudget;
    if (sel10Line) {
        gFlushSel10Lines++;
        char nm[32] = { 0 };
        proc_selfname(nm, (int)sizeof(nm));
        PEERLOG("flush-hook: FLUSH (selector 10, own budget %u of %u) on surface %p from pid %d (%s): scalars %u [%#llx, %#llx] -> kr %#x",
                gFlushSel10Lines, kFlushSel10Budget, self, proc_selfpid(), nm, nsc, (unsigned long long)s0, (unsigned long long)s1, kr);
    }
    if (log && interesting) {
        if (gFlushLogLines < kFlushLogBudget) {
            gFlushLogLines++;
            char nm[32] = { 0 };
            proc_selfname(nm, (int)sizeof(nm));
            const uint32_t sin = args ? args->structureInputSize : 0, sout = args ? args->structureOutputSize : 0;
            PEERLOG("flush-hook: #%u surface %p selector %u (%s) from pid %d (%s): scalars %u [%#llx, %#llx] struct in %u "
                    "out %u -> kr %#x", gFlushLogLines, self, selector, flush_selector_name(selector), proc_selfpid(), nm, nsc,
                    (unsigned long long)s0, (unsigned long long)s1, sin, sout, kr);
            if (!kr && args && (selector == 0 || selector == 3 || selector == 12 || selector == 14) &&
                args->structureOutput && args->structureOutputSize >= 0x58) {
                const char *o = static_cast<const char *>(args->structureOutput);
                PEERLOG("flush-hook:   lock info: address %#llx +0x20 %#x width %u height %u format %#x +0x30 %#x +0x44 %#x "
                        "+0x48 %#x +0x4c %#x +0x50 %#x", (unsigned long long)*reinterpret_cast<const uint64_t *>(o),
                        *reinterpret_cast<const uint32_t *>(o + 0x20), *reinterpret_cast<const uint32_t *>(o + 0x24),
                        *reinterpret_cast<const uint32_t *>(o + 0x28), *reinterpret_cast<const uint32_t *>(o + 0x2c),
                        *reinterpret_cast<const uint32_t *>(o + 0x30), *reinterpret_cast<const uint32_t *>(o + 0x44),
                        *reinterpret_cast<const uint32_t *>(o + 0x48), *reinterpret_cast<const uint32_t *>(o + 0x4c),
                        *reinterpret_cast<const uint32_t *>(o + 0x50));
            }
        } else {
            gFlushLogDropped++;
        }
    }
    if (selector == 10 && kr == kIOReturnSuccess && mode) {
        const bool detail = log && gFlushDetailLines < kFlushDetailBudget;
        if (detail) gFlushDetailLines++;
        uint64_t phys = 0, len = 0; uint32_t w = 0, h = 0;
        IOMemoryDescriptor *backing = nullptr;
        const bool resolved = flush_describe(self, detail, &phys, &len, &w, &h, &backing);
        // (switch 73) THE OTHER SCANOUT WRITER IS IDLE WHILE 73 IS ON. This copy puts a
        // flushed surface into the scanout with no P behind it, which is exactly what switch 73 exists to withhold; so while the
        // switch is ON it is skipped (counted in `gfxneuter 73`'s report) whatever the flush-hook mode. OFF, one call answering 0.
        if ((mode & 2u) && n48::hw_p73_on()) n48::hw_p73_flush_held();
        else if (mode & 2u) {
            uint64_t v[11] = { 0 };
            uint32_t st = 16;   // 16 = neither a contiguous VRAM segment nor a prepared backing for buffer 0
            // build 0.0.514 B4: the clamp is the LIVE framebuffer (Console,Width/Height), 1920 x kFlushCopyRows
            // only when that is absent - 0.0.513's constants, so a 1080p boot clamps exactly as before.
            uint32_t liveW = 0u, liveH = 0u;
            (void)navi48_scanout_live_dims(&liveW, &liveH);
            const uint32_t capW = n48_live_dim(liveW, 1920u), capH = n48_live_dim(liveH, kFlushCopyRows);
            const uint32_t cw = w < capW ? w : capW, ch = h < capH ? h : capH;
            const char *path = "none";
            if (w < kFlushCopyMinW || h < kFlushCopyMinH) {
                path = "NOT COPIED (smaller than 640x480)";
                st = 18;
                gFlushCopySmall++;
            } else if (resolved) {
                path = "VRAM";
                st = navi48_scanout_copy_vram(phys, len, w, h, w * 4u, 0, kFlushCopyDstY, cw, ch, v, 11);
            } else if (backing && w && h) {
                path = "STAGED from the system-memory backing";
                st = navi48_scanout_copy_staged(backing, w * 4u, w, h, 0, kFlushCopyDstY, cw, ch, v, 11);
            }
            gFlushLastCopySt = st; gFlushLastPlan = (uint32_t)v[1];
            if (st == 0) gFlushCopyOk++; else if (st != 18) gFlushCopyRefused++;
            const bool logCopy = gFlushCopyLogs < kFlushCopyLogBudget || (st != 0 && st != 18 && gFlushCopyFailLogs < kFlushCopyFailLogBudget);
            if (logCopy) {
                if (gFlushCopyLogs < kFlushCopyLogBudget) gFlushCopyLogs++; else gFlushCopyFailLogs++;
                char nm[32] = { 0 };
                proc_selfname(nm, (int)sizeof(nm));
                PEERLOG("flush-hook: COPY #%u of surface %p id %#x from pid %d (%s) buffer 0 (%ux%u, stride w*4; path %s; VRAM %#llx "
                        "len %#llx) -> rect (0,%u) %ux%u status %u (0 copied and read back; 13 interlock: positive control not passed; "
                        "16 buffer unresolved; 17 backing unprepared or short; 18 too small), plan reason %llu, row mismatches %llu of "
                        "%llu, samples dst/src centre %#010x/%#010x; copies ok %u refused %u small %u",
                        gFlushCopyOk + gFlushCopyRefused + gFlushCopySmall, self, gFlushLastId, proc_selfpid(), nm, w, h, path,
                        (unsigned long long)phys, (unsigned long long)len, kFlushCopyDstY, cw, ch, st, (unsigned long long)v[1],
                        (unsigned long long)v[5], (unsigned long long)v[6], (uint32_t)(v[9] >> 32), (uint32_t)v[9], gFlushCopyOk,
                        gFlushCopyRefused, gFlushCopySmall);
            }
        }
    }
    return kr;
}

static bool gSurfGuardFailed { false };

// First surface since arming: verify its class table against the guards and build the ONE shared copy.
static void flush_build_surface_copy(void *s) {
    if (!gFlushLock) return;
    IOLockLock(gFlushLock);
    void **vt = *reinterpret_cast<void ***>(s);
    if (!gSurfCopyVt && !gSurfGuardFailed && flush_kptr(vt)) {
        const uintptr_t d1 = reinterpret_cast<uintptr_t>(vt[0]);
        const uintptr_t em = reinterpret_cast<uintptr_t>(vt[kSurfExtMethodSlot]);
        const uintptr_t sm = reinterpret_cast<uintptr_t>(vt[kSurfSetIdModeSlot]);
        if (d1 - gFlushSlide != kStaticSurfD1 || em - gFlushSlide != kStaticSurfExtMethod ||
            sm - gFlushSlide != kStaticSurfSetIdMode) {
            gSurfGuardRefused++;
            gSurfGuardFailed = true;   // never retried: one refusal line, then every surface stays Apple's
            PEERLOG("flush-hook: surface %p class %s vtable GUARD REFUSED - slot 0 %#lx (want %#lx), slot 266 %#lx (want %#lx), "
                    "slot 321 %#lx (want %#lx), all minus slide %#lx. Nothing patched, now or later this boot.", s,
                    flush_class(s), (unsigned long)(d1 - gFlushSlide), (unsigned long)kStaticSurfD1,
                    (unsigned long)(em - gFlushSlide), (unsigned long)kStaticSurfExtMethod, (unsigned long)(sm - gFlushSlide),
                    (unsigned long)kStaticSurfSetIdMode, (unsigned long)gFlushSlide);
        } else {
            const size_t bytes = (kSurfVtableSlots + kVtHeader) * sizeof(void *);
            void **copy = static_cast<void **>(IOMalloc(bytes));
            if (copy) {
                memcpy(copy, vt - kVtHeader, bytes);
                gOrigSurfExt = reinterpret_cast<SurfExtFn>(vt[kSurfExtMethodSlot]);
                copy[kVtHeader + kSurfExtMethodSlot] = reinterpret_cast<void *>(&hook_surface_ext);
                gSurfOrigVt = vt;
                gSurfCopyVt = copy + kVtHeader;   // published last: a reader sees either nullptr or a complete table
                PEERLOG("flush-hook: first surface %p class %s: vtable GUARDS PASSED (D1 %#lx, externalMethod %#lx, set_id_mode "
                        "%#lx, one slide %#lx for AMDRadeonX6000 AND IOAcceleratorFamily2); shared %u-slot copy built, slot 266 "
                        "now ours", s, flush_class(s), (unsigned long)kStaticSurfD1, (unsigned long)kStaticSurfExtMethod,
                        (unsigned long)kStaticSurfSetIdMode, (unsigned long)gFlushSlide, kSurfVtableSlots);
            }
        }
    }
    IOLockUnlock(gFlushLock);
}

static void *hook_new_surface(void *accel) {
    void *s = gOrigNewSurface ? gOrigNewSurface(accel) : nullptr;
    gSurfMinted++;
    if (!s || gFlushMode == 0) return s;
    if (accel != gAccelObj) { gSurfForeign++; return s; }
    if (!gSurfCopyVt) flush_build_surface_copy(s);
    if (!gSurfCopyVt) return s;
    void ***slot = reinterpret_cast<void ***>(s);
    if (*slot == gSurfCopyVt) return s;
    if (*slot != gSurfOrigVt) { gSurfForeign++; return s; }
    __asm__ __volatile__("sfence" ::: "memory");
    *slot = gSurfCopyVt;
    gSurfPatched++;
    if (gSurfPatched <= 8)
        PEERLOG("flush-hook: surface %p (#%u minted) patched - externalMethod now ours, pass-through", s, gSurfMinted);
    return s;
}

// out[0] status (0 ok, 1 no accelerator table, 2 slide, 3 newSurface guard, 4 copy refused by the interlock, 5 bad
// argument), [1] mode, [2] installed, [3] slide, [4] minted | patched<<32, [5] foreign | guard refused<<32,
// [6] selector 7 calls | non-zero<<32, [7] shape calls, [8] lock | unlock<<32, [9] flushes | non-zero<<32,
// [10] copies ok | refused<<32, [11] last copy status | last plan reason<<32, [12] last flushed id | framebuffers<<32.
uint32_t navi48_flushhook_control(uint64_t arg, uint64_t *out, unsigned count) {
    uint32_t st = 0;
    if (!gFlushLock) gFlushLock = IOLockAlloc();
    if (arg == 4) {
        // The rejection counters, a different layout; the mode is not changed.
        uint64_t r[13] = { 0, gRej7, gRej7IdLow, gRej7BadBits, gRej7FrontBack, gRej7NoWin, gRej7Other, gRejShape, gRejShape4000,
                           gRejShapeForce, gRejShapeFb, ((uint64_t)gRejShapeOther << 32) | gRejShapeNoWin,
                           ((uint64_t)gRejWs << 32) | gSel7OkWs };
        PEERLOG("flush-hook: REJECTIONS - selector 7: %u (id<256 %u, bad bits %u, front+back %u, no windowed %u, other %u); shape: %u "
                "(option 0x4000 %u, mode 0x400/0x800 %u, fb index %u, no windowed %u, other %u); from WindowServer: %u refused, %u "
                "creates OK; census WindowServer keys %u (lines %u)", gRej7, gRej7IdLow, gRej7BadBits, gRej7FrontBack, gRej7NoWin,
                gRej7Other, gRejShape, gRejShape4000, gRejShapeForce, gRejShapeFb, gRejShapeNoWin, gRejShapeOther, gRejWs,
                gSel7OkWs, gCensusWsKeys, gCensusWsLines);
        if (out) for (unsigned i = 0; i < count && i < 13; i++) out[i] = r[i];
        return 0;
    }
    if (arg != 0 && arg != 1 && arg != 2 && arg != 3) st = 5;
    if (!st && (arg == 1 || arg == 3) && !gFlushInstalled) {
        if (!gAccelVt || !gAccelObj || !gFlushLock) {
            st = 1;
        } else {
            const uintptr_t start = reinterpret_cast<uintptr_t>(gAccelVt[kVtHeader + kAccelStartSlot]);
            const uintptr_t slide = start - kStaticAccelStart;
            const uintptr_t ns = reinterpret_cast<uintptr_t>(gAccelVt[kVtHeader + kAccelNewSurfaceSlot]);
            const uintptr_t pt = x6000_slide_from_page_texture();
            if (!flush_kptr(reinterpret_cast<void *>(start)) || (slide & 0xfff)) {
                st = 2;
            } else if (ns - slide != kStaticNewSurface) {
                st = 3;
            } else {
                gFlushSlide = slide;
                gOrigNewSurface = reinterpret_cast<NewSurfaceFn>(ns);
                __asm__ __volatile__("sfence" ::: "memory");
                gAccelVt[kVtHeader + kAccelNewSurfaceSlot] = reinterpret_cast<void *>(&hook_new_surface);
                gFlushInstalled = 1;
            }
            PEERLOG("flush-hook: install - accelerator %p slot 184 start %#lx -> slide %#lx (pageTexture slide %#lx: %s); slot 326 "
                    "%#lx minus slide = %#lx (want newSurface %#lx) -> %s", gAccelObj, (unsigned long)start,
                    (unsigned long)slide, (unsigned long)pt, pt ? (pt == slide ? "AGREES" : "DISAGREES") : "not captured",
                    (unsigned long)ns, (unsigned long)(ns - slide), (unsigned long)kStaticNewSurface,
                    st == 0 ? "INSTALLED (newSurface now ours)" : (st == 2 ? "REFUSED: slide" : "REFUSED: slot is not newSurface"));
            if (!st && pt && pt != slide) { /* recorded above; the accelerator's own two anchors decide */ }
        }
    }
    if (!st) {
        if (arg == 1) gFlushMode = 1;
        else if (arg == 2) gFlushMode = 0;
        else if (arg == 3) {
            if (navi48_scanout_pc_passed()) gFlushMode = 3;
            else { gFlushMode = 1; st = 4; }
        }
        if (arg) PEERLOG("flush-hook: mode now %u (%s)%s", gFlushMode,
                         gFlushMode == 3 ? "log + COPY into the scanout" : gFlushMode == 1 ? "LOG-ONLY" : "pass-through",
                         st == 4 ? " - copy REFUSED: the scanout positive control has not passed this boot" : "");
    }
    uint64_t v[13] = {
        st, gFlushMode, gFlushInstalled, gFlushSlide,
        ((uint64_t)gSurfPatched << 32) | gSurfMinted, ((uint64_t)gSurfGuardRefused << 32) | gSurfForeign,
        ((uint64_t)gSel7Bad << 32) | gSel7, gSelShape, ((uint64_t)gSelUnlock << 32) | gSelLock,
        ((uint64_t)gFlushBad << 32) | gFlushCalls, ((uint64_t)gFlushCopyRefused << 32) | gFlushCopyOk,
        ((uint64_t)gFlushLastPlan << 32) | gFlushLastCopySt, ((uint64_t)gFlushLastFbCount << 32) | gFlushLastId,
    };
    PEERLOG("flush-hook: control %llu -> status %u; minted %u patched %u foreign %u guard-refused %u; sel7 %u (non-zero %u) "
            "shape %u lock %u unlock %u flush %u (non-zero %u) copies %u refused %u; log lines %u dropped %u",
            (unsigned long long)arg, st, gSurfMinted, gSurfPatched, gSurfForeign, gSurfGuardRefused, gSel7, gSel7Bad,
            gSelShape, gSelLock, gSelUnlock, gFlushCalls, gFlushBad, gFlushCopyOk, gFlushCopyRefused, gFlushLogLines,
            gFlushLogDropped);
    if (out) for (unsigned i = 0; i < count && i < 13; i++) out[i] = v[i];
    return st;
}

// =====================================================================================================
// OBSERVE WindowServer's 2D context. READ-ONLY: every call goes to Apple unchanged.
//
// testa2 blocked in MPHWSync -> IOAccel2DContext::finish. AMD's 2D context has exactly two operations,
// AMDRadeonX6000_AMDAccel2DContext::blitCopy (slot 360, 0xbde1fe6) and ::blitFill (slot 361, 0xbde2658); blitFill takes
// (IOAccelEvent*, colour, IOAccelResource2 *dst, IOAccel2DBlitRectStruc *rects, n), reads each 12-byte rect's int16 x, y, w, h
// at +4/+6/+8/+10 (bde27e9-bde2806), and hands the batch to the blit manager (accel+0x1a60, vtable 0x128, bde2880) - where
// the GPU work and its stamp come from. The context is minted by AMDGraphicsAccelerator::new2DContext (accelerator slot 327,
// 0xbdc22e8). Guards as for surfaces: two-anchor slide, then slot 0 D1 0xbde1e2c, 316 contextStart 0xbde1fa2, 360 and 361 on
// the first 2D context minted; one shared copy of the 369-slot table (__ZTV32...AMDAccel2DContext 0xbf1bdb8..0xbf1c950).
// =====================================================================================================
static constexpr unsigned  kAccelNew2DSlot       = 327;
static constexpr uintptr_t kStaticNew2DContext   = 0x0bdc22e8ULL;
static constexpr unsigned  k2dVtableSlots        = 369;
static constexpr uintptr_t kStatic2dD1           = 0x0bde1e2cULL;
static constexpr unsigned  k2dStartSlot          = 316;
static constexpr uintptr_t kStatic2dStart        = 0x0bde1fa2ULL;
static constexpr unsigned  k2dCopySlot           = 360;
static constexpr uintptr_t kStatic2dCopy         = 0x0bde1fe6ULL;
static constexpr unsigned  k2dFillSlot           = 361;
static constexpr uintptr_t kStatic2dFill         = 0x0bde2658ULL;

typedef void    *(*New2DFn)(void *);
typedef uint64_t (*Blit2DCopyFn)(void *, void *, void *, void *, void *, uint32_t);
typedef uint64_t (*Blit2DFillFn)(void *, void *, uint32_t, void *, void *, uint32_t);
static uint32_t     g2dMode { 0 }, g2dInstalled { 0 };
static uintptr_t    g2dSlide { 0 };
static New2DFn      gOrigNew2D { nullptr };
static void       **g2dOrigVt { nullptr }, **g2dCopyVt { nullptr };
static bool         g2dGuardFailed { false };
static Blit2DCopyFn gOrig2dCopy { nullptr };
static Blit2DFillFn gOrig2dFill { nullptr };
static uint32_t     g2dMinted { 0 }, g2dPatched { 0 }, g2dCopies { 0 }, g2dFills { 0 }, g2dLines { 0 }, g2dRects { 0 };
static constexpr uint32_t k2dLogBudget = 48;

static void res_describe(const char *tag, void *res) {
    if (!flush_kptr(res)) { PEERLOG("ctx2d:   %s %p (not a kernel pointer)", tag, res); return; }
    const char *r = static_cast<const char *>(res);
    const uint32_t w = *reinterpret_cast<const uint16_t *>(r + 0xb0), h = *reinterpret_cast<const uint16_t *>(r + 0xb2);
    void *mem = *reinterpret_cast<void *const *>(r + 0x88);
    const char *mcls = flush_class(mem);
    uint64_t phys = 0, span = 0, mlen = 0;
    if (flush_kptr(mem) && !strcmp(mcls, "AMDRadeonX6000_AMDAccelVidMemory")) {
        mlen = *reinterpret_cast<const uint64_t *>(static_cast<const char *>(mem) + 0x40);
        void **mvt = *reinterpret_cast<void ***>(mem);
        const uintptr_t fn = flush_kptr(mvt) ? reinterpret_cast<uintptr_t>(mvt[0x158 / 8]) : 0;
        if (g2dSlide && fn == g2dSlide + kStaticVidSegment) phys = reinterpret_cast<PhysSegmentFn>(fn)(mem, 0, &span);
    }
    void *sm = *reinterpret_cast<void *const *>(r + 0x80);
    PEERLOG("ctx2d:   %s %p class %s %ux%u flags+0xe %#x bytes+0x230 %#llx | vidmem %p (%s) len %#llx VRAM %#llx span %#llx | backing %p (%s)",
            tag, res, flush_class(res), w, h, *reinterpret_cast<const uint8_t *>(r + 0xe),
            (unsigned long long)*reinterpret_cast<const uint64_t *>(r + 0x230), mem, mcls, (unsigned long long)mlen,
            (unsigned long long)phys, (unsigned long long)span, sm, flush_class(sm));
}

static void ctx2d_rects(void *rects, uint32_t n) {
    if (!flush_kptr(rects) || n == 0) return;
    const char *q = static_cast<const char *>(rects);
    for (uint32_t i = 0; i < n && i < 3; i++) {
        const char *e = q + 12 * i;
        PEERLOG("ctx2d:   rect[%u] +0 %#010x | int16 +4 %d +6 %d +8 %d +10 %d", i, *reinterpret_cast<const uint32_t *>(e),
                *reinterpret_cast<const int16_t *>(e + 4), *reinterpret_cast<const int16_t *>(e + 6),
                *reinterpret_cast<const int16_t *>(e + 8), *reinterpret_cast<const int16_t *>(e + 10));
    }
}

static void ctx2d_event(const char *when, void *ev) {
    if (!flush_kptr(ev)) { PEERLOG("ctx2d:   event %s %p (not a kernel pointer)", when, ev); return; }
    const uint64_t *q = reinterpret_cast<const uint64_t *>(ev);
    PEERLOG("ctx2d:   event %s %p = %#018llx %#018llx %#018llx %#018llx", when, ev, (unsigned long long)q[0],
            (unsigned long long)q[1], (unsigned long long)q[2], (unsigned long long)q[3]);
}

// Which of the accelerator's channels (accel+0x1a78[0..62], stamp index at chan+0x20 - the table
// `stampgap` reads) this LIVE 2D context holds a pointer to. It scans only the context's own 0x1770-byte object
// (new2DContext: `movl $0x1770,%edi`, bdc22fb) and the accelerator's own array; nothing read is dereferenced except the channel
// objects the accelerator itself lists, and only their +0x20 index.
static void ctx2d_find_channels(void *self) {
    if (!gAccelObj || !flush_kptr(self)) return;
    const char *a = static_cast<const char *>(gAccelObj);
    const uint64_t *ctx = reinterpret_cast<const uint64_t *>(self);
    uint32_t hits = 0;
    for (uint32_t slot = 0; slot < 63; slot++) {
        const uint64_t ch = *reinterpret_cast<const uint64_t *>(a + 0x1a78 + (uint64_t)slot * 8);
        if (ch < kKernelHalfBase) continue;
        for (uint32_t o = 0; o < 0x1770 / 8; o++) {
            if (ctx[o] != ch) continue;
            hits++;
            PEERLOG("ctx2d:   context %p holds accel channel slot %u (%#llx, stamp index %u) at +%#x", self, slot,
                    (unsigned long long)ch, *reinterpret_cast<const uint32_t *>(reinterpret_cast<const char *>(ch) + 0x20), o * 8);
        }
    }
    if (!hits) PEERLOG("ctx2d:   context %p holds NONE of the accelerator's channel pointers in its 0x1770 bytes", self);
}

static uint64_t hook_2d_fill(void *self, void *ev, uint32_t color, void *dst, void *rects, uint32_t n) {
    g2dFills++; g2dRects += n;
    const bool log = g2dMode && g2dLines < k2dLogBudget;
    if (log) {
        g2dLines++;
        char nm[24] = { 0 }; proc_selfname(nm, (int)sizeof(nm));
        PEERLOG("ctx2d: blitFill #%u ctx %p from pid %d (%s): colour %#010x, %u rect(s)", g2dFills, self, proc_selfpid(), nm, color, n);
        if (g2dLines <= 2) ctx2d_find_channels(self);
        res_describe("dst", dst); ctx2d_rects(rects, n); ctx2d_event("before", ev);
    }
    const uint64_t rv = gOrig2dFill ? gOrig2dFill(self, ev, color, dst, rects, n) : 0;
    if (log) ctx2d_event("after", ev);
    return rv;
}

static uint64_t hook_2d_copy(void *self, void *ev, void *a, void *b, void *rects, uint32_t n) {
    g2dCopies++; g2dRects += n;
    const bool log = g2dMode && g2dLines < k2dLogBudget;
    if (log) {
        g2dLines++;
        char nm[24] = { 0 }; proc_selfname(nm, (int)sizeof(nm));
        PEERLOG("ctx2d: blitCopy #%u ctx %p from pid %d (%s): %u rect(s)", g2dCopies, self, proc_selfpid(), nm, n);
        if (g2dLines <= 2) ctx2d_find_channels(self);
        res_describe("arg2", a); res_describe("arg3", b); ctx2d_rects(rects, n); ctx2d_event("before", ev);
    }
    const uint64_t rv = gOrig2dCopy ? gOrig2dCopy(self, ev, a, b, rects, n) : 0;
    if (log) ctx2d_event("after", ev);
    return rv;
}

// =====================================================================================================
// WHERE WINDOWSERVER'S PRESENT GOES, counted: the 2D context's three user-client methods.
// IOAccelerator2D.plugin (UUID E0F9FDCE, the image could not name) is a CFPlugIn implementing
// IOGraphicsAcceleratorInterface; CoreDisplay's MPHWSync calls its WaitComplete (+0xb0 = 0xa79), which is
// IOConnectCallMethod(selector 0x101, 1 scalar), and IOAccel2DContext2 serves selectors 0x100-0x102 from the legacy table
// s2DContextMethods @0x145eddc0 through getTargetAndMethodForIndex (vtable slot 296, 0x145858a8: `leal -0x100(%rdx)`,
// `cmpl $0x2`, 48-byte entries): [0] set_surface(j, modebits) 0x14584b2c, [1] finish(j) 0x14584e64, [2] blit(cmd, size)
// 0x14584fbc. Hooking slot 296 in the shared 2D-context vtable copy hands out wrapper entries whose function pointers are the
// stubs below; each stub counts per process, times the call and calls Apple's function with the same arguments. Guards: the
// returned entry must be exactly slide + table + 48*k, its function exactly slide + the static address, its adjustment 0.
static constexpr unsigned  k2dTargetMethodSlot  = 296;
static constexpr uintptr_t kStatic2dTargetMethod = 0x145858a8ULL;
static constexpr uintptr_t kStatic2dMethods      = 0x145eddc0ULL;
static constexpr uintptr_t kStatic2dMethodFn[3]  = { 0x14584b2cULL, 0x14584e64ULL, 0x14584fbcULL };
struct N48ExtMethod { void *object; uintptr_t fnPtr; intptr_t fnAdj; uint64_t flags; uint64_t count0; uint64_t count1; };
typedef N48ExtMethod *(*TargetMethodFn)(void *, void **, uint32_t);
typedef IOReturn (*Method6Fn)(void *, void *, void *, void *, void *, void *, void *);
static TargetMethodFn gOrig2dTargetMethod { nullptr };
static N48ExtMethod   g2dWrap[3] {};
static bool           g2dWrapReady[3] {};
static uint32_t       g2dTargetGuardRefused { 0 }, g2dEntryRefused { 0 };
static struct { int pid; char name[20]; uint64_t sel[3], finishReturns, finishMaxUs; } g2dPid[8] {};
static uint64_t       g2dCalls[3] {}, g2dFinishReturns { 0 }, g2dFinishMaxUs { 0 }, g2dWsFinishCalls { 0 };
static uint64_t       g2dLastFinishArg { 0 };
// The sync latency. Duration buckets (us): <100, <1000, <4000, <16000, <33000, <100000, <1000000, >=1 s;
// WindowServer's interval between successive syncs (ms): <8, <17, <34, <100, <500, <1000, <5000, >=5 s.
static uint64_t       g2dFinishHist[8] {}, g2dWsIntervalHist[8] {};
static uint64_t       g2dWsLastFinishAbs { 0 };
static uint32_t       g2dLastFinishKr { 0 }, g2dCallLines { 0 }, g2dSlowLines { 0 };
static constexpr uint32_t k2dCallLineBudget = 64, k2dSlowLineBudget = 16;

static unsigned ctx2d_pid_slot() {
    const int pid = proc_selfpid();
    for (unsigned i = 0; i < 8; i++) if (g2dPid[i].pid == pid && g2dPid[i].name[0]) return i;
    for (unsigned i = 0; i < 8; i++) if (!g2dPid[i].name[0]) { g2dPid[i].pid = pid; proc_selfname(g2dPid[i].name, (int)sizeof(g2dPid[i].name)); return i; }
    return 7;
}

static IOReturn ctx2d_method_common(unsigned k, void *self, void *a0, void *a1, void *a2, void *a3, void *a4, void *a5) {
    const Method6Fn fn = reinterpret_cast<Method6Fn>(g2dSlide + kStatic2dMethodFn[k]);
    const unsigned ps = ctx2d_pid_slot();
    g2dCalls[k]++;
    g2dPid[ps].sel[k]++;
    const bool ws = !strncmp(g2dPid[ps].name, "WindowServer", sizeof(g2dPid[ps].name));
    if (k == 1) { if (ws) g2dWsFinishCalls++; g2dLastFinishArg = reinterpret_cast<uint64_t>(a0); }
    const bool line = g2dCallLines < k2dCallLineBudget;
    if (line) {
        g2dCallLines++;
        PEERLOG("ctx2d-call: #%u ENTER selector %#x (%s) ctx %p from pid %d (%s): args %#llx %#llx", g2dCallLines, 0x100u + k,
                k == 0 ? "set_surface" : k == 1 ? "finish" : "blit", self, g2dPid[ps].pid, g2dPid[ps].name,
                (unsigned long long)reinterpret_cast<uint64_t>(a0), (unsigned long long)reinterpret_cast<uint64_t>(a1));
    }
    uint64_t t0 = 0; clock_get_uptime(&t0);
    const IOReturn kr = fn(self, a0, a1, a2, a3, a4, a5);
    uint64_t t1 = 0; clock_get_uptime(&t1);
    uint64_t ns = 0; absolutetime_to_nanoseconds(t1 - t0, &ns);
    const uint64_t us = ns / 1000u;
    if (k == 1) {
        static constexpr uint64_t durEdge[7] = { 100, 1000, 4000, 16000, 33000, 100000, 1000000 };
        unsigned db = 7;
        for (unsigned i = 0; i < 7; i++) if (us < durEdge[i]) { db = i; break; }
        g2dFinishHist[db]++;
        if (ws) {
            if (g2dWsLastFinishAbs) {
                uint64_t ins = 0; absolutetime_to_nanoseconds(t0 - g2dWsLastFinishAbs, &ins);
                const uint64_t ims = ins / 1000000u;
                static constexpr uint64_t ivEdge[7] = { 8, 17, 34, 100, 500, 1000, 5000 };
                unsigned ib = 7;
                for (unsigned i = 0; i < 7; i++) if (ims < ivEdge[i]) { ib = i; break; }
                g2dWsIntervalHist[ib]++;
            }
            g2dWsLastFinishAbs = t0;
        }
        g2dFinishReturns++; g2dPid[ps].finishReturns++; g2dLastFinishKr = (uint32_t)kr;
        if (ws) g2dWsFinishReturns++;
        if (us > g2dFinishMaxUs) g2dFinishMaxUs = us;
        if (us > g2dPid[ps].finishMaxUs) g2dPid[ps].finishMaxUs = us;
    }
    if (line || (k == 1 && us > 1000000u && g2dSlowLines++ < k2dSlowLineBudget))
        PEERLOG("ctx2d-call: RETURN selector %#x from pid %d (%s) -> kr %#x after %llu us%s", 0x100u + k, g2dPid[ps].pid, g2dPid[ps].name, kr,
                (unsigned long long)us, (k == 1 && ws) ? " - WindowServer's sync RETURNED" : "");
    return kr;
}
// Wsneuter2 PANICKED here. An IOExternalMethod's `func` is an Itanium member-function pointer: an ODD
// pointer means "virtual, vtable offset + 1". This kext is built -Os, the linker put ctx2d_stub1 at 0x58f95, and the kernel's
// shim_io_connect_method_scalarI_scalarO (+0x2ab) indexed WindowServer's 2D-context vtable with it (R11 = 0xffffff801d442f95 =
// load base + 0x58f95; CR2 = vtable + R11 - 1). 0.0.279's `if (stubAddr & 1) return m;` was folded away by the compiler, which
// assumes a function address is even. Now: the stubs are aligned to 16 bytes, and the parity test reads the addresses from
// volatile storage filled at run time, which the compiler cannot fold.
__attribute__((noinline, aligned(16)))
static IOReturn ctx2d_stub0(void *s, void *a0, void *a1, void *a2, void *a3, void *a4, void *a5) { return ctx2d_method_common(0, s, a0, a1, a2, a3, a4, a5); }
__attribute__((noinline, aligned(16)))
static IOReturn ctx2d_stub1(void *s, void *a0, void *a1, void *a2, void *a3, void *a4, void *a5) { return ctx2d_method_common(1, s, a0, a1, a2, a3, a4, a5); }
__attribute__((noinline, aligned(16)))
static IOReturn ctx2d_stub2(void *s, void *a0, void *a1, void *a2, void *a3, void *a4, void *a5) { return ctx2d_method_common(2, s, a0, a1, a2, a3, a4, a5); }
static volatile uintptr_t g2dStubAddr[3] {};
static uint32_t g2dStubOdd { 0 };

static N48ExtMethod *hook_2d_target_method(void *self, void **target, uint32_t index) {
    N48ExtMethod *m = gOrig2dTargetMethod ? gOrig2dTargetMethod(self, target, index) : nullptr;
    if (!m) return m;
    const uintptr_t table = g2dSlide + kStatic2dMethods;
    for (unsigned k = 0; k < 3; k++) {
        if (reinterpret_cast<uintptr_t>(m) != table + 48u * k) continue;
        if (m->fnPtr != g2dSlide + kStatic2dMethodFn[k] || m->fnAdj != 0) {
            if (g2dEntryRefused++ < 4u)
                PEERLOG("ctx2d-call: method entry %u at %p has function %#lx adj %ld (want %#lx, 0) - NOT wrapped", k, m,
                        (unsigned long)m->fnPtr, (long)m->fnAdj, (unsigned long)(g2dSlide + kStatic2dMethodFn[k]));
            return m;
        }
        const uintptr_t stubAddr = g2dStubAddr[k];   // volatile: this parity test must survive the optimiser
        if (stubAddr == 0 || (stubAddr & 1u)) { g2dStubOdd++; return m; }
        if (!g2dWrapReady[k]) {
            g2dWrap[k] = *m;
            g2dWrap[k].fnPtr = stubAddr;
            g2dWrapReady[k] = true;
        }
        return &g2dWrap[k];
    }
    return m;
}

static void *hook_new_2d(void *accel) {
    void *c = gOrigNew2D ? gOrigNew2D(accel) : nullptr;
    g2dMinted++;
    if (!c || !g2dMode || accel != gAccelObj || !gFlushLock) return c;
    void ***slot = reinterpret_cast<void ***>(c);
    if (!g2dCopyVt && !g2dGuardFailed) {
        IOLockLock(gFlushLock);
        void **vt = *slot;
        if (!g2dCopyVt && !g2dGuardFailed && flush_kptr(vt)) {
            const uintptr_t d1 = reinterpret_cast<uintptr_t>(vt[0]) - g2dSlide, st = reinterpret_cast<uintptr_t>(vt[k2dStartSlot]) - g2dSlide,
                            cp = reinterpret_cast<uintptr_t>(vt[k2dCopySlot]) - g2dSlide, fl = reinterpret_cast<uintptr_t>(vt[k2dFillSlot]) - g2dSlide;
            if (d1 != kStatic2dD1 || st != kStatic2dStart || cp != kStatic2dCopy || fl != kStatic2dFill) {
                g2dGuardFailed = true;
                PEERLOG("ctx2d: 2D context %p class %s GUARD REFUSED - D1 %#lx start %#lx copy %#lx fill %#lx (want %#lx %#lx %#lx %#lx) - "
                        "nothing patched this boot", c, flush_class(c), (unsigned long)d1, (unsigned long)st, (unsigned long)cp,
                        (unsigned long)fl, (unsigned long)kStatic2dD1, (unsigned long)kStatic2dStart, (unsigned long)kStatic2dCopy,
                        (unsigned long)kStatic2dFill);
            } else if (void **copy = static_cast<void **>(IOMalloc((k2dVtableSlots + kVtHeader) * sizeof(void *)))) {
                memcpy(copy, vt - kVtHeader, (k2dVtableSlots + kVtHeader) * sizeof(void *));
                gOrig2dCopy = reinterpret_cast<Blit2DCopyFn>(vt[k2dCopySlot]);
                gOrig2dFill = reinterpret_cast<Blit2DFillFn>(vt[k2dFillSlot]);
                copy[kVtHeader + k2dCopySlot] = reinterpret_cast<void *>(&hook_2d_copy);
                copy[kVtHeader + k2dFillSlot] = reinterpret_cast<void *>(&hook_2d_fill);
                // The method-table hook, under its own exact guard; a refusal leaves the blit hooks in place.
                const uintptr_t tm = reinterpret_cast<uintptr_t>(vt[k2dTargetMethodSlot]) - g2dSlide;
                g2dStubAddr[0] = reinterpret_cast<uintptr_t>(&ctx2d_stub0);
                g2dStubAddr[1] = reinterpret_cast<uintptr_t>(&ctx2d_stub1);
                g2dStubAddr[2] = reinterpret_cast<uintptr_t>(&ctx2d_stub2);
                const bool anyOdd = ((g2dStubAddr[0] | g2dStubAddr[1] | g2dStubAddr[2]) & 1u) != 0;
                PEERLOG("ctx2d-call: stub addresses %#lx %#lx %#lx (%s - an odd one would be read as a virtual call)",
                        (unsigned long)g2dStubAddr[0], (unsigned long)g2dStubAddr[1], (unsigned long)g2dStubAddr[2],
                        anyOdd ? "ONE IS ODD: the method hook is NOT installed" : "all even");
                if (tm == kStatic2dTargetMethod && !anyOdd) {
                    gOrig2dTargetMethod = reinterpret_cast<TargetMethodFn>(vt[k2dTargetMethodSlot]);
                    copy[kVtHeader + k2dTargetMethodSlot] = reinterpret_cast<void *>(&hook_2d_target_method);
                    PEERLOG("ctx2d-call: slot 296 getTargetAndMethodForIndex %#lx = IOAccel2DContext2's (0x145858a8): selectors 0x100-0x102 "
                            "now counted per process (set_surface, finish, blit)", (unsigned long)tm);
                } else {
                    g2dTargetGuardRefused++;
                    PEERLOG("ctx2d-call: slot 296 is %#lx minus slide, not getTargetAndMethodForIndex 0x145858a8 - NOT hooked", (unsigned long)tm);
                }
                g2dOrigVt = vt;
                g2dCopyVt = copy + kVtHeader;
                PEERLOG("ctx2d: first 2D context %p class %s: GUARDS PASSED (D1, contextStart, blitCopy, blitFill); shared %u-slot copy, "
                        "slots 360/361 now ours (pass-through)", c, flush_class(c), k2dVtableSlots);
            }
        }
        IOLockUnlock(gFlushLock);
    }
    if (g2dCopyVt && *slot == g2dOrigVt) {
        __asm__ __volatile__("sfence" ::: "memory");
        *slot = g2dCopyVt;
        g2dPatched++;
        char nm[24] = { 0 }; proc_selfname(nm, (int)sizeof(nm));
        PEERLOG("ctx2d: 2D context %p (#%u minted) patched, created from pid %d (%s)", c, g2dMinted, proc_selfpid(), nm);
    }
    return c;
}

void *navi48_accel_object(void) { return gAccelObj; }
void **navi48_accel_vtable_copy(void) { return gAccelVt; }
// The X6000 slide from the accelerator's own two anchors, as navi48_flushhook_control derives it.
uintptr_t navi48_x6000_slide(uint32_t *reason) {
    if (reason) *reason = 0;
    if (!gAccelVt || !gAccelObj) { if (reason) *reason = 1; return 0; }
    const uintptr_t start = reinterpret_cast<uintptr_t>(gAccelVt[kVtHeader + kAccelStartSlot]);
    const uintptr_t slide = start - kStaticAccelStart;
    if (!flush_kptr(reinterpret_cast<void *>(start)) || (slide & 0xfff)) { if (reason) *reason = 2; return 0; }
    const uintptr_t ns = reinterpret_cast<uintptr_t>(gAccelVt[kVtHeader + kAccelNewSurfaceSlot]);
    // The newSurface slot may already hold our flush hook; then the recorded original is the anchor.
    const uintptr_t nsOrig = (ns == reinterpret_cast<uintptr_t>(&hook_new_surface)) ? reinterpret_cast<uintptr_t>(gOrigNewSurface) : ns;
    if (nsOrig - slide != kStaticNewSurface) { if (reason) *reason = 3; return 0; }
    return slide;
}

// Folded into action 61 (`gfxcensus`): 1 installs new2DContext and arms the observe log, 2 stops logging (hooks stay,
// pass-through), 0 reads. out[0] installed, [1] mode, [2] minted, [3] patched, [4] blitCopy calls, [5] blitFill calls, [6] rects.
// 0.0.279, action 63 `finishread`: the 2D-context method counters. out[0] method hook installed | guard refusals << 8,
// [1] set_surface calls, [2] finish calls, [3] finish returns, [4] blit calls, [5] finish in flight, [6] WindowServer finish calls,
// [7] WindowServer finish returns, [8] longest finish us, [9] last finish arg | last kr << 32, [10] surface lines logged after a
// WindowServer finish returned, [11] contexts minted | patched << 32, [12] entry refusals.
uint32_t navi48_ctx2d_calls(uint64_t *out, unsigned count) {
    PEERLOG("ctx2d-call: hook %s; set_surface %llu, finish %llu (returned %llu, in flight %llu, longest %llu us, last arg %#llx kr %#x), "
            "blit %llu; WindowServer finish %llu returned %llu; post-return surface lines %u",
            gOrig2dTargetMethod ? "INSTALLED" : "not installed", (unsigned long long)g2dCalls[0], (unsigned long long)g2dCalls[1],
            (unsigned long long)g2dFinishReturns, (unsigned long long)(g2dCalls[1] - g2dFinishReturns), (unsigned long long)g2dFinishMaxUs,
            (unsigned long long)g2dLastFinishArg, g2dLastFinishKr, (unsigned long long)g2dCalls[2], (unsigned long long)g2dWsFinishCalls,
            (unsigned long long)g2dWsFinishReturns, g2dPostFinishSurfaceLines);
    PEERLOG("ctx2d-call: sync duration histogram (us) <100 %llu | <1000 %llu | <4000 %llu | <16000 %llu | <33000 %llu | <100000 %llu | "
            "<1000000 %llu | >=1s %llu; WindowServer sync interval (ms) <8 %llu | <17 %llu | <34 %llu | <100 %llu | <500 %llu | <1000 %llu | "
            "<5000 %llu | >=5s %llu", (unsigned long long)g2dFinishHist[0], (unsigned long long)g2dFinishHist[1],
            (unsigned long long)g2dFinishHist[2], (unsigned long long)g2dFinishHist[3], (unsigned long long)g2dFinishHist[4],
            (unsigned long long)g2dFinishHist[5], (unsigned long long)g2dFinishHist[6], (unsigned long long)g2dFinishHist[7],
            (unsigned long long)g2dWsIntervalHist[0], (unsigned long long)g2dWsIntervalHist[1], (unsigned long long)g2dWsIntervalHist[2],
            (unsigned long long)g2dWsIntervalHist[3], (unsigned long long)g2dWsIntervalHist[4], (unsigned long long)g2dWsIntervalHist[5],
            (unsigned long long)g2dWsIntervalHist[6], (unsigned long long)g2dWsIntervalHist[7]);
    for (unsigned i = 0; i < 8; i++)
        if (g2dPid[i].name[0])
            PEERLOG("ctx2d-call:   pid %d (%s): set_surface %llu, finish %llu returned %llu (longest %llu us), blit %llu", g2dPid[i].pid,
                    g2dPid[i].name, (unsigned long long)g2dPid[i].sel[0], (unsigned long long)g2dPid[i].sel[1],
                    (unsigned long long)g2dPid[i].finishReturns, (unsigned long long)g2dPid[i].finishMaxUs, (unsigned long long)g2dPid[i].sel[2]);
    const uint64_t v[13] = { (uint64_t)(gOrig2dTargetMethod ? 1u : 0u) | ((uint64_t)g2dTargetGuardRefused << 8), g2dCalls[0], g2dCalls[1],
                             g2dFinishReturns, g2dCalls[2], g2dCalls[1] - g2dFinishReturns, g2dWsFinishCalls, g2dWsFinishReturns,
                             g2dFinishMaxUs, g2dLastFinishArg | ((uint64_t)g2dLastFinishKr << 32), g2dPostFinishSurfaceLines,
                             (uint64_t)g2dMinted | ((uint64_t)g2dPatched << 32), g2dEntryRefused };
    if (out) for (unsigned i = 0; i < count && i < 13; i++) out[i] = v[i];
    return gOrig2dTargetMethod ? 1u : 0u;
}

uint32_t navi48_ctx2d_control(uint64_t arg, uint64_t *out, unsigned count) {
    if (!gFlushLock) gFlushLock = IOLockAlloc();
    if (arg == 1 && !g2dInstalled && gAccelVt && gAccelObj) {
        const uintptr_t start = reinterpret_cast<uintptr_t>(gAccelVt[kVtHeader + kAccelStartSlot]);
        const uintptr_t slide = start - kStaticAccelStart;
        const uintptr_t nc = reinterpret_cast<uintptr_t>(gAccelVt[kVtHeader + kAccelNew2DSlot]);
        if (flush_kptr(reinterpret_cast<void *>(start)) && !(slide & 0xfff) && nc - slide == kStaticNew2DContext) {
            g2dSlide = slide;
            gOrigNew2D = reinterpret_cast<New2DFn>(nc);
            __asm__ __volatile__("sfence" ::: "memory");
            gAccelVt[kVtHeader + kAccelNew2DSlot] = reinterpret_cast<void *>(&hook_new_2d);
            g2dInstalled = 1;
        }
        PEERLOG("ctx2d: install - slot 184 start %#lx -> slide %#lx; slot 327 %#lx minus slide %#lx (want new2DContext %#lx) -> %s",
                (unsigned long)start, (unsigned long)slide, (unsigned long)nc, (unsigned long)(nc - slide),
                (unsigned long)kStaticNew2DContext, g2dInstalled ? "INSTALLED" : "REFUSED");
    }
    if (arg == 1 && g2dInstalled) g2dMode = 1; else if (arg == 2) g2dMode = 0;
    const uint64_t v[7] = { g2dInstalled, g2dMode, g2dMinted, g2dPatched, g2dCopies, g2dFills, g2dRects };
    if (out) for (unsigned i = 0; i < count && i < 7; i++) out[i] = v[i];
    return g2dInstalled;
}

// =====================================================================================================
// `ucprobe`: THE DISPLAY-PIPE USER CLIENT'S OWN externalMethod, IN-KERNEL.
//
// WHY. saw userspace issue external method **selector 8** on a connection of our
// accelerator and get `kr=0`, while `pipe+0x2a4` never latched. That was read as "transactionEnd takes
// an early-success exit". The disassembly says it cannot be:
//
//   IOAccelDisplayPipeUserClient2::transactionEnd  0x145d3182  (CONFIRMED, symbol + bytes)
//     145d31e3  f6 83 91 01 00 00 01   test byte [rbx+0x191],1 ; jne -> continue
//                                      ... else  r13d = 0xe00002e2   RETURN (begin flag clear)
//     145d3203  mov r15,[rbx+0xe8]     ; je   -> r13d = 0xe00002d9   RETURN (no pipe)
//     145d3213  cmp byte [r15+0x299],0 ; jne  -> r13d = 0xe00002e3   RETURN   => 0 is the PASSING value
//     145d3221  cmp byte [r15+0x280],0 ; jne  -> r13d = 0xe00002d7   RETURN   => 0 is the PASSING value
//     145d323c  test byte [rax+0xc78],2; je   -> r13d = 0xe00002d8   RETURN   => bit 1 SET passes
//     145d3249  cmp byte [r15+0x282],0 ; jne  -> r13d = 0xe00002d8   RETURN   => 0 is the PASSING value
//     145d325a  call isActive 0x145cc03e = (pipe+0x298 != 0) ; je -> 0xe00002d8 => 1 passes
//     145d326e  eax = [r15+0x23c] - [r15+0x238] ; cmp 4 ; JNE -> 0x145d3399 = QUEUE
//     145d3399  call IOAccelDisplayPipe::transaction_end 0x145cd4b4 ; return ITS value
//
// So POLARITY IS SETTLED and the five bytes measured in
// (`accel+0xc78 = 2, pipe+0x280 = 0, +0x282 = 0, +0x298 = 1, +0x299 = 0`) **ALL PASS**, and
// **transactionEnd has NO early-success exit**: every exit that is not the queue returns a distinct
// non-zero code. The only way it returns 0 is through IOAccelDisplayPipe::transaction_end, which
// always calls transaction_queue -> transaction_queue_gated (0x145cf034), which latches +0x2a4.
// Therefore the observed kr=0 was NOT this function. The connection carrying it was connect type 5,
// and type 5 is IOAccelDevice2 (newUserClient jump table 0x145c0610), whose selector 8 is
// IOAccelDevice2::get_next_gid_group (method table 0x145f1bb0) - a different class, a different table.
//
// WHAT THIS INSTRUMENT DOES. Log only. It hooks the accelerator's own newUserClient (slot 239) on the
// per-instance vtable copy we already own, names EVERY user client's class IN-KERNEL from the object's
// own metaclass (never inferred from a connect type), and, for an IOAccelDisplayPipeUserClient2 only,
// swaps that instance's vptr for a copy whose slot 266 (externalMethod) is ours. The hook records the
// selector, the argument counts, the five gate bytes, the 4-slot ring indices, the transaction list and
// `+0x2a4` before and after, and - for selector 8, whose structIn is 0x118 - the transaction args
// themselves. It chains to Apple unconditionally, exactly as dpg_enableIrq does. No register is
// written, no behaviour changes.
//
// GUARDS, all against the ONE slide the accelerator's own two anchors give (slot 184 start 0xbdbddc2,
// slot 326 newSurface 0xbdc22b6):
//   accelerator slot 239 (byte 0x778) must read IOGraphicsAccelerator2::newUserClient 0x145bfe02;
//   the client's vtable must read D1 0x145d23a2 (slot 0), getMetaClass 0x145d23ec (slot 7),
//   externalMethod 0x145d2842 (slot 266) and clientClose 0x145d275c (slot 286), all minus that slide,
//   AND the object's own class name must be IOAccelDisplayPipeUserClient2. Anything else is counted
//   and left alone.
// =====================================================================================================
#define N48_UCPROBE_TOKEN "ucprobe-dpuc-externalmethod 0.0.333"

static constexpr unsigned  kAccelNewUserClientSlot = 239;          // byte 0x778
static constexpr uintptr_t kStaticNewUserClient    = 0x145bfe02ULL; // IOGraphicsAccelerator2::newUserClient
static constexpr unsigned  kDpUcVtableSlots        = 300;           // __ZTV29IOAccelDisplayPipeUserClient2 0x14600ab0, slot 300 NULL
static constexpr unsigned  kDpUcExtMethodSlot      = 266;           // byte 0x850
static constexpr uintptr_t kStaticDpUcD1           = 0x145d23a2ULL; // slot 0
static constexpr uintptr_t kStaticDpUcGetMeta      = 0x145d23ecULL; // slot 7
static constexpr uintptr_t kStaticDpUcExtMethod    = 0x145d2842ULL; // slot 266
static constexpr uintptr_t kStaticDpUcClientClose  = 0x145d275cULL; // slot 286
static const char * const  kDpUcClassName          = "IOAccelDisplayPipeUserClient2";

typedef IOReturn (*NewUserClientFn)(void *, task_t, void *, UInt32, IOUserClient **);
typedef IOReturn (*DpUcExtFn)(void *, uint32_t, IOExternalMethodArguments *, IOExternalMethodDispatch *, OSObject *, void *);

static uint32_t         gUcMode { 0 }, gUcInstalled { 0 };
static uintptr_t        gUcSlide { 0 };
static NewUserClientFn  gOrigNewUserClient { nullptr };
static void           **gDpUcOrigVt { nullptr }, **gDpUcCopyVt { nullptr };
static DpUcExtFn        gOrigDpUcExt { nullptr };
static uint32_t         gUcMinted { 0 }, gUcForeign { 0 }, gUcFailed { 0 };
static uint32_t         gDpUcSeen { 0 }, gDpUcPatched { 0 }, gDpUcGuardRefused { 0 };
static uint32_t         gDpUcCalls { 0 }, gDpUcSel4 { 0 }, gDpUcSel8 { 0 }, gDpUcLatched { 0 };
static uint32_t         gDpUcSelMask { 0 };          // bit n set = selector n seen (n < 32)
static uint32_t         gDpUcLastSel { 0 }, gDpUcLastKr { 0 }, gDpUcLast2a4 { 0 };
static uint32_t         gUcLines { 0 }, gUcArgLines { 0 }, gUcCensusLines { 0 };
static constexpr uint32_t kUcLineBudget = 192, kUcArgBudget = 6, kUcCensusBudget = 48;

// =====================================================================================================
// NAME THE SLOT. Selector 3 `request_notify` carries a 24-byte structIn and the
// dword at structIn+0x10 IS the slot selector. CONFIRMED from the bytes, twice:
//
//   IOAccelDisplayPipeUserClient2::s_request_notify  0x145d1e3e
//     145d1e42  mov  rsi,[rdx+0x10]      ; args->asyncReference
//     145d1e46  test rsi,rsi ; je  -> 0xe00002c2                     (no async reference -> refuse)
//     145d1e4b  mov  rdx,[rdx+0x30]      ; args->structureInput
//     145d1e4f  cmp  dword [rdx+0x10],1
//     145d1e53  ja   -> 0xe00002c2       ; so structIn+0x10 is 0 or 1 AND NOTHING ELSE
//     145d1e56  jmp  requestNotify(asyncReference, structureInput)
//
//   IOAccelDisplayPipeUserClient2::requestNotify    0x145d2c0a
//     145d2c1f  lea  rax,[rdi+0x140]     ; record 1
//     145d2c26  lea  rcx,[rdi+0xf8]      ; record 0
//     145d2c2d  cmp  dword [rdx+0x10],0
//     145d2c31  cmove rax,rcx            ; structIn+0x10 == 0 -> record 0, else record 1
//     ... -> IOAccelDisplayPipe::request_notify(asyncRef, {record, structIn}) -> request_notify_gated
//
//   IOAccelDisplayPipeUserClient2::init            (uc+0x138 / uc+0x180 = each record's +0x40)
//     145d2517  mov  dword [r14+0x138],0 ; record0+0x40 = 0   <- THE ARMING KIND
//     145d252b  mov  dword [r14+0x180],1 ; record1+0x40 = 1   <- NEVER ARMS
//
//   IOAccelDisplayPipe::request_notify_gated       0x145cfd34
//     145cfd4a  cmp  qword [r12+0x10],0 ; jne -> 0xe00002d5  (a request is already outstanding)
//     145cfd92  cmp  dword [r12+0x40],0
//     145cfd98  je   -> 0x145cfdc8       ; ARMING path: link onto pipe+0x258/+0x260, then
//               145cfdf8  cmp dword [rbx+0x2a0],0 ; jne -> skip
//               145cfe01  mov dword [rbx+0x2a0],1
//               145cfe0b  call [pipe vtable +0x878] = slot 271 enableVBLInterrupt
//               ^^ NOTE: the enable call happens ONLY on the 0 -> 1 edge of +0x2a0. A slot-0 registration
//                  taken while pipe+0xd8 is still NULL therefore burns the edge for the whole boot.
//     (record+0x40 != 0) fall-through 145cfd9a: zero record+0x28/+0x30 and RETURN 0 - no link, NO ARM.
//
// So `structIn+0x10` decides everything, and this block LOGS it. No write, no behaviour change.
// =====================================================================================================
#define N48_REQNOTIFY_TOKEN "reqnotify-slot-structin-0x10 0.0.335"

static constexpr unsigned kUcRecord0Off = 0xf8;   // 145d2c26
static constexpr unsigned kUcRecord1Off = 0x140;  // 145d2c1f
static constexpr unsigned kUcRecordKindOff = 0x40; // record+0x40, tested at 145cfd92

static uint32_t gRnLines { 0 }, gVblLines { 0 };
static constexpr uint32_t kRnBudget = 10, kVblBudget = 40;
static uint32_t gRnCalls { 0 }, gRnSlot0 { 0 }, gRnSlot1 { 0 }, gRnSlotOther { 0 };
static uint32_t gRnCookieLiveBefore { 0 };          // sel-3 calls whose pipe+0xd8 was ALREADY non-NULL
static uint32_t gRnLastSlot { 0xffffffff }, gRnLastKind { 0xffffffff };
static uint32_t gRnLastCookieB { 0 }, gRnLastCookieA { 0 }, gRnLastArmB { 0 }, gRnLastArmA { 0 };
static uint32_t gUcMaxArm { 0 };                    // the largest pipe+0x2a0 ever seen at this hook
static uint32_t gUcCookieEverLive { 0 };

// Read the seven pipe fields the VBL path turns on. Every one is a LOAD. Nothing here writes.
struct ucp_vbl_state {
    void *cookie, *reqHead, *reqTail, *pending, *live;
    uint32_t arm, transactIR; uint8_t txnOverVbl;
};
static void ucp_read_vbl(const void *pipe, ucp_vbl_state *s) {
    *s = ucp_vbl_state { nullptr, nullptr, nullptr, nullptr, nullptr, 0, 0, 0 };
    if (!pipe || !flush_kptr(pipe)) return;
    const char *p = static_cast<const char *>(pipe);
    s->cookie     = *reinterpret_cast<void *const *>(p + 0xd8);
    s->pending    = *reinterpret_cast<void *const *>(p + 0x248);   // Apple's name `Pending` (triage fmt 0x145e2aeb)
    s->live       = *reinterpret_cast<void *const *>(p + 0x250);   // Apple's name `Live`
    s->reqHead    = *reinterpret_cast<void *const *>(p + 0x258);
    s->reqTail    = *reinterpret_cast<void *const *>(p + 0x260);
    s->txnOverVbl = (uint8_t)p[0x281];
    s->arm        = *reinterpret_cast<const uint32_t *>(p + 0x2a0);
    s->transactIR = *reinterpret_cast<const uint32_t *>(p + 0x2a4);  // Apple's name `TransactIR`
}

static const char *ucp_dp_sel_name(uint32_t s) {
    switch (s) {
    case 0:  return "set_pipe_index";      case 1:  return "get_display_mode_scaler";
    case 2:  return "get_capabilities_data"; case 3: return "request_notify";
    case 4:  return "TRANSACTION_BEGIN";   case 5:  return "set_plane_gamma_table";
    case 6:  return "set_pipe_pregamma";   case 7:  return "set_pipe_postgamma";
    case 8:  return "TRANSACTION_END";     case 9:  return "transaction_wait";
    case 10: return "set_pipe_precsclin";  case 11: return "set_pipe_postcscgamma";
    case 12: return "copy_surface";        case 13: return "triage";
    default: return "(out of table)";
    }
}

// The exit transactionEnd WILL take, decided from the SAME conditions the code tests, in the code's own
// order. Pure: reads nothing, decides nothing, changes nothing - its only job is to make the prediction
// falsifiable against the kern_return_t the very next call produces.
static const char *ucp_predict_exit(uint32_t begin, const void *pipe, uint8_t b299, uint8_t b280,
                                    uint8_t c78, uint8_t b282, uint8_t b298, uint32_t idx3c, uint32_t idx38,
                                    const void *txnHead, uint32_t *krOut) {
    if (!(begin & 1))          { *krOut = 0xe00002e2; return "0xe00002e2 begin flag clear (145d31e3)"; }
    if (!pipe)                 { *krOut = 0xe00002d9; return "0xe00002d9 uc+0xe8 NULL (145d320d)"; }
    if (b299)                  { *krOut = 0xe00002e3; return "0xe00002e3 pipe+0x299 non-zero (145d321b)"; }
    if (b280)                  { *krOut = 0xe00002d7; return "0xe00002d7 pipe+0x280 non-zero (145d3229)"; }
    if (!(c78 & 2))            { *krOut = 0xe00002d8; return "0xe00002d8 accel+0xc78 bit1 clear (145d3243)"; }
    if (b282)                  { *krOut = 0xe00002d8; return "0xe00002d8 pipe+0x282 non-zero (145d3251)"; }
    if (!b298)                 { *krOut = 0xe00002d8; return "0xe00002d8 isActive() false (145d3268)"; }
    if (idx3c - idx38 == 4)    { *krOut = 0;          return "RING FULL - waits at 145d3285, then retries"; }
    if (!txnHead)              { *krOut = 0xe00002f0; return "QUEUE PATH, but pipe+0xf8 is NULL -> transaction_end returns 0xe00002f0 (EMPTY)"; }
    *krOut = 0;
    return "QUEUE PATH (145d3399) -> transaction_end -> transaction_queue -> +0x2a4 MUST latch";
}

static void ucp_dump_txn_args(const void *p, size_t len) {
    if (!flush_kptr(p) || gUcArgLines >= kUcArgBudget) return;
    gUcArgLines++;
    const uint64_t *q = static_cast<const uint64_t *>(p);
    const uint32_t id = *reinterpret_cast<const uint32_t *>(static_cast<const char *>(p) + 0x10);
    PEERLOG("ucprobe:   TXNARGS %p len %llu  id(+0x10) %#x  [the field IOAccelDisplayPipe::transaction_end "
            "matches against transaction+0x54 at 145cd4e5]", p, (unsigned long long)len, id);
    const size_t words = (len > 0x118 ? 0x118 : len) / 8;
    for (size_t i = 0; i < words; i += 4)
        PEERLOG("ucprobe:   TXNARGS +%#04llx  %#018llx %#018llx %#018llx %#018llx", (unsigned long long)(i * 8),
                (unsigned long long)q[i], (unsigned long long)(i + 1 < words ? q[i + 1] : 0),
                (unsigned long long)(i + 2 < words ? q[i + 2] : 0), (unsigned long long)(i + 3 < words ? q[i + 3] : 0));
}

static IOReturn ucp_hook_ext(void *self, uint32_t selector, IOExternalMethodArguments *args,
                             IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) {
    const bool ours = gDpUcCopyVt && *reinterpret_cast<void ***>(self) == gDpUcCopyVt + kVtHeader;
    const char *cls = flush_class(self);
    const bool ident = ours && cls && !strcmp(cls, kDpUcClassName);
    gDpUcCalls++;
    if (selector == 4) gDpUcSel4++;
    if (selector == 8) gDpUcSel8++;
    if (selector < 32) gDpUcSelMask |= (1u << selector);
    gDpUcLastSel = selector;

    const char *c = static_cast<const char *>(self);
    void *accel = *reinterpret_cast<void *const *>(c + 0xd8);
    void *pipe  = *reinterpret_cast<void *const *>(c + 0xe8);
    const uint8_t begin = *reinterpret_cast<const uint8_t *>(c + 0x191);
    const uint8_t c78 = (accel && flush_kptr(accel)) ? *reinterpret_cast<const uint8_t *>(static_cast<const char *>(accel) + 0xc78) : 0xff;
    uint8_t b280 = 0xff, b282 = 0xff, b298 = 0xff, b299 = 0xff;
    uint32_t i38 = 0, i3c = 0, a4pre = 0xffffffff;
    void *txnHead = nullptr; uint32_t txnId0 = 0; uint32_t txnCount = 0;
    if (pipe && flush_kptr(pipe)) {
        const char *p = static_cast<const char *>(pipe);
        b280 = *reinterpret_cast<const uint8_t *>(p + 0x280); b282 = *reinterpret_cast<const uint8_t *>(p + 0x282);
        b298 = *reinterpret_cast<const uint8_t *>(p + 0x298); b299 = *reinterpret_cast<const uint8_t *>(p + 0x299);
        i38 = *reinterpret_cast<const uint32_t *>(p + 0x238); i3c = *reinterpret_cast<const uint32_t *>(p + 0x23c);
        a4pre = *reinterpret_cast<const uint32_t *>(p + 0x2a4);
        txnHead = *reinterpret_cast<void *const *>(p + 0xf8);
        for (void *t = txnHead; t && flush_kptr(t) && txnCount < 8; txnCount++) {
            if (txnCount == 0) txnId0 = *reinterpret_cast<const uint32_t *>(static_cast<const char *>(t) + 0x54);
            t = *reinterpret_cast<void *const *>(static_cast<const char *>(t) + 0x10);
        }
    }
    uint32_t predKr = 0;
    const char *pred = (selector == 8)
        ? ucp_predict_exit(begin, pipe, b299, b280, c78, b282, b298, i3c, i38, txnHead, &predKr) : nullptr;

    const bool logIt = gUcMode && gUcLines < kUcLineBudget;
    if (logIt) {
        gUcLines++;
        PEERLOG("ucprobe: CALL uc %p class %s%s sel %u (%s) | scalarIn %u structIn %u scalarOut %u structOut %u | "
                "begin(uc+0x191) %#x pipe(uc+0xe8) %p accel(uc+0xd8) %p", self, cls, ident ? "" : " [IDENTITY MISMATCH]",
                selector, ucp_dp_sel_name(selector), args ? args->scalarInputCount : 0,
                args ? args->structureInputSize : 0, args ? args->scalarOutputCount : 0,
                args ? args->structureOutputSize : 0, begin, pipe, accel);
        PEERLOG("ucprobe:   GATES accel+0xc78 %#x (bit1 %u) | pipe +0x280 %u +0x282 %u +0x298 %u +0x299 %u | "
                "ring +0x238 %u +0x23c %u (diff %u) | +0x2a4 BEFORE %u | txn list head %p count %u first id %#x",
                c78, (unsigned)((c78 >> 1) & 1), b280, b282, b298, b299, i38, i3c, i3c - i38, a4pre,
                txnHead, txnCount, txnId0);
        if (pred) PEERLOG("ucprobe:   PREDICTED EXIT: %s  (expected kr %#x)", pred, predKr);
    }
    if (selector == 8 && args && args->structureInput && args->structureInputSize)
        ucp_dump_txn_args(args->structureInput, args->structureInputSize);

    // The VBL state at the moment of the call, and for selector 3 the SLOT.
    // Counters are kept unconditionally so a truncated log cannot lose the answer; only the PEERLOGs
    // are budgeted. (token: N48_REQNOTIFY_TOKEN)
    ucp_vbl_state vb; ucp_read_vbl(pipe, &vb);
    if (vb.cookie) gUcCookieEverLive = 1;
    if (vb.arm > gUcMaxArm) gUcMaxArm = vb.arm;
    const bool vblSel = (selector == 3 || selector == 4 || selector == 8);
    if (gUcMode && vblSel && gVblLines < kVblBudget) {
        gVblLines++;
        PEERLOG("ucprobe:   VBL BEFORE sel %u | pipe+0xd8 cookie %p (%s) | +0x2a0 arm %u | +0x2a4 TransactIR %u | "
                "+0x248 Pending %p | +0x250 Live %p | +0x258 head %p +0x260 tail %p (%s) | +0x281 txn-over-vbl %u",
                selector, vb.cookie, vb.cookie ? "a VBL source EXISTS" : "NULL - enableVBLInterrupt is a no-op",
                vb.arm, vb.transactIR, vb.pending, vb.live, vb.reqHead, vb.reqTail,
                (vb.reqTail == static_cast<const void *>(static_cast<const char *>(pipe) + 0x258) || !vb.reqTail)
                    ? "EMPTY (the tail points at the head itself)" : "a request IS linked",
                (unsigned)vb.txnOverVbl);
    }
    if (selector == 3) {
        gRnCalls++;
        const void *si = args ? args->structureInput : nullptr;
        const uint32_t siLen = args ? args->structureInputSize : 0;
        uint32_t slot = 0xffffffff, kind = 0xffffffff;
        const char *recName = "(unreadable structIn)";
        const void *rec = nullptr;
        if (si && siLen >= 0x18 && flush_kptr(si)) {
            slot = *reinterpret_cast<const uint32_t *>(static_cast<const char *>(si) + 0x10);
            rec  = static_cast<const char *>(self) + (slot == 0 ? kUcRecord0Off : kUcRecord1Off);
            kind = *reinterpret_cast<const uint32_t *>(static_cast<const char *>(rec) + kUcRecordKindOff);
            recName = (slot == 0) ? "record 0 at uc+0xf8  -> +0x40 is 0 at init (145d2517): THE ARMING KIND"
                                  : "record 1 at uc+0x140 -> +0x40 is 1 at init (145d252b): NEVER ARMS, NEVER LINKS";
            if (slot == 0) gRnSlot0++; else if (slot == 1) gRnSlot1++; else gRnSlotOther++;
        }
        if (vb.cookie) gRnCookieLiveBefore++;
        gRnLastSlot = slot; gRnLastKind = kind;
        gRnLastCookieB = vb.cookie != nullptr; gRnLastArmB = vb.arm;
        if (gUcMode && gRnLines < kRnBudget && si && siLen && flush_kptr(si)) {
            gRnLines++;
            const uint64_t *q = static_cast<const uint64_t *>(si);
            const uint32_t words = (siLen > 0x18 ? 0x18 : siLen) / 8;
            PEERLOG("ucprobe:   REQNOTIFY structIn %p len %u raw %#018llx %#018llx %#018llx | asyncRef %p "
                    "[" N48_REQNOTIFY_TOKEN "]", si, siLen,
                    (unsigned long long)(words > 0 ? q[0] : 0), (unsigned long long)(words > 1 ? q[1] : 0),
                    (unsigned long long)(words > 2 ? q[2] : 0), args ? (void *)args->asyncReference : nullptr);
            PEERLOG("ucprobe:   REQNOTIFY *** SLOT SELECTOR structIn+0x10 = %u *** -> %s; that record is at %p and its "
                    "+0x40 reads %u (145cfd92 takes the NON-ARMING early-out on non-zero); record+0x10 (already-pending "
                    "gate at 145cfd4a) %p; pipe+0xd8 cookie %p, pipe+0x2a0 arm %u BEFORE this call",
                    slot, recName, rec, kind,
                    rec && flush_kptr(rec) ? *reinterpret_cast<void *const *>(static_cast<const char *>(rec) + 0x10) : nullptr,
                    vb.cookie, vb.arm);
        }
    }

    const IOReturn kr = gOrigDpUcExt ? gOrigDpUcExt(self, selector, args, dispatch, target, reference)
                                     : kIOReturnUnsupported;

    uint32_t a4post = 0xffffffff, beginPost = 0xff;
    if (pipe && flush_kptr(pipe)) a4post = *reinterpret_cast<const uint32_t *>(static_cast<const char *>(pipe) + 0x2a4);
    beginPost = *reinterpret_cast<const uint8_t *>(c + 0x191);
    if (a4post && a4post != 0xffffffff) gDpUcLatched++;
    gDpUcLastKr = (uint32_t)kr; gDpUcLast2a4 = a4post;
    // The same seven fields AFTER the call. `+0x2a0 arm 0 -> 1` is the arm actually happening;
    // `+0x2a4 TransactIR` going non-zero is the STOP condition of this brief.
    ucp_vbl_state va; ucp_read_vbl(pipe, &va);
    if (va.cookie) gUcCookieEverLive = 1;
    if (va.arm > gUcMaxArm) gUcMaxArm = va.arm;
    if (selector == 3) { gRnLastCookieA = va.cookie != nullptr; gRnLastArmA = va.arm; }
    if (gUcMode && vblSel && gVblLines < kVblBudget) {
        gVblLines++;
        PEERLOG("ucprobe:   VBL AFTER  sel %u kr %#x | pipe+0xd8 cookie %p | +0x2a0 arm %u (was %u)%s | +0x2a4 "
                "TransactIR %u (was %u)%s | +0x248 Pending %p | +0x250 Live %p | +0x258/+0x260 %p / %p",
                selector, (unsigned)kr, va.cookie, va.arm, vb.arm,
                (va.arm != vb.arm) ? "  *** THE VBL ARM HAPPENED ***" : "  (unchanged - request_notify_gated never reached 145cfe01)",
                va.transactIR, vb.transactIR,
                (va.transactIR != vb.transactIR) ? "  *** TransactIR ARMED - FIRST TRANSACTION ***" : "",
                va.pending, va.live, va.reqHead, va.reqTail);
    }
    if (logIt)
        PEERLOG("ucprobe:   RETURN sel %u kr %#x | +0x2a4 AFTER %u (was %u)%s | begin AFTER %#x | ring +0x23c %u", selector,
                (unsigned)kr, a4post, a4pre, (a4post != a4pre) ? "  *** LATCHED ***" : "", beginPost,
                (pipe && flush_kptr(pipe)) ? *reinterpret_cast<const uint32_t *>(static_cast<const char *>(pipe) + 0x23c) : 0);
    if (selector == 8 && pred && (uint32_t)kr != predKr && gUcLines < kUcLineBudget) {
        gUcLines++;
        PEERLOG("ucprobe:   *** PREDICTION MISSED: predicted %#x, got %#x - the decode of 145d3182 is wrong "
                "or a condition moved between the read and the call ***", predKr, (unsigned)kr);
    }
    return kr;
}

// Build the one shared vtable copy for IOAccelDisplayPipeUserClient2 and put slot 266 in it. Every guard is
// against gUcSlide, which came from the accelerator's own two anchors before any of this ran.
static bool ucp_build_dpuc_copy(void *uc) {
    if (gDpUcCopyVt) return true;
    void **vt = *reinterpret_cast<void ***>(uc);
    if (!flush_kptr(vt)) { gDpUcGuardRefused++; PEERLOG("ucprobe: REFUSED - client %p has no kernel vtable", uc); return false; }
    struct { unsigned slot; uintptr_t want; const char *name; } g[] = {
        { 0,                   kStaticDpUcD1,          "~IOAccelDisplayPipeUserClient2 D1" },
        { 7,                   kStaticDpUcGetMeta,     "getMetaClass" },
        { kDpUcExtMethodSlot,  kStaticDpUcExtMethod,   "externalMethod" },
        { 286,                 kStaticDpUcClientClose, "clientClose" },
    };
    for (unsigned i = 0; i < sizeof(g) / sizeof(g[0]); i++) {
        const uintptr_t got = reinterpret_cast<uintptr_t>(vt[g[i].slot]) - gUcSlide;
        if (got != g[i].want) {
            gDpUcGuardRefused++;
            PEERLOG("ucprobe: REFUSED - client %p vtable slot %u (%s) = %#lx minus slide %#lx, want %#lx", uc,
                    g[i].slot, g[i].name, (unsigned long)got, (unsigned long)gUcSlide, (unsigned long)g[i].want);
            return false;
        }
    }
    void **copy = static_cast<void **>(IOMalloc((kDpUcVtableSlots + kVtHeader) * sizeof(void *)));
    if (!copy) { gDpUcGuardRefused++; PEERLOG("ucprobe: REFUSED - IOMalloc of the %u-slot copy failed", kDpUcVtableSlots); return false; }
    memcpy(copy, vt - kVtHeader, (kDpUcVtableSlots + kVtHeader) * sizeof(void *));
    gOrigDpUcExt = reinterpret_cast<DpUcExtFn>(vt[kDpUcExtMethodSlot]);
    copy[kVtHeader + kDpUcExtMethodSlot] = reinterpret_cast<void *>(&ucp_hook_ext);
    gDpUcOrigVt = vt;
    __asm__ __volatile__("sfence" ::: "memory");
    gDpUcCopyVt = copy;   // published last: a reader sees either nullptr or a complete table
    PEERLOG("ucprobe: client %p vtable GUARDS PASSED (D1 %#lx, getMetaClass %#lx, externalMethod %#lx, clientClose %#lx, "
            "one slide %#lx); %u-slot copy built, slot %u now ours (%s)", uc, (unsigned long)kStaticDpUcD1,
            (unsigned long)kStaticDpUcGetMeta, (unsigned long)kStaticDpUcExtMethod, (unsigned long)kStaticDpUcClientClose,
            (unsigned long)gUcSlide, kDpUcVtableSlots, kDpUcExtMethodSlot, N48_UCPROBE_TOKEN);
    return true;
}

// =====================================================================================================================
// SWITCH 68, THE HYBRID: WindowServer on the GPU,
// every other process kept off it. The slot-239 hook is installed at tryPatchAcceleratorStop time (ucp_install_at_start,
// inside the accelerator's own start(), before it registers), so it sees every client from the first. The policy is
// hybrid_policy.h's n48_hy_decide (host-tested): switch 68 OFF admits everyone and the hook calls Apple exactly as before;
// ON, a caller that is not named "WindowServer" with uid 88 is REFUSED with kIOReturnNotPermitted and *handler NULL BEFORE
// Apple's newUserClient is called. The switch is read ONCE per call (`on`), and that value feeds the decision and the
// counters. It writes no register, no page table and nothing of Apple's: the refusal writes only the caller's out-pointer.
// Until the `ucprobe 1` verb asks, the 0.0.333 census below stays off (gUcInstalled 0), exactly as when the verb installed it.
// =====================================================================================================================
static volatile uint32_t gHyOn { 0u };              // switch 68; OFF at boot
static uint32_t gUcHooked { 0u };                   // 1 once slot 239 is ours (at accelerator start, or by the verb)
static uint32_t gHyRegisteredAtInstall { 0xffu };   // the accelerator's registered bit when the hook went in (0xff: never)
static n48_hy_counts gHyC {};
static uint64_t gHyOwnerMismatch { 0u };            // newUserClient's owner task is not the calling thread's task (counted)
static uint32_t gHyRefuseLines { 0u }, gHyAdmitLines { 0u };
static constexpr uint32_t kHyRefuseLineBudget = 48u, kHyAdmitLineBudget = 8u;

static IOReturn ucp_hook_new_user_client(void *accel, task_t owner, void *sid, UInt32 type, IOUserClient **handler) {
    if (accel == gAccelObj) {
        const uint32_t on = gHyOn;                   // LATCHED: one reading of switch 68 for this whole call
        char nm[33]; nm[0] = '\0';
        proc_selfname(nm, (int)sizeof(nm));
        const uint32_t uid = (uint32_t)kauth_getuid();
        if (owner != current_task()) gHyOwnerMismatch++;
        const uint32_t dec = n48_hy_decide(nm, uid, on);
        n48_hy_count(&gHyC, dec, nm, uid, on);
        if (dec == N48_HY_REFUSE) {
            if (handler) *handler = nullptr;
            if (gHyRefuseLines < kHyRefuseLineBudget) {
                gHyRefuseLines++;
                PEERLOG(N48_HY_REFUSE_FMT, proc_selfpid(), nm, uid, (unsigned)type, (unsigned long long)gHyC.refused);
            }
            return kIOReturnNotPermitted;            // BEFORE Apple: nothing of the accelerator's is touched
        }
        if (on && gHyAdmitLines < kHyAdmitLineBudget) {
            gHyAdmitLines++;
            PEERLOG(N48_HY_ADMIT_FMT, proc_selfpid(), uid, (unsigned)type, (unsigned long long)gHyC.ws);
        }
    }
    const IOReturn kr = gOrigNewUserClient ? gOrigNewUserClient(accel, owner, sid, type, handler)
                                           : kIOReturnUnsupported;
    if (!gUcInstalled) return kr;                    // The 0.0.333 census starts at `ucprobe 1`, as before
    gUcMinted++;
    if (accel != gAccelObj) { gUcForeign++; return kr; }
    IOUserClient *uc = handler ? *handler : nullptr;
    if (kr != kIOReturnSuccess || !uc || !flush_kptr(uc)) { gUcFailed++; return kr; }
    const char *cls = flush_class(uc);
    const bool isDp = cls && !strcmp(cls, kDpUcClassName);
    if (isDp) gDpUcSeen++;
    if (gUcCensusLines < kUcCensusBudget) {
        gUcCensusLines++;
        PEERLOG("ucprobe: NEWUSERCLIENT #%u type %u -> %p class %s (kr %#x)%s", gUcMinted, (unsigned)type, uc, cls,
                (unsigned)kr, isDp ? "   <<< THE DISPLAY-PIPE USER CLIENT" : "");
    }
    if (!isDp || !gUcMode) return kr;
    if (!ucp_build_dpuc_copy(uc)) return kr;
    void ***slot = reinterpret_cast<void ***>(uc);
    if (*slot == gDpUcCopyVt + kVtHeader) return kr;
    if (*slot != gDpUcOrigVt) { gDpUcGuardRefused++;
        PEERLOG("ucprobe: client %p carries a foreign vtable %p (not %p) - NOT patched", uc, *slot, gDpUcOrigVt); return kr; }
    __asm__ __volatile__("sfence" ::: "memory");
    *slot = gDpUcCopyVt + kVtHeader;
    if (*slot == gDpUcCopyVt + kVtHeader) {
        gDpUcPatched++;
        PEERLOG("ucprobe: client %p PATCHED - externalMethod (slot %u) is now ours, pass-through", uc, kDpUcExtMethodSlot);
    }
    return kr;
}

// Called from tryPatchAcceleratorStop with Apple's vtable `vt` and our unpublished `copy` of it. The
// slide comes from the same two anchors as navi48_x6000_slide (start, slot 184; newSurface, slot 326); slot 239 must then be
// IOGraphicsAccelerator2::newUserClient (0x145bfe02, the ucprobe verb's own guard, CONFIRMED on hardware: "slot 239
// 0xffffff7fb18a4e02 minus slide = 0x145bfe02"). Any mismatch leaves slot 239 Apple's (the hybrid is then INERT and says so).
static void ucp_install_at_start(IOService *accel, void **vt, void **copy) {
    gHyRegisteredAtInstall = (accel && (accel->getState() & kIOServiceRegisteredState)) ? 1u : 0u;
    const uintptr_t start = reinterpret_cast<uintptr_t>(vt[kAccelStartSlot]);
    const uintptr_t slide = start - kStaticAccelStart;
    const uintptr_t ns    = reinterpret_cast<uintptr_t>(vt[kAccelNewSurfaceSlot]);
    const uintptr_t nuc   = reinterpret_cast<uintptr_t>(vt[kAccelNewUserClientSlot]);
    const char *why = nullptr;
    if (gUcHooked) why = "already installed";
    else if (!flush_kptr(reinterpret_cast<void *>(start)) || (slide & 0xfff)) why = "slide (start anchor)";
    else if (ns - slide != kStaticNewSurface) why = "slide (newSurface anchor)";
    else if (nuc - slide != kStaticNewUserClient) why = "slot 239 is not newUserClient";
    if (!why) {
        gUcSlide = slide;
        gOrigNewUserClient = reinterpret_cast<NewUserClientFn>(nuc);
        copy[kVtHeader + kAccelNewUserClientSlot] = reinterpret_cast<void *>(&ucp_hook_new_user_client);
        gUcHooked = 1u;
    }
    PEERLOG("hybrid68: slot-239 hook at accelerator start - accelerator %p %s; slide %#lx; slot 239 %#lx minus slide = %#lx "
            "(want IOGraphicsAccelerator2::newUserClient %#lx) -> %s%s; switch 68 %s [" N48_HY_TOKEN "]", accel,
            gHyRegisteredAtInstall ? "ALREADY REGISTERED" : "not yet registered", (unsigned long)slide, (unsigned long)nuc,
            (unsigned long)(nuc - slide), (unsigned long)kStaticNewUserClient, why ? "NOT INSTALLED: " : "INSTALLED in the copy",
            why ? why : "", gHyOn ? "ON" : "OFF");
}

// Switch 68's three entry points for hw_hook_gfx_neuter (AppleHardwareHook.cpp), which owns the
// verb and its mid-arm guard. Declared in Navi48Ttl.hpp.
uint32_t navi48_hybrid_get(void) { return gHyOn; }
void navi48_hybrid_set(uint32_t on) { gHyOn = on ? 1u : 0u; }
void navi48_hybrid_report(const char *how) {
    PEERLOG(N48_HY_REPORT_FMT, gHyOn ? "ON" : "OFF (default)", how ? how : "", (gHyOn && !gUcHooked) ? N48_HY_INERT_TXT : "",
            gUcHooked ? "INSTALLED" : "NOT installed",
            gHyRegisteredAtInstall == 0xffu ? "never seen" : gHyRegisteredAtInstall ? "ALREADY REGISTERED" : "not yet registered",
            (unsigned long long)gHyC.ws, (unsigned long long)gHyC.others_off, (unsigned long long)gHyC.others_on,
            (unsigned long long)gHyC.refused, (unsigned long long)gHyOwnerMismatch);
}

// action 81 `ucprobe [0|1|2]`: 0 reads, 1 installs + logs, 2 stops logging (the hook stays, pass-through).
// out[0] status (0 ok, 1 no accelerator vtable, 2 slide, 3 slot 239 is not newUserClient, 5 bad argument),
// [1] installed | mode<<32, [2] slide, [3] clients minted | foreign<<32, [4] failed | census lines<<32,
// [5] display-pipe clients SEEN | PATCHED<<32, [6] guard refusals | sel-3 calls<<16 | slot-0<<32 | slot-1<<48,
// [7] externalMethod calls,
// [8] selector 4 count | selector 8 count<<32, [9] selector bitmask (bit n = selector n seen),
// [10] calls that saw +0x2a4 non-zero afterwards | last sel-3 cookie-before<<32, cookie-after<<33,
//      arm-before-nonzero<<34, arm-after-nonzero<<35, (last slot selector + 1)<<36 (4 b), last record+0x40<<40 (8 b),
//      max pipe+0x2a0 ever seen<<48 (8 b), sel-3 calls with the cookie ALREADY live<<56 (8 b),
// [11] last selector | last kr<<32, [12] last +0x2a4 | cookie ever non-NULL<<32.
uint32_t navi48_ucprobe_control(uint64_t arg, uint64_t *out, unsigned count) {
    uint32_t st = 0;
    if (!gFlushLock) gFlushLock = IOLockAlloc();
    if (arg != 0 && arg != 1 && arg != 2) st = 5;
    if (!st && arg == 1 && !gUcInstalled && gUcHooked) {
        // Slot 239 has been ours since the accelerator's start() (ucp_install_at_start); the verb now
        // only starts the census, which is what its install did before.
        gUcInstalled = 1;
        PEERLOG("ucprobe: install - slot 239 already ours since accelerator start (slide %#lx) -> INSTALLED (census on)",
                (unsigned long)gUcSlide);
    }
    if (!st && arg == 1 && !gUcInstalled) {
        if (!gAccelVt || !gAccelObj) {
            st = 1;
            PEERLOG("ucprobe: REFUSED - no accelerator vtable copy (accelerator %p, table %p)", gAccelObj, gAccelVt);
        } else {
            uint32_t sr = 0;
            const uintptr_t slide = navi48_x6000_slide(&sr);
            const uintptr_t nuc = reinterpret_cast<uintptr_t>(gAccelVt[kVtHeader + kAccelNewUserClientSlot]);
            if (!slide) {
                st = 2;
            } else if (nuc - slide != kStaticNewUserClient) {
                st = 3;
            } else {
                gUcSlide = slide;
                gOrigNewUserClient = reinterpret_cast<NewUserClientFn>(nuc);
                __asm__ __volatile__("sfence" ::: "memory");
                gAccelVt[kVtHeader + kAccelNewUserClientSlot] = reinterpret_cast<void *>(&ucp_hook_new_user_client);
                gUcInstalled = 1;
                gUcHooked = 1u;   // The start-time install was refused; the verb's late one carries switch 68 too
            }
            PEERLOG("ucprobe: install - accelerator %p slide %#lx (reason %u); slot %u %#lx minus slide = %#lx "
                    "(want IOGraphicsAccelerator2::newUserClient %#lx) -> %s", gAccelObj, (unsigned long)slide, sr,
                    kAccelNewUserClientSlot, (unsigned long)nuc, (unsigned long)(slide ? nuc - slide : 0),
                    (unsigned long)kStaticNewUserClient,
                    st == 0 ? "INSTALLED (newUserClient now ours)" : st == 2 ? "REFUSED: slide" : "REFUSED: slot is not newUserClient");
        }
    }
    if (!st) {
        if (arg == 1 && gUcInstalled) gUcMode = 1;
        else if (arg == 2) gUcMode = 0;
    }
    PEERLOG("ucprobe: control %llu -> status %u; installed %u mode %u; clients minted %u (foreign %u, failed %u); "
            "display-pipe clients seen %u patched %u (guard refusals %u); externalMethod calls %u "
            "[sel 4 = transaction_begin: %u | sel 8 = transaction_end: %u | selector bitmask %#x]; "
            "calls after which pipe+0x2a4 was non-zero: %u; last sel %u kr %#x +0x2a4 %u",
            (unsigned long long)arg, st, gUcInstalled, gUcMode, gUcMinted, gUcForeign, gUcFailed, gDpUcSeen,
            gDpUcPatched, gDpUcGuardRefused, gDpUcCalls, gDpUcSel4, gDpUcSel8, gDpUcSelMask, gDpUcLatched,
            gDpUcLastSel, gDpUcLastKr, gDpUcLast2a4);
    PEERLOG("ucprobe: REQNOTIFY CENSUS (" N48_REQNOTIFY_TOKEN "): sel-3 calls %u = slot 0 (ARMING, uc+0xf8) %u + "
            "slot 1 (NEVER ARMS, uc+0x140) %u + out of range %u; of those, %u arrived with pipe+0xd8 ALREADY NON-NULL. "
            "Last sel-3: slot %d, that record's +0x40 %d, cookie before/after %u/%u, pipe+0x2a0 before/after %u/%u. "
            "Max pipe+0x2a0 ever seen here %u; cookie ever non-NULL %u",
            gRnCalls, gRnSlot0, gRnSlot1, gRnSlotOther, gRnCookieLiveBefore,
            gRnLastSlot == 0xffffffff ? -1 : (int)gRnLastSlot, gRnLastKind == 0xffffffff ? -1 : (int)gRnLastKind,
            gRnLastCookieB, gRnLastCookieA, gRnLastArmB, gRnLastArmA, gUcMaxArm, gUcCookieEverLive);
    const uint64_t v[13] = {
        st, (uint64_t)gUcInstalled | ((uint64_t)gUcMode << 32), (uint64_t)gUcSlide,
        (uint64_t)gUcMinted | ((uint64_t)gUcForeign << 32), (uint64_t)gUcFailed | ((uint64_t)gUcCensusLines << 32),
        (uint64_t)gDpUcSeen | ((uint64_t)gDpUcPatched << 32),
        (uint64_t)(gDpUcGuardRefused & 0xffff) | ((uint64_t)(gRnCalls & 0xffff) << 16) |
            ((uint64_t)(gRnSlot0 & 0xffff) << 32) | ((uint64_t)(gRnSlot1 & 0xffff) << 48),
        gDpUcCalls,
        (uint64_t)gDpUcSel4 | ((uint64_t)gDpUcSel8 << 32), gDpUcSelMask,
        (uint64_t)gDpUcLatched | ((uint64_t)(gRnLastCookieB != 0) << 32) | ((uint64_t)(gRnLastCookieA != 0) << 33) |
            ((uint64_t)(gRnLastArmB != 0) << 34) | ((uint64_t)(gRnLastArmA != 0) << 35) |
            ((uint64_t)((gRnLastSlot == 0xffffffff ? 0u : gRnLastSlot + 1u) & 0xf) << 36) |
            ((uint64_t)((gRnLastKind == 0xffffffff ? 0xffu : gRnLastKind) & 0xff) << 40) |
            ((uint64_t)(gUcMaxArm & 0xff) << 48) | ((uint64_t)(gRnCookieLiveBefore & 0xff) << 56),
        (uint64_t)gDpUcLastSel | ((uint64_t)gDpUcLastKr << 32),
        (uint64_t)gDpUcLast2a4 | ((uint64_t)gUcCookieEverLive << 32),
    };
    if (out) for (unsigned i = 0; i < count && i < 13; i++) out[i] = v[i];
    return st;
}
