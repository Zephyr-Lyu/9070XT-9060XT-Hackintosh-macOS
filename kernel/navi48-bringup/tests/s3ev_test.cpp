// s3ev_test.cpp - host test of amd/n48_s3ev_pure.h (S3 step 1, the evidence record).
// Build: clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -Isrc/amd tests/s3ev_test.cpp -o /tmp/s3ev_test && /tmp/s3ev_test
#include <cstdio>
#include <cstring>
#include <string>
#include "n48_s3ev_pure.h"
using namespace n48s3ev;

static int checks = 0, failed = 0;
static void expect(bool ok, const char *what) { checks++; if (!ok) { failed++; std::printf("FAIL: %s\n", what); } }
constexpr uint32_t CPU = 1u;

static Event &push(Ring &r, uint32_t kind, uint32_t msg, uint32_t flags, uint32_t from, uint32_t to, uint64_t ms) {
    Event &e = add(r); e.kind = kind; e.message = msg; e.flags = flags; e.from = from; e.to = to; e.upNs = ms * 1000000ull;
    e.utcSec = 1795600000ull + ms / 1000ull; e.utcUsec = static_cast<uint32_t>(ms % 1000ull) * 1000u;
    return e;
}

int main() {
    // --- order and sequence numbers
    Ring r{};
    expect(stored(r) == 0 && r.count == 0, "empty ring");
    push(r, Arm, 0, 0, 0, 0, 100);
    push(r, Capability, kMsgCapabilityChange, 0, 0, 0xf, 101);
    push(r, Message, kMsgCanSleep, 0, 0, 0, 5000);
    Event &ws = push(r, Message, kMsgWillSleep, 0, 0, 0, 5010); ws.pmcsr = 0x0008; ws.id = 0x75501002u;
    push(r, Capability, kMsgCapabilityChange, 1, 0xf, 0x0, 5020);
    push(r, PowerState, 0, 0, 0, 0, 5100);
    expect(r.count == 6 && stored(r) == 6, "six events stored");
    expect(at(r, 0).seq == 1 && at(r, 5).seq == 6, "oldest first, sequence 1..6");
    expect(at(r, 3).pmcsr == 0x0008 && at(r, 2).pmcsr == kUnread, "registers default to unread");

    // --- one event as text
    char buf[200];
    expect(format_event(at(r, 3), buf, sizeof buf, false) > 0 && std::string(buf) == "#4 up=5.010s utc=1795600005.010000 SystemWillSleep pmcsr=0x0008 id=0x75501002", "full WillSleep line");
    expect(format_event(at(r, 3), buf, sizeof buf, true) > 0 && std::string(buf) == "4:WS@5010/8", "compact WillSleep");
    expect(format_event(at(r, 4), buf, sizeof buf, false) > 0 && std::strstr(buf, "CapabilityChange will 0xf->0") != nullptr, "full capability line");
    expect(format_event(at(r, 4), buf, sizeof buf, true) > 0 && std::string(buf) == "5:Cwf>0@5020", "compact capability");
    expect(format_event(at(r, 1), buf, sizeof buf, true) > 0 && std::string(buf) == "2:Cs0>f@101", "compact initial snapshot");
    expect(format_event(at(r, 5), buf, sizeof buf, true) > 0 && std::string(buf) == "6:P0@5100", "compact power state");
    expect(format_event(at(r, 5), buf, sizeof buf, false) > 0 && std::strstr(buf, "setPowerState(0)") != nullptr, "full power state");
    expect(format_event(at(r, 0), buf, sizeof buf, true) > 0 && std::string(buf) == "1:A@100", "compact arm");
    { Ring u{}; push(u, Message, 0xe0000999u, 0, 0, 0, 7);
      expect(format_event(at(u, 0), buf, sizeof buf, true) > 0 && std::string(buf) == "1:Me0000999@7", "unknown message keeps its number");
      expect(format_event(at(u, 0), buf, sizeof buf, false) > 0 && std::strstr(buf, "message 0xe0000999") != nullptr, "unknown message, full"); }
    // too small a buffer: nothing written, never past the end
    { char tiny[8]; std::memset(tiny, 'x', sizeof tiny); expect(format_event(at(r, 3), tiny, 5, true) == 0 && tiny[0] == 0 && tiny[5] == 'x', "event that does not fit writes an empty string"); }
    expect(format_event(at(r, 3), nullptr, 10, true) == 0 && format_event(at(r, 3), buf, 0, true) == 0, "null / zero buffer");

    // --- the whole list
    char all[4096];
    size_t n = format_all(r, all, sizeof all);
    expect(n == std::strlen(all) && std::strncmp(all, "#1 ", 3) == 0 && std::strstr(all, "; #6 ") != nullptr, "list has all six, in order");
    { char small[120]; size_t m = format_all(r, small, sizeof small);
      expect(m == std::strlen(small) && m < sizeof small && std::strstr(small, "#1 ") == small, "short list starts with the oldest");
      const char *last = std::strrchr(small, '#'); char one[160]; bool whole = false;
      for (uint32_t i = 0; i < stored(r); i++) { format_event(at(r, i), one, sizeof one, false); if (last && std::strcmp(last, one) == 0) whole = true; }
      expect(whole, "short list never cuts an event in the middle"); }

    // --- wrap: 200 events, the newest 64 stay
    Ring big{};
    for (uint32_t i = 0; i < 200; i++) push(big, Message, kMsgWillSleep, 0, 0, 0, 1000 + i);
    expect(big.count == 200 && stored(big) == kSlots && at(big, 0).seq == 137 && at(big, kSlots - 1).seq == 200, "ring keeps the newest 64");
    n = format_all(big, all, sizeof all);
    expect(n > 0 && std::strncmp(all, "#137 ", 5) == 0, "list after a wrap starts at the oldest stored");

    // --- NVRAM text
    char nv[1024]; std::memset(nv, 'x', sizeof nv);
    n = format_nvram(r, 1795592010ull, nv, sizeof nv);
    expect(n == std::strlen(nv) && std::string(nv) == "v1 b=1795592010 n=6 1:A@100 2:Cs0>f@101 3:CS@5000 4:WS@5010/8 5:Cwf>0@5020 6:P0@5100", "NVRAM text of the six events");
    std::memset(nv, 'x', sizeof nv);
    n = format_nvram(big, 1795592010ull, nv, sizeof nv);
    expect(n < kNvramMax && nv[n] == 0 && nv[kNvramMax] == 'x', "NVRAM text is clamped to kNvramMax");
    expect(std::strstr(nv, " 200:WS@1199") != nullptr && nv[n - 1] == '9', "the newest event is the last one in the NVRAM text");
    expect(std::strstr(nv, "v1 b=1795592010 n=200 ") == nv, "NVRAM header carries the total count");
    { const char *p = std::strchr(nv + 22, ' '); (void)p; unsigned firstSeq = 0; std::sscanf(nv + 22, "%u:", &firstSeq);
      unsigned prev = firstSeq - 1; bool ordered = true; const char *q = nv + 22;
      while (q && *q) { unsigned s = 0; if (std::sscanf(q, "%u:", &s) != 1 || s != prev + 1) { ordered = false; break; } prev = s; q = std::strchr(q, ' '); if (q) q++; }
      expect(ordered && prev == 200 && firstSeq > 137, "NVRAM text: consecutive events ending at the newest"); }
    { char tiny[24]; n = format_nvram(r, 1795592010ull, tiny, sizeof tiny); expect(n == std::strlen(tiny) && n < sizeof tiny, "NVRAM text in a tiny buffer stays inside it"); }
    { char tiny[8]; expect(format_nvram(r, 1795592010ull, tiny, sizeof tiny) == 0 && tiny[0] == 0, "header that does not fit: empty"); }
    { Ring e{}; n = format_nvram(e, 5, nv, sizeof nv); expect(std::string(nv) == "v1 b=5 n=0", "empty ring: header only"); }

    // --- what is written to NVRAM at once
    expect(persist_worthy(Message, kMsgWillSleep, 0, 0, CPU, false), "WillSleep is persisted");
    expect(persist_worthy(Message, kMsgHasPoweredOn, 0, 0, CPU, false) && persist_worthy(Message, kMsgWillPowerOn, 0, 0, CPU, false), "the wake messages are persisted");
    expect(persist_worthy(Message, kMsgWillNotSleep, 0, 0, CPU, false), "a cancelled sleep is persisted");
    expect(!persist_worthy(Message, kMsgCanSleep, 0, 0, CPU, false) && !persist_worthy(Message, kMsgPagingOff, 0, 0, CPU, false), "CanSleep / PagingOff are not");
    expect(persist_worthy(Capability, kMsgCapabilityChange, 0xf, 0x0, CPU, false) && persist_worthy(Capability, kMsgCapabilityChange, 0x0, 0xf, CPU, false), "a capability change that drops or regains the CPU");
    expect(!persist_worthy(Capability, kMsgCapabilityChange, 0xf, 0x9, CPU, false) && !persist_worthy(Capability, kMsgCapabilityChange, 0x9, 0xf, CPU, false), "the dark state (f->9, 9->f) is not");
    expect(!persist_worthy(Capability, kMsgCapabilityChange, 0, 0xf, 0, false), "no CPU bit given: nothing");
    expect(persist_worthy(PowerState, 0, 0, 0, CPU, false) && !persist_worthy(PowerState, 0, 0, 1, CPU, false) && persist_worthy(PowerState, 0, 0, 1, CPU, true),
           "power state 0 always; the way back only after a 0 (not the first state at registration)");
    expect(!persist_worthy(Arm, 0, 0, 0, CPU, true), "arming is not persisted");

    std::printf("s3ev_test: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
