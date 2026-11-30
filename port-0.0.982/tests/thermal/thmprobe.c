// thmprobe.c: reads the RDNA4 thermal block's registers through the kernel driver's register-read selector (7, read-only) and, when it
// answers, the driver's SMU temperature reading (selector 35) for comparison.  sudo thmprobe [rounds]
// Register layout (Linux asic_reg/thm/thm_14_0_2_offset.h / _sh_mask.h): THM segment 0 + 0x0 TCON_CUR_TMP (CUR_TEMP bits 31:21, 1/8 C;
// CUR_TEMP_RANGE_SEL bit 19: -49 C range), + 0xf CG_MULT_THERMAL_STATUS, + 0x14 CG_TACH_CTRL, + 0x15 CG_TACH_STATUS.
// THM segment 0 is assumed at 0x16600 (MP1 segment 0 is 0x16000 on this card, as on Navi 3x where THM is 0x16600): this tool checks it.
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
struct Navi48ThermalReading { uint32_t version, size, rc, refusal, edgeC, hotspotC, memoryC, fanRPM, pwm, socketW, gfxMHz, memMHz, gfxActivity, uclkActivity, counter, featuresLo, featuresHi, automaticFan, zeroRpmOff, count;
    uint64_t sentUs, copiedUs, exportUs, serial, receipt; uint8_t raw[412]; uint8_t pad[4]; };
static io_connect_t c;
static int rd(uint32_t a, uint32_t *v) { uint64_t in = a | 0x80000000u, out = 0; uint32_t n = 1; if (IOConnectCallScalarMethod(c, 7, &in, 1, &out, &n) != KERN_SUCCESS) return 0; *v = (uint32_t)out; return 1; }
int main(int argc, char **argv) {
    const int rounds = argc > 1 ? atoi(argv[1]) : 1; const uint32_t base = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 0) : 0x16600u;
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup"));
    if (!s || IOServiceOpen(s, mach_task_self(), 0, &c) != KERN_SUCCESS) { printf("cannot open the driver\n"); return 1; }
    for (int i = 0; i < rounds; i++) {
        uint32_t t = 0, m = 0, tc = 0, ts = 0;
        if (!rd(base, &t) || !rd(base + 0xf, &m) || !rd(base + 0x14, &tc) || !rd(base + 0x15, &ts)) { printf("register read refused\n"); break; }
        const double cur = (t >> 21) / 8.0 - ((t >> 19) & 1u ? 49.0 : 0.0);
        printf("TCON_CUR_TMP 0x%08x -> %.3f C (range_sel %u tj_sel %u) | MULT_THERMAL_STATUS 0x%08x | TACH_CTRL 0x%08x STATUS 0x%08x", t, cur, (t >> 19) & 1u, (t >> 16) & 3u, m, tc, ts);
        struct Navi48ThermalReading r = {0}; size_t n = sizeof r;
        if (IOConnectCallStructMethod(c, 35, NULL, 0, &r, &n) == KERN_SUCCESS && r.rc == 0) printf(" || SMU: edge %u hot %u mem %u, fan %u rpm, %u W\n", r.edgeC, r.hotspotC, r.memoryC, r.fanRPM, r.socketW);
        else printf(" || SMU reading: rc %u refusal %u\n", r.rc, r.refusal);
        fflush(stdout); if (i + 1 < rounds) sleep(2);
    }
    IOServiceClose(c); return 0;
}
