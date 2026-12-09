// n48metrics.c: reads the kernel driver's temperature / clock / load reading (Navi48UserClient selector 35, Navi48ThermalABI.h: read-only,
// three firmware messages, at most one a second) every two seconds.   sudo n48metrics [samples] [out file]      Needs root.
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
struct Navi48ThermalReading { uint32_t version, size, rc, refusal, edgeC, hotspotC, memoryC, fanRPM, pwm, socketW, gfxMHz, memMHz, gfxActivity, uclkActivity, counter, featuresLo, featuresHi, automaticFan, zeroRpmOff, count;
    uint64_t sentUs, copiedUs, exportUs, serial, receipt; uint8_t raw[412]; uint8_t pad[4]; };
_Static_assert(sizeof(struct Navi48ThermalReading) == 536, "abi");
int main(int argc, char **argv) {
    const int cnt = argc > 1 ? atoi(argv[1]) : 1; FILE *o = argc > 2 ? fopen(argv[2], "w") : stdout; if (!o) return 2;
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup"));
    if (!s) { fprintf(o, "no Navi48Bringup service\n"); return 1; }
    io_connect_t c = 0; kern_return_t r = IOServiceOpen(s, mach_task_self(), 0, &c);
    if (r != KERN_SUCCESS) { fprintf(o, "IOServiceOpen 0x%x\n", r); return 1; }
    int bad = 0;
    for (int i = 0; i < cnt; i++) {
        struct Navi48ThermalReading m = {0}; size_t n = sizeof m;
        r = IOConnectCallStructMethod(c, 35, NULL, 0, &m, &n);
        time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
        if (r != KERN_SUCCESS) { fprintf(o, "%02d:%02d:%02d call 0x%x\n", tm.tm_hour, tm.tm_min, tm.tm_sec, r); bad++; }
        else if (m.rc != 0) { fprintf(o, "%02d:%02d:%02d rc %u refusal %u\n", tm.tm_hour, tm.tm_min, tm.tm_sec, m.rc, m.refusal); if (m.refusal == 11 || m.refusal == 12 || m.refusal == 10) bad += 100; else if (!getenv("N48M_KEEP")) bad++; }
        else { bad = 0; fprintf(o, "%02d:%02d:%02d gfx %4u MHz mem %4u MHz | busy gfx %3u%% mem %3u%% | socket %3u W | temp edge %u hot %u mem %u | fan %u rpm pwm %u | ctr %u\n",
            tm.tm_hour, tm.tm_min, tm.tm_sec, m.gfxMHz, m.memMHz, m.gfxActivity, m.uclkActivity, m.socketW, m.edgeC, m.hotspotC, m.memoryC, m.fanRPM, m.pwm, m.counter); }
        fflush(o);
        if (bad >= 100) { fprintf(o, "stopping: transport / layout / faulted refusal\n"); break; }   // never keep asking after those
        if (bad >= 5 && !getenv("N48M_KEEP")) { fprintf(o, "stopping: repeated refusals\n"); break; }   // N48M_KEEP=1: busy refusals (video engine in use) are waited out
        if (i + 1 < cnt) sleep(2);
    }
    IOServiceClose(c); return 0;
}
