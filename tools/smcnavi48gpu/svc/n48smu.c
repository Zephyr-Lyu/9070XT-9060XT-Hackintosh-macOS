// n48smu.c: root service (LaunchDaemon local.n48smu). About once a second (the driver's minimum gap is 1 s) it asks the kernel driver for its full reading (Navi48UserClient
// selector 35: edge / hot spot / memory temperature, fan, power; read-only, three firmware messages) and hands edge + memory to the
// SMCNavi48GPU plugin (IORegistryEntrySetCFProperties: N48EdgeC / N48MemC) -> SMC TG0p / TG0P / TG0M -> iStat "GPU Proximity" /
// "GPU Memory". A refused reading keeps the last measured value for at most 3 s (single "busy" refusals happen about once a
// minute); after 3 s without a reading (video engine in use) it sends 0 = no value. iStat never shows a value older than 3 s.
// After a transport / layout / faulted refusal it stops for good (exit 0: launchd does not restart it) and never asks again.
// Last reading: /Users/Shared/n48-smu.txt.     Usage: n48smu [interval ms, >= 1050, default 1100]
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
struct Navi48ThermalReading { uint32_t version, size, rc, refusal, edgeC, hotspotC, memoryC, fanRPM, pwm, socketW, gfxMHz, memMHz, gfxActivity, uclkActivity, counter, featuresLo, featuresHi, automaticFan, zeroRpmOff, count;
    uint64_t sentUs, copiedUs, exportUs, serial, receipt; uint8_t raw[412]; uint8_t pad[4]; };
_Static_assert(sizeof(struct Navi48ThermalReading) == 536, "abi");
static void handOver(uint32_t edge, uint32_t mem) {
    io_service_t p = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("SMCNavi48GPU"));
    if (!p) return;
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    int32_t e = (int32_t)edge, m = (int32_t)mem;
    CFNumberRef ne = CFNumberCreate(NULL, kCFNumberSInt32Type, &e), nm = CFNumberCreate(NULL, kCFNumberSInt32Type, &m);
    CFDictionarySetValue(d, CFSTR("N48EdgeC"), ne); CFDictionarySetValue(d, CFSTR("N48MemC"), nm);
    IORegistryEntrySetCFProperties(p, d);
    CFRelease(ne); CFRelease(nm); CFRelease(d); IOObjectRelease(p);
}
static void note(const char *line) {
    FILE *f = fopen("/Users/Shared/n48-smu.txt.tmp", "w"); if (!f) return;
    fputs(line, f); fclose(f); chmod("/Users/Shared/n48-smu.txt.tmp", 0644); rename("/Users/Shared/n48-smu.txt.tmp", "/Users/Shared/n48-smu.txt");
}
int main(int argc, char **argv) {
    const int everyMs = argc > 1 && atoi(argv[1]) >= 1050 ? atoi(argv[1]) : 1100;
    // Never during the boot's own display transition: wait until the boot guard has verified this boot.
    for (;;) { char st[32] = {0}; FILE *g = fopen("/usr/local/navi48/nb/state", "r");
        if (g) { if (fgets(st, sizeof st, g)) {} fclose(g); }
        if (!strncmp(st, "verified", 8)) break;
        sleep(5); }
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup"));
    if (!s) { fprintf(stderr, "no Navi48Bringup service\n"); return 1; }
    io_connect_t c = 0; kern_return_t r = IOServiceOpen(s, mach_task_self(), 0, &c);
    if (r != KERN_SUCCESS) { fprintf(stderr, "IOServiceOpen 0x%x\n", r); return 1; }
    char line[256];
    uint32_t lastEdge = 0, lastMem = 0; time_t lastGood = 0;
    for (;;) {
        struct Navi48ThermalReading m = {0}; size_t n = sizeof m;
        r = IOConnectCallStructMethod(c, 35, NULL, 0, &m, &n);
        time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
        if (r == KERN_SUCCESS && m.rc == 0 && m.edgeC > 0 && m.edgeC < 125 && m.memoryC < 125) {
            handOver(m.edgeC, m.memoryC); lastEdge = m.edgeC; lastMem = m.memoryC; lastGood = t;
            snprintf(line, sizeof line, "%02d:%02d:%02d edge %u hot %u mem %u fan %u rpm %u W\n", tm.tm_hour, tm.tm_min, tm.tm_sec,
                     m.edgeC, m.hotspotC, m.memoryC, m.fanRPM, m.socketW);
        } else {
            const int hold = lastGood && t >= lastGood && t - lastGood <= 3;
            if (hold) handOver(lastEdge, lastMem); else handOver(0, 0);
            snprintf(line, sizeof line, "%02d:%02d:%02d no reading (call 0x%x rc %u refusal %u)%s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, r, m.rc, m.refusal,
                     hold ? "; last value kept" : "");
            if (r == KERN_SUCCESS && (m.refusal == 10 || m.refusal == 11 || m.refusal == 12)) {
                handOver(0, 0); note(line); fprintf(stderr, "stopped for good: refusal %u\n", m.refusal); IOServiceClose(c); return 0;
            }
        }
        note(line);
        usleep((useconds_t)everyMs * 1000u);
    }
}
