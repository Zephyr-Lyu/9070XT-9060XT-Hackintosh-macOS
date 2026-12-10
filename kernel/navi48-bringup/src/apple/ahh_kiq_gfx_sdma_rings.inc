// ahh_kiq_gfx_sdma_rings.inc — part of AppleHardwareHook.cpp: route 1 (KIQ stamp), gfxmap / gfxstate and sdmamap / sdmastate.
// Included in place by AppleHardwareHook.cpp (one translation unit: the statics and the order are those of the
// original single file). Not compiled on its own.

// ===========================================================================
// route 1 — satisfy Apple's KIQ stamp wait from software.   Actions 34/35
// ===========================================================================
//
// WHAT waitForHwStamp ACTUALLY WAITS FOR — read out of the binary, not assumed.
// (com.apple.kext.AMDRadeonX6000, Tahoe 26.6.2 x86_64; the extracted kext's
//  __TEXT vmaddr is 0xbdbd000, so these file addresses ARE the static ones.)
//
//   AMDKIQHWChannel::submitKIQFrame  @0xbe18956
//     0xbe18966  call *0x140(ring vtbl)      ; "KIQ ring is disabled" gate
//     0xbe18970  ff 83 80 00 00 00           ; incl 0x80(%rbx)   <-- chan+0x80++
//     0xbe1897f  call AMDCommandRing::commitBlock(0x20)
//     0xbe1898b  call *0x158(ring vtbl)      ; writeTail (rings the doorbell)
//     0xbe18991  8b b3 80 00 00 00           ; mov esi,[rbx+0x80]  <-- THE STAMP
//     0xbe1899a  call AMDHWChannel::waitForHwStamp(esi)
//
//   => THE STAMP IS THE POST-INCREMENT VALUE OF chan+0x80. Not a frame-local
//      counter, not a GPU sequence number: literally the channel's own submitted
//      counter, read back from memory one instruction before the call. So
//      writing chan+0x84 = chan+0x80 is exactly the value the wait is looking
//      for, and nothing else has to be derived.
//
//   AMDHWChannel::waitForHwStamp(uint32 stamp)  @0xbe08824
//     0xbe08839  call *0x150(vtbl)           ; AMDHWChannel::isEnabled @0xbe08382
//     0xbe08847  89 d8 41 2b 86 84 00 00 00  ; eax = stamp - [r14+0x84]
//     0xbe08850  85 c0                       ; test eax,eax
//     0xbe08852  jle  0xbe088f2              ; -> mov al,1 ; return TRUE
//     ... timeout 0x4c4b40 us (5 s), interval 0x64 (100 us), then the loop:
//     0xbe088ae  call IAMDHWInterface::pollWait(ctx)
//     0xbe088c0  ff 90 a8 01 00 00           ; call *0x1a8(vtbl)
//                                            ;   = AMDHWChannel::checkForTimestampUpdate
//     0xbe088c6  41 39 9e 84 00 00 00        ; cmp [r14+0x84], ebx   <-- MEMORY
//     0xbe088cd  79 11                       ; jns -> leave the loop
//     0xbe088cf  call *0x2a0(chan+0x20 vtbl) ; keep-polling predicate
//     0xbe088de  jne 0xbe088ae               ; the back edge
//     0xbe088e0  41 2b 9e 84 00 00 00        ; ebx -= [r14+0x84]      <-- MEMORY
//     0xbe088e9  0f 9e c0                    ; setle al  -> return (stamp<=done)
//
//   => THE LOOP RE-READS chan+0x84 FROM MEMORY ON EVERY ITERATION (0xbe088c6 and
//      0xbe088e0 are both memory operands inside/after the back edge at
//      0xbe088de). There is no cached register copy, so a store made by another
//      thread IS observed. Nothing here is volatile-qualified in Apple's source,
//      but the call to vtbl[0x1a8] between iterations is an opaque call, which
//      is why the compiler had to reload it.
//
// WHY WRITING chan+0x84 = chan+0x80 IS SELF-PROTECTING
//
//   AMDHWChannel::checkForTimestampUpdate @0xbe084c4, the thing the loop calls
//   before every compare, starts:
//     0xbe084cb  44 8b b7 84 00 00 00        ; r14d = [rdi+0x84]
//     0xbe084d2  44 39 b7 80 00 00 00        ; cmp  [rdi+0x80], r14d
//     0xbe084d9  jne  ...                    ; equal -> xor eax,eax ; return
//   so once +0x84 == +0x80 it returns immediately and never reaches
//   AMDHWChannel::timestampUpdated @0xbe08502, whose PATH B is
//     0xbe08548  48 8b 83 c0 00 00 00        ; rax = [rbx+0xc0]
//     0xbe0854f  8b 10                       ; edx = *rax
//     0xbe08551  89 93 84 00 00 00           ; [rbx+0x84] = edx
//   i.e. it would otherwise OVERWRITE +0x84 from the writeback dword. Making the
//   two words equal is therefore the one value that both satisfies the wait and
//   stops Apple's own code from undoing it.
//
// WHAT THE 13 SEP 22:44 RUN PROVED, AND THE TWO CORRECTIONS IT FORCED
//
//   (A) THE STALE COUNT. The FIRST pm4powerup, run before kiqenable, already left
//       submitted = 1 / completed = 0: submitKIQFrame's `incl [rbx+0x80]`
//       @0xbe18970 runs BEFORE the ring-enabled gate can refuse the frame. So the
//       poller armed on a channel that was already "submitted > completed", fired
//       at ~0 ms on that stale count, wrote 1 and exited — before the second
//       pm4powerup had submitted anything. The fix is a BASELINE: sample
//       chan+0x80 at arm time and require submitted > baseline as well as
//       submitted > completed.
//
//   (B) APPLE OVERWROTE US. The second pm4powerup submitted (KIQ ring wptr 0->32),
//       chan+0x80 went to 2, and chan+0x84 read back 0 — our 1 was gone.
//       waitForHwStamp's loop calls vtbl[0x1a8] = checkForTimestampUpdate
//       @0xbe084c4 on every iteration, which calls timestampUpdated @0xbe08502,
//       which copies the UNTOUCHED write-back dword over whatever we put in +0x84.
//       Writing +0x84 is therefore writing the wrong word. Emulate the GPU
//       instead: write the dword that [chan+0xc0] POINTS AT and let Apple's own
//       code propagate it.
//
//   WHAT [chan+0xc0] IS — AMDHWChannel::init @0xbe07bbe, CONFIRMED:
//     0xbe07caa  call *0x148(vtbl)            ; a per-class predicate
//     0xbe07cb4  48 8d 83 84 00 00 00         ; TRUE  -> rax = this+0x84
//     0xbe07cbd  ...call *0x348 / *0x358 on [this+0x20] (the IAMDHWInterface)
//     0xbe07cdf  48 89 83 b0 00 00 00         ; FALSE -> [this+0xb0] = rax
//     0xbe07ce6  48 89 83 c0 00 00 00         ;          [this+0xc0] = rax
//   GFX10KIQHWChannel's vtbl[0x148] is 0xbe4a5f6 = `xor eax,eax ; ret` — FALSE.
//   So on THIS channel +0xc0 is NOT self-referential: it equals +0xb0 and points
//   into the interface's timestamp write-back memory. A plain 32-bit CPU store
//   there is exactly what the GPU's EOP write-back would have done.
//
//   WHICH PATH timestampUpdated TAKES — CONFIRMED, statically, no live read
//   needed. PATH A (the AMDSWScheduler one) runs only when [chan+0xe0] != -1.
//   init sets +0xe0 = -1 at 0xbe07c66 and only ONE site ever changes it:
//     0xbe07d9f  call *0x1c8(vtbl)  ; must be TRUE
//     0xbe07dc3  call AMDSWScheduler::addHWChannel(this, id)  ; must be TRUE
//     0xbe07dd0  48 89 83 e0 00 00 00   ; [this+0xe0] = (int)[this+0xc]
//   GFX10KIQHWChannel's vtbl[0x1c8] is 0xbe4a610 = `call *0x140(vtbl) ; xor al,1`
//   and its vtbl[0x140] is 0xbe4a5ee = `mov al,1 ; ret`, so 0x1c8 returns FALSE,
//   addHWChannel is never called, and +0xe0 STAYS -1. The KIQ channel always
//   takes PATH B. (kiqchan prints +0xe0 anyway, as the positive control.)
//   PATH A would not have changed the answer: SWScheduler::timestampUpdated
//   @0xbe17e58 also reads `*(uint32*)[chan+0xc0]` (0xbe17ec4 `mov edx,(%rax)`)
//   and also stores into chan+0x84 through its third argument (0xbe17f79/f80).
//
//   NOTHING REFRESHES THE DWORD FIRST. checkForTimestampUpdate calls vtbl[0x2d0]
//   before timestampUpdated; on this class that is 0xbe4a710 =
//   `push rbp ; mov rsp,rbp ; pop rbp ; ret` — an empty stub. The read is a plain
//   load of a kernel-mapped dword, so our store is visible to it.
//
//   THE 300 ms FALLBACK. If Apple does not propagate (no wait in flight, so
//   checkForTimestampUpdate is never called), the poller writes chan+0x84
//   directly and LOGS that the fallback was needed — because "we had to do it
//   ourselves" and "Apple did it for us" are different findings and the run must
//   not blur them.
//
// WHY A KERNEL THREAD AND NOT THE WORK LOOP
//
//   pm4powerup (action 31) blocks inside waitForHwStamp for the full 5 s while
//   holding the external-method path, and an IOTimerEventSource fires on the
//   work loop whose gate that same path can be holding. A plain kernel thread
//   started with kernel_thread_start owes nothing to either, so it keeps polling
//   while pm4powerup is stuck. Falling off the end of the continuation is the
//   supported way to end it - IOCreateThread hands kernel_thread_start an
//   IOThreadFunc that simply returns.
//
// THIS VERB WRITES 32-BIT WORDS OF ONE IDENTIFIED APPLE OBJECT (the write-back
// dword it owns, and chan+0x84 only as a logged fallback) AND NOTHING ELSE. No
// MMIO, no doorbell, no register. It is an instrument (route 1), not a fix;
// route 2 - wiring the doorbell to a real gfx12 queue through MES - is the
// honest answer.

static constexpr uintptr_t kChannelSubmittedOff = 0x80;   // submitKIQFrame's incl
static constexpr uintptr_t kChannelCompletedOff = 0x84;   // what waitForHwStamp reads
// AMDHWChannel::init @0xbe07ce6 stores the write-back pointer here; PATH B of
// timestampUpdated @0xbe08548 reads `*(uint32_t *)[chan+0xc0]`. 32-bit, and no
// second word at +0xc4 is consulted by either path.
static constexpr uintptr_t kChannelWritebackOff = 0xc0;
// -1 here means timestampUpdated takes PATH B (0xbe0850b `cmpq $-1, 0xe0(%rdi)`).
static constexpr uintptr_t kChannelSchedIdOff   = 0xe0;
// The IAMDHWRing* AMDHWChannel::init stored at 0xbe07c39. Identical to the PM4
// engine's own +0x70 on every run so far; kiqchan cross-checks them rather than
// trusting either alone.
static constexpr uintptr_t kChannelRingPtrOff   = 0x30;
static constexpr uint32_t  kKiqChannelId        = 1;      //: engine+0xe0 is id 1
// measured this live: the KIQ channel's vtbl[0x328] is
// GFX10KIQHWChannel::writeDataCmdPacket @0xbe4a48c. Used as a class identity
// check, the same way kiqenable checks slot 0x130 before calling enable().
static constexpr uintptr_t kVaKiqWriteDataCmd   = 0x0be4a48cULL;

static constexpr uint32_t kKiqPollIntervalMs = 5;
static constexpr uint32_t kKiqPollBudgetMs   = 60000;     // hard lifetime bound (0.0.180: was 20 s; pm4powerup can take 15 s of stamp waits)
// How long we give Apple's own checkForTimestampUpdate to copy the write-back
// dword into chan+0x84 before we do it ourselves and say so.
static constexpr uint32_t kKiqPropWaitMs     = 300;
// After the last settle, this much silence ends the run early. Anything shorter
// would cut off a second MAP_QUEUES; anything longer just burns the 20 s budget.
static constexpr uint32_t kKiqQuietMs        = 20000;    // 2 s left the UNMAP frames unstamped - outlive the powerUp call

enum : uint32_t {
    kKiqPollIdle     = 0,
    kKiqPollArmed    = 1,
    kKiqPollFired    = 2,   // fired at least once, still awaiting propagation
    kKiqPollTimedOut = 3,   // hit the 20 s bound
    kKiqPollSettled  = 4,   // completed == submitted and quiet for kKiqQuietMs
};
// A FACT, not a state — OR'd into pollState so it rides out on the same scalar.
static constexpr uint32_t kKiqPathBFlag = 0x100;

static volatile uint32_t gKiqPollLive  { 0 };   // CAS'd 0->1 to claim the arm
static volatile uint32_t gKiqPollState { kKiqPollIdle };
static void * volatile   gKiqPollChan  { nullptr };
static volatile uint32_t gKiqBaseline  { 0 };   // (A) chan+0x80 at arm time
static volatile uint32_t gKiqFires     { 0 };   // write-back-dword writes made
static volatile uint32_t gKiqFallbacks { 0 };   // direct chan+0x84 writes made
static volatile uint32_t gKiqLastWrit  { 0 };   // stamp value of the last fire
static volatile uint32_t gKiqLastProp  { 0xFFFFFFFFu }; // ms fire -> propagation
static volatile uint32_t gKiqPollMs    { 0 };   // total accounted ms
static void * volatile   gKiqWbPtr     { nullptr };     // [chan+0xc0] at arm time
static volatile uint32_t gKiqPathB     { 0 };   // chan+0xe0 == -1 at arm time

// The poller. Runs on its own kernel thread; touches only the channel it was
// handed, the write-back dword that channel owns, and — as a logged fallback —
// the one dword at chan+0x84.
//
// It EMULATES THE GPU rather than Apple: the GPU's EOP write-back lands in
// *[chan+0xc0], and Apple's checkForTimestampUpdate @0xbe084c4 ->
// timestampUpdated @0xbe08502 PATH B is what moves it into chan+0x84. Writing
// +0x84 ourselves is what 0.0.175 did, and 0xbe08551 copied 0 straight back over
// it. See the derivation block above.
static void kiq_stamp_poller(void *param, wait_result_t /*wr*/) {
    char *c = reinterpret_cast<char *>(param);
    volatile uint32_t *submitted = reinterpret_cast<volatile uint32_t *>(c + kChannelSubmittedOff);
    volatile uint32_t *completed = reinterpret_cast<volatile uint32_t *>(c + kChannelCompletedOff);
    volatile uint32_t *wb        = reinterpret_cast<volatile uint32_t *>(gKiqWbPtr);

    const uint32_t baseline = gKiqBaseline;

    uint32_t elapsedMs   = 0;
    uint32_t lastHandled = baseline;   // highest stamp we have already fired for
    uint32_t fireMs      = 0;          // when the outstanding fire happened
    uint32_t settledMs   = 0;          // when the last propagation/fallback landed
    bool     awaiting    = false;      // a fire is outstanding, not yet propagated
    bool     everFired   = false;

    for (;;) {
        const uint32_t s = *submitted;
        const uint32_t d = *completed;
        gKiqPollMs = elapsedMs;

        // ---- (A) a NEW submission, measured against the baseline --------------
        // SIGNED, exactly as Apple compares it: 0xbe08847 does
        // `eax = stamp - [0x84]` then `jle`, and 0xbe088e9 is `setle`. A signed
        // difference is what wraps correctly, so use the same one. The baseline
        // term is what 0.0.175 lacked: the first pm4powerup had already left
        // submitted = 1 / completed = 0 through submitKIQFrame's incl @0xbe18970
        // running ahead of the ring-enabled gate, so `s > d` alone fired on a
        // count that predated the arm.
        if (!awaiting &&
            (int32_t)(s - lastHandled) > 0 &&
            (int32_t)(s - d) > 0) {
            if (wb) {
                const uint32_t wbBefore = *wb;
                *wb = s;                              // ---- (B) emulate the GPU
                __asm__ __volatile__("mfence" ::: "memory");
                gKiqFires   = gKiqFires + 1;
                gKiqLastWrit = s;
                gKiqLastProp = 0xFFFFFFFFu;
                gKiqPollState = kKiqPollFired | gKiqPathB;
                HWLOG("kiqstamp: FIRE #%u at ~%u ms — baseline %#x, submitted(+0x80) "
                      "%#x, completed(+0x84) %#x ; wrote the WRITE-BACK dword "
                      "*(%p) %#x -> %#x (the word AMDHWChannel::timestampUpdated "
                      "@0xbe08551 copies into +0x84). NOT writing +0x84 directly.",
                      gKiqFires, elapsedMs, baseline, s, d,
                      (void *)wb, wbBefore, s);
            } else {
                // Guarded at arm time; reaching here means [chan+0xc0] was NULL,
                // so there is no GPU-side word to emulate and the only lever left
                // is the one 0.0.175 used. Say so loudly - the result means
                // something different.
                *completed = s;
                __asm__ __volatile__("mfence" ::: "memory");
                gKiqFires     = gKiqFires + 1;
                gKiqFallbacks = gKiqFallbacks + 1;
                gKiqLastWrit  = s;
                gKiqLastProp  = 0xFFFFFFFFu;
                gKiqPollState = kKiqPollFired | gKiqPathB;
                HWLOG("kiqstamp: FIRE #%u at ~%u ms — baseline %#x, submitted %#x, "
                      "completed %#x ; [chan+0xc0] is NULL so there is NO write-back "
                      "dword — wrote chan+0x84 = %#x directly (FALLBACK-ONLY MODE; "
                      "Apple's 0xbe08551 can still overwrite this)",
                      gKiqFires, elapsedMs, baseline, s, d, s);
            }
            lastHandled = s;
            fireMs      = elapsedMs;
            // Only the write-back path has anything to wait FOR. In fallback-only
            // mode we already wrote +0x84, so entering the awaiting state would
            // make the very next tick log a "PROPAGATED" that was our own store
            // read back — a lie the run would carry forward.
            awaiting    = (wb != nullptr);
            if (!awaiting) settledMs = elapsedMs;
            everFired   = true;
        }
        // ---- propagation, or the fallback that admits it did not happen -------
        else if (awaiting) {
            if ((int32_t)(d - gKiqLastWrit) >= 0) {
                gKiqLastProp = elapsedMs - fireMs;
                gKiqPollState = kKiqPollFired | gKiqPathB;
                HWLOG("kiqstamp: PROPAGATED after ~%u ms — completed(+0x84) = %#x "
                      ">= the %#x we wrote; Apple's own checkForTimestampUpdate "
                      "@0xbe084c4 -> timestampUpdated @0xbe08502 moved it. "
                      "waitForHwStamp's `stamp - [0x84] <= 0` (0xbe08852 / "
                      "0xbe088e0) is satisfied WITHOUT us touching +0x84.",
                      gKiqLastProp, d, gKiqLastWrit);
                awaiting  = false;
                settledMs = elapsedMs;
            } else if (elapsedMs - fireMs >= kKiqPropWaitMs) {
                *completed = gKiqLastWrit;
                __asm__ __volatile__("mfence" ::: "memory");
                gKiqFallbacks = gKiqFallbacks + 1;
                gKiqPollState = kKiqPollFired | gKiqPathB;
                HWLOG("kiqstamp: FALLBACK NEEDED after ~%u ms — completed(+0x84) "
                      "was still %#x, not the %#x in the write-back dword, so "
                      "nothing called checkForTimestampUpdate. Wrote chan+0x84 = "
                      "%#x directly (fallback #%u). The write-back dword still "
                      "holds %#x, so 0xbe08551 cannot undo it this time.",
                      kKiqPropWaitMs, d, gKiqLastWrit, gKiqLastWrit,
                      gKiqFallbacks, gKiqLastWrit);
                awaiting  = false;
                settledMs = elapsedMs;
            }
        }
        // ---- quiet exit: settled, and no new submission for kKiqQuietMs -------
        else if (everFired &&
                 (int32_t)(s - d) <= 0 &&
                 elapsedMs - settledMs >= kKiqQuietMs) {
            gKiqPollState = kKiqPollSettled | gKiqPathB;
            HWLOG("kiqstamp: SETTLED — completed(+0x84) = %#x, submitted(+0x80) = "
                  "%#x, no new submission for %u ms. %u fire(s), %u fallback(s); "
                  "stopping after ~%u ms of the %u ms budget.",
                  d, s, kKiqQuietMs, gKiqFires, gKiqFallbacks,
                  elapsedMs, kKiqPollBudgetMs);
            break;
        }

        if (elapsedMs >= kKiqPollBudgetMs) {
            gKiqPollState = (everFired ? kKiqPollFired : kKiqPollTimedOut) | gKiqPathB;
            HWLOG("kiqstamp: BOUND REACHED at %u ms — submitted(+0x80) = %#x, "
                  "completed(+0x84) = %#x, baseline %#x, %u fire(s), %u "
                  "fallback(s)%s",
                  elapsedMs, s, d, baseline, gKiqFires, gKiqFallbacks,
                  everFired ? "" : " — NOTHING was submitted past the baseline");
            break;
        }
        IOSleep(kKiqPollIntervalMs);
        elapsedMs += kKiqPollIntervalMs;     // accounted, IOSleep granularity
    }

    gKiqPollMs = elapsedMs;
    __asm__ __volatile__("mfence" ::: "memory");
    gKiqPollLive = 0;
    // Return terminates the thread: kernel_thread_start's continuation is called
    // through Call_continuation, which terminates on return — which is why
    // IOCreateThread can take a plain void-returning IOThreadFunc.
}

// Locate the KIQ channel and verify its identity. Read-only; fills `out`.
// Returns the channel on success, nullptr (with a log line) on refusal.
// `outEngine`, when non-null, receives the PM4 engine the channel was found on,
// so kiqchan can cross-check engine+0x70 against chan+0x30 instead of trusting
// either pointer alone.
static void *kiq_locate_channel(KiqStampInfo *out, const char *tag,
                                void **outEngine = nullptr) {
    if (!gHardware) { HWLOG("%s: no Hardware pointer", tag); return nullptr; }

    // The slide is optional here (we call nothing), but when it IS available the
    // class check is free, so take it: a wrong object is the only way this verb
    // could write somewhere it should not.
    bool haveSlide = false; uintptr_t slide = 0;
    if (gOrigRingGetHead) {
        const uintptr_t gh = reinterpret_cast<uintptr_t>(gOrigRingGetHead);
        if ((gh & 0xFFFULL) == (kVaRingGetHead & 0xFFFULL)) {
            slide = gh - kVaRingGetHead;
            haveSlide = (slide & 0xFFFULL) == 0;
        }
    }

    char  *hw   = reinterpret_cast<char *>(gHardware);
    void **engs = reinterpret_cast<void **>(hw + kHardwareEnginesOff);
    for (unsigned e = 0; e < kHardwareEngineSlots; e++) {
        void *eng = engs[e];
        if (!eng || reinterpret_cast<uintptr_t>(eng) < kKernelHalfBase) continue;
        char *pe = reinterpret_cast<char *>(eng);
        if (*reinterpret_cast<volatile uint32_t *>(pe + 0x348) != 5) continue;  // the PM4 engine

        void *kiq = *reinterpret_cast<void **>(pe + 0xe0);
        if (!kiq || reinterpret_cast<uintptr_t>(kiq) < kKernelHalfBase) {
            HWLOG("%s: engine+0xe0 (KIQ chan) = %p is not a kernel pointer - REFUSING",
                  tag, kiq);
            return nullptr;
        }
        char *kc = reinterpret_cast<char *>(kiq);

        // Identity 1: the id field, read exactly the way poke-completion reads it
        // for chan 14 (chan+0x0c, the same word GFX10KIQHWChannel's own getter at
        // 0xbe18a2c returns).
        const uint32_t id = *reinterpret_cast<volatile uint32_t *>(kc + kChannelIdOff);
        const uint32_t sub = *reinterpret_cast<volatile uint32_t *>(kc + kChannelSubmittedOff);
        const uint32_t don = *reinterpret_cast<volatile uint32_t *>(kc + kChannelCompletedOff);
        if (out) { out->chan = (uint64_t)(uintptr_t)kiq; out->id = id;
                   out->submitted = sub; out->completed = don; }

        HWLOG("%s: KIQ chan=%p id=%u submitted(+0x80)=%#x completed(+0x84)=%#x",
              tag, kiq, id, sub, don);

        if (id != kKiqChannelId) {
            HWLOG("%s: chan+0x0c reads %u, expected %u (: engine+0xe0 IS the "
                  "id-1 channel) - REFUSING, nothing written", tag, id, kKiqChannelId);
            return nullptr;
        }

        // Identity 2: the class, when a slide is available.
        if (haveSlide) {
            void **kvt = *reinterpret_cast<void ***>(kiq);
            if (!kvt || reinterpret_cast<uintptr_t>(kvt) < kKernelHalfBase) {
                HWLOG("%s: KIQ chan has no vtable - REFUSING", tag);
                return nullptr;
            }
            const uintptr_t st = reinterpret_cast<uintptr_t>(kvt[0x328 / 8]) - slide;
            if (st != kVaKiqWriteDataCmd) {
                HWLOG("%s: vtbl[0x328] is 0x%llx, not GFX10KIQHWChannel::"
                      "writeDataCmdPacket (0x%llx) - this is not the KIQ channel, "
                      "REFUSING", tag, (unsigned long long)st,
                      (unsigned long long)kVaKiqWriteDataCmd);
                return nullptr;
            }
            HWLOG("%s: class CONFIRMED - vtbl[0x328] static = 0x%llx (slide %#llx)",
                  tag, (unsigned long long)st, (unsigned long long)slide);
        } else {
            HWLOG("%s: no ring-hook slide yet, so the class check is SKIPPED; "
                  "identity rests on chan+0x0c == %u alone", tag, kKiqChannelId);
        }

        // The write-back dword and the PATH A/B discriminator. Both are
        // plain reads, both are the evidence the 22:44 run was missing, and both
        // ride out on scalars so a log flood cannot erase them (rule 14).
        void *wbp = *reinterpret_cast<void **>(kc + kChannelWritebackOff);
        const uint64_t e0 = *reinterpret_cast<volatile uint64_t *>(kc + kChannelSchedIdOff);
        const uint64_t b0 = *reinterpret_cast<volatile uint64_t *>(kc + 0xb0);
        uint32_t wbv = 0;
        const bool wbOk = wbp && reinterpret_cast<uintptr_t>(wbp) >= kKernelHalfBase;
        if (wbOk) wbv = *reinterpret_cast<volatile uint32_t *>(wbp);
        if (out) { out->wbPtr = (uint64_t)(uintptr_t)wbp; out->wbValue = wbv; }
        HWLOG("%s: writeback [chan+0xc0] = %p %s ; *[0xc0] = %#x ; chan+0xb0 = "
              "0x%llx (init @0xbe07cdf/0xbe07ce6 set them together) ; chan+0xe0 = "
              "0x%llx -> timestampUpdated takes PATH %s",
              tag, wbp,
              wbOk ? "(kernel)" : "*** NOT A KERNEL POINTER - fallback only ***",
              wbv, (unsigned long long)b0, (unsigned long long)e0,
              (e0 == 0xFFFFFFFFFFFFFFFFULL)
                  ? "B (0xbe08548: [0x84] = *[0xc0])"
                  : "A (0xbe08515: AMDSWScheduler::timestampUpdated)");
        if (wbOk && wbp == static_cast<void *>(kc + kChannelCompletedOff)) {
            // Would mean vtbl[0x148] returned TRUE and +0xc0 is self-referential
            // (0xbe07cb4). It does not on GFX10KIQHWChannel (0xbe4a5f6 is
            // `xor eax,eax; ret`), so seeing it means the object is not what we
            // think it is.
            HWLOG("%s: *** [chan+0xc0] POINTS AT chan+0x84 ITSELF — that is the "
                  "vtbl[0x148]==TRUE layout, not GFX10KIQHWChannel's. Treat every "
                  "reading here as suspect.", tag);
        }

        if (outEngine) *outEngine = eng;
        return kiq;
    }
    HWLOG("%s: no PM4 engine (no slot with +0x348 == 5)", tag);
    return nullptr;
}

// ---------------------------------------------------------------------------
// (C) the KIQ ring dump. READ-ONLY.
//
// The ring is a GFX10ComputeRing (vtable measured live). AMDHWChannel::init
// @0xbe07c39 stored it at chan+0x30 from its IAMDHWRing* argument, and the PM4
// engine keeps the same pointer at engine+0x70. getKIQFrame drives it through
// AMDCommandRing::getRingBlock/commitBlock, so the dwords below ARE the frame
// submitKIQFrame committed - on the 22:44 run, wptr went 0 -> 32, i.e. one
// 32-dword MAP_QUEUES block.
static const char *kiq_pm4_opname(uint32_t op) {
    switch (op) {
    case 0x10: return "NOP";
    case 0x37: return "WRITE_DATA";
    case 0x3C: return "WAIT_REG_MEM";
    case 0x3F: return "INDIRECT_BUFFER";
    case 0x46: return "EVENT_WRITE";
    case 0x49: return "RELEASE_MEM";
    case 0x58: return "ACQUIRE_MEM";
    case 0x69: return "SET_CONTEXT_REG";
    case 0x76: return "SET_SH_REG";
    case 0x79: return "SET_UCONFIG_REG";
    case 0xA0: return "SET_RESOURCES";
    case 0xA2: return "MAP_QUEUES";
    case 0xA3: return "UNMAP_QUEUES";
    case 0xA4: return "QUERY_STATUS";
    case 0xA5: return "RUN_LIST";
    default:   return "?";
    }
}

static constexpr uint32_t kKiqRingDumpDwords = 256;

static void kiq_dump_ring(void *kiq, void *eng) {
    char *kc = reinterpret_cast<char *>(kiq);
    void *ringFromChan = *reinterpret_cast<void **>(kc + kChannelRingPtrOff);
    void *ringFromEng  = eng ? *reinterpret_cast<void **>(
                                   reinterpret_cast<char *>(eng) + 0x70)
                             : nullptr;
    HWLOG("kiqchan: ring chan+0x30 = %p ; engine+0x70 = %p -> %s",
          ringFromChan, ringFromEng,
          (ringFromChan == ringFromEng) ? "SAME object"
                                        : "*** DIFFERENT - dumping chan+0x30 ***");
    void *ring = ringFromChan;
    if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
        HWLOG("kiqchan: chan+0x30 (ring) = %p is not a kernel pointer - no dump",
              ring);
        return;
    }
    char *r = reinterpret_cast<char *>(ring);

    // The ring's own view, raw. We do not know what every one of these words is,
    // so print them unlabelled rather than guess: 0x30 size, 0x40 cpubuf, 0x58
    // wptr and 0xa8/0xc0 are the four this project has measured, and an rptr-
    // shaped field would have to be among the rest.
    for (unsigned o = 0x30; o <= 0x68; o += 0x10) {
        HWLOG("kiqchan: ring+0x%02x..0x%02x = 0x%016llx 0x%016llx", o, o + 8,
              (unsigned long long)*reinterpret_cast<volatile uint64_t *>(r + o),
              (unsigned long long)*reinterpret_cast<volatile uint64_t *>(r + o + 8));
    }
    const uint32_t wptr = *reinterpret_cast<volatile uint32_t *>(r + 0x58);
    const uint32_t size = *reinterpret_cast<volatile uint32_t *>(r + 0x30);
    void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
    HWLOG("kiqchan: ring=%p enabled(0xa8)=%u doorbell(0xc0)=%p cpubuf(0x40)=%p "
          "wptr(0x58)=%u dwords size(0x30)=%u",
          ring, *reinterpret_cast<volatile uint8_t *>(r + kRingEnabledOff),
          *reinterpret_cast<void **>(r + kRingDoorbellOff), cpu, wptr, size);

    if (!cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase) {
        HWLOG("kiqchan: ring+0x40 (cpubuf) = %p is not a kernel pointer - no dump",
              cpu);
        return;
    }
    if (!wptr) {
        HWLOG("kiqchan: ring wptr is 0 - nothing has been committed, no dump");
        return;
    }
    const uint32_t n = wptr > kKiqRingDumpDwords ? kKiqRingDumpDwords : wptr;
    const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);

    HWLOG("kiqchan: ring dwords [0, %u) of wptr %u follow (read-only)", n, wptr);
    for (uint32_t k = 0; k < n; k += 8) {
        const uint32_t m = (n - k) < 8 ? (n - k) : 8;
        uint32_t w[8] = {0,0,0,0,0,0,0,0};
        for (uint32_t j = 0; j < m; j++) w[j] = d[k + j];
        HWLOG("kiqchan: [%04x] %08x %08x %08x %08x %08x %08x %08x %08x",
              k, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
    }
    // PM4 type-3 header: [31:30] type, [29:16] count (= payload dwords - 1),
    // [15:8] opcode, [1:0] predicate/shadow. Packet total = count + 2.
    for (uint32_t i = 0; i < n; ) {
        const uint32_t h = d[i];
        const uint32_t type = h >> 30;
        if (type == 3) {
            const uint32_t op  = (h >> 8) & 0xFF;
            const uint32_t cnt = (h >> 16) & 0x3FFF;
            HWLOG("kiqchan: pm4 [%04x] TYPE3 op=0x%02x %-15s count=%u -> %u dwords "
                  "(header %08x)", i, op, kiq_pm4_opname(op), cnt, cnt + 2, h);
            if (cnt + 2 == 0) break;
            i += cnt + 2;
        } else if (type == 2) {
            HWLOG("kiqchan: pm4 [%04x] TYPE2 filler NOP (header %08x)", i, h);
            i += 1;
        } else {
            HWLOG("kiqchan: pm4 [%04x] type %u is not a packet header (%08x) - "
                  "stopping the decode here rather than misparsing the rest",
                  i, type, h);
            break;
        }
    }
}

// Fill the scalar-borne bookkeeping from the poller's globals. Shared by both
// verbs so a refusal reports the same numbers a success does.
static void kiq_fill_poll_fields(KiqStampInfo *dst) {
    dst->pollState   = gKiqPollState;
    dst->baseline    = gKiqBaseline;
    dst->fires       = gKiqFires;
    dst->fallbacks   = gKiqFallbacks;
    dst->lastWritten = gKiqLastWrit;
    dst->lastPropMs  = gKiqLastProp;
}

uint32_t hw_hook_kiq_stamp(KiqStampInfo *out) {
    KiqStampInfo local {};
    KiqStampInfo *dst = out ? out : &local;
    *dst = KiqStampInfo {};
    kiq_fill_poll_fields(dst);

    void *kiq = kiq_locate_channel(dst, "kiqstamp");
    if (!kiq) return 0;

    // Arm-once: a second arm while one is live would give two threads racing to
    // write the same dword and would orphan the first thread's bookkeeping.
    if (!__sync_bool_compare_and_swap(&gKiqPollLive, 0u, 1u)) {
        HWLOG("kiqstamp: a poller is already live (state %u) - REFUSING to arm twice",
              gKiqPollState);
        kiq_fill_poll_fields(dst);
        return 0;
    }

    char *kc = reinterpret_cast<char *>(kiq);

    // (A) THE BASELINE. Sampled here, under the arm, not inside the thread: the
    // point is that it predates every submission the run is about to make.
    const uint32_t baseline = *reinterpret_cast<volatile uint32_t *>(kc + kChannelSubmittedOff);
    const uint32_t done0    = *reinterpret_cast<volatile uint32_t *>(kc + kChannelCompletedOff);

    // (B) the word we will actually write. Guarded: a NULL or non-kernel pointer
    // means fallback-only mode, and the poller says so on every fire.
    void *wbp = *reinterpret_cast<void **>(kc + kChannelWritebackOff);
    const bool wbOk = wbp && reinterpret_cast<uintptr_t>(wbp) >= kKernelHalfBase;
    const uint64_t e0 = *reinterpret_cast<volatile uint64_t *>(kc + kChannelSchedIdOff);

    gKiqPollChan  = kiq;
    gKiqWbPtr     = wbOk ? wbp : nullptr;
    gKiqPathB     = (e0 == 0xFFFFFFFFFFFFFFFFULL) ? kKiqPathBFlag : 0u;
    gKiqBaseline  = baseline;
    gKiqFires     = 0;
    gKiqFallbacks = 0;
    gKiqLastWrit  = 0;
    gKiqLastProp  = 0xFFFFFFFFu;
    gKiqPollMs    = 0;
    gKiqPollState = kKiqPollArmed | gKiqPathB;
    __asm__ __volatile__("mfence" ::: "memory");

    thread_t th = nullptr;
    const kern_return_t kr = kernel_thread_start(&kiq_stamp_poller, kiq, &th);
    if (kr != KERN_SUCCESS) {
        gKiqPollState = kKiqPollIdle;
        __asm__ __volatile__("mfence" ::: "memory");
        gKiqPollLive = 0;
        HWLOG("kiqstamp: kernel_thread_start failed (0x%x) - NOT armed", kr);
        kiq_fill_poll_fields(dst);
        return 0;
    }
    thread_deallocate(th);

    HWLOG("kiqstamp: ARMED — chan %p, BASELINE submitted(+0x80) = %#x, "
          "completed(+0x84) = %#x. Polling every %u ms for up to %u ms. It fires "
          "only when submitted > BASELINE **and** submitted > completed, so the "
          "stale count the first pm4powerup leaves behind (submitKIQFrame's incl "
          "@0xbe18970 runs before the ring-enabled gate) cannot trigger it.",
          kiq, baseline, done0, kKiqPollIntervalMs, kKiqPollBudgetMs);
    HWLOG("kiqstamp: on each fire it writes *(%p) = submitted — the WRITE-BACK "
          "dword at [chan+0xc0], the word the GPU would have written — then keeps "
          "polling: PROPAGATED if Apple copies it into +0x84 within %u ms, "
          "FALLBACK (logged) if not. %s",
          wbOk ? wbp : nullptr, kKiqPropWaitMs,
          wbOk ? "Now run `accel pm4powerup`, then `accel kiqchan`."
               : "*** [chan+0xc0] IS NOT USABLE - fallback-only mode ***");
    kiq_fill_poll_fields(dst);
    return 1;
}

uint32_t hw_hook_kiq_chan_state(KiqStampInfo *out) {
    KiqStampInfo local {};
    KiqStampInfo *dst = out ? out : &local;
    *dst = KiqStampInfo {};
    kiq_fill_poll_fields(dst);

    void *eng = nullptr;
    void *kiq = kiq_locate_channel(dst, "kiqchan", &eng);

    const uint32_t bare = dst->pollState & 0xFFu;
    const char *st = bare == kKiqPollSettled  ? "SETTLED"
                   : bare == kKiqPollFired    ? "FIRED"
                   : bare == kKiqPollTimedOut ? "TIMED OUT (nothing past baseline)"
                   : bare == kKiqPollArmed    ? "ARMED (still polling)"
                                              : "never armed";
    HWLOG("kiqchan: poller %s ; live=%u chan=%p baseline=%#x fires=%u fallbacks=%u "
          "lastWritten=%#x propagation=%s after ~%u ms of polling",
          st, gKiqPollLive, gKiqPollChan, dst->baseline, dst->fires,
          dst->fallbacks, dst->lastWritten,
          dst->lastPropMs == 0xFFFFFFFFu ? "NONE" : "yes", gKiqPollMs);
    if (dst->lastPropMs != 0xFFFFFFFFu)
        HWLOG("kiqchan: last propagation took ~%u ms (Apple's own "
              "checkForTimestampUpdate did the +0x84 store, not us)",
              dst->lastPropMs);
    if (dst->fallbacks)
        HWLOG("kiqchan: %u FALLBACK write(s) were needed — on those, nothing "
              "called checkForTimestampUpdate within %u ms and we wrote chan+0x84 "
              "ourselves. A run that needs the fallback is NOT evidence that "
              "Apple's propagation path works.", dst->fallbacks, kKiqPropWaitMs);

    if (kiq) kiq_dump_ring(kiq, eng);
    return kiq ? 1u : 0u;
}

// ===========================================================================
// `gfxmap` (36) and `gfxstate` (37): give the GPU Apple's GFX ring.
// ===========================================================================
//
// WHAT 0.0.177 LEFT. doStart submits five KIQ frames, stores engine+0x340, then
// fails a THREE-PART gate 15 instructions later (0xbe24357):
//
//     movq 0x50(%rbx),%rcx ; cmpl $0,0x54(%rcx) ; jne doStop   ring[0] software
//     testl %r12d,%r12d                        ; jne doStop   CP_RB0_RPTR  != 0
//     orl %r15d,%eax                           ; jne doStop   CP_RB0_WPTR  != 0
//
// Measured live: dword 0x21c0 (CP_RB0_RPTR) = 0x4a and 0x3054 (CP_RB0_WPTR) =
// 0x4a. Those registers are the GFX HQD on pipe0/queue0 — and pipe0/queue0 is
// OURS: the bring-up ladder mapped its kernel GFX queue there (cp_map_gfx_kgq_mes,
// MES ADD_QUEUE type=GFX pipe=0 queue=0) long before Apple's accelerator loaded.
// Apple's own GFX ring was never mapped onto any hardware queue at all, because
// the only thing that WOULD map it is the KIQ MAP_QUEUES packet the GPU never
// executes (our KIQ is a software emulation).
//
// So the gate is not lying. It is asking a true question and getting the wrong
// ring's answer. The fix is not to forge the registers — it is to hand
// pipe0/queue0 over to Apple's ring, which is what this verb does:
//
//   MAP_QUEUES(engine_sel 4) seen on the KIQ ring
//     -> PTE-check every page of Apple's ring + its write-backs   (refuse if any)
//     -> HDP flush (Apple's own flush is blocked by our reg hook)
//     -> MES REMOVE_QUEUE  our KGQ off GFX pipe0/queue0
//     -> build a v12_gfx_mqd for APPLE'S ring in our MQD buffer
//     -> MES ADD_QUEUE     map_legacy_kq, GFX pipe0/queue0, our doorbell index
//     -> HDP flush
//     -> read 0x30e0/0x21c0/0x3054/0x3055 back; `proceed` only if ACTIVE == 1
//        and rptr == wptr == 0
//     -> then the WRITE_DATA stamp, so doStart cannot advance past the frame
//        until the takeover has either succeeded or refused.
//
// Until `proceed` is set, hook_regRead's gate shadow answers a live-zero
// CP_RB0_RPTR with 1, so doStart's gate fails and doStop unwinds — the same
// bounded path 0.0.177 already survives five times a run.
//
// THE FRAME FORMAT, read out of the binary rather than guessed. Every KIQ
// submission is ONE 32-dword block (AMDCommandRing::getRingBlock(0x20)):
// the command packet at dword 0, and the WRITE_DATA stamp at dword 16 —
// submitMapQueuesPacket does `leaq 0x40(%rax),%rsi ; callq *0x328(%rax)`
// (0xbe4a361), and 0x40 bytes is 16 dwords. The 0.0.177 ring dump confirms it:
// packets at dwords 0x00/0x10/0x20/0x30/0x40/0x50/0x60/0x70/0x80/0x90 with
// ffff1000 NOP padding between, wptr 160 = five 32-dword frames.
//
// THE MAP_QUEUES FIELDS, from submitMapQueuesPacket @0xbe4a2c2:
//   dw0  0xc005a200                                  header
//   dw1  ringType==0 -> 0x30000000, else (8|(t==5))<<26, then
//        |= (low byte of (spec[0]<<5 | 0xe0 | spec[1]<<3 | spec[2])) << 13
//        => bits [28:26] are engine_sel: 4 = GFX, 1 = HIQ
//   dw2  (doorbellDwordIndex << 2) & 0x0FFFFFFC      0xbe4a312
//   dw3/4  MQD address            (the 5th argument)
//   dw5/6  wptr write-back addr   (the 3rd argument, = ring->0xd0)
//
// THE WRITE_DATA FIELDS, from GFX10KIQHWChannel::writeDataCmdPacket @0xbe4a48c:
//   dw0/1  0x00100500c0033700 stored as one qword                 0xbe4a495
//   dw2    chan+0xc8 & ~3     <-- THE CHANNEL WRITE-BACK GPU ADDRESS
//   dw3    chan+0xcc
//   dw4    vtbl[0x1b0]()      <-- the stamp value the GPU would write
// so "emulating the packet" means storing dw4 into *[chan+0xc0], and dw2/dw3
// are a checkable assertion about WHERE, not a guess.
static constexpr uint32_t kKiqFrameDwords     = 32;   // getRingBlock(0x20)
static constexpr uint32_t kKiqCmdDwords       = 16;   // the WRITE_DATA sits here
static constexpr uint32_t kGfxMaxFramesPerTick = 8;
static constexpr uintptr_t kChannelWbGpuOff   = 0xc8; // writeDataCmdPacket's dw2/dw3
static constexpr uintptr_t kEngineRing0Off    = 0x50; // engine+0x50 = ring[GFX]
static constexpr uint32_t kPm4OpSetResources  = 0xA0;
static constexpr uint32_t kPm4OpMapQueues     = 0xA2;
static constexpr uint32_t kPm4OpUnmapQueues   = 0xA3;
static constexpr uint32_t kPm4OpWriteData     = 0x37;
static constexpr uint32_t kEngineSelGfx       = 4;
// Upstream's MAP_QUEUES engine_sel encoding, ref/linux-amdgpu/gfx_v12_0.c:314-326 - COMPUTE 0, GFX 4,
// MES 5. Apple's own dw1 formula (@0xbe4a2c2, decoded above) yields 4 for ringType 0, 1 for ringType 5 and 0 otherwise.
static constexpr uint32_t kEngineSelCompute   = 0;
static constexpr uint32_t kEngineSelHiq       = 1;

// Apple's GFX ring object (engine+0x50). Offsets measured on the KIQ ring in
// 0.0.177 and shared by the class: +0x30 size in DWORDS, +0x40 CPU buffer,
// +0x48 GPU VA, +0x58 wptr in dwords, +0xb8 rptr-report GPU address, +0xc0 the
// doorbell pointer, +0xd0 the wptr write-back GPU address.
static constexpr uintptr_t kRingRptrReportOff = 0xb8;
static constexpr uintptr_t kRingWptrWbOff     = 0xd0;

// What startEngineQueue(queue=9) was handed and what it answered. Recorded so
// the emulator works from the values Apple actually used, not from constants.
static AppleGfxQueueParams gAppleGfx {};

void hw_hook_note_apple_gfx_queue(const AppleGfxQueueParams &p) {
    gAppleGfx = p;
    HWLOG("gfxmap: recorded Apple's GFX queue from startEngineQueue(9) — ring "
          "%#llx +%#x, wptr wb %#llx, Apple MQD gpu %#llx cpu %p ; we answered "
          "doorbell dword index %u at OUT+0x08 and pointer %p at OUT+0x00",
          (unsigned long long)p.ringGpu, p.sizeBytes,
          (unsigned long long)p.wptrWbGpu, (unsigned long long)p.mqdGpu,
          p.mqdCpu, p.doorbellIndex, p.doorbellPtr);
}

bool hw_hook_gfxmap_armed() { return gGfxMapArmed != 0; }

// ---- emulator state (all read back through out-scalars, rule 14) ----------
static volatile uint32_t gGfxFrames     { 0 };   // 32-dword frames decoded
static volatile uint32_t gGfxStamps     { 0 };   // WRITE_DATA packets emulated
static volatile uint32_t gGfxRefusals   { 0 };   // WRITE_DATA refused (wrong dst)
static volatile uint32_t gGfxMapResult  { 0 };   // 0 none, 1 MAPPED, 2 refused
static volatile uint32_t gGfxFailStep   { 0 };
static volatile uint32_t gGfxAddKr      { 0 };
static volatile uint32_t gGfxRemoveKr   { 0 };
static volatile uint64_t gGfxMqdGpu     { 0 };
static volatile uint32_t gGfxDoorbell   { 0xFFFFFFFFu };
static volatile uint32_t gGfxTakeoverMs { 0 };
static volatile uint32_t gGfxLastPacket { 0 };   // op<<8 | engine_sel
// X9's C13, the KIQ half. Upstream gfx_v12_0_kiq_map_queues encodes AMDGPU_RING_TYPE_COMPUTE as
// engine_sel 0 and AMDGPU_RING_TYPE_GFX as 4 (ref/linux-amdgpu/gfx_v12_0.c:314-326, CONFIRMED). We map 4 and only 4, so a
// queue mapped at engine_sel 0 is a COMPUTE queue Apple believes is live that no engine fetches - its submissions are
// dropped writes. engine_sel 1 (Apple's ringType 5, the HIQ map) is neither GFX nor compute: it is counted apart, as an
// instrument, because it appears 349 times across the logged boots and has never carried a submission.
static volatile uint64_t gGfxComputeMaps { 0 };  // MAP_QUEUES/UNMAP_QUEUES at engine_sel 0 - REFUSES
static volatile uint64_t gGfxHiqMaps     { 0 };  // ... at engine_sel 1 - counted only, never a refusal
static volatile uint64_t gGfxKiqUnknown  { 0 };  // KIQ frames the emulator could not decode - REFUSES
// RULE E1's ring-generation clause, the queue half. Counted at the PACKET, not at the takeover, so a
// MAP_QUEUES(GFX) whose takeover refused still counts as a generation of Apple's ring. E1 requires EXACTLY ONE map and ZERO
// unmaps before arming: a second map, or an unmap, means the ring the arm-time walk read is not the ring that was mapped,
// and the history the walk certified belongs to a different generation of it.
static volatile uint32_t gGfxQueueMaps   { 0 };  // MAP_QUEUES(engine_sel 4) packets seen on the KIQ ring
static volatile uint32_t gGfxQueueUnmaps { 0 };  // UNMAP_QUEUES(engine_sel 4) packets seen on the KIQ ring
static void * volatile   gGfxEngine     { nullptr };
static volatile uint32_t gGfxRegRptr    { 0xFFFFFFFFu };
static volatile uint32_t gGfxRegWptr    { 0xFFFFFFFFu };
static volatile uint32_t gGfxRegWptrHi  { 0xFFFFFFFFu };
static volatile uint32_t gGfxRegCntl    { 0xFFFFFFFFu };
static volatile uint32_t gGfxRegActive  { 0xFFFFFFFFu };

// The takeover. Called from the poller thread, in the window where doStart is
// blocked inside waitForHwStamp for the MAP_QUEUES frame — which is exactly the
// right window: nothing of Apple's runs until we stamp.
static void gfxmap_take_over(uint32_t pktDoorbell, uint64_t pktMqd, uint64_t pktWptrWb) {
    gGfxMapResult = 2;                    // refused until proven otherwise
    gGfxTakeoverMs = gGfxTakeoverMs + 1;  // how many takeovers were attempted

    void *eng = gGfxEngine;
    if (!eng || reinterpret_cast<uintptr_t>(eng) < kKernelHalfBase) {
        HWLOG("gfxmap: no PM4 engine recorded - REFUSING the takeover"); return;
    }
    if (!gAppleGfx.valid) {
        HWLOG("gfxmap: startEngineQueue(queue=9) never ran, so Apple's ring "
              "parameters are unknown - REFUSING the takeover"); return;
    }
    void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(eng) + kEngineRing0Off);
    if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
        HWLOG("gfxmap: engine+0x50 (the GFX ring) = %p is not a kernel pointer - "
              "REFUSING", ring); return;
    }
    char *r = reinterpret_cast<char *>(ring);
    const uint64_t ringVa   = *reinterpret_cast<volatile uint64_t *>(r + kRingGpuVaOff);
    const uint64_t rptrRep  = *reinterpret_cast<volatile uint64_t *>(r + kRingRptrReportOff);
    const uint64_t ringWbGa = *reinterpret_cast<volatile uint64_t *>(r + kRingWptrWbOff);

    // Cross-check the packet against the object. Two independent sources for
    // every address is what makes this safe to act on.
    // 0.0.178 PANICKED here (a kernel panic log): reading Apple's MQD
    // through the slot-36 IN[6] CPU pointer (0xffffffe42423b000) page-faulted at
    // +0x230 (dword 140) inside gfxmap_poller. That pointer is NOT a mapping this
    // thread can touch. Never dereference it; the rptr report comes from ring+0xb8.
    const uint64_t appleMqdRptr = 0;   // mqd-deref-removed-0.0.179
    HWLOG("gfxmap: cross-check — ring+0x48 (VA) %#llx vs slot-36 IN %#llx ; "
          "ring+0xb8 (rptr report) %#llx vs Apple's MQD dwords 139-140 %#llx ; "
          "ring+0xd0 (wptr wb) %#llx vs slot-36 IN %#llx vs MAP_QUEUES dw5/6 %#llx ; "
          "MAP_QUEUES dw3/4 (Apple's MQD) %#llx vs slot-36 IN %#llx ; "
          "MAP_QUEUES dw2>>2 (doorbell) %u vs the %u we returned",
          (unsigned long long)ringVa, (unsigned long long)gAppleGfx.ringGpu,
          (unsigned long long)rptrRep, (unsigned long long)appleMqdRptr,
          (unsigned long long)ringWbGa, (unsigned long long)gAppleGfx.wptrWbGpu,
          (unsigned long long)pktWptrWb, (unsigned long long)pktMqd,
          (unsigned long long)gAppleGfx.mqdGpu, pktDoorbell, gAppleGfx.doorbellIndex);

    if (ringVa != gAppleGfx.ringGpu || ringVa == 0) {
        HWLOG("gfxmap: ring+0x48 and the slot-36 IN disagree about Apple's ring "
              "address - REFUSING rather than mapping the wrong memory"); return;
    }
    if (pktDoorbell != gAppleGfx.doorbellIndex) {
        HWLOG("gfxmap: the MAP_QUEUES packet asks for doorbell dword %u but we "
              "answered %u at OUT+0x08 - REFUSING (a doorbell mismatch means the "
              "GPU would listen where Apple does not write)",
              pktDoorbell, gAppleGfx.doorbellIndex); return;
    }
    if (pktWptrWb != gAppleGfx.wptrWbGpu || pktWptrWb == 0) {
        HWLOG("gfxmap: MAP_QUEUES dw5/6 %#llx != the slot-36 wptr write-back %#llx "
              "- REFUSING", (unsigned long long)pktWptrWb,
              (unsigned long long)gAppleGfx.wptrWbGpu); return;
    }
    if (rptrRep == 0) {
        HWLOG("gfxmap: Apple's ring+0xb8 rptr-report address is 0 - the CP would "
              "write its read pointer into page 0 - REFUSING"); return;
    }
    if (appleMqdRptr && appleMqdRptr != rptrRep)
        HWLOG("gfxmap: NOTE — Apple's MQD dwords 139-140 (%#llx) differ from "
              "ring+0xb8 (%#llx). initGraphicsMQD copies one into the other at "
              "0xbe25549, so this should not happen; using ring+0xb8.",
              (unsigned long long)appleMqdRptr, (unsigned long long)rptrRep);

    Navi48GfxTakeover t {};
    t.ringGpu       = gAppleGfx.ringGpu;
    t.ringBytes     = gAppleGfx.sizeBytes;
    t.wptrPollGpu   = pktWptrWb;
    t.rptrReportGpu = rptrRep;
    t.doorbellIndex = gAppleGfx.doorbellIndex;

    const bool ok = navi48_gfx_takeover(t);
    gGfxRemoveKr = (uint32_t)t.removeKr;
    gGfxAddKr    = (uint32_t)t.addKr;
    gGfxMqdGpu   = t.mqdGpu;
    gGfxDoorbell = t.doorbellIndex;
    gGfxFailStep = t.failStep;
    if (!ok) {
        HWLOG("gfxmap: TAKEOVER REFUSED at step %u (1 not-ready, 2 a page is not "
              "resident, 3 the wptr write-back is bogus, 4 REMOVE_QUEUE, 5 the MQD "
              "build, 6 ADD_QUEUE). proceed stays FALSE, so the gate shadow keeps "
              "doStart on its doStop path.", t.failStep);
        return;
    }

    // (7) Read the gate's own registers back. These are the ONLY evidence that
    //     matters: the queue the gate reads is now supposed to be Apple's.
    const uint32_t rptr   = navi48_reg_read32(kRegCpRb0Rptr);
    const uint32_t wptr   = navi48_reg_read32(kRegCpRb0Wptr);
    const uint32_t wptrHi = navi48_reg_read32(kRegCpRb0WptrHi);
    const uint32_t cntl   = navi48_reg_read32(kRegCpRb0Cntl);
    const uint32_t active = navi48_reg_read32(kRegCpGfxHqdActive);
    const uint32_t grbm   = navi48_reg_read32(kRegGrbmGfxCntl);
    gGfxRegRptr = rptr; gGfxRegWptr = wptr; gGfxRegWptrHi = wptrHi;
    gGfxRegCntl = cntl; gGfxRegActive = active;
    HWLOG("gfxmap: AFTER THE MAP — 0x21c0 CP_RB0_RPTR=%#010x 0x3054 CP_RB0_WPTR=%#010x "
          "0x3055 WPTR_HI=%#010x 0x3041 CP_RB0_CNTL=%#010x (expect bufsz 16 -> "
          "0x00f00e10) 0x30e0 CP_GFX_HQD_ACTIVE=%#010x 0xa900 GRBM_GFX_CNTL=%#010x",
          rptr, wptr, wptrHi, cntl, active, grbm);

    if (active == 1 && rptr == 0 && wptr == 0 && wptrHi == 0) {
        gGfxMapResult = 1;
        gGfxMapProceed = 1;
        __asm__ __volatile__("mfence" ::: "memory");
        HWLOG("gfxmap: *** PROCEED — CP_GFX_HQD_ACTIVE is 1 and rptr/wptr are 0 on "
              "pipe0/queue0, which now holds APPLE'S ring %#llx. The gate shadow is "
              "off; doStart's 0xbe24357 gate should PASS, waitForActiveValue(type 0) "
              "should see ACTIVE == 1 immediately, and performClearState will submit "
              "on Apple's ring and ring doorbell dword %u. ***",
              (unsigned long long)gAppleGfx.ringGpu, t.doorbellIndex);
    } else {
        HWLOG("gfxmap: the map was ACKED but the registers do not read idle "
              "(active=%#x rptr=%#x wptr=%#x/%#x) - leaving proceed FALSE so the "
              "gate shadow keeps doStart on doStop. Nothing is unmapped: Apple's "
              "ring owns pipe0/queue0 and the CP is simply not where we expected.",
              active, rptr, wptr, wptrHi);
    }
}

// Decode one 32-dword frame. Returns the stamp value to write, or 0 if this
// frame must NOT be stamped (Apple then times out safely in its 5 s bound).
static uint32_t gfxmap_decode_frame(const volatile uint32_t *ring, uint32_t ringDwords,
                                    uint32_t base, uint64_t wbGpu) {
    auto at = [&](uint32_t i) -> uint32_t { return ring[(base + i) % ringDwords]; };

    const uint32_t h = at(0);
    if ((h >> 30) != 3) {
        HWLOG("gfxmap: frame at dword %u does not start with a TYPE3 header "
              "(%08x) - NOT emulating it", base, h);
        gGfxKiqUnknown = gGfxKiqUnknown + 1;   // C13 - a KIQ frame we could not decode at all
        return 0;
    }
    const uint32_t op  = (h >> 8) & 0xFFu;
    const uint32_t cnt = (h >> 16) & 0x3FFFu;
    bool stampable = false;

    switch (op) {
    case kPm4OpSetResources:
        HWLOG("gfxmap: frame %u SET_RESOURCES (hdr %08x count=%u) [%08x %08x %08x] "
              "- acknowledged, nothing to map", base, h, cnt, at(1), at(2), at(3));
        stampable = true;
        break;

    case kPm4OpMapQueues: {
        const uint32_t dw1 = at(1);
        const uint32_t engSel = (dw1 >> 26) & 0x7u;
        const uint32_t nQueue = (dw1 >> 29) & 0x7u;
        const uint32_t db     = at(2) >> 2;
        const uint64_t mqd    = ((uint64_t)at(4) << 32) | at(3);
        const uint64_t wwb    = ((uint64_t)at(6) << 32) | at(5);
        gGfxLastPacket = (op << 8) | engSel;
        HWLOG("gfxmap: frame %u MAP_QUEUES (hdr %08x) dw1=%08x -> engine_sel=%u "
              "num_queues=%u, doorbell dword index %u (dw2 %08x), MQD %#llx, "
              "wptr write-back %#llx", base, h, dw1, engSel, nQueue, db, at(2),
              (unsigned long long)mqd, (unsigned long long)wwb);
        if (engSel == kEngineSelCompute) gGfxComputeMaps = gGfxComputeMaps + 1;   // C13
        else if (engSel == kEngineSelHiq) gGfxHiqMaps = gGfxHiqMaps + 1;
        if (engSel == kEngineSelGfx) {
            gGfxQueueMaps = gGfxQueueMaps + 1;   // RULE E1's ring generation
            gfxmap_take_over(db, mqd, wwb);
        } else {
            HWLOG("gfxmap: engine_sel %u is NOT GFX (4) — this is the HIQ map. "
                  "Logged and acknowledged, NOT mapped: nothing of ours listens on "
                  "that queue and mapping it is a separate decision.", engSel);
        }
        stampable = true;
        break;
    }

    case kPm4OpUnmapQueues: {
        const uint32_t dw1 = at(1);
        const uint32_t engSel = (dw1 >> 26) & 0x7u;
        gGfxLastPacket = (op << 8) | engSel;
        HWLOG("gfxmap: frame %u UNMAP_QUEUES (hdr %08x) dw1=%08x -> engine_sel=%u, "
              "dw2=%08x", base, h, dw1, engSel, at(2));
        if (engSel == kEngineSelCompute) gGfxComputeMaps = gGfxComputeMaps + 1;   // C13
        else if (engSel == kEngineSelHiq) gGfxHiqMaps = gGfxHiqMaps + 1;
        if (engSel == kEngineSelGfx) {
            gGfxQueueUnmaps = gGfxQueueUnmaps + 1;   // RULE E1's ring generation
            gGfxMapProceed = 0;
            __asm__ __volatile__("mfence" ::: "memory");
            if (gGfxMapResult == 1) {
                int32_t kr = 0;
                const bool ok = navi48_gfx_remove_queue(gGfxDoorbell, kr);
                gGfxMapResult = 0;
                gGfxRemoveKr  = (uint32_t)kr;
                HWLOG("gfxmap: UNMAP_QUEUES(GFX) — removed the queue we mapped "
                      "(%s, %#x). proceed is FALSE again and pipe0/queue0 is now "
                      "UNMAPPED; nothing fetches.", ok ? "acked" : "NOT acked", kr);
            } else {
                HWLOG("gfxmap: UNMAP_QUEUES(GFX) but we never mapped anything - "
                      "proceed cleared, nothing removed");
            }
        }
        stampable = true;
        break;
    }

    default:
        HWLOG("gfxmap: frame %u TYPE3 op=0x%02x %s count=%u (hdr %08x) — NOT "
              "emulated and NOT stamped. Apple's waitForHwStamp will time out on "
              "its own 5 s bound, which is the safe outcome.",
              base, op, kiq_pm4_opname(op), cnt, h);
        gGfxLastPacket = (op << 8) | 0xFFu;
        gGfxKiqUnknown = gGfxKiqUnknown + 1;   // C13 - a queue operation we did not understand
        return 0;
    }
    if (!stampable) return 0;

    // The stamp: the WRITE_DATA packet this frame carries at dword 16.
    const uint32_t wh = at(kKiqCmdDwords + 0);
    if ((wh >> 30) != 3 || ((wh >> 8) & 0xFFu) != kPm4OpWriteData) {
        HWLOG("gfxmap: frame %u has no WRITE_DATA at dword %u (header %08x) - "
              "nothing to stamp", base, base + kKiqCmdDwords, wh);
        return 0;
    }
    const uint64_t dst = ((uint64_t)at(kKiqCmdDwords + 3) << 32) | at(kKiqCmdDwords + 2);
    const uint32_t val = at(kKiqCmdDwords + 4);
    if (dst != (wbGpu & ~3ull)) {
        gGfxRefusals = gGfxRefusals + 1;
        HWLOG("gfxmap: frame %u WRITE_DATA targets %#llx but the channel's own "
              "write-back GPU address (chan+0xc8, the very field "
              "writeDataCmdPacket @0xbe4a4a9 reads) is %#llx - REFUSING to write "
              "anywhere else. No store made.", base, (unsigned long long)dst,
              (unsigned long long)(wbGpu & ~3ull));
        return 0;
    }
    if (val == 0) {
        HWLOG("gfxmap: frame %u WRITE_DATA carries value 0. The stamp is the "
              "channel's own submitted counter (vtbl[0x1b0] @0xbe4a4c1) and that "
              "is never 0 on a live frame, so this is not a frame we understand - "
              "NOT stamping.", base);
        return 0;
    }
    HWLOG("gfxmap: frame %u WRITE_DATA ctl=%08x dst=%#llx value=%#x - dst matches "
          "chan+0xc8, emulating the GPU's store", base, at(kKiqCmdDwords + 1),
          (unsigned long long)dst, val);
    return val;
}

// The gfxmap poller. Same skeleton as kiq_stamp_poller — baseline at arm, a 5 ms
// tick, a 20 s hard bound, a 300 ms propagation window, a 2 s quiet exit — but
// it is driven by the RING WPTR rather than by chan+0x80, because the frame has
// to be fully committed before it can be decoded. submitKIQFrame's order is
// `incl [rbx+0x80]` (0xbe18970) THEN commitBlock (0xbe1897f), so the counter
// moves first and the dwords land second; triggering on the counter would race.
static void gfxmap_poller(void *param, wait_result_t /*wr*/) {
    char *c = reinterpret_cast<char *>(param);
    volatile uint32_t *submitted = reinterpret_cast<volatile uint32_t *>(c + kChannelSubmittedOff);
    volatile uint32_t *completed = reinterpret_cast<volatile uint32_t *>(c + kChannelCompletedOff);
    volatile uint32_t *wb        = reinterpret_cast<volatile uint32_t *>(gKiqWbPtr);
    const uint64_t wbGpu = *reinterpret_cast<volatile uint64_t *>(c + kChannelWbGpuOff);

    void *ringObj = *reinterpret_cast<void **>(c + kChannelRingPtrOff);
    char *r = reinterpret_cast<char *>(ringObj);
    const volatile uint32_t *ring =
        *reinterpret_cast<const volatile uint32_t **>(r + kRingCpuBufOff);
    const uint32_t ringDwords = *reinterpret_cast<volatile uint32_t *>(r + 0x30);

    uint32_t lastWptr  = *reinterpret_cast<volatile uint32_t *>(r + 0x58);
    uint32_t elapsedMs = 0, fireMs = 0, settledMs = 0, lastWrit = 0;
    bool awaiting = false, everFired = false;

    for (;;) {
        const uint32_t s = *submitted;
        const uint32_t d = *completed;
        const uint32_t w = *reinterpret_cast<volatile uint32_t *>(r + 0x58);
        gKiqPollMs = elapsedMs;

        if (!awaiting && (int32_t)(w - lastWptr) >= (int32_t)kKiqFrameDwords) {
            uint32_t stamp = 0, frames = 0;
            while ((int32_t)(w - lastWptr) >= (int32_t)kKiqFrameDwords &&
                   frames < kGfxMaxFramesPerTick) {
                const uint32_t v = gfxmap_decode_frame(ring, ringDwords,
                                                       lastWptr % ringDwords, wbGpu);
                gGfxFrames = gGfxFrames + 1;
                lastWptr += kKiqFrameDwords;
                frames++;
                if (v == 0) { stamp = 0; break; }     // refuse the whole batch
                stamp = v;
            }
            if (stamp && wb) {
                const uint32_t before = *wb;
                *wb = stamp;
                __asm__ __volatile__("mfence" ::: "memory");
                gGfxStamps = gGfxStamps + 1;
                gKiqFires  = gKiqFires + 1;
                gKiqLastWrit = stamp;
                gKiqLastProp = 0xFFFFFFFFu;
                lastWrit   = stamp;
                gKiqPollState = kKiqPollFired | gKiqPathB;
                HWLOG("gfxmap: STAMP #%u at ~%u ms — wrote the WRITE-BACK dword "
                      "*(%p) %#x -> %#x (the value the frame's own WRITE_DATA "
                      "carries); submitted(+0x80)=%#x completed(+0x84)=%#x",
                      gGfxStamps, elapsedMs, (void *)wb, before, stamp, s, d);
                fireMs    = elapsedMs;
                awaiting  = true;
                everFired = true;
            } else if (!stamp) {
                HWLOG("gfxmap: %u frame(s) decoded at ~%u ms, NOT stamped. Apple's "
                      "waitForHwStamp will hit its own 5 s bound and doStart will "
                      "unwind through doStop.", frames, elapsedMs);
                settledMs = elapsedMs;
            }
        }
        else if (awaiting) {
            if ((int32_t)(d - lastWrit) >= 0) {
                gKiqLastProp = elapsedMs - fireMs;
                HWLOG("gfxmap: PROPAGATED after ~%u ms — completed(+0x84) = %#x >= "
                      "the %#x we wrote; Apple's own timestampUpdated @0xbe08551 "
                      "did the +0x84 store.", gKiqLastProp, d, lastWrit);
                awaiting  = false;
                settledMs = elapsedMs;
            } else if (elapsedMs - fireMs >= kKiqPropWaitMs) {
                *completed = lastWrit;
                __asm__ __volatile__("mfence" ::: "memory");
                gKiqFallbacks = gKiqFallbacks + 1;
                HWLOG("gfxmap: FALLBACK NEEDED after ~%u ms — completed(+0x84) was "
                      "still %#x; wrote chan+0x84 = %#x directly (fallback #%u)",
                      kKiqPropWaitMs, d, lastWrit, gKiqFallbacks);
                awaiting  = false;
                settledMs = elapsedMs;
            }
        }
        else if (everFired && (int32_t)(s - d) <= 0 &&
                 elapsedMs - settledMs >= kKiqQuietMs) {
            gKiqPollState = kKiqPollSettled | gKiqPathB;
            HWLOG("gfxmap: SETTLED — %u frame(s) decoded, %u stamp(s), %u refusal(s), "
                  "map result %s. No new frame for %u ms; stopping after ~%u ms.",
                  gGfxFrames, gGfxStamps, gGfxRefusals,
                  gGfxMapResult == 1 ? "MAPPED" : (gGfxMapResult == 2 ? "REFUSED" : "none"),
                  kKiqQuietMs, elapsedMs);
            break;
        }

        if (elapsedMs >= kKiqPollBudgetMs) {
            gKiqPollState = (everFired ? kKiqPollFired : kKiqPollTimedOut) | gKiqPathB;
            HWLOG("gfxmap: BOUND REACHED at %u ms — %u frame(s), %u stamp(s), "
                  "submitted=%#x completed=%#x%s", elapsedMs, gGfxFrames, gGfxStamps,
                  s, d, everFired ? "" : " — NOTHING was committed past the baseline");
            break;
        }
        IOSleep(kKiqPollIntervalMs);
        elapsedMs += kKiqPollIntervalMs;
    }

    gKiqPollMs = elapsedMs;
    __asm__ __volatile__("mfence" ::: "memory");
    gGfxMapArmed = 0;
    gKiqPollLive = 0;
}

static void gfx_fill(GfxMapInfo *dst) {
    dst->armed      = gGfxMapArmed;
    dst->proceed    = gGfxMapProceed;
    dst->gateShadows= gGateShadows;
    dst->frames     = gGfxFrames;
    dst->stamps     = gGfxStamps;
    dst->refusals   = gGfxRefusals;
    dst->mapResult  = gGfxMapResult;
    dst->failStep   = gGfxFailStep;
    dst->addKr      = gGfxAddKr;
    dst->removeKr   = gGfxRemoveKr;
    dst->mqdGpu     = gGfxMqdGpu;
    dst->doorbell   = gGfxDoorbell;
    dst->lastPacket = gGfxLastPacket;
}

uint32_t hw_hook_gfx_map(GfxMapInfo *out) {
    GfxMapInfo local {};
    GfxMapInfo *dst = out ? out : &local;
    *dst = GfxMapInfo {};
    gfx_fill(dst);

    KiqStampInfo ki {};
    void *eng = nullptr;
    void *kiq = kiq_locate_channel(&ki, "gfxmap", &eng);
    if (!kiq) return 0;

    if (!__sync_bool_compare_and_swap(&gKiqPollLive, 0u, 1u)) {
        HWLOG("gfxmap: an emulator is already live (kiqstamp or gfxmap, state %u) - "
              "REFUSING. gfxmap SUPERSEDES kiqstamp for a boot; run one or the "
              "other, never both.", gKiqPollState);
        gfx_fill(dst);
        return 0;
    }

    char *kc = reinterpret_cast<char *>(kiq);
    void *ringObj = *reinterpret_cast<void **>(kc + kChannelRingPtrOff);
    if (!ringObj || reinterpret_cast<uintptr_t>(ringObj) < kKernelHalfBase) {
        HWLOG("gfxmap: KIQ chan+0x30 (ring) = %p is not a kernel pointer - REFUSING",
              ringObj);
        gKiqPollLive = 0; gfx_fill(dst); return 0;
    }
    char *r = reinterpret_cast<char *>(ringObj);
    void *cpu = *reinterpret_cast<void **>(r + kRingCpuBufOff);
    const uint32_t ringDwords = *reinterpret_cast<volatile uint32_t *>(r + 0x30);
    const uint32_t wptr0      = *reinterpret_cast<volatile uint32_t *>(r + 0x58);
    if (!cpu || reinterpret_cast<uintptr_t>(cpu) < kKernelHalfBase ||
        ringDwords < kKiqFrameDwords ||
        (ringDwords & (ringDwords - 1u)) != 0) {
        HWLOG("gfxmap: KIQ ring cpubuf=%p size=%u dwords is unusable (needs a "
              "kernel pointer and a power-of-two size >= %u) - REFUSING",
              cpu, ringDwords, kKiqFrameDwords);
        gKiqPollLive = 0; gfx_fill(dst); return 0;
    }
    void *wbp = *reinterpret_cast<void **>(kc + kChannelWritebackOff);
    const uint64_t wbGpu = *reinterpret_cast<volatile uint64_t *>(kc + kChannelWbGpuOff);
    if (!wbp || reinterpret_cast<uintptr_t>(wbp) < kKernelHalfBase || wbGpu == 0) {
        HWLOG("gfxmap: [chan+0xc0] = %p / chan+0xc8 = %#llx — this emulator writes "
              "the write-back dword and validates every WRITE_DATA against that GPU "
              "address, so neither may be absent - REFUSING", wbp,
              (unsigned long long)wbGpu);
        gKiqPollLive = 0; gfx_fill(dst); return 0;
    }

    const uint64_t e0 = *reinterpret_cast<volatile uint64_t *>(kc + kChannelSchedIdOff);
    gKiqPollChan  = kiq;
    gKiqWbPtr     = wbp;
    gKiqPathB     = (e0 == 0xFFFFFFFFFFFFFFFFULL) ? kKiqPathBFlag : 0u;
    gKiqBaseline  = *reinterpret_cast<volatile uint32_t *>(kc + kChannelSubmittedOff);
    gKiqFires = 0; gKiqFallbacks = 0; gKiqLastWrit = 0;
    gKiqLastProp = 0xFFFFFFFFu; gKiqPollMs = 0;
    gGfxFrames = 0; gGfxStamps = 0; gGfxRefusals = 0;
    gGfxMapResult = 0; gGfxFailStep = 0; gGfxAddKr = 0; gGfxRemoveKr = 0;
    gGfxMqdGpu = 0; gGfxDoorbell = 0xFFFFFFFFu; gGfxLastPacket = 0;
    gGfxRegRptr = gGfxRegWptr = gGfxRegWptrHi = gGfxRegCntl = gGfxRegActive = 0xFFFFFFFFu;
    gGfxEngine    = eng;
    gGfxMapProceed = 0;
    gKiqPollState = kKiqPollArmed | gKiqPathB;
    gGfxMapArmed  = 1;
    __asm__ __volatile__("mfence" ::: "memory");

    thread_t th = nullptr;
    const kern_return_t kr = kernel_thread_start(&gfxmap_poller, kiq, &th);
    if (kr != KERN_SUCCESS) {
        gGfxMapArmed = 0; gKiqPollState = kKiqPollIdle;
        __asm__ __volatile__("mfence" ::: "memory");
        gKiqPollLive = 0;
        HWLOG("gfxmap: kernel_thread_start failed (0x%x) - NOT armed", kr);
        gfx_fill(dst); return 0;
    }
    thread_deallocate(th);

    uint32_t kgqDb = 0xFFFFFFFFu;
    (void)navi48_kgq_doorbell_index(kgqDb);
    HWLOG("gfxmap: ARMED — KIQ chan %p, ring %p cpubuf %p %u dwords, wptr baseline "
          "%u, write-back dword %p (GPU %#llx). Our KGQ's doorbell dword index is "
          "%u; that is the index startEngineQueue(9) hands Apple and the index the "
          "takeover re-maps. The GATE SHADOW is ON: CP_RB0_RPTR reads of 0 answer 1 "
          "until the map is verified.",
          kiq, ringObj, cpu, ringDwords, wptr0, wbp,
          (unsigned long long)wbGpu, kgqDb);
    HWLOG("gfxmap: on MAP_QUEUES(engine_sel 4) it will PTE-check Apple's ring, HDP "
          "flush, MES REMOVE_QUEUE our KGQ, build a v12_gfx_mqd for Apple's ring, "
          "MES ADD_QUEUE it on GFX pipe0/queue0, then read 0x30e0/0x21c0/0x3054 back "
          "before it stamps. Now run `accel pm4powerup`, then `accel gfxstate`.");
    gfx_fill(dst);
    return 1;
}

// ---- gfxstate: READ-ONLY -------------------------------------------------
uint32_t hw_hook_gfx_state(GfxMapInfo *out) {
    GfxMapInfo local {};
    GfxMapInfo *dst = out ? out : &local;
    *dst = GfxMapInfo {};
    gfx_fill(dst);

    HWLOG("gfxstate: emulator %s, proceed=%s, %u frame(s) decoded, %u stamp(s), "
          "%u WRITE_DATA refusal(s), %u gate-shadow(s). Last packet op=0x%02x "
          "engine_sel=%u. Map result: %s (failStep %u, REMOVE %#x, ADD %#x, MQD "
          "%#llx, doorbell dword %u).",
          gGfxMapArmed ? "ARMED" : "not armed", gGfxMapProceed ? "TRUE" : "false",
          gGfxFrames, gGfxStamps, gGfxRefusals, gGateShadows,
          (gGfxLastPacket >> 8) & 0xFFu, gGfxLastPacket & 0xFFu,
          gGfxMapResult == 1 ? "MAPPED" : (gGfxMapResult == 2 ? "REFUSED" : "not attempted"),
          gGfxFailStep, gGfxRemoveKr, gGfxAddKr,
          (unsigned long long)gGfxMqdGpu, gGfxDoorbell);

    const uint32_t rptr   = navi48_reg_read32(kRegCpRb0Rptr);
    const uint32_t wptrR  = navi48_reg_read32(kRegCpRb0Wptr);
    const uint32_t wptrHi = navi48_reg_read32(kRegCpRb0WptrHi);
    const uint32_t cntl   = navi48_reg_read32(kRegCpRb0Cntl);
    const uint32_t active = navi48_reg_read32(kRegCpGfxHqdActive);
    const uint32_t grbm   = navi48_reg_read32(kRegGrbmGfxCntl);
    dst->regRptr = rptr; dst->regWptr = wptrR; dst->regWptrHi = wptrHi;
    dst->regCntl = cntl; dst->regActive = active;
    HWLOG("gfxstate: LIVE registers — 0x21c0 CP_RB0_RPTR=%#010x 0x3054 CP_RB0_WPTR="
          "%#010x 0x3055 WPTR_HI=%#010x 0x3041 CP_RB0_CNTL=%#010x 0x30e0 "
          "CP_GFX_HQD_ACTIVE=%#010x 0xa900 GRBM_GFX_CNTL=%#010x (read straight "
          "through our own MMIO path, NOT through Apple's hooked accessor)",
          rptr, wptrR, wptrHi, cntl, active, grbm);

    // Apple's GFX ring header + its content.
    void *eng = gGfxEngine;
    if (!eng) { KiqStampInfo ki {}; (void)kiq_locate_channel(&ki, "gfxstate", &eng); }
    if (!eng || reinterpret_cast<uintptr_t>(eng) < kKernelHalfBase) {
        HWLOG("gfxstate: no PM4 engine - cannot dump Apple's GFX ring");
        return 1;
    }
    void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(eng) + kEngineRing0Off);
    if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) {
        HWLOG("gfxstate: engine+0x50 (the GFX ring) = %p - no dump", ring);
        return 1;
    }
    char *r = reinterpret_cast<char *>(ring);
    const uint32_t size  = *reinterpret_cast<volatile uint32_t *>(r + 0x30);
    void    *cpu         = *reinterpret_cast<void **>(r + kRingCpuBufOff);
    const uint64_t gpuVa = *reinterpret_cast<volatile uint64_t *>(r + kRingGpuVaOff);
    const uint32_t wptr  = *reinterpret_cast<volatile uint32_t *>(r + 0x58);
    const uint64_t b8    = *reinterpret_cast<volatile uint64_t *>(r + kRingRptrReportOff);
    void    *db          = *reinterpret_cast<void **>(r + kRingDoorbellOff);
    const uint64_t d0    = *reinterpret_cast<volatile uint64_t *>(r + kRingWptrWbOff);
    dst->appleRingWptr = wptr;
    HWLOG("gfxstate: Apple's GFX ring (engine+0x50) = %p — +0x30 size=%u dwords "
          "+0x40 cpubuf=%p +0x48 gpuVa=%#llx +0x58 wptr=%u +0xb8 rptr report=%#llx "
          "+0xc0 doorbell=%p +0xd0 wptr wb=%#llx +0xa8 enabled=%u",
          ring, size, cpu, (unsigned long long)gpuVa, wptr,
          (unsigned long long)b8, db, (unsigned long long)d0,
          *reinterpret_cast<volatile uint8_t *>(r + kRingEnabledOff));

    if (cpu && reinterpret_cast<uintptr_t>(cpu) >= kKernelHalfBase && wptr) {
        const uint32_t n = wptr > 384 ? 384u : wptr;   // Frames 1-3 (the blit lands as frame 2 at dword 0x80)
        const volatile uint32_t *d = reinterpret_cast<const volatile uint32_t *>(cpu);
        HWLOG("gfxstate: Apple's GFX ring dwords [0, %u) of wptr %u follow — this is "
              "performClearState's frame if the takeover worked", n, wptr);
        for (uint32_t k = 0; k < n; k += 8) {
            const uint32_t m = (n - k) < 8 ? (n - k) : 8;
            uint32_t w[8] = {0,0,0,0,0,0,0,0};
            for (uint32_t j = 0; j < m; j++) w[j] = d[k + j];
            HWLOG("gfxstate: [%04x] %08x %08x %08x %08x %08x %08x %08x %08x",
                  k, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        }
        for (uint32_t i = 0; i < n; ) {
            const uint32_t h = d[i];
            const uint32_t type = h >> 30;
            if (type == 3) {
                const uint32_t op = (h >> 8) & 0xFFu, cnt = (h >> 16) & 0x3FFFu;
                HWLOG("gfxstate: pm4 [%04x] TYPE3 op=0x%02x %-15s count=%u -> %u "
                      "dwords (header %08x)", i, op, kiq_pm4_opname(op), cnt,
                      cnt + 2, h);
                if (cnt + 2 == 0) break;
                i += cnt + 2;
            } else if (type == 2) { i += 1; }
            else {
                HWLOG("gfxstate: pm4 [%04x] type %u is not a packet header (%08x) - "
                      "stopping the decode", i, type, h);
                break;
            }
        }
    } else {
        HWLOG("gfxstate: Apple's GFX ring wptr is %u — nothing has been committed to "
              "it, so performClearState has not run", wptr);
    }

    // The two write-backs whose ADVANCE is the proof the CP consumed the ring.
    uint64_t v = 0;
    if (d0 && navi48_gart_read_range(d0, &v, sizeof(v)))
        HWLOG("gfxstate: wptr write-back at %#llx = %#llx (Apple writes this; the "
              "doorbell mirrors it)", (unsigned long long)d0, (unsigned long long)v);
    else if (d0)
        HWLOG("gfxstate: wptr write-back at %#llx is not readable through our GART",
              (unsigned long long)d0);
    v = 0;
    if (b8 && navi48_gart_read_range(b8, &v, sizeof(v)))
        HWLOG("gfxstate: rptr report at %#llx = %#llx — *** THIS ADVANCING IS THE "
              "PROOF THE CP CONSUMED APPLE'S RING ***", (unsigned long long)b8,
              (unsigned long long)v);
    else if (b8)
        HWLOG("gfxstate: rptr report at %#llx is not readable through our GART",
              (unsigned long long)b8);
    return 1;
}

// ===========================================================================
// `sdmamap` (38) / `sdmastate` (39): Apple's SDMA ring on SDMA0 QUEUE1
//
// Design: notes/re/sdma-takeover-design.md, recorded as. This is the SDMA
// counterpart of `gfxmap`, and it is the simpler one: an SDMA v7 queue is pure
// register state — no MES, no MQD, no KIQ — so the whole takeover is (a) prove
// the ring's pages are resident, (b) program QUEUE1, (c) give Apple a doorbell
// the hardware is actually listening on.
//
// THE CHANNEL. Apple starts eight SDMA queues at `fire` time; chan id 14 is
// (queue 10, inst 1) — the engine's QUEUE1 on its SDMA1 — ring 0x8400220000,
// 0x40000 BYTES = 65536 dwords [CONFIRMED, reproduced in r9 on a different
// boot]. That is Apple's numbering; what we give it is OUR SDMA0 QUEUE1, because
// keeps our own SDMA0 QUEUE0 (stage 15's copy_linear ring) running as the
// liveness control and QUEUE1 on the same engine is an independent block.
//
// THE FRAME. AMDRTRing::allocateMemoryResources @0xbe1b90e stores, from the two
// pointers the interface hands it, ring->0xc8 = cpu_frame+0x10, ring->0xd0 =
// gpu_frame+0x10 [0xbe1b9c2 / 0xbe1b9cd], and — ONLY when ring->0xa4 bit 0 is
// set [0xbe1ba2b: a8 01 testb $1,%al ; 74 38 je] — ring->0xb0 = cpu_frame+0x08,
// ring->0xb8 = gpu_frame+0x08 [0xbe1ba33 / 0xbe1ba3e]. So:
//   * ring->0xd0 is the WPTR write-back ('s correction to), and
//   * ring->0xb8 is the rptr report, sitting 8 bytes BELOW it in the same frame,
//     and the frame base (the channel's completion dword, the FENCE target) is
//     ring->0xd0 - 0x10.
// The GFX ring is the control: +0xb8 = 0x8400000008 and +0xd0 = 0x8400000010,
// exactly 8 apart, frame base 0x8400000000 [ r4]. For chan 14, ring->0xd0 =
// 0x8400000190 gives frame base 0x8400000180 — which IS the FENCE target r9
// measured. [CONFIRMED by construction; ring->0xb8 itself has never been read,
// which is why this code READS it rather than computing it.]
// PREDICTION, written before the run: chan 14's flags are 0xa4 = 6, so bit 0 is
// CLEAR and ring->0xb8 was never stored — it should read 0, and the fallback
// (our own write-back slot,'s value) is what RB_RPTR_ADDR will get.
//
// THE DOORBELL. writeTail @0xbe1bb5c takes the doorbell path when ring->0xa4 bit
// 1 is set [0xbe1bb73: f6 40 a4 02 testb $2,0xa4(%rax) ; jne 0xbe1bbb7] and then
// stores wptr << ring->0xa0 to *[ring+0xc8] and *[ring+0xc0]:
//   0xbe1bbb7  49 8b 86 c8 00 00 00   movq 0xc8(%r14),%rax
//   0xbe1bbbe  48 89 18               movq %rbx,(%rax)
//   0xbe1bbc1  49 8b 86 c0 00 00 00   movq 0xc0(%r14),%rax
//   0xbe1bbc8  48 89 18               movq %rbx,(%rax)
// **It re-loads ring->0xc0 from memory on every call and caches it nowhere**, so
// REWRITING that pointer after the queue has started takes effect on the very
// next writeTail. That matters, because Apple starts all eight SDMA queues
// during `fire`, long before userspace can arm anything: the slot-36 route alone
// could never reach this ring. So we do both — slot 36 answers with the real
// doorbell while armed (for any later restart), and the takeover rewrites
// ring->0xc0 for the queue that is already running.
// ===========================================================================

static constexpr uint32_t kChanIdAppleSdma = 14;   // (queue 10, inst 1),

// Apple's SDMA ring frame: rptr report at +0x08 and wptr write-back at +0x10
// inside a 64-byte channel write-back frame, so frameBase = ring->0xd0 - 0x10.
static constexpr uint64_t kSdmaFrameWptrOff = 0x10;

// Refusal steps, reported through SdmaMapInfo::failStep and printed by navi48test.
enum : uint32_t {
    kSdmaMapStepNone      = 0,
    kSdmaMapStepNoChannel = 1,   // no chan id 14, or it has no ring
    kSdmaMapStepIdentity  = 2,   // the ring object failed its vtable geometry check
    kSdmaMapStepGeometry  = 3,   // ring VA / size / wptr are not programmable
    kSdmaMapStepPte       = 4,   // a page of the ring or its frame is NOT RESIDENT
    kSdmaMapStepProgram   = 5,   // SDMA0 QUEUE1 refused, or read back wrong
    kSdmaMapStepDoorbell  = 6,   // could not resolve the BAR2 dword for 0x202
    kSdmaMapStepOwnership = 7,   // ring->0xc0 is not the word our TTL handed out
    kSdmaMapStepRouting   = 8,   // the boot-time self-test says 0x202 does not route
};

static volatile uint32_t gSdmaMapArmed  { 0 };
static volatile uint32_t gSdmaMapResult { 0 };
static volatile uint32_t gSdmaMapStep   { 0 };
static volatile uint32_t gSdmaMapDb     { 0xFFFFFFFFu };

// ---------------------------------------------------------------------------
// Slot 36's record, for EVERY SDMA-type queue Apple starts.
//
//'s fire-time trace: Apple starts eight of them at `fire` — queue type 10
// inst 0-3 (rings 0x8400160000 / 0x8400220000 / 0x84002e0000 / 0x84003a0000)
// and type 7 inst 0-3 (0x8400100000 / 0x84001c0000 / 0x8400280000 /
// 0x8400340000), 0x40000 bytes each at a 0xc0000 stride. Until 0.0.195 only
// (10,1) was recorded, so seven of the eight had no provenance at all and the
// takeover could not have identified them.
//
// THE RECORD IS ALSO THE (type, inst) <-> chan id MAP. Nothing in a channel
// object names its queue type; what ties the two together is the ring GPU VA —
// slot 36 receives it at IN+0x08 and the channel reaches the same ring through
// chan+0x30 -> ring+0x48. So a channel whose ring->0x48 equals a recorded
// ringGpu IS that (queue, inst), by address identity rather than by naming.
static constexpr uint32_t kMaxAppleSdmaQueues = 8;
static AppleSdmaQueueParams gAppleSdma[kMaxAppleSdmaQueues] {};
static uint32_t gAppleSdmaCount { 0 };

void hw_hook_note_apple_sdma_queue(const AppleSdmaQueueParams &p) {
    // Same (queue, inst) twice means Apple restarted the engine: overwrite in
    // place so the array never grows a stale duplicate.
    uint32_t idx = gAppleSdmaCount;
    for (uint32_t k = 0; k < gAppleSdmaCount; k++)
        if (gAppleSdma[k].valid && gAppleSdma[k].queue == p.queue &&
            gAppleSdma[k].inst == p.inst) { idx = k; break; }
    if (idx >= kMaxAppleSdmaQueues) {
        HWLOG("sdmamap: slot 36 offered a %u'th SDMA queue (queue=%u inst=%u ring "
              "%#llx) but the record holds only %u — NOT RECORDED",
              gAppleSdmaCount + 1, p.queue, p.inst,
              (unsigned long long)p.ringGpu, kMaxAppleSdmaQueues);
        return;
    }
    gAppleSdma[idx] = p;
    if (idx == gAppleSdmaCount) gAppleSdmaCount++;
    HWLOG("sdmamap: recorded Apple SDMA queue [%u/%u] from startEngineQueue("
          "queue=%u inst=%u) — ring %#llx +%#x, wptr wb %#llx; we answered "
          "OUT+0x00 = %p (%s). AMDGFX10SDMAEngine::start stores that at "
          "ring->0xc0 (0xbe2797c) and writeTail dereferences it on every submit.",
          idx, gAppleSdmaCount, p.queue, p.inst, (unsigned long long)p.ringGpu,
          p.sizeBytes, (unsigned long long)p.wptrWbGpu, p.doorbellPtr,
          p.realDoorbell ? "a REAL BAR2 doorbell — a hardware queue is listening"
                         : "private aperture word, nothing watches it");
}

static const AppleSdmaQueueParams *apple_sdma_record_for_ring(uint64_t ringVa) {
    if (ringVa == 0) return nullptr;
    for (uint32_t k = 0; k < gAppleSdmaCount; k++)
        if (gAppleSdma[k].valid && gAppleSdma[k].ringGpu == ringVa)
            return &gAppleSdma[k];
    return nullptr;
}

// ---- what `sdmamap` has actually mapped, this boot -------------------------
struct SdmaMappedRing {
    bool     used        { false };
    uint32_t chanId      { 0 };
    uint32_t appleQueue  { 0 };   // Apple's queue TYPE (7 or 10)
    uint32_t appleInst   { 0 };
    uint32_t slot        { 0 };   // index into amdgpu::kSDMAExtSlots
    uint32_t hwInstance  { 0 };
    uint32_t hwQueue     { 0 };
    uint32_t doorbell    { 0 };
    uint64_t ringGpu     { 0 };
    uint32_t ringDwords  { 0 };
    uint64_t frameBase   { 0 };
    uint64_t wptrWb      { 0 };
};
static SdmaMappedRing gSdmaMapped[kMaxAppleSdmaQueues] {};
static uint32_t gSdmaMappedCount { 0 };

static const SdmaMappedRing *sdma_mapping_for_chan(uint32_t chanId) {
    for (uint32_t k = 0; k < gSdmaMappedCount; k++)
        if (gSdmaMapped[k].used && gSdmaMapped[k].chanId == chanId)
            return &gSdmaMapped[k];
    return nullptr;
}
static bool sdma_slot_taken(uint32_t slot) {
    for (uint32_t k = 0; k < gSdmaMappedCount; k++)
        if (gSdmaMapped[k].used && gSdmaMapped[k].slot == slot) return true;
    return false;
}

bool hw_hook_sdmamap_armed() { return gSdmaMapArmed != 0; }

// The TTL's question at slot 36: has `sdmamap` claimed a hardware queue for
// THIS (queue type, inst)? Answering by (queue, inst) rather than by a hardcoded
// (10,1) is what lets a restarted engine of any instance get a live doorbell.
bool hw_hook_sdmamap_doorbell_for(uint32_t queue, uint32_t inst,
                                  uint32_t *dbIndexOut) {
    if (dbIndexOut) *dbIndexOut = 0;
    if (!gSdmaMapArmed) return false;
    for (uint32_t k = 0; k < gSdmaMappedCount; k++)
        if (gSdmaMapped[k].used && gSdmaMapped[k].appleQueue == queue &&
            gSdmaMapped[k].appleInst == inst) {
            if (dbIndexOut) *dbIndexOut = gSdmaMapped[k].doorbell;
            return true;
        }
    return false;
}

// Locate Apple's chan id 14 and its ring, with the same AMDGFX10SDMARing vtable
// geometry check start_hw_engines uses to decide what is an SDMA ring at all,
// PLUS an exact page-offset guard on writeTail — the one Apple function whose
// behaviour this whole design depends on.
static constexpr uintptr_t kRingWriteTailPageOff = 0xb5c;   // 0xbe1bb5c
static constexpr long kRingSubmitMinusWriteTail  = 0xb8;    // 0xc14 - 0xb5c

// Does THIS ring object have AMDGFX10SDMARing geometry? Identity by vtable
// layout, never by a name: the enable/gate delta and page offset, writeTail's
// own page offset, and submit's distance from it.
static bool sdma_ring_identity_ok(uint32_t chanId, void *ring) {
    void **rvt = *reinterpret_cast<void ***>(ring);
    if (reinterpret_cast<uintptr_t>(rvt) < kKernelHalfBase) {
        HWLOG("sdma: chan %u ring vtable %p is not a kernel pointer - REFUSING",
              chanId, rvt);
        return false;
    }
    const uintptr_t en = reinterpret_cast<uintptr_t>(rvt[kRingEnableSlot]);
    const uintptr_t gt = reinterpret_cast<uintptr_t>(rvt[kRingGateSlot]);
    uintptr_t wt = reinterpret_cast<uintptr_t>(rvt[kRingWriteTailSlot]);
    uintptr_t sb = reinterpret_cast<uintptr_t>(rvt[kRingSubmitSlot]);
    // R12 refused here because the ring-hook instrument (installed at
    // `fire`,) has already replaced slots 43/47 with OUR functions, so the
    // page test saw our kext's pages (0x5f8) instead of Apple's (0xb5c). When
    // the hook is live, judge identity by the ORIGINALS it saved, which are
    // exactly what Apple's vtable held before we touched it.
    if (gOrigRingWriteTail && gOrigRingSubmit &&
        wt == reinterpret_cast<uintptr_t>(&hook_ringWriteTail)) {
        wt = reinterpret_cast<uintptr_t>(gOrigRingWriteTail);
        sb = reinterpret_cast<uintptr_t>(gOrigRingSubmit);
    }
    if (en < kKernelHalfBase || gt < kKernelHalfBase ||
        wt < kKernelHalfBase || sb < kKernelHalfBase ||
        (long)(gt - en) != kRingGateMinusEnable ||
        (en & 0xFFF) != kRingEnablePageOff ||
        (wt & 0xFFF) != kRingWriteTailPageOff ||
        (long)(sb - wt) != kRingSubmitMinusWriteTail) {
        HWLOG("sdma: chan %u ring geometry MISMATCH — enable %#lx gate %#lx "
              "(delta %#lx want %#lx, page %#lx want %#lx), writeTail %#lx "
              "(page %#lx want %#lx), submit - writeTail %#lx want %#lx "
              "- REFUSING", chanId, (unsigned long)en, (unsigned long)gt,
              (long)(gt - en), kRingGateMinusEnable, (unsigned long)(en & 0xFFF),
              (unsigned long)kRingEnablePageOff, (unsigned long)wt,
              (unsigned long)(wt & 0xFFF), (unsigned long)kRingWriteTailPageOff,
              (long)(sb - wt), kRingSubmitMinusWriteTail);
        return false;
    }
    return true;
}

// Every Apple channel whose ring IS one of the SDMA rings slot 36 handed out.
//
// THE GATE IS THE RECORD, not the channel id and not a heuristic: a channel
// qualifies only when its ring->0x48 equals a ringGpu the TTL saw pass through
// startEngineQueue for an SDMA queue type. That is what keeps chan 0 (Apple's
// GFX ring, whose packets are PM4 and whose bytes would misparse catastrophically
// under an SDMA walker) out of every generalised walk below.

static uint32_t sdma_enumerate_apple_rings(AppleSdmaChan *out, uint32_t max,
                                           const char *tag) {
    if (!gHardware) { HWLOG("%s: no Hardware pointer", tag); return 0; }
    if (gAppleSdmaCount == 0) {
        HWLOG("%s: slot 36 has recorded NO SDMA queue — has `accel fire` run on "
              "this boot? REFUSING to guess which channels are SDMA", tag);
        return 0;
    }
    char  *hw       = reinterpret_cast<char *>(gHardware);
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
    uint32_t n = 0;
    for (unsigned id = 0; id < kMaxChannels && n < max; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t chanId = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        void *ring = *reinterpret_cast<void **>(c + kChannelRingOff);
        if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) continue;
        char *r = reinterpret_cast<char *>(ring);
        const uint64_t gpuVa = *reinterpret_cast<volatile uint64_t *>(r + kRingGpuVaOff);
        const AppleSdmaQueueParams *rec = apple_sdma_record_for_ring(gpuVa);
        if (!rec) continue;                      // not an SDMA ring of Apple's
        if (!sdma_ring_identity_ok(chanId, ring)) continue;
        out[n].chanId  = chanId;
        out[n].chan    = chan;
        out[n].ring    = ring;
        out[n].queue   = rec->queue;
        out[n].inst    = rec->inst;
        out[n].ringGpu = gpuVa;
        out[n].wptr    = *reinterpret_cast<volatile uint64_t *>(r + 0x58);
        n++;
    }
    HWLOG("%s: %u Apple SDMA ring(s) identified from %u slot-36 record(s)",
          tag, n, gAppleSdmaCount);
    for (uint32_t k = 0; k < n; k++)
        HWLOG("%s:   chan %u = (queue type %u, inst %u) ring %#llx wptr %llu dwords%s",
              tag, out[k].chanId, out[k].queue, out[k].inst,
              (unsigned long long)out[k].ringGpu,
              (unsigned long long)out[k].wptr,
              out[k].wptr ? "" : "   <- EMPTY");
    return n;
}

// The chan-14 special case the single-ring verbs still want, expressed through
// the enumeration so there is one identity rule and not two.
static void *sdma_find_apple_ring(void **chanOut, uint32_t *stepOut) {
    if (chanOut) *chanOut = nullptr;
    if (stepOut) *stepOut = kSdmaMapStepNoChannel;
    AppleSdmaChan list[kMaxAppleSdmaQueues] {};
    const uint32_t n = sdma_enumerate_apple_rings(list, kMaxAppleSdmaQueues, "sdma");
    for (uint32_t k = 0; k < n; k++) {
        if (list[k].chanId != kChanIdAppleSdma) continue;
        if (chanOut) *chanOut = list[k].chan;
        if (stepOut) *stepOut = kSdmaMapStepNone;
        return list[k].ring;
    }
    HWLOG("sdma: no chan id 14 SDMA ring found — has `accel fire` run?");
    return nullptr;
}

// Read every ring header field the two verbs care about, in one place.
struct SdmaRingView {
    void    *ring      { nullptr };
    void    *chan      { nullptr };
    uint32_t dwords    { 0 };      // +0x30
    void    *cpu       { nullptr };// +0x40
    uint64_t gpuVa     { 0 };      // +0x48
    uint64_t wptr      { 0 };      // +0x58
    uint32_t shift     { 0 };      // +0xa0
    uint32_t flags     { 0 };      // +0xa4
    uint8_t  enabled   { 0 };      // +0xa8
    uint64_t rptrReport{ 0 };      // +0xb8
    void    *doorbell  { nullptr };// +0xc0
    void    *tailWb    { nullptr };// +0xc8
    uint64_t wptrWb    { 0 };      // +0xd0
    uint64_t frameBase { 0 };      // wptrWb - 0x10
};

static void sdma_read_ring(void *ring, void *chan, uint32_t chanId, SdmaRingView &v) {
    char *r = reinterpret_cast<char *>(ring);
    v.ring       = ring;
    v.chan       = chan;
    v.dwords     = *reinterpret_cast<volatile uint32_t *>(r + kRingSizeOff);
    v.cpu        = *reinterpret_cast<void *volatile *>(r + kRingCpuBufOff);
    v.gpuVa      = *reinterpret_cast<volatile uint64_t *>(r + kRingGpuVaOff);
    v.wptr       = *reinterpret_cast<volatile uint64_t *>(r + 0x58);
    v.shift      = *reinterpret_cast<volatile uint8_t  *>(r + 0xa0);
    v.flags      = *reinterpret_cast<volatile uint8_t  *>(r + kRingFlagsOff);
    v.enabled    = *reinterpret_cast<volatile uint8_t  *>(r + kRingEnabledOff);
    v.rptrReport = *reinterpret_cast<volatile uint64_t *>(r + kRingRptrReportOff);
    v.doorbell   = *reinterpret_cast<void *volatile *>(r + kRingDoorbellOff);
    v.tailWb     = *reinterpret_cast<void *volatile *>(r + kRingTailWbOff);
    v.wptrWb     = *reinterpret_cast<volatile uint64_t *>(r + kRingWptrWbOff);
    v.frameBase  = v.wptrWb > kSdmaFrameWptrOff ? (v.wptrWb - kSdmaFrameWptrOff) : 0;
    HWLOG("sdma: chan %u ring %p — +0x30 size=%u dwords, +0x40 cpubuf=%p, "
          "+0x48 gpuVa=%#llx, +0x58 wptr=%#llx, +0xa0 shift=%u, +0xa4 flags=%#x, "
          "+0xa8 enabled=%u, +0xb8 rptr report=%#llx, +0xc0 doorbell=%p, "
          "+0xc8 tail wb cpu=%p, +0xd0 wptr wb=%#llx (frame base %#llx)",
          chanId, ring, v.dwords, v.cpu, (unsigned long long)v.gpuVa,
          (unsigned long long)v.wptr, v.shift, v.flags, v.enabled,
          (unsigned long long)v.rptrReport, v.doorbell, v.tailWb,
          (unsigned long long)v.wptrWb, (unsigned long long)v.frameBase);
    HWLOG("sdma:   chan %u +0xb8 is %s. allocateMemoryResources stores it ONLY when "
          "+0xa4 bit 0 is set (0xbe1ba2b), and this ring's flags are %#x, so "
          "bit 0 is %s — %s",
          chanId,
          v.rptrReport ? "NON-ZERO: Apple allocated an rptr report" : "ZERO",
          v.flags, (v.flags & 1) ? "SET" : "CLEAR",
          v.rptrReport ? "it goes in RB_RPTR_ADDR after a PTE check"
                       : "RB_RPTR_ADDR falls back to OUR write-back slot");
}

// Every page of [addr, addr+len) must read VALID|IS_PTE in our own GART table.
static bool sdma_pte_check(uint64_t addr, uint64_t len, const char *what) {
    if (len == 0) return true;
    const uint64_t first = addr & ~0xFFFULL;
    const uint64_t last  = (addr + len - 1) & ~0xFFFULL;
    uint32_t pages = 0, resident = 0;
    for (uint64_t p = first; p <= last; p += 4096ULL) {
        pages++;
        uint64_t pte = 0;
        if (!navi48_gart_read_pte(p, pte)) {
            HWLOG("sdmamap: %s page %#llx — cannot read its PTE (outside our GART "
                  "aperture?) - REFUSING", what, (unsigned long long)p);
            return false;
        }
        if (!(pte & 1ULL) || !(pte & (1ULL << 63))) {
            HWLOG("sdmamap: %s page %#llx PTE %#llx is NOT RESIDENT (needs "
                  "VALID|IS_PTE) — run `accel synctables` first - REFUSING",
                  what, (unsigned long long)p, (unsigned long long)pte);
            return false;
        }
        resident++;
    }
    HWLOG("sdmamap: %s PTE check PASSED — %u of %u page(s) resident (%#llx +%#llx)",
          what, resident, pages, (unsigned long long)addr, (unsigned long long)len);
    return true;
}

// Map ONE Apple SDMA ring onto ONE hardware queue slot.
//
// Byte for byte the 0.0.185-0.0.188 sequence that put chan 14 on SDMA0 QUEUE1
//, with the queue and the doorbell now coming from kSDMAExtSlots instead
// of being the only pair there was: geometry refusals, PTE checks on every page
// of the ring and its write-back frame, HDP flush, program-verify-enable, the
// identity check on ring->0xc0 against what slot 36 handed out for exactly this
// (queue type, inst), the ring->0xc0 rewrite, and the re-ring with wptr x 4.
//
// Returns 1 on success; on refusal it leaves that slot DISABLED and nothing
// half-armed, and writes the refusal step through stepOut.
static uint32_t sdma_map_one_ring(const AppleSdmaChan &ch, uint32_t slot,
                                  SdmaMapInfo *out, uint32_t *stepOut) {
    uint32_t hwInst = 0, hwQueue = 0, dbIndex = 0;
    bool usable = false;
    if (!navi48_sdma_slot_info(slot, &hwInst, &hwQueue, &dbIndex, &usable) || !usable) {
        HWLOG("sdmamap: chan %u — slot %u is not usable on this boot - REFUSING",
              ch.chanId, slot);
        if (stepOut) *stepOut = kSdmaMapStepProgram;
        return 0;
    }
    SdmaRingView v {};
    sdma_read_ring(ch.ring, ch.chan, ch.chanId, v);
    if (out) {
        out->ringGpu = v.gpuVa;  out->ringDwords = v.dwords;
        out->ringWptr = (uint32_t)v.wptr; out->rptrReport = v.rptrReport;
        out->wptrWb = v.wptrWb;  out->ringFlags = v.flags;
        out->frameBase = v.frameBase;
        out->oldDoorbellPtr = (uint64_t)v.doorbell;
    }

    // (1) Geometry — each refusal named.
    if (stepOut) *stepOut = kSdmaMapStepGeometry;
    if (v.gpuVa == 0 || (v.gpuVa & 0xFF) != 0) {
        HWLOG("sdmamap: chan %u ring gpuVa %#llx is 0 or not 256-byte aligned "
              "(RB_BASE is gpuVa>>8) - REFUSING", ch.chanId,
              (unsigned long long)v.gpuVa); return 0;
    }
    if (v.dwords == 0 || (v.dwords & (v.dwords - 1))) {
        HWLOG("sdmamap: chan %u ring size %u dwords is 0 or not a power of two "
              "(RB_SIZE is log2) - REFUSING", ch.chanId, v.dwords); return 0;
    }
    if (v.wptr > v.dwords) {   // Wptr 0 is a legitimate idle ring - map it, do not refuse
        HWLOG("sdmamap: chan %u ring wptr %#llx is 0 or past the ring (%u dwords) "
              "- REFUSING", ch.chanId, (unsigned long long)v.wptr, v.dwords);
        return 0;
    }
    if (!(v.flags & 2u)) {
        HWLOG("sdmamap: chan %u ring flags %#x has bit 1 CLEAR, so "
              "AMDRTRing::writeTail takes its REGISTER path (0xbe1bb7c) and never "
              "stores through ring->0xc0 — a doorbell would never be rung "
              "- REFUSING", ch.chanId, v.flags);
        return 0;
    }
    if (v.wptrWb == 0 || v.frameBase == 0) {
        HWLOG("sdmamap: chan %u ring->0xd0 is %#llx — no wptr write-back, so there "
              "is nothing to put in RB_WPTR_POLL_ADDR - REFUSING", ch.chanId,
              (unsigned long long)v.wptrWb); return 0;
    }

    // (2) PTE-check the ring and the write-back frame. Nothing is enabled on the
    //     hardware before this passes (hang risk 1 of the design memo).
    if (stepOut) *stepOut = kSdmaMapStepPte;
    if (!sdma_pte_check(v.gpuVa, (uint64_t)v.dwords * 4ULL, "ring")) return 0;
    if (!sdma_pte_check(v.frameBase, 64, "write-back frame")) return 0;
    if (v.rptrReport && !sdma_pte_check(v.rptrReport, 8, "rptr report")) return 0;

    // (3) HDP flush — Apple's own flush (0xe17 <- 1) is blocked by our hook, so
    //     without this nothing it wrote into the ring is visible to the engine.
    (void)navi48_hdp_flush_now();

    // (4) Program the slot. Apple's rptr report into RB_RPTR_ADDR when it exists
    //     and PTE-checks, our own per-slot write-back word otherwise; Apple's
    //     wptr write-back into RB_WPTR_POLL_ADDR either way.
    if (stepOut) *stepOut = kSdmaMapStepProgram;
    uint64_t rptrAddr = v.rptrReport;
    if (rptrAddr == 0) {
        if (!navi48_sdma_slot_fallback_rptr_addr(slot, &rptrAddr) || rptrAddr == 0) {
            HWLOG("sdmamap: chan %u has no rptr report AND slot %u's own "
                  "write-back word is unavailable - REFUSING", ch.chanId, slot);
            return 0;
        }
    }
    HWLOG("sdmamap: chan %u = (queue type %u, inst %u) -> SDMA%u QUEUE%u, doorbell "
          "dword %#x. RB_BASE from ring %#llx (%u dwords), RB_RPTR_ADDR <- %#llx "
          "(%s), RB_WPTR_POLL_ADDR <- %#llx (Apple's ring->0xd0)",
          ch.chanId, ch.queue, ch.inst, hwInst, hwQueue, dbIndex,
          (unsigned long long)v.gpuVa, v.dwords, (unsigned long long)rptrAddr,
          v.rptrReport ? "APPLE's ring->0xb8" : "OURS (per-slot WB word)",
          (unsigned long long)v.wptrWb);
    uint32_t progStep = 0;
    if (!navi48_sdma_map_external_ring_slot(slot, v.gpuVa, v.dwords, rptrAddr,
                                            v.wptrWb, &progStep)) {
        HWLOG("sdmamap: chan %u — SDMA%u QUEUE%u programming refused at internal "
              "step %u; RB_ENABLE is 0 and the engine fetches nothing",
              ch.chanId, hwInst, hwQueue, progStep);
        return 0;
    }

    // (5) Give Apple a doorbell the hardware is listening on.
    //
    // Apple started this queue during `fire`, so slot 36 already answered with a
    // private aperture word; arming now cannot change that answer retroactively.
    // Rewriting ring->0xc0 is what does, and it is safe because writeTail
    // re-reads the pointer on every call (0xbe1bbc1) — evidence that holds for
    // every AMDRTRing, not just chan 14's.
    if (stepOut) *stepOut = kSdmaMapStepDoorbell;
    void    *realDb  = nullptr;
    uint64_t realOff = 0;
    if (!navi48_sdma_q1_doorbell_ptr(dbIndex, &realDb, &realOff) || !realDb) {
        HWLOG("sdmamap: chan %u — could not resolve the BAR2 dword for index %#x. "
              "Disabling SDMA%u QUEUE%u again so nothing is half-armed.",
              ch.chanId, dbIndex, hwInst, hwQueue);
        (void)navi48_sdma_slot_disable(slot);
        return 0;
    }

    // IDENTITY CHECK before the write: ring->0xc0 must still be exactly the
    // pointer our own TTL slot 36 handed out for THIS (queue type, inst).
    if (stepOut) *stepOut = kSdmaMapStepOwnership;
    const AppleSdmaQueueParams *rec = apple_sdma_record_for_ring(v.gpuVa);
    if (!rec || rec->queue != ch.queue || rec->inst != ch.inst) {
        HWLOG("sdmamap: chan %u — slot 36 has no record of startEngineQueue(%u,%u) "
              "for ring %#llx. REFUSING to rewrite ring->0xc0; disabling SDMA%u "
              "QUEUE%u.", ch.chanId, ch.queue, ch.inst,
              (unsigned long long)v.gpuVa, hwInst, hwQueue);
        (void)navi48_sdma_slot_disable(slot);
        return 0;
    }
    if (v.doorbell != rec->doorbellPtr) {
        HWLOG("sdmamap: chan %u — ring->0xc0 is %p but slot 36 handed out %p for "
              "(%u,%u) — somebody else owns that pointer. REFUSING; disabling "
              "SDMA%u QUEUE%u.", ch.chanId, v.doorbell, rec->doorbellPtr,
              ch.queue, ch.inst, hwInst, hwQueue);
        (void)navi48_sdma_slot_disable(slot);
        return 0;
    }
    {
        char *r = reinterpret_cast<char *>(ch.ring);
        *reinterpret_cast<void *volatile *>(r + kRingDoorbellOff) = realDb;
        void *back = *reinterpret_cast<void *volatile *>(r + kRingDoorbellOff);
        HWLOG("sdmamap: chan %u ring->0xc0 %p -> %p (BAR2 + %#llx, dword index "
              "%#x); read-back %p. AMDRTRing::writeTail re-loads this pointer on "
              "every call (0xbe1bbc1 movq 0xc0(%%r14),%%rax), so the next submit "
              "rings the real doorbell.", ch.chanId, v.doorbell, realDb,
              (unsigned long long)realOff, dbIndex, back);
        if (back != realDb) {
            HWLOG("sdmamap: chan %u — the read-back does NOT match; disabling "
                  "SDMA%u QUEUE%u.", ch.chanId, hwInst, hwQueue);
            (void)navi48_sdma_slot_disable(slot);
            return 0;
        }
        if (out) out->newDoorbellPtr = (uint64_t)realDb;

        // Apple already rang its LAST submit into the private word we handed
        // out; the frame is in the ring but the engine never saw a doorbell for
        // it. Re-ring with Apple's ring wptr in BYTES (0.0.188: the private word
        // holds our 0xffffffffffffffff sentinel, NOT a wptr — rule 28).
        const uint64_t privWord  = *reinterpret_cast<volatile uint64_t *>(v.doorbell);
        const uint64_t ringWptr  = *reinterpret_cast<volatile uint64_t *>(r + 0x58);
        const uint64_t ringBytes = (uint64_t)v.dwords * 4u;
        const uint64_t kickBytes = ringWptr * 4u;
        if (gSdmaMapNoRering) {
            // The drain's arm kicks this ring itself, with the wptr it has TRANSLATED;
            // re-ringing Apple's ring+0x58 here could publish a frame the drain has not reached yet.
            HWLOG("sdmamap: chan %u — no re-ring here (drain mode: ring+0x58 wptr %llu dwords; the drain kicks "
                  "with its translated wptr)", ch.chanId, (unsigned long long)ringWptr);
        } else if (ringWptr != 0 && kickBytes < ringBytes) {
            *reinterpret_cast<volatile uint64_t *>(realDb) = kickBytes;
            HWLOG("sdmamap: chan %u — re-rang the real doorbell with %#llx bytes "
                  "(ring+0x58 wptr = %llu dwords; private word held %#llx, "
                  "ignored)", ch.chanId, (unsigned long long)kickBytes,
                  (unsigned long long)ringWptr, (unsigned long long)privWord);
        } else {
            HWLOG("sdmamap: chan %u — no re-ring (wptr %llu dwords, ring %llu "
                  "bytes, private word %#llx)", ch.chanId,
                  (unsigned long long)ringWptr, (unsigned long long)ringBytes,
                  (unsigned long long)privWord);
        }
    }

    // (6) Read the queue block back and log it.
    Navi48SdmaQ1Regs g {};
    if (navi48_sdma_slot_read_regs(slot, &g)) {
        HWLOG("sdmamap: chan %u SDMA%u QUEUE%u AFTER — RB_CNTL=%#010x "
              "RB_BASE=%#010x:%#010x RPTR=%#010x:%#010x WPTR=%#010x:%#010x "
              "IB_CNTL=%#010x DOORBELL=%#010x OFF=%#010x RPTR_ADDR=%#010x:%#010x "
              "WPTR_POLL=%#010x:%#010x MINOR=%#010x",
              ch.chanId, hwInst, hwQueue, g.rb_cntl, g.rb_base_hi, g.rb_base,
              g.rb_rptr_hi, g.rb_rptr, g.rb_wptr_hi, g.rb_wptr, g.ib_cntl,
              g.doorbell, g.doorbell_offset, g.rb_rptr_addr_hi, g.rb_rptr_addr_lo,
              g.wptr_poll_hi, g.wptr_poll_lo, g.minor_ptr_update);
        if (out) { out->regCntl = g.rb_cntl; out->regRptr = g.rb_rptr;
                   out->regWptr = g.rb_wptr; out->regDoorbell = g.doorbell;
                   out->regDoorbellOff = g.doorbell_offset; }
    }

    if (gSdmaMappedCount < kMaxAppleSdmaQueues) {
        SdmaMappedRing &m = gSdmaMapped[gSdmaMappedCount++];
        m.used = true;      m.chanId = ch.chanId;
        m.appleQueue = ch.queue; m.appleInst = ch.inst;
        m.slot = slot;      m.hwInstance = hwInst; m.hwQueue = hwQueue;
        m.doorbell = dbIndex;
        m.ringGpu = v.gpuVa; m.ringDwords = v.dwords;
        m.frameBase = v.frameBase; m.wptrWb = v.wptrWb;
    }
    if (stepOut) *stepOut = kSdmaMapStepNone;
    return 1;
}
