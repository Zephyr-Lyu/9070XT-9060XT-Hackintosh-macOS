#pragma once
#include <stdint.h>
// Forward coordinator of the main display's (ASUS, DIG1, DP) 4K60 -> CTA 4K120 ODM 2:1 transition and its MANUAL 4K60
// return, beside the HDMI 165 secondary. It connects the pieces in the order the kernel prototype navi48_dp_commit.inc runPrepared uses:
//   fresh memory queries + owned memory policy -> 620 MHz DISPCLK raise/verification with presentation open -> lease preflight ->
//   mutation mark -> producer/framebuffer quiesce -> configuration snapshot/receiver qualification -> BLANK -> main link stop (dcn41_dp_stop) -> register stages STOP, DET,
//   TIMING, ODM, DSC, FRONTEND (pipe 3: HUBP3 / DPP3 / MPCC3 / OPP3), SECONDARY_SYNC (HDMI 165 global sync beside 4K120), DLG, START_TG
//   (dcn41_dp_modeset_run) -> source (dcn41_dp_source_prepare: FEC_READY, HBR3 x4) -> stream (dcn41_dp_pipeline_start: training, FEC, DSC
//   stream, PPS) -> UNBLANK -> measure (OTG0 120, OTG2 165) -> paired presentation (scanDpPairPrepare / Activate) -> producer resume.
// Policy (user, 2026-10-22): NO automatic mode rollback. A refusal that changed nothing is REFUSED. Any error after a firmware query was sent or
// the mutation mark records the first fault, latches FAULTED, performs NO further IO, keeps acquired ownership, and blocks new 4K120
// transitions for the boot. The only way back is manual_return60(): its phases undo the forward ones from the snapshot and the separate 4K60 parts,
// MEASURE both screens (OTG0 60, OTG2 165) and publish 4K60, and only then release the clock step (dal_dp_clock_manual_release with verified60).
// A return that does not verify never releases the clock and reports FAILED.
// The opt-in link-test adapter binds the forward path; it is not live-qualified merely by compilation. The forward parts exist in
// dcn41_dp_*.c / smu_dp_clock.h / navi48_dcn.cpp; the 4K60 return parts exist dormant too: stage60 = dcn41_dp_restore60.c, dsc_off60 /
// source60 / stream60 / unblank60 = dcn41_dp_source.c / dcn41_dp_stream.c *60 with the captured dcn41_dp_profile60, pair end / single resume =
// navi48_dp_pair_runtime.h end() / resume_single(). The live link-test adapter does not bind a manual return.
namespace n48dpco {

enum class Phase : uint8_t { Idle, Preflight, Capture, Mark, Clock, Blank, LinkStop, Registers, Source, Stream, Unblank, Measure, Pair, Resume, Live,
                             // manual 4K60 return
                             Pause, PairEnd, Blank60, DscOff60, LinkStop60, Registers60, Source60, Stream60, Unblank60, Measure60, ScanResume, Publish60, Release,
                             // Appended: preserve existing diagnostic phase numbers.
                             Quiesce, Memory, MemoryQuery };
// The executor's register stages (dcn41_dp_modeset_stage), in its order. BLANK and UNBLANK are separate phases around the link.
enum class Stage : uint8_t { Stop, Det, Timing, Odm, Dsc, Frontend, SecondarySync, Dlg, StartTg };
constexpr Stage kStages[] = { Stage::Stop, Stage::Det, Stage::Timing, Stage::Odm, Stage::Dsc, Stage::Frontend, Stage::SecondarySync, Stage::Dlg, Stage::StartTg };
constexpr unsigned kStageCount = sizeof(kStages) / sizeof(kStages[0]);
enum class State : uint8_t { Mode60, Busy, Live, Faulted, Failed };
// ABI-like results (navi48 N48_SMR_* meaning, kept local so the header is self-contained).
enum Rc : int { kOk = 0, kRefused = 1, kBusy = 2, kFailed = 3, kRestored = 4 };
constexpr uint32_t kMainHz60 = 60, kMainHz120 = 120, kHdmiHz = 165;
constexpr uint64_t kForwardUs = 2000000, kReturnUs = 3000000;
// Clock negotiation happens with presentation open. Keep the display-side
// two-second deadline unchanged; it starts only after the clock is held.
constexpr uint64_t kClockUs = 4000000;

struct Fault { Phase phase; Stage stage; bool display_written; bool clock_attempted; uint32_t count; bool memory_attempted; };

// Parts: every operation is bounded by the coordinator's deadline (passed in) and returns true only when it completed AND verified its own
// postcondition. qualified() is the outer owner's full proof set (navi48_dp_commit.inc DpCommitProof: Q_ALL, clock/memory policy, all writers +
// cursor owned, manual60 qualified); without it nothing is touched.
//   bool qualified();                      bool abort();               uint64_t now_us();
//   bool memory_query(uint64_t end, bool *attempted); // reserves firmware ownership without stopping presentation
//   bool preflight(uint64_t end);          bool capture(uint64_t end); bool mark_mutation();
//   bool quiesce(uint64_t end);            bool memory_acquire(uint64_t end, bool *attempted); // before preflight (689)
//   bool clock_raise(uint64_t end, bool *attempted);  bool clock_held();  bool clock_release(bool verified60, uint64_t end);
//   bool blank(uint64_t end);              bool link_stop(uint64_t end);
//   bool stage(Stage, uint64_t end);       bool source(uint64_t end);  bool stream(uint64_t end);   bool unblank(uint64_t end);
//   bool measure(uint32_t mainHz, uint32_t hdmiHz, uint64_t end);
//   bool pair_live(uint64_t end);          bool producer_resume(uint64_t end);
//   bool producer_pause(uint64_t end);     bool pair_end(uint64_t end);
//   bool dsc_off60(uint64_t end);          bool unblank60(uint64_t end);   (video off, PPS / DSC off at source and sink: link_stop refuses before)
//   bool stage60(Stage, uint64_t end);     bool source60(uint64_t end); bool stream60(uint64_t end);
//   bool scan_resume_single(uint64_t end); bool publish60();
template<class P> class Coordinator {
    P &p;
    State s = State::Mode60;
    Phase phase = Phase::Idle;
    Fault fault{};
    Phase refusalPhase = Phase::Idle; // diagnostics survive untouched cleanup
    bool blocked = false;         // set by any fault; cleared only by a new boot (never by a manual return)
    bool written = false;         // a display-side write (BLANK onward) was attempted in the current forward attempt
    bool clockUp = false;         // the clock step may be up (an attempted raise, or held)
    bool memoryAttempted = false; // includes read-only firmware query packets, not only policy writes
    bool snapshot = false;
    uint32_t mainHz = kMainHz60;  // what is known to be on the main display: 60, 120, or 0 = unknown

    bool live_deadline(uint64_t end) { const uint64_t t = p.now_us(); return t < end; }
    int refuse() { refusalPhase = phase; s = blocked ? State::Faulted : State::Mode60; phase = Phase::Idle; return kRefused; }
    int record(Phase ph, Stage st = Stage::Stop) {
        if (fault.count == 0) fault = Fault{ ph, st, written, clockUp, 0u, memoryAttempted };
        if (written) mainHz = 0;                                    // a display-side write was attempted: the glass is unknown
        fault.count++;
        blocked = true; s = State::Faulted; phase = ph;
        return kFailed;                                           // nothing else is called: no restore, no release, no cleanup
    }
    // One forward step: deadline, abort, the step itself.
    template<class F> bool step(Phase ph, uint64_t end, F f) { phase = ph; return live_deadline(end) && !p.abort() && f(); }
public:
    explicit Coordinator(P &parts) : p(parts) {}
    Coordinator(const Coordinator &) = delete;
    Coordinator &operator=(const Coordinator &) = delete;
    State state() const { return s; }
    Phase last_phase() const { return phase; }
    Phase last_refusal_phase() const { return refusalPhase; }
    const Fault &recorded_fault() const { return fault; }
    bool is_blocked() const { return blocked; }
    uint32_t main_hz() const { return mainHz; }
    bool clock_may_be_up() const { return clockUp; }

    // 4K60 -> 4K120 (+ HDMI 165 kept). Returns kOk (Live), kRefused (nothing changed), kBusy, kFailed (recorded, blocked).
    int enter120() {
        if (s == State::Busy) return kBusy;
        if (s == State::Live) return kOk;
        if (s != State::Mode60 || blocked) return kFailed;       // blocked for the boot: only manual_return60()
        refusalPhase = Phase::Idle;
        s = State::Busy; written = false; clockUp = false; snapshot = false; memoryAttempted = false;
        const auto begin=p.now_us();if(begin>UINT64_MAX-kForwardUs)return refuse();
        uint64_t end = begin + kForwardUs;
        // Qualify firmware tables before closing presentation or requesting a
        // producer pause. A sent query consumes the attempt even without policy.
        phase = Phase::Preflight;
        if (!p.qualified() || !live_deadline(end) || p.abort()) return refuse();
        bool attempted = false;
        phase = Phase::MemoryQuery;
        const bool queried = live_deadline(end) && !p.abort() && p.memory_query(end, &attempted);
        memoryAttempted = attempted;
        if (!queried || !live_deadline(end) || p.abort()) return memoryAttempted ? record(Phase::MemoryQuery) : refuse();
        // 689: the memory floor is set while both displays still present. At
        // 4K60 PMFW already switches UCLK under its own DCN handshake, so a
        // refused or failed floor stops here with presentation still open.
        attempted = false;
        phase = Phase::Memory;
        const bool memoryOk = live_deadline(end) && !p.abort() && p.memory_acquire(end, &attempted);
        memoryAttempted = memoryAttempted || attempted;
        if (!memoryOk || !live_deadline(end) || p.abort()) return memoryAttempted ? record(Phase::Memory) : refuse();
        // Raise and verify while BOTH presentation paths are still open.
        // The clock adapter records its 600 MHz baseline before sending;
        // the later display snapshot does not contain these clock registers.
        // A failed/uncertain request retains ownership and the floor, never
        // pauses producers, retries, or automatically lowers the clock.
        attempted=false;
        phase = Phase::Clock;
        const auto clockBegin=p.now_us();
        if(clockBegin>=end||clockBegin<begin||clockBegin>UINT64_MAX-kClockUs||p.abort())
            return memoryAttempted ? record(Phase::Clock) : refuse();
        end=clockBegin+kClockUs;
        const bool raised = live_deadline(end) && !p.abort() && p.clock_raise(end, &attempted);
        clockUp = attempted || raised;
        if (!raised || !live_deadline(end) || p.abort() || !p.clock_held()) return (memoryAttempted || clockUp) ? record(Phase::Clock) : refuse();
        const auto displayBegin=p.now_us();
        if(displayBegin>=end||displayBegin<clockBegin||displayBegin>UINT64_MAX-kForwardUs||p.abort())
            return record(Phase::Clock);
        end=displayBegin+kForwardUs;
        if (!step(Phase::Preflight, end, [&] { return p.preflight(end); })) return (memoryAttempted || clockUp) ? record(Phase::Preflight) : refuse();
        if (!live_deadline(end) || p.abort() || !p.clock_held()) return record(Phase::Clock);
        phase = Phase::Mark;
        if (!live_deadline(end) || p.abort()) return (memoryAttempted || clockUp) ? record(Phase::Mark) : refuse();
        // A partly accepted software mark is already a retention boundary.
        if (!p.mark_mutation()) return record(Phase::Mark);
        // ---- from here every failure is recorded and blocks; nothing is undone automatically
        if(!step(Phase::Quiesce,end,[&]{return p.quiesce(end);}))return record(Phase::Quiesce);
        if(!step(Phase::Capture,end,[&]{return p.capture(end);}))return record(Phase::Capture);
        snapshot=true;
        if (!live_deadline(end) || p.abort() || !p.clock_held()) return record(Phase::Clock);
        written = true;                                           // BLANK is the first display-side write
        if (!step(Phase::Blank, end, [&] { return p.blank(end); })) return record(Phase::Blank);
        if (!step(Phase::LinkStop, end, [&] { return p.link_stop(end); })) return record(Phase::LinkStop);
        for (Stage st : kStages) {
            phase = Phase::Registers;
            if (!live_deadline(end) || p.abort() || !p.clock_held() || !p.stage(st, end)) return record(Phase::Registers, st);
        }
        if (!step(Phase::Source, end, [&] { return p.source(end); })) return record(Phase::Source);
        if (!step(Phase::Stream, end, [&] { return p.stream(end); })) return record(Phase::Stream);
        if (!step(Phase::Unblank, end, [&] { return p.unblank(end); })) return record(Phase::Unblank);
        if (!step(Phase::Measure, end, [&] { return p.measure(kMainHz120, kHdmiHz, end); })) return record(Phase::Measure);
        if (!step(Phase::Pair, end, [&] { return p.pair_live(end); })) return record(Phase::Pair);
        if (!step(Phase::Resume, end, [&] { return p.producer_resume(end) && p.clock_held(); })) return record(Phase::Resume);
        phase = Phase::Live; s = State::Live; mainHz = kMainHz120;
        return kOk;
    }

    // A healthy Live that the watchdog finds unhealthy: recorded and blocked; NOTHING is written (no automatic 4K60).
    int health_fault() {
        if (s != State::Live) return kOk;
        written = true;
        return record(Phase::Live);
    }

    // The ONLY way back. From Live (the user's own choice) or after a fault. Release of the clock step strictly last, after both screens are
    // measured at 60 / 165 and 4K60 is published. After a fault the block stays for the boot.
    int manual_return60() {
        if (s == State::Busy) return kBusy;
        if (s == State::Failed) return kFailed;
        if (s == State::Mode60 && !blocked) return kOk;
        const bool fromFault = s == State::Faulted;
        s = State::Busy;
        const uint64_t end = p.now_us() + kReturnUs;
        auto failed = [&](Phase ph) { phase = ph; s = State::Failed; mainHz = 0; return kFailed; };   // never releases the clock
        if (fromFault && !fault.display_written) {
            // The display was never touched (a clock fault before BLANK): only prove 4K60 / 165 and take the step down if it may be up.
            if (!step(Phase::Measure60, end, [&] { return p.measure(kMainHz60, kHdmiHz, end); })) return failed(Phase::Measure60);
            if (clockUp && !step(Phase::Release, end, [&] { return p.clock_release(true, end); })) { phase = Phase::Release; s = State::Failed; return kFailed; }   // 4K60 measured: mode still known
            clockUp = false; s = State::Faulted; phase = Phase::Idle;
            return kRestored;
        }
        if (!snapshot) return failed(Phase::Registers60);           // nothing to return to
        if (!step(Phase::Pause, end, [&] { return p.producer_pause(end); })) return failed(Phase::Pause);
        if (!step(Phase::PairEnd, end, [&] { return p.pair_end(end); })) return failed(Phase::PairEnd);
        if (!step(Phase::Blank60, end, [&] { return p.blank(end); })) return failed(Phase::Blank60);
        if (!step(Phase::DscOff60, end, [&] { return p.dsc_off60(end); })) return failed(Phase::DscOff60);
        if (!step(Phase::LinkStop60, end, [&] { return p.link_stop(end); })) return failed(Phase::LinkStop60);
        for (Stage st : kStages) {
            phase = Phase::Registers60;
            if (!live_deadline(end) || p.abort() || !p.stage60(st, end)) return failed(Phase::Registers60);
        }
        if (!step(Phase::Source60, end, [&] { return p.source60(end); })) return failed(Phase::Source60);
        if (!step(Phase::Stream60, end, [&] { return p.stream60(end); })) return failed(Phase::Stream60);
        if (!step(Phase::Unblank60, end, [&] { return p.unblank60(end); })) return failed(Phase::Unblank60);
        if (!step(Phase::Measure60, end, [&] { return p.measure(kMainHz60, kHdmiHz, end); })) return failed(Phase::Measure60);
        if (!step(Phase::ScanResume, end, [&] { return p.scan_resume_single(end); })) return failed(Phase::ScanResume);
        if (!step(Phase::Publish60, end, [&] { return p.publish60(); })) return failed(Phase::Publish60);
        // 4K60 is verified on the glass and published: only now may the 620 MHz floor come down.
        mainHz = kMainHz60;                                        // measured and published
        if (clockUp && !step(Phase::Release, end, [&] { return p.clock_release(true, end); })) { s = State::Failed; return kFailed; }
        clockUp = false; snapshot = false; written = false;
        s = blocked ? State::Faulted : State::Mode60; phase = Phase::Idle;
        return fromFault ? kRestored : kOk;
    }
};

} // namespace n48dpco
