// The second DisplayPort link and a monitor that sleeps when its link is due (issue #29): dcn/navi48_dp2_wake_pure.h over the REAL AUX engine (kernel/dcn41/dcn41_aux1.c)
// and a simulated receiver. No GPU access.
extern "C" {
#include "../../dcn41/dcn41_aux1.c"
}
#include "navi48_dp2_wake_pure.h"
#include "../src/Navi48Dp2ABI.h"
#include <cstdio>
#include <cstring>
#include <vector>
static int checks = 0, bad = 0;
static void ok(bool v, const char *what) { ++checks; if (!v) { ++bad; printf("FAILED: %s\n", what); } }

struct Sink {
    uint8_t dpcd[0x10000] = {};
    uint64_t now = 0, awakeAt = 0, longAt = 0;      // us: before awakeAt no reply at all, before longAt no reply longer than one byte
    uint64_t powerAt = 0;                            // 0x600 reads back its old value until then
    bool plugged = true, stuckEngine = false, nack = false; int pad = -1, padEvery = 1; int noAck = -1; uint64_t unplugAt = ~0ull, end = ~0ull;
    unsigned reads = 0, writes = 0, acks = 0, slept = 0;
    // the AUX block
    bool own = false, done = false, timeout = false; size_t rp = 0; std::vector<uint8_t> wire, reply;
    void go() {
        const bool wr = (wire[0] >> 4) == 8; const unsigned a = (unsigned)(wire[0] & 15) << 16 | (unsigned)wire[1] << 8 | wire[2], n = wire[3] + 1u;
        done = true; rp = 0; reply.clear(); timeout = false; (wr ? writes : reads)++;
        if (now < awakeAt || (!wr && n > 1u && now < longAt) || (wr && noAck == (int)a)) { timeout = true; return; }
        if (nack) { reply = { 0x10 }; return; }
        if (wr) {
            for (unsigned i = 0; i < n; ++i) if (a + i != 0x600u || now >= powerAt) dpcd[a + i] = wire[4 + i];
            reply = { 0 }; if (pad >= 0 && ++acks % (unsigned)padEvery == 0) reply.push_back((uint8_t)pad);
        } else { reply = { 0 }; reply.insert(reply.end(), dpcd + a, dpcd + a + n); }
    }
};
static bool sGuard(void *) { return true; }
static bool sRead(void *p, uint32_t a, uint32_t *v) {
    Sink &s = *(Sink *)p; *v = 0;
    switch (a) {
        case 0x16ce: *v = 1; break;
        case 0x16d0: *v = s.own ? 4u : 0u; break;
        case 0x16d2: *v = s.done ? 1u | (s.timeout ? 0x80u : 0u) | (uint32_t)s.reply.size() << 24 : 0u; break;
        case 0x16d4: *v = (uint32_t)(s.rp < s.reply.size() ? s.reply[s.rp] : 0) << 8; ++s.rp; break;
    }
    return true;
}
static bool sWrite(void *p, uint32_t a, uint32_t v) {
    Sink &s = *(Sink *)p;
    if (a == 0x16d0) { if ((v & 0x30000u) == 0x10000u) s.own = true; if ((v & 0x30000u) == 0x20000u && !s.stuckEngine) s.own = false; }
    if (a == 0x16d1) s.done = false;
    if (a == 0x16cf && (v & 1u)) { s.now += 500; s.go(); }
    if (a == 0x16d4) { if (v & 1u) s.rp = 0; else { if (v & 0x80000000u) s.wire.clear(); s.wire.push_back((uint8_t)(v >> 8)); } }
    return true;
}
static void sDelay(void *p, uint32_t us) { ((Sink *)p)->now += us; }
struct Env {
    Sink &s;
    int xfer(dcn41_aux1_state &st, bool w, uint32_t a, uint8_t *b, unsigned n) { dcn41_aux1_io io{ &s, sRead, sWrite, sGuard, sDelay }; return (int)dcn41_aux1_transfer(&io, &st, true, w, a, b, n); }
    bool plugged() { return s.plugged && s.now < s.unplugAt; }
    bool left(uint32_t us) { return s.now + us < s.end; }
    void sleep(uint32_t us) { s.now += us; ++s.slept; }
};
using namespace n48dp2w;
static Sink fresh() { Sink s; for (unsigned i = 0; i < 16; ++i) s.dpcd[i] = (uint8_t)(0x14 + i); return s; }

int main() {
    dcn41_aux1_state st{}; unsigned tries = 0; uint8_t back = 0, buf[16]; bool bytes = false;
    // an awake monitor: one more 1-byte read, and the setup is the same two transfers per register as before
    { Sink s = fresh(); Env e{ s }; ok(wake(e, st, tries) == Got::Ok && tries == 1 && s.reads == 1 && s.writes == 0 && s.slept == 0, "awake: one read, no wait");
      ok(block(e, st, 0, buf, 16, bytes) == Got::Ok && !bytes && s.reads == 2 && !memcmp(buf, s.dpcd, 16), "awake: the capabilities in one read");
      ok(set(e, st, 0x600, 1, tries, back) == Set::Confirmed && tries == 1 && s.reads == 3 && s.writes == 1 && s.slept == 0, "awake: one write, one read back"); }
    { Sink s = fresh(); s.awakeAt = 300000; Env e{ s }; ok(wake(e, st, tries) == Got::Ok && tries > 1 && s.writes == 0 && s.now < 500000, "asleep for 300 ms: answered, nothing written"); }
    { Sink s = fresh(); s.awakeAt = ~0ull; Env e{ s }; ok(wake(e, st, tries) == Got::Asleep && tries == kWakeTries && s.writes == 0 && s.now < 1000000 && !s.own, "asleep for good: bounded, under one second, the engine is free"); }
    { Sink s = fresh(); s.awakeAt = ~0ull; s.end = 200000; Env e{ s }; ok(wake(e, st, tries) == Got::Asleep && s.now < 200000, "the op's deadline ends the wait"); }
    { Sink s = fresh(); s.nack = true; Env e{ s }; ok(wake(e, st, tries) == Got::Fault && tries == 1, "a NACK is not tried again"); }
    { Sink s = fresh(); s.awakeAt = ~0ull; s.unplugAt = 120000; Env e{ s }; ok(wake(e, st, tries) == Got::Fault && s.now < 200000, "the cable is pulled while waiting: over"); }
    { Sink s = fresh(); s.awakeAt = ~0ull; s.stuckEngine = true; Env e{ s }; ok(wake(e, st, tries) == Got::Fault && tries == 1 && st.engine_held, "an engine that is not released is never used again"); }
    { Sink s = fresh(); s.longAt = ~0ull; Env e{ s }; memset(buf, 0, 16); ok(block(e, st, 0, buf, 16, bytes) == Got::Ok && bytes && !memcmp(buf, s.dpcd, 16), "long replies time out: the same bytes one by one"); }
    { Sink s = fresh(); s.awakeAt = ~0ull; Env e{ s }; ok(block(e, st, 0, buf, 16, bytes) == Got::Asleep, "nothing answers: asleep"); }
    { Sink s = fresh(); s.dpcd[0x600] = 2; s.powerAt = 45000; Env e{ s }; ok(set(e, st, 0x600, 1, tries, back) == Set::Confirmed && tries > 1 && s.dpcd[0x600] == 1, "D0 taken after some tries"); }
    { Sink s = fresh(); s.dpcd[0x600] = 2; s.powerAt = ~0ull; Env e{ s }; ok(set(e, st, 0x600, 1, tries, back) == Set::Unconfirmed && tries == kSetTries && back == 2, "ACKed, never read back: the training decides"); }
    { Sink s = fresh(); s.noAck = 0x600; Env e{ s }; ok(set(e, st, 0x600, 1, tries, back) == Set::Asleep && tries == kSetTries, "a write nobody ACKed is never 'unconfirmed'"); }
    { Sink s = fresh(); s.nack = true; Env e{ s }; ok(set(e, st, 0x100, 0x1e, tries, back) == Set::Fault && tries == 1, "a refused setup write ends the op"); }
    for (int pad : { 1, 0, 9 }) { Sink s = fresh(); s.pad = pad; s.padEvery = 2; Env e{ s }; bool all = true; for (unsigned i = 0; i < 40; ++i) all = all && set(e, st, 0x100 + i, (uint8_t)(i + 1), tries, back) == Set::Confirmed && tries == 1; ok(all, "every other ACK padded (the MSI monitor): all registers set"); }
    // the boot's decision
    const Rc k = { N48DP2_AUX, N48DP2_TRAINING, N48DP2_STREAM, N48DP2_WHY_ASLEEP };
    ok(park(true, N48DP2_AUX, 3, N48DP2_WHY_ASLEEP, k) == Park::Idle, "asleep before anything was lit: parked");
    ok(park(true, N48DP2_AUX, 8, N48DP2_WHY_ASLEEP, k) == Park::DownThenIdle && park(true, N48DP2_TRAINING, 9, 1003, k) == Park::DownThenIdle && park(true, N48DP2_STREAM, 13, 11, k) == Park::DownThenIdle, "half lit: down first");
    ok(park(false, N48DP2_AUX, 3, N48DP2_WHY_ASLEEP, k) == Park::No, "switched off or a foreign main display: as before");
    unsigned parked = 0;
    for (uint32_t rc = 0; rc <= 21; ++rc) for (uint32_t stage = 0; stage < 30; ++stage) for (uint32_t why = 0; why < 1200; ++why) if (park(true, rc, stage, why, k) != Park::No) {
        ++parked;
        if (rc != N48DP2_AUX && rc != N48DP2_TRAINING && rc != N48DP2_STREAM) { ok(false, "only the monitor's own failures park the slot"); break; }
        if (rc == N48DP2_AUX && (why == 100 + DCN41_AUX_IO || why == 120 + DCN41_AUX_IO || why == 150 || why == 100 + DCN41_AUX_FAULT || (stage > 3 && stage < 8))) ok(false, "a register fault never parks the slot");
    }
    ok(parked > 0 && park(true, N48DP2_OK, 13, 0, k) == Park::No && park(true, N48DP2_FIRMWARE, 7, 250, k) == Park::No && park(true, N48DP2_ALLOW, 6, 91, k) == Park::No && park(true, N48DP2_CLOCK, 4, 2, k) == Park::No, "faults of the card's side end the boot as before");
    printf("%s: %d checks, %d failed\n", bad ? "FAILED" : "dp2 wake", checks, bad);
    return bad ? 1 : 0;
}
