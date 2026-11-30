#pragma once
#include <stdint.h>
#define NAVI48_OWNED_CLOCK_VERSION 1u
#define NAVI48_OWNED_CLOCK_MAGIC UINT64_C(0x4e34384f434c4b31)
#define NAVI48_OWNED_CLOCK_MAX_MESSAGES 107u
#define NAVI48_OWNED_CLOCK_BUDGET_US 1005000u
enum Navi48OwnedClockStatus { kN48ClockIdle=0,kN48ClockRunning=1,kN48ClockRefused=2,kN48ClockCaptured=3,kN48ClockFailed=4 };
enum Navi48OwnedClockStage { kN48ClockNone=0,kN48ClockLease=1,kN48ClockProof=2,kN48ClockRefresh=3,kN48ClockRelease=4,kN48ClockComplete=5 };
// flags: 1 sent, 2 response observed, 4 reply provenance verified, 8 ACK accepted.
struct Navi48OwnedClockMessage { uint32_t channel,message,parameter,response,reply_message,reply_argument,flags,elapsed_us; };
struct Navi48OwnedClockTable { uint32_t clock,descriptor,count,mhz[16]; };
// Capability-table diagnostics only: no kernel pointers or reusable lease token.
struct Navi48OwnedClockReport {
    uint32_t version,size,status,stage,attempted,released,elapsed_us,budget_us;
    uint32_t phase,failed_phase,fault,messages,queries,response,last_clock,last_index;
    uint32_t notification_sent,notification_ack,tables_complete,quarantined;
    uint32_t active_mask,physical_mask,pipes[3],reserved;
    uint32_t firmware,interface_version,features_lo,features_hi;
    uint64_t epoch_before,epoch_after,serial_before,serial_after,display_generation,lease_serial,captured_us;
    struct Navi48OwnedClockMessage trace[NAVI48_OWNED_CLOCK_MAX_MESSAGES];
    struct Navi48OwnedClockTable tables[6];
};
#ifdef __cplusplus
static_assert(sizeof(Navi48OwnedClockReport)==4056,"owned clock diagnostic ABI");
#endif
