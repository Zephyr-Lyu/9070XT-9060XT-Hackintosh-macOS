// RX 9060 XT sensor fields for IOAccelerator PerformanceStatistics.
#pragma once
#include "smu_metrics.h"
#include "../Navi48LiveTelemetryABI.h"

namespace n44sensors {
using amdgpu::SmuMetrics;

// SMU 14.0.2 reports pre/post deep-sleep averages. Follow amdgpu's 5%
// threshold. AverageMemclk is already scaled to the actual memory clock.
inline uint32_t averageMHz(uint32_t activity, uint32_t pre, uint32_t post) {
    // SMU 14 occasionally returns a negative 16-bit UCLK busy result near idle.
    const bool idle = activity <= 5 || activity > INT16_MAX;
    const uint32_t preferred = idle ? post : pre;
    if (preferred && preferred <= 5000) return preferred;
    return idle ? pre : post;
}

inline bool decode(const Navi48LiveTelemetry &sample, SmuMetrics &m) {
    static_assert(sizeof(m) <= sizeof(sample.raw), "metrics exceed TABLE5");
    if (sample.version != NAVI48_LIVE_TELEMETRY_VERSION || sample.bytes != sizeof(sample) ||
        sample.status != N48LiveObserved || sample.firmware != 0x664700 || sample.driver_if != 0x33 ||
        sample.scpm_raw != 0x40000000 || !sample.generation || sample.capability_epoch ||
        sample.changed_bytes != sizeof(sample.raw) || sample.response != 1 || !sample.sequence) return false;
    __builtin_memcpy(&m, sample.raw, sizeof(m));
    return sample.counter == m.MetricsCounter;
}

struct Vram {
    uint64_t used{}, available{};
    bool valid{};
};

// Allow a missed turn on the shared mailboxes or allocator. Never extend
// the original timestamp when keeping fields from a previous dictionary.
inline bool keepPrevious(uint64_t lastUs, uint64_t nowUs, bool busy) {
    return busy && lastUs && nowUs >= lastUs && nowUs - lastUs <= 2500000;
}

template<class Update> void memoryStatistics(const Vram &vram, Update update) {
    update("vramFreeBytes", vram.available, vram.valid, 64);
    update("vramUsedBytes", vram.used, vram.valid, 64);
    update("inUseVidMemoryBytes", vram.used, vram.valid, 64);
}

// Visit the same keys on every pass so missing sensors and expired samples
// are removed from a copy of the previous dictionary. Zero RPM is valid.
template<class Update> void statistics(const SmuMetrics &m, bool valid, Update update) {
    using namespace amdgpu;
    auto field = [&](const char *key, uint32_t value, uint32_t maximum, uint32_t minimum = 0) {
        update(key, value, valid && value >= minimum && value <= maximum, 32);
    };
    const uint32_t gfx = averageMHz(m.AverageGfxActivity, m.AverageGfxclkFrequencyPreDs, m.AverageGfxclkFrequencyPostDs);
    const uint32_t board = m.AverageTotalBoardPower;

    // Names and units consumed by the AMD driver clients on macOS.
    field("Core Clock(MHz)", gfx && gfx <= 5000 ? gfx : m.CurrClock[SMUClk::GFXCLK], 5000);
    field("Memory Clock(MHz)", averageMHz(m.AverageUclkActivity, m.AverageMemclkFrequencyPreDs, m.AverageMemclkFrequencyPostDs), 5000, 1);
    field("Temperature(C)", m.AvgTemperature[SMUTemp::HOTSPOT], 125, 1);
    field("Fan Speed(RPM)", m.AvgFanRpm, 10000);
    field("Fan Speed(%)", m.AvgFanPwm, 100);
    field("Total Power(W)", board && board <= 1000 ? board : m.AverageSocketPower, 1000, 1);
    field("Device Utilization %", m.AverageGfxActivity, 100);
    field("GPU Activity(%)", m.AverageGfxActivity, 100);

    field("Memory Activity(%)", m.AverageUclkActivity, 100);
    field("Peak Memory Activity(%)", m.AverageUclkActivity_MAX, 100);
    field("Video Activity(%)", m.AverageVcn0ActivityPercentage, 100);
    field("PCIe Activity(%)", m.AveragePCIeBusy, 100);
    field("Socket Power(W)", m.AverageSocketPower, 1000, 1);
    field("Board Power(W)", board, 1000, 1);
    field("PCIe Generation", m.PcieRate, 5, 1);
    const uint32_t lanes = m.PcieWidth;
    update("PCIe Link Width", lanes, valid && lanes && lanes <= 16 && !(lanes & (lanes - 1)), 32);
    field("GFX Target Clock(MHz)", m.AverageGfxclkFrequencyTarget, 5000, 1);
    field("Average VCLK(MHz)", m.AverageVclk0Frequency, 5000);
    field("Average DCLK(MHz)", m.AverageDclk0Frequency, 5000);
    field("Average FCLK(MHz)", averageMHz(m.AverageUclkActivity, m.AverageFclkFrequencyPreDs, m.AverageFclkFrequencyPostDs), 5000);

    static constexpr const char *clocks[] = {
        "GFXCLK(MHz)", "SOCCLK(MHz)", "UCLK(MHz)", "FCLK(MHz)", "DCLK(MHz)", "VCLK(MHz)",
        "DISPCLK(MHz)", "DPPCLK(MHz)", "DPREFCLK(MHz)", "DCFCLK(MHz)", "DTBCLK(MHz)"
    };
    static constexpr const char *temperatures[] = {
        "Edge Temperature(C)", "Hot Spot Temperature(C)", "GFX Hot Spot Temperature(C)", "SoC Hot Spot Temperature(C)",
        "Memory Temperature(C)", "VR GFX Temperature(C)", "VR SoC Temperature(C)", "VR Memory 0 Temperature(C)",
        "VR Memory 1 Temperature(C)", "Liquid 0 Temperature(C)", "Liquid 1 Temperature(C)", "PLX Temperature(C)"
    };
    static constexpr const char *volts[] = {
        "Core Voltage(mV)", "SoC Voltage(mV)", "VDDCI Voltage(mV)", "Memory Voltage(mV)"
    };
    // IF33 does not specify a conversion to amperes for the SVI counters.
    static constexpr const char *currents[] = {
        "Core Current(raw)", "SoC Current(raw)", "VDDCI Current(raw)", "Memory Current(raw)"
    };
    static_assert(sizeof(clocks) / sizeof(*clocks) == kSMUPpClkCount, "clock count");
    static_assert(sizeof(temperatures) / sizeof(*temperatures) == kSMUTempCount, "temperature count");
    static_assert(sizeof(volts) / sizeof(*volts) == kSMUSviPlaneCount, "SVI count");
    for (unsigned i = 0; i < kSMUPpClkCount; ++i) field(clocks[i], m.CurrClock[i], 5000);
    for (unsigned i = 0; i < kSMUTempCount; ++i) field(temperatures[i], m.AvgTemperature[i], 125, 1);
    static_assert(sizeof(currents) / sizeof(*currents) == kSMUSviPlaneCount, "current count");
    for (unsigned i = 0; i < kSMUSviPlaneCount; ++i) {
        field(volts[i], m.AvgVoltage[i], 2500, 1);
        field(currents[i], m.AvgCurrent[i], UINT16_MAX - 1, 1);
    }
    field("Fan Intake Temperature(C)", m.AvgTemperatureFanIntake, 125, 1);

    static constexpr const char *limits[] = {
        "Edge Throttling(%)", "Hot Spot Throttling(%)", "GFX Hot Spot Throttling(%)", "SoC Hot Spot Throttling(%)",
        "Memory Throttling(%)", "VR GFX Throttling(%)", "VR SoC Throttling(%)", "VR Memory 0 Throttling(%)",
        "VR Memory 1 Throttling(%)", "Liquid 0 Throttling(%)", "Liquid 1 Throttling(%)", "PLX Throttling(%)",
        "TDC GFX Throttling(%)", "TDC SoC Throttling(%)", "PPT0 Throttling(%)", "PPT1 Throttling(%)",
        "PPT2 Throttling(%)", "PPT3 Throttling(%)", "FIT Throttling(%)", "GFX APCC+ Throttling(%)", "GFX DVO Throttling(%)"
    };
    static_assert(sizeof(limits) / sizeof(*limits) == kSMUThrottlerCount, "throttler count");
    uint32_t throttlers = 0;
    for (unsigned i = 0; i < kSMUThrottlerCount; ++i) {
        field(limits[i], m.ThrottlingPercentage[i], 100, 1);
        if (m.ThrottlingPercentage[i] && m.ThrottlingPercentage[i] <= 100) throttlers |= 1u << i;
    }
    field("Throttle Status", throttlers, (1u << kSMUThrottlerCount) - 1);
    field("Vmax Throttling(%)", m.VmaxThrottlingPercentage, 100);
}
} // namespace n44sensors
