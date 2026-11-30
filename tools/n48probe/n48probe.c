// n48probe.c (rc4q, 25 Nov 2026): READ-ONLY facts for RDNA4 Report, through the kernel driver's register-read selector (7). No firmware
// (SMU) message, no write. Run as root:   /usr/local/navi48/n48probe
//   GPU temperature and fan speed: the thermal controller's registers (THM_TCON_CUR_TMP 0x16600: bits 31:21 in 1/8 C, bit 19 = the
//   -49 C range; CG_TACH_STATUS 0x16615: fan period, rpm ~= 1.5e9 / value), as lol-test/thm/n48temp on the RX 9070 XT.
//   Display clock state: the registers the video engine's power window samples (amd/vcn_runtime.cpp: CLK0 PLL 0x16e37, the DFS words
//   0x16e69 / 6c / 6f / 72 / 75, DENTIST_DISPCLK_CNTL 0x124) - needed to open hardware video on monitors other than the qualified one.
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
static io_connect_t c;
static int rd(uint32_t a, uint32_t *v) {
    uint64_t in = a | 0x80000000u, out = 0; uint32_t n = 1;
    if (IOConnectCallScalarMethod(c, 7, &in, 1, &out, &n) != KERN_SUCCESS) return 0;
    *v = (uint32_t)out; return 1;
}
int main(void) {
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Bringup"));
    if (!s) { printf("the driver Navi48Bringup is not loaded\n"); return 1; }
    if (IOServiceOpen(s, mach_task_self(), 0, &c) != KERN_SUCCESS) { printf("the driver refused the connection (run as root)\n"); return 1; }
    for (int i = 0; i < 3; i++) {
        uint32_t t = 0, f = 0;
        if (!rd(0x16600u, &t) || !rd(0x16615u, &f)) { printf("thermal registers: read refused\n"); break; }
        const double temp = (t >> 21) / 8.0 - (((t >> 19) & 1u) ? 49.0 : 0.0);
        if (t == 0 || t == 0xffffffffu || temp < 5 || temp > 125) printf("GPU temperature: unavailable (raw 0x%08x)", t);
        else printf("GPU temperature: %.1f C (raw 0x%08x)", temp, t);
        if (f && f != 0xffffffffu) printf("   fan: %.0f rpm (raw 0x%08x)\n", 1.5e9 / f, f); else printf("   fan: stopped or unreadable (raw 0x%08x)\n", f);
        if (i < 2) usleep(1000000);
    }
    static const struct { uint32_t reg; const char *name; } clk[] = {
        { 0x16e37u, "CLK0_PLL_REQ" }, { 0x16e69u, "CLK0 DFS 0x16e69" }, { 0x16e6cu, "CLK0 DFS 0x16e6c" }, { 0x16e6fu, "CLK0 DFS 0x16e6f (video window: dfsF)" },
        { 0x16e72u, "CLK0 DFS 0x16e72 (video window: dfsD, DCF DID)" }, { 0x16e75u, "CLK0 DFS 0x16e75" }, { 0x124u, "DENTIST_DISPCLK_CNTL" } };
    for (int pass = 0; pass < 2; pass++) {
        printf("display clock registers, sample %d:\n", pass + 1);
        for (unsigned k = 0; k < sizeof clk / sizeof clk[0]; k++) {
            uint32_t v = 0;
            if (rd(clk[k].reg, &v)) printf("  0x%05x = 0x%08x  %s\n", clk[k].reg, v, clk[k].name); else printf("  0x%05x read refused  %s\n", clk[k].reg, clk[k].name);
        }
        if (!pass) usleep(500000);
    }
    // rc4r: the two firmware mailboxes the video engine's power request looks at before it sends anything (reads only)
    static const struct { uint32_t reg; const char *name; } mb[] = {
        { 0x1628au, "DAL_MSG (C2PMSG_74)" }, { 0x16273u, "DAL_ARG (C2PMSG_51)" }, { 0x16274u, "DAL_RESP (C2PMSG_52)" },
        { 0x16282u, "PPSMC_MSG (C2PMSG_66)" }, { 0x1629au, "PPSMC_RESP (C2PMSG_90)" } };
    printf("firmware mailboxes:\n");
    for (unsigned k = 0; k < sizeof mb / sizeof mb[0]; k++) {
        uint32_t v = 0;
        if (rd(mb[k].reg, &v)) printf("  0x%05x = 0x%08x  %s\n", mb[k].reg, v, mb[k].name); else printf("  0x%05x read refused  %s\n", mb[k].reg, mb[k].name);
    }
    IOServiceClose(c); return 0;
}
