// Host-only mailbox for the actual VCN power transport and receipt check.
#include "amdgpu_ip.h"
#include "vcn50_pure.h"
#include "vcn_hint_pure.h"
#include "vcn_runtime_pure.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {
using Message = std::pair<uint32_t, uint32_t>; // PPSMC id and argument as written
constexpr uint32_t getLow = 0x0c, disableLow = 0x0a, enableLow = 0x08;
constexpr uint32_t powerUp = 0x2a, powerDown = 0x2b;
constexpr uint32_t gfxOff = 1u << 18, dsFclk = 1u << 12;
constexpr uint32_t gfxWord = 0x90040000, fclkWord = 0x90001000, dclkWord = 0x406407d0;
struct Mock {
    bool mode = true, window = true, owns = true, outer = true;
    uint32_t msg = 0, arg = 0, response = 1, dalArg = 0, writePhase = 0;
    uint32_t features = gfxOff | dsFclk, faultMsg = 0, faultAnswer = 1, skipFaultMatches = 0;
    bool dirtyDal = false, invalidated = false;
    uint64_t serial = 7, nowUs = 0;
    std::vector<Message> sent;
} mock;
} // namespace

namespace n48vcn50 {
static bool mode2() { return mock.mode; }
static bool window() { return mock.window; }
}
namespace n48psp {
static bool allowOuter(Outer) { return mock.outer; }
}

namespace amdgpu {
struct DeviceContext {
    IPBaseTable ip;
    bool smuOnline = true;
    const void *rmmio = &mock;
    size_t rmmioSize = (n48dal::kPpsmcResp + 1) * 4;
    DeviceContext() { ip.setBase(IPBlock::MP1, 1, 0x16200); }
};
static uint32_t SOC15_REG_OFFSET_BIDX(const DeviceContext &dev, IPBlock block, int idx, uint32_t off) {
    return dev.ip.getBase(block, idx) + off;
}
static bool vcn50Owned(const DeviceContext &) { return mock.owns; }
static unsigned gSmuOwner = 1;
static unsigned current_thread() { return 1; }
static uint64_t smu_traffic_serial() { return mock.serial; }
static void smu_note_traffic() { ++mock.serial; }
static void smu_boot_dpm_invalidate() { mock.invalidated = true; }
static uint64_t probe_now_us() { return mock.nowUs; }
static void IOSleep(unsigned ms) {
    mock.nowUs += ms * 1000;
    assert(mock.nowUs <= 2000000);
}
static uint32_t RREG32(const DeviceContext &, uint32_t reg) {
    switch (reg) {
    case n48dal::kPpsmcMsg: return mock.msg;
    case n48dal::kPpsmcArg: return mock.arg;
    case n48dal::kPpsmcResp: return mock.response;
    default: assert(false); return 0;
    }
}
static void probe_mailbox_snapshot(const DeviceContext &, uint32_t out[3],
                                   uint32_t msgReg, uint32_t argReg, uint32_t respReg) {
    assert(msgReg == n48dal::kRegMsg && argReg == n48dal::kRegArg && respReg == n48dal::kRegResp);
    out[0] = 0x1234; out[1] = mock.dalArg; out[2] = SMUResp::OK;
}
static void WREG32(const DeviceContext &, uint32_t reg, uint32_t value) {
    if (reg == n48dal::kPpsmcResp) {
        assert(mock.writePhase == 0 && value == 0);
        mock.response = value; mock.writePhase = 1;
        return;
    }
    if (reg == n48dal::kPpsmcArg) {
        assert(mock.writePhase == 1);
        mock.arg = value; mock.writePhase = 2;
        return;
    }
    assert(reg == n48dal::kPpsmcMsg && mock.writePhase == 2);
    mock.writePhase = 0;
    mock.msg = value;
    mock.sent.emplace_back(value, mock.arg);
    const bool fault = value == mock.faultMsg && !mock.skipFaultMatches;
    if (value == mock.faultMsg && mock.skipFaultMatches) --mock.skipFaultMatches;
    mock.response = fault ? mock.faultAnswer : SMUResp::OK;
    if (fault && mock.dirtyDal) ++mock.dalArg;
    if (mock.response != SMUResp::OK) return;
    if (value == getLow) mock.arg = mock.features;
    if (value == disableLow) mock.features &= ~mock.arg;
    if (value == enableLow) mock.features |= mock.arg;
}
#define SMU_LOG(...) ((void)0)
#include "vcn50_smu.inc"
#undef SMU_LOG
} // namespace amdgpu

namespace {
using n48vcnrt::Code;
using namespace amdgpu;
DeviceContext dev;

void request(std::initializer_list<uint32_t> words) {
    vcn50HintSet(words.begin(), static_cast<unsigned>(words.size()));
}

// The display owner's receipt advances once for the entire bundle.
struct Receipt {
    uint64_t accepted;
    uint32_t response = 0, sent = 0;
    Code result = Code::Ok;
    bool owns() const { return mock.owns; }
    bool fault() const { return false; }
    uint64_t serial() const { return mock.serial; }
    uint64_t receipt() const { return accepted; }
    void before(uint64_t, uint64_t) {}
    void after(uint64_t) {}
    void receipt(uint64_t next) { accepted = next; }
    bool send(bool up) {
        result = vcn50Transport(dev, up, response, sent);
        return result == Code::Ok;
    }
};

void cycle(bool up, std::initializer_list<Message> expected, Code wanted = Code::Ok) {
    mock.sent.clear();
    mock.invalidated = false;
    const uint64_t initial = mock.serial;
    const uint32_t cycles = gV50HintCycles[up ? 0 : 1];
    Receipt check{initial};
    const bool ok = n48vcn50::transaction(check, up);
    assert(ok == (wanted == Code::Ok) && check.result == wanted);
    assert(mock.sent == std::vector<Message>(expected));
    assert(mock.writePhase == 0 && check.sent == 1 && mock.serial == initial + 1);
    assert(check.accepted == initial + (ok ? 1 : 0));
    assert(gV50HintCycles[up ? 0 : 1] == cycles + 1);
    assert(mock.invalidated == !ok);
    if (ok) assert(check.response == SMUResp::OK);
}

void noHintsAndOwnerGates() {
    request({});
    cycle(true, {{powerUp, 0}});
    cycle(false, {{powerDown, 0}});
    request({gfxWord});
    const uint64_t initial = mock.serial;
    const auto cycles = gV50HintCycles[0];
    mock.sent.clear();
    auto refused = [] {
        uint32_t response = 99, sent = 99;
        assert(vcn50Transport(dev, true, response, sent) == Code::Owner);
        assert(!sent && !response && mock.sent.empty());
    };
    for (bool *gate : {&mock.mode, &mock.window, &mock.owns, &mock.outer}) {
        *gate = false; refused(); *gate = true;
    }
    gSmuOwner = 2; refused(); gSmuOwner = 1;
    assert(mock.serial == initial && gV50HintCycles[0] == cycles);
}

void combinedHintsAndLiveEdit() {
    request({dclkWord, gfxWord});
    cycle(true, {{0x19, 0x407d0}, {getLow, 0}, {disableLow, gfxOff}, {getLow, 0}, {powerUp, 0}});
    assert(mock.features == dsFclk);
    request({});
    cycle(false, {{0x19, 0x40064}, {enableLow, gfxOff}, {getLow, 0}, {powerDown, 0}});
    assert(mock.features == (gfxOff | dsFclk));
    cycle(true, {{powerUp, 0}});
    cycle(false, {{powerDown, 0}});
}

void featureAbsentOrRefused() {
    request({gfxWord});
    mock.features = dsFclk;
    cycle(true, {{getLow, 0}, {powerUp, 0}});
    cycle(false, {{powerDown, 0}});
    assert(mock.features == dsFclk);
    mock.features |= gfxOff;
    mock.faultAnswer = SMUResp::CmdRejectedPrereq;
    mock.faultMsg = getLow;
    cycle(true, {{getLow, 0}, {powerUp, 0}});
    assert((gV50FeatureQuery & 0xff) == mock.faultAnswer);
    cycle(false, {{powerDown, 0}});
    mock.faultMsg = disableLow;
    cycle(true, {{getLow, 0}, {disableLow, gfxOff}, {powerUp, 0}});
    assert((gV50HintAnswer[0][0] & 0xff) == mock.faultAnswer);
    cycle(false, {{powerDown, 0}});
    assert(mock.features == (gfxOff | dsFclk));
    mock.faultMsg = 0;
}

void releaseRefusalPreservesDebt() {
    request({gfxWord});
    cycle(true, {{getLow, 0}, {disableLow, gfxOff}, {getLow, 0}, {powerUp, 0}});
    mock.faultMsg = enableLow; mock.faultAnswer = SMUResp::CmdRejectedBusy;
    cycle(false, {{enableLow, gfxOff}, {powerDown, 0}});
    assert((gV50HintAnswer[1][0] & 0xff) == mock.faultAnswer);
    assert(mock.features == dsFclk);
    mock.faultMsg = 0;
    // DCLK requests the occupied slot, and a different feature occupies the
    // second slot. Neither can overwrite the release that the SMU refused.
    request({dclkWord, fclkWord});
    cycle(true, {{powerUp, 0}});
    cycle(false, {{enableLow, gfxOff}, {getLow, 0}, {powerDown, 0}});
    assert(mock.features == (gfxOff | dsFclk));
    cycle(true, {{0x19, 0x407d0}, {getLow, 0}, {disableLow, dsFclk}, {getLow, 0}, {powerUp, 0}});
    cycle(false, {{0x19, 0x40064}, {enableLow, dsFclk}, {getLow, 0}, {powerDown, 0}});
}

void refusedReadbackKeepsRestoreObligation() {
    request({gfxWord});
    mock.faultMsg = getLow; mock.faultAnswer = SMUResp::CmdRejectedPrereq;
    mock.skipFaultMatches = 1; // Accept the pre-query, refuse both post-queries.
    cycle(true, {{getLow, 0}, {disableLow, gfxOff}, {getLow, 0}, {powerUp, 0}});
    assert(mock.features == dsFclk && gV50HintRest[0] == gfxWord);
    request({});
    cycle(false, {{enableLow, gfxOff}, {getLow, 0}, {powerDown, 0}});
    assert(mock.features == (gfxOff | dsFclk) && gV50HintRest[0] == gfxWord);
    mock.faultMsg = 0;
    cycle(true, {{powerUp, 0}});
    cycle(false, {{enableLow, gfxOff}, {getLow, 0}, {powerDown, 0}});
    assert(gV50HintRest[0] == 0);
}

void uncertainMessagesStopTheBundle() {
    request({gfxWord});
    const auto saved = mock.features;
    mock.features = UINT32_MAX;
    cycle(true, {{getLow, 0}}, Code::Transport);
    mock.features = saved;
    mock.faultMsg = getLow; mock.faultAnswer = SMUResp::OK; mock.dirtyDal = true;
    cycle(true, {{getLow, 0}}, Code::Transport);
    mock.dirtyDal = false;
    mock.faultMsg = disableLow; mock.faultAnswer = 0;
    cycle(true, {{getLow, 0}, {disableLow, gfxOff}}, Code::Transport);
    assert(mock.nowUs > 0 && mock.nowUs <= 200000);
}
} // namespace

int main() {
    noHintsAndOwnerGates();
    combinedHintsAndLiveEdit();
    featureAbsentOrRefused();
    releaseRefusalPreservesDebt();
    refusedReadbackKeepsRestoreObligation();
    uncertainMessagesStopTheBundle();
    std::puts("VCN power hint transport tests passed");
}
