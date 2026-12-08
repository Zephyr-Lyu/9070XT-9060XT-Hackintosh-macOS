//
//  Navi48BringupInternal.hpp — state shared by the Navi48Bringup*.cpp translation units.
//  Internal to the bring-up kext: not an interface for other modules. Each name here was file-static in
//  Navi48Bringup.cpp before the split; it is defined once, in the .cpp named next to it.
//
#pragma once

extern amdgpu::BringupContext gBringup;   // Navi48Bringup.cpp: one ladder per boot
extern IOLock    *gScanoutLock;   // Navi48BringupScanout.cpp
extern IOLock *gFmLock;   // Navi48BringupScanout.cpp
extern IOLock   *gSfLock;   // Navi48BringupScanout.cpp
uint32_t scanout_sdma_copies(amdgpu::DeviceContext &dev, amdgpu::SDMAInstance &inst, const uint64_t *srcMc, const uint64_t *dstMc, const uint32_t *bytes, uint32_t n, uint32_t fenceValue, uint32_t timeoutMs, uint64_t *usOut, uint32_t *lastFenceOut);   // Navi48BringupScanout.cpp
extern IOService *gBringupPci;   // Navi48Bringup.cpp
extern IOLock *gVramMmLock;   // Navi48Bringup.cpp
extern n48_cg_poison  gCgPoison;   // Navi48Bringup.cpp
extern volatile uint32_t gMmPrioOn;   // Navi48Bringup.cpp
extern volatile uint32_t gMmPrioNesting;   // Navi48Bringup.cpp
extern uintptr_t gMmPrioOwner;   // Navi48Bringup.cpp
extern n48_mmprio_stats gMmPrioStats;   // Navi48Bringup.cpp

// clock_get_uptime ticks to whole microseconds, mirroring AppleHardwareHook.cpp's n48_pol_ns (which
// converts to nanoseconds); microseconds are what IODelay and gfx_mmprio.h's 4 ms bound are already expressed in.
static inline uint64_t navi48_mmprio_us(uint64_t t0, uint64_t t1) {
	uint64_t ns = 0ull;
	if (t1 >= t0) absolutetime_to_nanoseconds(t1 - t0, &ns);
	return ns / 1000ull;
}

static inline uint64_t dp_snapshot_now_ns(){uint64_t t=0,ns=0;clock_get_uptime(&t);absolutetime_to_nanoseconds(t,&ns);return ns;}
extern n48_mmhold_stats gMmHold;   // Navi48Bringup.cpp
__attribute__((noinline)) void mm_hold_note(uint64_t h0, uint32_t tag, uint32_t dwords = 0u);   // Navi48Bringup.cpp
__attribute__((noinline)) void mm_lockwait_note(uint64_t l0);   // Navi48Bringup.cpp
extern n48_c88_watch gC88W;   // Navi48Bringup.cpp
void c88_now(uint64_t *wallS, uint32_t *wallUs, uint64_t *upMs);   // Navi48Bringup.cpp

// Refusal / status codes shared by both entry points (out[0]). 0 = done and verified.
enum : uint32_t {
	kScanStOk = 0, kScanStNoContext = 1, kScanStNoFramebuffer = 2, kScanStGeom = 3, kScanStMcBase = 4,
	kScanStQueue = 5, kScanStQueueBusy = 6, kScanStAlloc = 7, kScanStSourceCtl = 8, kScanStPreflight = 9,
	kScanStFence = 10, kScanStReadback = 11, kScanStPlan = 12, kScanStInterlock = 13, kScanStRing = 14,
	kScanStNoSave = 15,
	// (G2) the named refusals of `accel scanout 7`'s source window.
	kScanStGcrAlign = 18, kScanStGcrRange = 19, kScanStGcrOverlap = 20,
	// A writer into the console refused because flip mode is ON (the display may be
	// scanning B, and A is flip mode's to write: only the flip path and its restore write A or B while the switch is ON).
	kScanStFlipMode = 21,
	// `scanout 9` / `scanout 10` refused; out[1] names why (apple/scanout_full.h N48_SF_*).
	kScanStFull = 22,
};
extern n48_mmt_table gMmTk;   // Navi48Bringup.cpp
extern IOService *gBringupSelf;   // Navi48Bringup.cpp
extern bool gSdmaDccDefaultDone;   // Navi48BringupVram.cpp
void navi48_sdmadcc_default(void);   // Navi48BringupVram.cpp
