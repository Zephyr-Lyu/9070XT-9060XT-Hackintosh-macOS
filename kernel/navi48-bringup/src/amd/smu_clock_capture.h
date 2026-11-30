#pragma once
#include <stdint.h>

// PPSMC capability acquisition, not a frequency setter or readiness receipt.
// Protocol references are recorded in reference-sources.json. No DAL IDs here.
namespace n48capture {
constexpr uint32_t MaxLevels = 16, Domains = 7, MaxMessages = 130;
constexpr uint32_t ClockIds[Domains] = {1, 2, 3, 6, 7, 9, 10};
constexpr uint32_t RequiredMask = 0x6ceu;
constexpr uint64_t TotalBudgetUs = 1000000, QueryBudgetUs = 100000;
constexpr uint32_t PollLimit = 128;
enum class Status : uint32_t { NotAttempted, Failed, Complete };
enum class Failure : uint32_t {
    None, Admission, Epoch, Serial, Time, Deadline, InitialMailbox,
    Continuity, Request, Response, Identity, Features, Descriptor, Level,
    DcLimit, PollLimitReached
};
// Register order: PPSMC MSG/ARG/RESP, DAL MSG/ARG/RESP.
struct Mailbox { uint32_t v[6]{}; };
struct Row {
    uint32_t clock{}, descriptor{}, count{}, readCount{};
    uint32_t raw[MaxLevels]{}, mhz[MaxLevels]{};
    uint32_t dcResponse{}, dcRaw{}, dcMhz{};
};
struct Report {
    uint32_t version{1}, bytes{sizeof(Report)};
    Status status{Status::NotAttempted}; Failure failure{Failure::None};
    uint32_t sent{}, tableMask{}, dcKnownMask{}, mailboxUncertain{};
    uint32_t firmware{}, driverIf{}, featuresLo{}, featuresHi{};
    uint32_t lastMessage{}, lastParam{}, lastResponse{}, lastValue{};
    uint64_t epoch{}, serialStart{}, serialEnd{}, startUs{}, endUs{};
    Mailbox initial{}, last{};
    Row rows[Domains]{};
    uint32_t reserved{}; // Explicit tail word; no uninitialized struct padding.
};
static_assert(sizeof(Row)==156,"raw clock row layout changed");
static_assert(sizeof(Report)==1248,"internal capture record layout changed");
inline bool same(const Mailbox &a, const Mailbox &b) {
    for (uint32_t i=0; i<6; ++i) if (a.v[i]!=b.v[i]) return false;
    return true;
}
inline bool allowed(uint32_t message, uint32_t param) {
    if (message==2 || message==3 || message==0xc || message==0xd) return param==0;
    bool clock=false;
    for (auto id : ClockIds) clock |= id==(param>>16);
    if (!clock) return false;
    const auto low=param&65535u;
    return (message==0x1f && (low<MaxLevels || low==255)) || (message==0x27 && !low);
}
inline bool frequency(uint32_t raw, uint32_t &mhz) {
    mhz=raw&0x7fffffffu;
    return mhz>0 && mhz<65535u;
}

// IO supplies the real guarded mailbox accesses in the kernel adapter, and
// deterministic fault injection in tests. The caller owns one attempt and the
// whole shared SMU lock. This function never acquires a lock or retries a query.
template<class IO> class Reader {
    IO &io; Report &r; Mailbox previous{};
    uint64_t epoch{}, serial{}, deadline{}, lastTime{};
    bool inFlight{};
    bool fail(Failure f) {
        r.failure=f;
        if (inFlight) r.mailboxUncertain=1;
        return false;
    }
    bool time(uint64_t &now, uint64_t until) {
        now=io.now(); r.endUs=now;
        if (now<lastTime) return fail(Failure::Time);
        lastTime=now;
        if (now>=until) return fail(Failure::Deadline);
        return true;
    }
    bool guard() {
        if (!io.admitted()) return fail(Failure::Admission);
        if (io.epoch()!=epoch) return fail(Failure::Epoch);
        r.serialEnd=io.serial();
        if (r.serialEnd!=serial+r.sent) return fail(Failure::Serial);
        return true;
    }
    bool query(uint32_t message, uint32_t param, uint32_t &value) {
        r.lastMessage=message; r.lastParam=param; r.lastResponse=0; r.lastValue=0;
        if (!allowed(message,param) || r.sent>=MaxMessages) return fail(Failure::Request);
        uint64_t now=0;
        if (!guard() || !time(now,deadline)) return false;
        const Mailbox before=io.snapshot();
        if (!guard() || !same(before,previous) || before.v[2]!=1 || before.v[5]!=1)
            return r.failure!=Failure::None ? false : fail(Failure::Continuity);
        if (!time(now,deadline) || !guard()) return false;
        const uint64_t queryEnd = deadline-now<QueryBudgetUs ? deadline : now+QueryBudgetUs;
        if (!io.reserve_serial(serial+r.sent)) return fail(Failure::Serial);
        ++r.sent;
        // Quarantine is established before the first hardware write. A pending
        // or ambiguous completion remains blocked, even after a late response.
        io.block(); inFlight=true;
        if (!guard()) return false;
        io.write(2,0);
        if (!guard()) return false;
        io.write(1,param);
        if (!guard()) return false;
        io.write(0,message);
        for (uint32_t poll=0; poll<PollLimit; ++poll) {
            if (!guard()) return false;
            const Mailbox after=io.snapshot(); r.last=after;
            r.lastResponse=after.v[2]; r.lastValue=after.v[1];
            if (!guard() || !time(now,queryEnd)) return false;
            if (after.v[0]!=message || after.v[3]!=previous.v[3] ||
                after.v[4]!=previous.v[4] || after.v[5]!=previous.v[5])
                return fail(Failure::Continuity);
            if (after.v[2]) {
                const Mailbox stable=io.snapshot();
                if (!guard() || !time(now,queryEnd)) return false;
                if (!same(after,stable)) return fail(Failure::Continuity);
                const auto response=after.v[2];
                if (response!=1 && response!=0xff && response!=0xfe && response!=0xfd && response!=0xfc)
                    return fail(Failure::Response);
                inFlight=false; previous=after;
                if (response!=1) return fail(Failure::Response);
                value=after.v[1];
                return true;
            }
            io.pause();
        }
        return fail(Failure::PollLimitReached);
    }
    bool body() {
        if (!io.admitted()) return fail(Failure::Admission);
        epoch=io.epoch(); serial=io.serial();
        r.epoch=epoch; r.serialStart=r.serialEnd=serial;
        if (!epoch || epoch==UINT64_MAX) return fail(Failure::Epoch);
        if (!serial || serial>UINT64_MAX-MaxMessages) return fail(Failure::Serial);
        r.startUs=r.endUs=lastTime=io.now();
        if (r.startUs>UINT64_MAX-TotalBudgetUs) return fail(Failure::Time);
        deadline=r.startUs+TotalBudgetUs;
        previous=r.initial=r.last=io.snapshot();
        if (previous.v[2]!=1 || previous.v[5]!=1) return fail(Failure::InitialMailbox);
        if (!query(2,0,r.firmware) || !query(3,0,r.driverIf)) return false;
        if (r.firmware!=0x00685000u || r.driverIf!=0x33u) return fail(Failure::Identity);
        if (!query(0xc,0,r.featuresLo) || !query(0xd,0,r.featuresHi)) return false;
        constexpr uint32_t requiredFeatures=(1u<<3)|(1u<<4)|(1u<<7);
        if ((r.featuresLo&requiredFeatures)!=requiredFeatures) return fail(Failure::Features);
        for (uint32_t n=0; n<Domains; ++n) {
            Row &row=r.rows[n];
            if (!query(0x1f,(row.clock<<16)|255u,row.descriptor)) return false;
            // PPSMC count is bits 30:0. Fine-grained bit31 is retained, but
            // does NOT force count=2 (the separate DAL reader does that).
            row.count=row.descriptor&0x7fffffffu;
            if (!row.count || row.count>MaxLevels) return fail(Failure::Descriptor);
            for (uint32_t i=0; i<row.count; ++i) {
                if (!query(0x1f,(row.clock<<16)|i,row.raw[i])) return false;
                ++row.readCount;
                if (!frequency(row.raw[i],row.mhz[i]) || (i && row.mhz[i]<row.mhz[i-1]))
                    return fail(Failure::Level);
            }
            r.tableMask |= 1u<<row.clock;
        }
        // GetDcModeMaxDpmFreq is PPSMC 0x27, not GetMaxDpmFreq (0x1e).
        // All tables are retained if an optional-to-firmware DC query fails.
        // Stop on that response; never reset/retry or turn unknown into zero.
        for (auto &row : r.rows) {
            uint32_t raw=0;
            const bool ok=query(0x27,row.clock<<16,raw);
            row.dcResponse=r.lastResponse; row.dcRaw=r.lastValue;
            if (!ok) return false;
            if (!raw || raw>=65535u) return fail(Failure::DcLimit);
            row.dcMhz=raw; r.dcKnownMask |= 1u<<row.clock;
        }
        uint64_t now=0;
        if (!guard() || !time(now,deadline)) return false;
        const Mailbox final=io.snapshot();
        if (!guard() || !time(now,deadline)) return false;
        if (!same(previous,final)) return fail(Failure::Continuity);
        return true;
    }
public:
    Reader(IO &backend,Report &report):io(backend),r(report) {}
    void run() {
        r=Report{}; r.status=Status::Failed;
        for (uint32_t n=0;n<Domains;++n) r.rows[n].clock=ClockIds[n];
        if (body()) r.status=Status::Complete;
        io.finish(r.mailboxUncertain!=0);
    }
};
template<class IO> inline bool acquire_once(IO &io,Report &report) {
    if (!io.claim_once()) return false;
    Reader<IO>(io,report).run();
    io.publish();
    return true;
}
} // namespace n48capture
