#pragma once
#include <stdint.h>
// Which path the main-display present and the WindowServer close take (review 2026-10-22, findings 1 / 2).
// 0.0.672's present is lock-free (sess_peek) and its close disarms the display pipe FIRST with no lock held (0.0.617 K1).
// The DP producer pause needs the session lock + gCliLock only once the qualified protocol is in play:
//   present: only when the protocol is qualified AND this session is attached (a pause can only exist after ATTACH);
//   close:   whenever the protocol is qualified (the closing latch must serialise with a concurrent ATTACH).
// Otherwise both keep 672's lock-free behaviour, so a BoFree waiting for the GPU under the session lock cannot stall
// the present queue (which also carries the HDMI presents) or delay the disarm. Host test: tests/native_dp_path_test.cpp.
namespace n48native { namespace dppath {
constexpr bool present_needs_lock(bool protocolQualified, uint32_t sessionAttached) { return protocolQualified && sessionAttached != 0u; }
constexpr bool close_needs_lock(bool protocolQualified) { return protocolQualified; }
} }
