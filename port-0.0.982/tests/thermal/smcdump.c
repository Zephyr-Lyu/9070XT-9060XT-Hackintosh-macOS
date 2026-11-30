// smcdump.c: lists the SMC keys that start with a given letter (default T = temperatures) and their values, read through AppleSMC
// (works as a normal user). Types: sp78 / flt / ui8 / ui16 / ui32.   cc -O1 -framework IOKit -o smcdump smcdump.c && ./smcdump [letter]
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint8_t major, minor, build, reserved; uint16_t release; } SMCVers;
typedef struct { uint16_t version, length; uint32_t cpuPLimit, gpuPLimit, memPLimit; } SMCPLimit;
typedef struct { uint32_t dataSize, dataType; uint8_t dataAttributes; } SMCKeyInfo;
typedef struct { uint32_t key; SMCVers vers; SMCPLimit pLimitData; SMCKeyInfo keyInfo; uint8_t result, status, data8; uint32_t data32; uint8_t bytes[32]; } SMCKeyData;
static io_connect_t c;
static int call(SMCKeyData *in, SMCKeyData *out) { size_t n = sizeof *out; return IOConnectCallStructMethod(c, 2, in, sizeof *in, out, &n) == KERN_SUCCESS && out->result == 0; }
static uint32_t k4(const char *s) { return (uint32_t)s[0] << 24 | (uint32_t)s[1] << 16 | (uint32_t)s[2] << 8 | (uint32_t)s[3]; }
static void s4(uint32_t k, char *o) { o[0] = k >> 24; o[1] = k >> 16; o[2] = k >> 8; o[3] = k; o[4] = 0; }
static int readkey(uint32_t key, SMCKeyInfo *ki, uint8_t *b) {
    SMCKeyData in = {0}, out = {0}; in.key = key; in.data8 = 9; if (!call(&in, &out)) return 0; *ki = out.keyInfo;
    memset(&in, 0, sizeof in); in.key = key; in.keyInfo.dataSize = ki->dataSize; in.data8 = 5; memset(&out, 0, sizeof out); if (!call(&in, &out)) return 0; memcpy(b, out.bytes, 32); return 1;
}
int main(int argc, char **argv) {
    const char want = argc > 1 ? argv[1][0] : 'T';
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSMC"));
    if (!s || IOServiceOpen(s, mach_task_self(), 0, &c) != KERN_SUCCESS) { printf("no AppleSMC\n"); return 1; }
    SMCKeyInfo ki; uint8_t b[32]; if (!readkey(k4("#KEY"), &ki, b)) { printf("#KEY unreadable\n"); return 1; }
    const uint32_t n = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    printf("%u keys\n", n);
    for (uint32_t i = 0; i < n; i++) {
        SMCKeyData in = {0}, out = {0}; in.data8 = 8; in.data32 = i; if (!call(&in, &out)) continue;
        char name[5], type[5]; s4(out.key, name); if (name[0] != want) continue;
        if (!readkey(out.key, &ki, b)) continue; s4(ki.dataType, type);
        double v = 0; int ok = 1;
        if (!strcmp(type, "sp78")) v = (int16_t)(b[0] << 8 | b[1]) / 256.0;
        else if (!strcmp(type, "flt ")) { float f; memcpy(&f, b, 4); v = f; }
        else if (!strcmp(type, "ui8 ")) v = b[0]; else if (!strcmp(type, "ui16")) v = b[0] << 8 | b[1];
        else if (!strcmp(type, "ui32")) v = (double)((uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]); else ok = 0;
        if (ok) printf("%s %s %.2f\n", name, type, v); else printf("%s %s (%u bytes)\n", name, type, ki.dataSize);
    }
    IOServiceClose(c); return 0;
}
