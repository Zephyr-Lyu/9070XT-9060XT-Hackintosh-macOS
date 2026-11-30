#pragma once
#include <stdint.h>

// Independent additive ABI. No user-supplied address, message or clock.
// Raw bytes use the observed SMU14 reference layout, not a thermal policy.
#define NAVI48_LIVE_TELEMETRY_VERSION 2u
#define NAVI48_LIVE_TELEMETRY_BYTES 600u
enum Navi48LiveStatus {
    N48LiveNotReady=0, N48LiveDisabled, N48LiveBusy, N48LiveRateLimited,
    N48LiveBaseline, N48LiveFresh, N48LiveStopped,
    // Version2 never emits Baseline/Fresh. A completed transfer is an
    // unqualified reference-layout observation, not sensor freshness.
    N48LiveObserved
};
enum Navi48LiveReason {
    N48LiveNone=0, N48LiveProfile, N48LiveOwner, N48LiveTime,
    N48LiveSerial, N48LivePrepare, N48LiveTransport, N48LiveCopy,
    N48LiveLength, N48LiveValues, N48LiveCounter, N48LiveLock
};
struct Navi48LiveTelemetry {
    uint32_t version,bytes,status,reason;
    uint32_t firmware,driver_if,scpm_raw,counter;
    uint32_t changed_bytes,attempted,reference_layout_only,reserved;
    uint32_t response,reply_value,observed_message,polls;
    uint64_t generation,capability_epoch,serial_before,serial_after;
    uint64_t requested_us,copied_us,completed_us,sequence,next_allowed_us;
    uint32_t ppsmc_before[3],ppsmc_after[3],dal_before[3],dal_after[3];
    uint8_t raw[412];
    uint32_t reserved_tail;
};
#if defined(__cplusplus)
static_assert(sizeof(Navi48LiveTelemetry)==NAVI48_LIVE_TELEMETRY_BYTES,"live metrics ABI");
#else
_Static_assert(sizeof(struct Navi48LiveTelemetry)==NAVI48_LIVE_TELEMETRY_BYTES,"live metrics ABI");
#endif
