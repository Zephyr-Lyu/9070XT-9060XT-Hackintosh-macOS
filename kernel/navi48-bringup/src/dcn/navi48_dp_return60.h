#pragma once
// Internal return orchestration. No public selector or automatic recovery.
// This binds the real register/stream return executors into one bounded
// transaction. Backend callbacks below are REQUIRED missing integration work,
// not hardware qualification supplied by this header. Pins are never released.
// Complete means measured/published single-pipe scanout control flow completed;
// it does NOT claim the legacy producer/provider writer handback is implemented.
#include <stdint.h>
#include <stddef.h>
extern "C" {
#include "dcn41_dp_profile_dispatch.h"
#include "dcn41_dp_stream.h"
}
namespace n48return60 {
// roadmap-4k160 801: 3 s -> 5 s. The display phases end with a fixed 1.0 .. 1.1 s measurement window; the phases before it
// (drain, HDMI re-capture, link stop, nine register stages, PHY enable, training) had only 1.9 s left. Same single deadline.
constexpr uint64_t BudgetUs = 5000000;
constexpr uint64_t ClockBudgetUs = 8000000;
enum class Phase : uint8_t { Admission, Pause, PairEnd, CursorOff, Blank,
 DscOff, LinkStop, Registers, Source, Train, TrainingExit, Attributes,
 StreamEnable, Unblank, Measure, Single, Publish, Release, Complete };
enum class Result : uint8_t { Refused, Busy, Failed, Complete };
struct Saved {
 uint64_t bootEpoch = 0;
 uint32_t generation = 0, lease = 0;
 uint64_t singleMc = 0, singleBytes = 0;
 uint32_t pitchBytes = 0;
 dcn41_dp_modeset_snapshot registers{};
 dcn41_dp_profile60 stream{};
};
// These MUST be current observations from the real retained owner. A nonzero
// mask from a caller or historical log is not enough to admit a live return.
struct Facts {
 uint64_t bootEpoch = 0;
 uint32_t generation = 0, lease = 0;
 bool healthyLivePair = false; // narrow scope: faulted/unknown transport refused
 bool transportUnpoisoned = false;
 bool ringContinuationKnown = false;
 bool memoryPolicyHeld = false, clockHeld = false;
 bool allPinsHeld = false, originalTableRetained = false;
 bool originalSourceImmutable = false; // old user producer remains ACKed/drained
 bool privateProducerPauseQualified = false;
 bool providerReturnQualified = false, cursorReturnQualified = false;
 bool secondarySyncCaptured = false;
};
struct Binding {
 void *ctx = nullptr;
 uint64_t (*now_us)(void *) = nullptr;
 bool (*aborted)(void *) = nullptr;
 // Must check generation/lease/pins/memory/clock and exclusive return access.
 // It must not reuse the expired or poisoned forward DpTransport::guard.
 bool (*retained)(void *, const Saved &) = nullptr;
 bool (*pause_private)(void *, uint64_t) = nullptr;
 bool (*end_pair)(void *, uint64_t) = nullptr;
 bool (*disable_cursor)(void *, uint64_t) = nullptr;
 // Fresh return stop/link/source objects, SAME retained owner and ring cursor.
 // No clearing forward faults or resetting firmware ring state is authorized.
 bool (*stop_link)(void *, uint64_t) = nullptr;
 bool (*source60)(void *, const dcn41_dp_profile60 &, uint64_t) = nullptr;
 // Must run actual link training with this fresh return stream's pattern
 // callback. A successful return is verified four-lane equalization.
 bool (*train60)(void *, dcn41_dp_stream &, uint64_t) = nullptr;
 bool (*measure60_165)(void *, uint64_t) = nullptr;
 bool (*resume_single)(void *, const Saved &, uint64_t) = nullptr;
 bool (*publish60)(void *, uint64_t) = nullptr;
 // True means ownership release VERIFIED, even if this callback returns late.
 // Live-baseline hold must not invent a firmware downclock. False is uncertain.
 bool (*release_clock)(void *, const dcn41_dp_restore60 &, const dcn41_dp_stream &,
                       const dcn41_dp_profile60 &, uint64_t) = nullptr;
 dcn41_dp_modeset_io registers{};
 dcn41_dp_stream_io stream{};
};
struct Report {
 Result result = Result::Refused;
 Phase phase = Phase::Admission;
 unsigned registerStage = 0;
 bool attempted = false, displayMutationPossible = false;
 bool clockMayBeHeld = true, pinsRetained = true;
 bool memoryPolicyRetained = true, desktopResumed = false;
 uint32_t mainHz = 0; // set only after measurement + single resume + publication
 unsigned registerError = 0, streamError = 0;
 // roadmap-4k160 801: milliseconds since the start at which each phase began (index = Phase; Registers = its last stage),
 // and at which the run ended. CPU bookkeeping only.
 uint32_t phaseMs[19] = {}, endMs = 0;
};
class Return {
 Saved saved{};
 Binding b{};
 dcn41_dp_restore60 restore{};
 dcn41_dp_stream stream{};
 Report report{};
 bool spent = false, running = false, bound = false;
 uint64_t last = 0, end = 0, began = 0;
 bool time_valid() {
  const uint64_t now = b.now_us(b.ctx);
  const bool ok = now >= last && now < end;
  last = now;
  return ok;
 }
 bool before() {
  return time_valid() && !b.aborted(b.ctx) && b.retained(b.ctx, saved);
 }
 // The release callback is terminal. Postcheck only time/abort: retained()
 // requires a held floor, which successful release necessarily invalidates.
 bool after(bool terminal) {
  return time_valid() && !b.aborted(b.ctx) &&
   (terminal || b.retained(b.ctx, saved));
 }
 template<class F> bool step(Phase phase, F f, bool terminal = false) {
  report.phase = phase;
  const bool ok = before();
  report.phaseMs[(unsigned)phase] = (uint32_t)((last - began) / 1000u);
  return ok && f() && after(terminal);
 }
 Result fail() {
  report.endMs = (uint32_t)((b.now_us(b.ctx) - began) / 1000u);
  report.result = Result::Failed;
  report.registerError = restore.first_error;
  report.streamError = stream.first_error;
  running = false;
  return report.result;
 }
 bool stage(dcn41_dp_modeset_stage st, Phase phase) {
  report.registerStage = st;
  const bool ok = step(phase, [&]{ return dcn41_dp_profile_restore(&restore, st); });
  report.displayMutationPossible |= restore.mutation_attempted;
  return ok;
 }
 // Keep the common deadline/ownership guard around every concrete executor IO.
 // This detects a late callback; it cannot preempt a backend that blocks.
 static Return &self(void *v) { return *static_cast<Return *>(v); }
 static bool reg_read(void *v,uint32_t seg,uint32_t off,uint32_t *out) {
  auto &r=self(v);return r.before()&&r.b.registers.read(r.b.registers.ctx,seg,off,out)&&r.after(false);
 }
 static bool reg_write(void *v,uint32_t seg,uint32_t off,uint32_t value) {
  auto &r=self(v);return r.before()&&r.b.registers.write(r.b.registers.ctx,seg,off,value)&&r.after(false);
 }
 static bool reg_wait(void *v,uint32_t us) {
  auto &r=self(v);return r.before()&&us<r.end-r.last&&r.b.registers.wait_us(r.b.registers.ctx,us)&&r.after(false);
 }
 static uint64_t reg_now(void *v) { auto &r=self(v);return r.b.now_us(r.b.ctx); }
 static bool reg_guard(void *v,dcn41_dp_modeset_stage st) {
  auto &r=self(v);return r.before()&&r.b.registers.guard(r.b.registers.ctx,st)&&r.after(false);
 }
 static bool stream_read(void *v,uint32_t off,uint32_t *out) {
  auto &r=self(v);return r.before()&&r.b.stream.read(r.b.stream.ctx,off,out)&&r.after(false);
 }
 static bool stream_write(void *v,uint32_t off,uint32_t value) {
  auto &r=self(v);return r.before()&&r.b.stream.write(r.b.stream.ctx,off,value)&&r.after(false);
 }
 static bool aux_read(void *v,uint32_t off,uint8_t *out,unsigned n) {
  auto &r=self(v);return r.before()&&r.b.stream.aux_read(r.b.stream.ctx,off,out,n)&&r.after(false);
 }
 static bool aux_write(void *v,uint32_t off,const uint8_t *in,unsigned n) {
  auto &r=self(v);return r.before()&&r.b.stream.aux_write(r.b.stream.ctx,off,in,n)&&r.after(false);
 }
 static bool stream_wait(void *v,uint32_t us) {
  auto &r=self(v);return r.before()&&us<r.end-r.last&&r.b.stream.wait_us(r.b.stream.ctx,us)&&r.after(false);
 }
 static bool stream_guard(void *v) {
  auto &r=self(v);return r.before()&&r.b.stream.guard(r.b.stream.ctx)&&r.after(false);
 }
 bool complete_bindings() const {
  const auto &r = b.registers; const auto &s = b.stream;
  return b.now_us && b.aborted && b.retained && b.pause_private && b.end_pair &&
   b.disable_cursor && b.stop_link && b.source60 && b.train60 &&
   b.measure60_165 && b.resume_single && b.publish60 && b.release_clock &&
   r.read && r.write && r.guard && r.wait_us && r.now_us &&
   s.read && s.write && s.aux_read && s.aux_write && s.wait_us && s.guard;
 }
 bool admissible(const Facts &f) {
  if (!bound || !complete_bindings() || !saved.bootEpoch || !saved.generation || !saved.lease ||
   f.bootEpoch != saved.bootEpoch || f.generation != saved.generation || f.lease != saved.lease ||
   !f.healthyLivePair || !f.transportUnpoisoned || !f.ringContinuationKnown ||
   !f.memoryPolicyHeld || !f.clockHeld || !f.allPinsHeld || !f.originalTableRetained ||
   !f.originalSourceImmutable || !f.privateProducerPauseQualified ||
   !f.providerReturnQualified || !f.cursorReturnQualified || !f.secondarySyncCaptured ||
   !saved.singleMc || (saved.singleMc & 65535u) || saved.singleMc >= (1ull << 48) ||
   saved.pitchBytes != 15360 || saved.singleBytes < 15360ull * 2160 ||
   saved.singleBytes > (1ull << 48) - saved.singleMc ||
   !dcn41_dp_snapshot_valid(&saved.registers))
   return false;
  uint32_t high=0,low=0,pitch=0,mask=0;
  if (!dcn41_dp_profile_saved(&saved.registers,2,0x60b,&high,&mask) || mask!=0xffffu ||
      !dcn41_dp_profile_saved(&saved.registers,2,0x60a,&low,&mask) || mask!=0xffffff00u ||
      !dcn41_dp_profile_saved(&saved.registers,2,0x607,&pitch,&mask) || mask!=0xffffu ||
      ((uint64_t(high&0xffffu)<<32)|(low&0xffffff00u))!=saved.singleMc ||
      ((pitch&0xffffu)+1u)*4u!=saved.pitchBytes) return false;
  // Revalidate all profile words, not just caller-supplied valid/link fields.
  return dcn41_dp_profile60_check(&saved.stream);
 }
public:
 constexpr Return() = default;
 Return(const Saved &s, const Binding &io): saved(s), b(io), bound(true) {}
 bool bind(const Saved &s, const Binding &io) {
  if (bound || spent || running) return false;
  saved=s;b=io;bound=true;return true;
 }
 Return(const Return &) = delete;
 Return &operator=(const Return &) = delete;
 // roadmap-4k160 827 (D1b-2): the engine of a COMPLETED return is forgotten so that the next round's return can bind a fresh one.
 // Only a spent, idle engine whose result is Complete; anything else stays as it is for the record.
 bool rearm_round() {
  if (running || !spent || report.result != Result::Complete || report.phase != Phase::Complete) return false;
  saved = Saved{}; b = Binding{}; restore = dcn41_dp_restore60{}; stream = dcn41_dp_stream{}; report = Report{};
  spent = bound = false; last = end = began = 0;
  return true;
 }
 const Report &status() const { return report; }
 // roadmap-4k160 799: read-only views for the failure log (no IO).
 const dcn41_dp_stream &stream_state() const { return stream; }
 const dcn41_dp_restore60 &restore_state() const { return restore; }
 Result run(const Facts &facts) {
  if (running) return Result::Busy;
  if (spent) return report.result; // no callback or cleanup on a second request
  spent = true;
  if (!admissible(facts)) return report.result;
  last = b.now_us(b.ctx); began = last;
  if (last > UINT64_MAX - BudgetUs) return report.result;
  end = last + BudgetUs;
  if (!before()) return report.result;
  running = true; report.attempted = true;
  restore.io = {this,reg_read,reg_write,reg_wait,reg_now,reg_guard}; restore.snap = &saved.registers;
  stream.io = {this,stream_read,stream_write,aux_read,aux_write,stream_wait,stream_guard}; stream.qualified = true;
  if (!step(Phase::Pause, [&]{return b.pause_private(b.ctx, end);})) return fail();
  if (!step(Phase::PairEnd, [&]{return b.end_pair(b.ctx, end);})) return fail();
  // Cursor disable may partially mutate even when false. Keep ownership.
  if (!step(Phase::CursorOff, [&]{
       report.displayMutationPossible = true;
       return b.disable_cursor(b.ctx, end);
      })) return fail();
  if (!stage(DCN41_DP_MS_BLANK, Phase::Blank)) return fail();
  if (!step(Phase::DscOff, [&]{return dcn41_dp_stream_dsc_off60(&stream, &saved.stream);})) return fail();
  if (!step(Phase::LinkStop, [&]{return b.stop_link(b.ctx, end);})) return fail();
  for (unsigned st = DCN41_DP_MS_STOP; st <= DCN41_DP_MS_START_TG; ++st)
   if (!stage((dcn41_dp_modeset_stage)st, Phase::Registers)) return fail();
  if (!step(Phase::Source, [&]{return b.source60(b.ctx, saved.stream, end);})) return fail();
  if (!step(Phase::Train, [&]{return b.train60(b.ctx, stream, end);})) return fail();
  if (!step(Phase::TrainingExit, [&]{return dcn41_dp_stream_finish_training60(&stream, true);})) return fail();
  if (!step(Phase::Attributes, [&]{return dcn41_dp_stream_attributes60(&stream, &saved.stream);})) return fail();
  if (!step(Phase::StreamEnable, [&]{return dcn41_dp_stream_unblank60(&stream, &saved.stream);})) return fail();
  if (!stage(DCN41_DP_MS_UNBLANK, Phase::Unblank)) return fail();
  if (!step(Phase::Measure, [&]{return b.measure60_165(b.ctx, end);})) return fail();
  if (!step(Phase::Single, [&]{return b.resume_single(b.ctx, saved, end);})) return fail();
  if (!step(Phase::Publish, [&]{return b.publish60(b.ctx, end);})) return fail();
  report.mainHz = 60;
  // The display phases retain their3s bound. Shared clock restoration has two
  // physical60/165 measurements plus two bounded DAL completions; give this
  // phase its own8s budget only after the display's deadline/owner checks pass.
  if (!before() || last > UINT64_MAX - ClockBudgetUs) return fail();
  end = last + ClockBudgetUs;
  if (!step(Phase::Release, [&]{
       const bool released = b.release_clock(b.ctx, restore, stream, saved.stream, end);
       if (released) report.clockMayBeHeld = false;
       return released;
      }, true)) return fail();
  report.endMs = (uint32_t)((b.now_us(b.ctx) - began) / 1000u);
  report.phase = Phase::Complete; report.result = Result::Complete;
  running = false;
  return report.result;
 }
};
} // namespace n48return60
