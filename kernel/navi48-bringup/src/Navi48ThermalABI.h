// roadmap-4k160 885: selector 35 (kNavi48SelThermalRead), one temperature / fan READING of the card.
// No input. rc 0 = a reading; 2 = busy (a display operation is running; ask again); 3 = refused: `refusal` says why
// (n48tmon::Refusal in amd/n48_thermal_monitor_pure.h) and NOTHING was sent, except refusal 11 (transport: a message was not
// answered; the driver stops its clock operations for the boot) and 12 (layout: answered, but not the known table).
#pragma once
#include <stdint.h>
#define NAVI48_THERMAL_RAW_BYTES 412
struct Navi48ThermalReading {
    uint32_t version, size, rc, refusal;
    uint32_t edgeC, hotspotC, memoryC, fanRPM, pwm, socketW, gfxMHz, memMHz, gfxActivity, uclkActivity, counter;
    uint32_t featuresLo, featuresHi, automaticFan, zeroRpmOff, count;
    uint64_t sentUs, copiedUs, exportUs, serial, receipt;
    uint8_t raw[NAVI48_THERMAL_RAW_BYTES];   // the external part of the firmware's metrics table, as copied
    uint8_t pad[4];
};
