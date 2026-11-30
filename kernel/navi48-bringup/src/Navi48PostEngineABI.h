#pragma once
#include "Navi48LiveTelemetryABI.h"

// A saved startup record, never a live temperature or a thermal-policy grant.
enum Navi48PostState { N48PostAbsent, N48PostRunning, N48PostComplete, N48PostStopped };
enum Navi48PostReason { N48PostNone, N48PostOwner, N48PostTime, N48PostSnapshot,
                       N48PostSample, N48PostWait, N48PostCounter };
enum Navi48MailboxState { N48MailboxAbsent, N48MailboxComplete, N48MailboxRefused,
                         N48MailboxBusy, N48MailboxPartial };
struct Navi48MailboxObservation {
    uint32_t state,valid_first,valid_second,stable_mask;
    uint64_t started_us,completed_us,serial;
    // PPSMC MSG/ARG/RESP, DAL MSG/ARG/RESP, MP1 IH CREDIT/SW_INT/CTRL.
    // Fixed read-only registers. No read-to-clear or firmware command.
    uint32_t first[9],second[9];
};
struct Navi48PostEngineEntry {
    Navi48MailboxObservation before;
    Navi48LiveTelemetry metrics;
    Navi48MailboxObservation after;
};
struct Navi48PostEngineReport {
    uint32_t version,bytes,state,reason,count,stage,pre_engine_counter,reserved;
    uint64_t started_us,completed_us;
    Navi48PostEngineEntry entries[2];
};
static_assert(sizeof(Navi48MailboxObservation)==112,"mailbox observation ABI");
static_assert(sizeof(Navi48PostEngineEntry)==824,"post-engine entry ABI");
static_assert(sizeof(Navi48PostEngineReport)==1696,"post-engine record ABI");
