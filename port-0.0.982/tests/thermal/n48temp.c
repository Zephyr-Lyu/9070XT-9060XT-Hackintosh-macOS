// n48temp.c: GPU temperature and fan speed of the RX 9070 XT from the thermal controller's registers, read through the kernel driver's
// register-read selector (7, read-only). No firmware (SMU) message is sent, so it also works while the hardware video encoder holds the
// 160 Hz window (the driver's own reading, selector 35, is refused then).   sudo n48temp [-n count] [-i seconds] [-o file]
//   THM_TCON_CUR_TMP (0x16600): CUR_TEMP bits 31:21 in 1/8 C (bit 19 = the -49 C range). An instantaneous die temperature: in a comparison
//   on 21 Nov 2026 it equalled the driver's averaged hotspot at idle (48 C), read ~3 C below it under steady load and briefly spiked higher.
//   CG_TACH_STATUS (0x16615): fan period; rpm ~= 1.5e9 / value (matched the firmware's fan reading within 1 %, 1000 rpm).
//   -o file: the latest line is written to <file> (replaced atomically each time), e.g. for an OBS text source "read from file".
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
static io_connect_t c;
static int rd(uint32_t a, uint32_t *v) { uint64_t in = a | 0x80000000u, out = 0; uint32_t n = 1; if (IOConnectCallScalarMethod(c, 7, &in, 1, &out, &n) != KERN_SUCCESS) return 0; *v = (uint32_t)out; return 1; }
int main(int argc, char **argv) {
    long count = 1; double every = 2.0; const char *file = NULL; int o;
    while ((o = getopt(argc, argv, "n:i:o:")) != -1) { if (o == 'n') count = atol(optarg); else if (o == 'i') every = atof(optarg); else if (o == 'o') file = optarg; else { fprintf(stderr, "usage: n48temp [-n count (0 = endless)] [-i seconds] [-o file]\n"); return 2; } }
    if (every < 0.5) every = 0.5;
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup"));
    if (!s) { fprintf(stderr, "the driver Navi48Bringup is not loaded\n"); return 1; }
    if (IOServiceOpen(s, mach_task_self(), 0, &c) != KERN_SUCCESS) { fprintf(stderr, "the driver refused the connection (run as root)\n"); return 1; }
    for (long i = 0; count == 0 || i < count; i++) {
        uint32_t t = 0, f = 0; char line[128];
        time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
        if (!rd(0x16600u, &t) || !rd(0x16615u, &f)) { fprintf(stderr, "register read refused\n"); break; }
        const double temp = (t >> 21) / 8.0 - (((t >> 19) & 1u) ? 49.0 : 0.0);
        if (t == 0 || t == 0xffffffffu || temp < 5 || temp > 125) snprintf(line, sizeof line, "%02d:%02d:%02d GPU temperature unavailable (0x%08x)", tm.tm_hour, tm.tm_min, tm.tm_sec, t);
        else if (f && f != 0xffffffffu) snprintf(line, sizeof line, "%02d:%02d:%02d GPU %.0f C  fan %.0f rpm", tm.tm_hour, tm.tm_min, tm.tm_sec, temp, 1.5e9 / f);
        else snprintf(line, sizeof line, "%02d:%02d:%02d GPU %.0f C  fan stopped", tm.tm_hour, tm.tm_min, tm.tm_sec, temp);
        printf("%s\n", line); fflush(stdout);
        if (file) { char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.new", file); FILE *w = fopen(tmp, "w"); if (w) { fprintf(w, "%s\n", strchr(line, ' ') + 1); fclose(w); chmod(tmp, 0644); rename(tmp, file); } }
        if (count == 0 || i + 1 < count) usleep((useconds_t)(every * 1e6));
    }
    IOServiceClose(c); return 0;
}
