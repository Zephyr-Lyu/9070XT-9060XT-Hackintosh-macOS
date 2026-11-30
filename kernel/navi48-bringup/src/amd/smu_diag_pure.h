#pragma once
#include <stdint.h>
namespace n48diag {
constexpr uint32_t kWords = 93;
struct Capture { uint32_t firmware, interface_version, words[kWords]; };
enum Status : uint32_t { Ready = 0, Pending = 1, Failed = 2 };
struct State {
    bool attempted = false;
    Status status = Failed;
    uint64_t generation = 0;
    Capture data{};
};
// Caller holds the shared SMU lock. After a transfer timeout, later calls
// only observe that SAME transaction. They never resend or clear a response.
// Any intervening PPSMC request invalidates the shared-buffer provenance.
template<class IO> Status capture(IO &io, State &s) {
    if (s.attempted && s.status != Pending) return s.status;
    if (!s.attempted) {
        s.attempted = true;
        if (io.response() != 1u || !io.send(2u, 0u, s.data.firmware)) return s.status;
        if (io.response() != 1u || !io.send(3u, 0u, s.data.interface_version)) return s.status;
        if (s.data.interface_version != 0x2eu && s.data.interface_version != 0x33u) return s.status;
        if (io.response() != 1u) return s.status;
        uint32_t ignored = 0;
        const bool ok = io.send(0x12u, 10u, ignored);
        s.generation = io.generation();
        if (!ok && !io.timed_out()) return s.status;
        s.status = Pending;
    }
    if (io.generation() != s.generation || io.message() != 0x12u) return s.status = Failed;
    const uint32_t response = io.response();
    if (response == 0u) return Pending;
    if (response != 1u) return s.status = Failed;
    uint32_t words[kWords]{};
    if (!io.read(words, kWords) || io.generation() != s.generation ||
        io.message() != 0x12u || io.response() != 1u) return s.status = Failed;
    for (uint32_t i = 0; i < kWords; ++i) s.data.words[i] = words[i];
    return s.status = Ready;
}
}
