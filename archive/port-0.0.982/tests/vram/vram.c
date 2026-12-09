// Prints the kernel's VRAM budget report for an allow-listed process: cap and avail (free bytes of the VRAM pools as this session may take them).
// Build as "Resolve" (allow-listed name). Opens a native client, HELLO, QUERYINFO, closes at once. Reads only.
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <stdlib.h>
#include <time.h>
int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 1, step = argc > 2 ? atoi(argv[2]) : 1;
    io_service_t svc = IOServiceGetMatchingService(0, IOServiceMatching("Navi48Accelerator"));
    if (!svc) { printf("no accelerator\n"); return 1; }
    for (int i = 0; i < n; i++) {
        io_connect_t c = 0; kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0x4E34384Eu, &c);
        if (kr) { printf("open 0x%x\n", kr); return 1; }
        uint64_t in[2] = { 1ull, 1ull << 8 }, out[4] = { 0 }; uint32_t oc = 4;
        kr = IOConnectCallScalarMethod(c, 0, in, 2, out, &oc);
        uint8_t info[192]; size_t sz = sizeof info; memset(info, 0, sizeof info);
        kern_return_t ik = IOConnectCallStructMethod(c, 1, NULL, 0, info, &sz);
        uint32_t r[8]; memcpy(r, info + 160, sizeof r);
        const uint64_t cap = (uint64_t)r[4] | ((uint64_t)r[5] << 32), avail = (uint64_t)r[6] | ((uint64_t)r[7] << 32);
        time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
        uint64_t q[4]; memcpy(q, info + 32, sizeof q);   // vram_vis_total, vram_vis_free, vram_hi_total, vram_hi_free
        printf("%02d:%02d:%02d vis %llu/%llu MiB free, hi %llu/%llu MiB free | cap %llu avail %llu MiB -> others hold %llu MiB (hello 0x%x info 0x%x)\n", tm.tm_hour, tm.tm_min, tm.tm_sec,
               q[1] >> 20, q[0] >> 20, q[3] >> 20, q[2] >> 20, cap >> 20, avail >> 20, (cap - avail) >> 20, kr, ik);
        fflush(stdout);
        IOServiceClose(c);
        if (i + 1 < n) sleep(step);
    }
    return 0;
}
