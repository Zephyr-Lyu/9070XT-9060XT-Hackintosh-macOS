// regcheck.c: read-only check of the register addresses the 0.1.15 S3 witness uses, through the running driver's selector 7.
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdint.h>
int main(void) {
    static const struct { const char *n; uint32_t dw; } r[] = { {"memsize",0xde3},{"psp35",0x16063},{"psp64",0x16080},{"psp81",0x16091},{"smu66",0x16282},{"smu82",0x16292},{"smu90",0x1629a},{"thm",0x16600},{"tach",0x16615},{"grbm",0x2004},{"cpstat",0x21a0},{"rlcboot",0xee7c},{"dbaper",0xde0} };
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup")); io_connect_t c;
    if (!s || IOServiceOpen(s, mach_task_self(), 0, &c) != KERN_SUCCESS) { printf("no driver connection\n"); return 1; }
    for (unsigned i = 0; i < sizeof r / sizeof r[0]; i++) {
        uint64_t in = r[i].dw | 0x80000000u, out = 0; uint32_t n = 1;
        kern_return_t k = IOConnectCallScalarMethod(c, 7, &in, 1, &out, &n);
        if (k != KERN_SUCCESS) printf("%s (dword %#x, byte %#x): refused %#x\n", r[i].n, r[i].dw, r[i].dw * 4, k); else printf("%s (dword %#x, byte %#x) = %#010x\n", r[i].n, r[i].dw, r[i].dw * 4, (uint32_t)out);
    }
    IOServiceClose(c); return 0;
}
