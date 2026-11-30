// roadmap-4k160 hp5 (hot-plug while a VCN bracket runs; design: hp1/HP1_NOTES.md section 13). Included right after ../amd/vcn50_dcn.inc.
// The VCN side (vcnyield patch, encoder session): n48dcn::vcnHoldsDisplay() (vcn50_dcn.inc) and n48dcn::vcnDisplayYield(bool) (vcn_runtime.cpp: the VCN
// ends its bracket through its ordinary power-down, refuses new brackets while on, expires a forgotten request after 15 s). This file keeps only the
// watcher's own record of what it asked (hpYieldSet / vcnDisplayYieldWanted), so a request is sent once per change.
static volatile uint32_t gVcnYield = 0, gVcnYieldAsks = 0;
bool vcnDisplayYieldWanted() { return __atomic_load_n(&gVcnYield, __ATOMIC_ACQUIRE) != 0u; }
void hpYieldSet(bool on) {
    const uint32_t was = __atomic_exchange_n(&gVcnYield, on ? 1u : 0u, __ATOMIC_ACQ_REL);
    if (was == (on ? 1u : 0u)) return;
    if (on) ++gVcnYieldAsks;
    N48LOG("hot-plug: the display side %s the VCN bracket's display lock (request %u; VCN holds it: %u)", on ? "ASKS FOR" : "no longer needs", gVcnYieldAsks, vcnHoldsDisplay() ? 1u : 0u);
    vcnDisplayYield(on);
}
