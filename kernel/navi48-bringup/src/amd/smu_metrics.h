// Public SMU 14 metrics layout shared by the driver and the host decoder.
#pragma once
#include <stdint.h>

namespace amdgpu {
constexpr uint32_t kSMUPpClkCount   = 11;   // PPCLK_COUNT
constexpr uint32_t kSMUSviPlaneCount = 4;   // SVI_PLANE_COUNT
constexpr uint32_t kSMUTempCount    = 12;   // TEMP_COUNT
constexpr uint32_t kSMUThrottlerCount = 21; // THROTTLER_COUNT
constexpr uint32_t kSMUD3HotCount   = 4;    // D3HOT_SEQUENCE_COUNT

// PPCLK_e indices into CurrClock[].
namespace SMUClk {
    constexpr uint32_t GFXCLK = 0, SOCCLK = 1, UCLK = 2, FCLK = 3,
                       DCLK_0 = 4, VCLK_0 = 5, DISPCLK = 6, DPPCLK = 7,
                       DPREFCLK = 8, DCFCLK = 9, DTBCLK = 10;
}
// TEMP_e indices into AvgTemperature[].
namespace SMUTemp {
    constexpr uint32_t EDGE = 0, HOTSPOT = 1, HOTSPOT_GFX = 2, HOTSPOT_SOC = 3,
                       MEM = 4, VR_GFX = 5, VR_SOC = 6, VR_MEM0 = 7,
                       VR_MEM1 = 8, LIQUID0 = 9, LIQUID1 = 10, PLX = 11;
}

struct SmuMetrics {
    uint32_t CurrClock[kSMUPpClkCount];
    uint16_t AverageGfxclkFrequencyTarget;
    uint16_t AverageGfxclkFrequencyPreDs;
    uint16_t AverageGfxclkFrequencyPostDs;
    uint16_t AverageFclkFrequencyPreDs;
    uint16_t AverageFclkFrequencyPostDs;
    uint16_t AverageMemclkFrequencyPreDs;
    uint16_t AverageMemclkFrequencyPostDs;
    uint16_t AverageVclk0Frequency;
    uint16_t AverageDclk0Frequency;
    uint16_t AverageVclk1Frequency;
    uint16_t AverageDclk1Frequency;
    uint16_t AveragePCIeBusy;
    uint16_t dGPU_W_MAX;
    uint16_t padding;
    uint16_t MovingAverage[16];        // Target..Padding, see the header
    uint32_t MetricsCounter;
    uint16_t AvgVoltage[kSMUSviPlaneCount];
    uint16_t AvgCurrent[kSMUSviPlaneCount];
    uint16_t AverageGfxActivity;
    uint16_t AverageUclkActivity;
    uint16_t AverageVcn0ActivityPercentage;
    uint16_t Vcn1ActivityPercentage;
    uint32_t EnergyAccumulator;
    uint16_t AverageSocketPower;
    uint16_t AverageTotalBoardPower;
    uint16_t AvgTemperature[kSMUTempCount];
    uint16_t AvgTemperatureFanIntake;
    uint8_t  PcieRate;
    uint8_t  PcieWidth;
    uint8_t  AvgFanPwm;
    uint8_t  Padding[1];
    uint16_t AvgFanRpm;
    uint8_t  ThrottlingPercentage[kSMUThrottlerCount];
    uint8_t  VmaxThrottlingPercentage;
    uint8_t  padding1[2];
    uint32_t D3HotEntryCountPerMode[kSMUD3HotCount];
    uint32_t D3HotExitCountPerMode[kSMUD3HotCount];
    uint32_t ArmMsgReceivedCountPerMode[kSMUD3HotCount];
    uint16_t ApuSTAPMSmartShiftLimit;
    uint16_t ApuSTAPMLimit;
    uint16_t AvgApuSocketPower;
    uint16_t AverageUclkActivity_MAX;
    uint32_t PublicSerialNumberLower;
    uint32_t PublicSerialNumberUpper;
};
static_assert(sizeof(SmuMetrics) == 260, "SmuMetrics must match SmuMetrics_t");

static_assert(__builtin_offsetof(SmuMetrics, MetricsCounter) == 104, "SMU counter offset");
static_assert(__builtin_offsetof(SmuMetrics, AvgTemperature) == 140, "SMU temperature offset");
static_assert(__builtin_offsetof(SmuMetrics, AvgFanRpm) == 170, "SMU fan offset");
} // namespace amdgpu
