// Included in the nub's private namespace. The inventory is NOT advertised as
// executable. Only the already-scanning typed row is exposed until a general
// HDMI backend owns forward / restore, PLL, AVI and the main rate interlock.
// HDMI42-BEGIN
#include "navi48_hdmirate_status.inc"
// HDMI42-END
// HDMI44-BEGIN
#include "navi48_hdmirate44_status.inc"
// HDMI44-END
bool hdmi_edid_nub(void *nub) {
    return n48dcn::hdmiEdidOn() && nub && nub==gNub[0] && __atomic_load_n(&gHaveSnap[0],__ATOMIC_ACQUIRE);
}
int hdmi_edid_row(void *nub,uint32_t ordinal,N48DispMode4 *out) {
// HDMI47-BEGIN
    // the same-clock 50 Hz row (navi48-hdmirate=1): the boot row with the 50 Hz raster (2640 x 1125 at 148.5 MHz), never Safe / Default
    uint32_t ht=0u,mhz=0u;   // REVIEW 928: every row of the EDID rate table (ordinal k = mode k+1), never Safe / Default
    if (ordinal>=1u && out && hdmi_edid_nub(nub) && n48dcn::hdmiRetimeOn()) {
        N48DispMode4 b{};
        if (!n48he::boot_row(gSnap[0],0u,&b) || !n48dcn::hdmiRetimeRate(ordinal+1u,&ht,&mhz)) return 1;
        *out=b; out->id=ordinal+1u; out->refresh1616=uint32_t(((uint64_t)mhz*65536u+500u)/1000u); out->htotal=ht; out->flags=N48_DM4_VALID;
        return 0;
    }
// HDMI47-END
    return hdmi_edid_nub(nub) && n48he::boot_row(gSnap[0],ordinal,out) ? 0 : 1;
}
int hdmi_edid_set(void *nub,uint32_t mode,uint32_t *now) {
    if (!now) return N48_SMR_REFUSED;
    *now=0u;
    if (!hdmi_edid_nub(nub)) return N48_SMR_REFUSED;
// HDMI47-BEGIN
    if (n48dcn::hdmiRetimeOn()) {
        const int r47=n48dcn::hdmiRetimeSet(mode,now);
        FBLOG("HDMI: set_mode %u -> answer %d, now %u (same-clock rate engine)",mode,r47,*now);
        return r47;
    }
// HDMI47-END
    const int rc=n48he::request(mode,now);
// HDMI44-BEGIN
    hdmi_rate44_status(gNub[0],gSnap[0],mode,rc,true);
    return rc; // checkpoint: retain the existing no-write result, one log
// HDMI44-END
// HDMI42-BEGIN
    hdmi_rate_checkpoint(gNub[0],mode,rc);
// HDMI42-END
    if (rc!=N48_SMR_OK) FBLOG("HDMI EDID: mode %u refused before mutation; generic clock/AVI/rollback owner unavailable, old mode 1 retained",mode);
    return rc;
}
int hdmi_edid_state(void *nub,uint32_t *now,uint32_t *flags) {
    if (!hdmi_edid_nub(nub) || !now || !flags) return -1;
// HDMI47-BEGIN
    if (n48dcn::hdmiRetimeOn()) { *now=n48dcn::hdmiRetimeMode(); *flags=n48dcn::hdmiRetimeFlags(); return 0; }
// HDMI47-END
    *now=1u; *flags=0u; return 0;
}
int hdmi_edid_conn(void *nub,uint32_t *generation,uint32_t *flags) {
    if (!hdmi_edid_nub(nub) || !generation || !flags) return -1;
    *generation=1u; *flags=N48_DCS_ONLINE; return 0;
}
int hdmi_edid_watch(void *nub,N48DispWatchFn,void *) {
    // H2 is design only: no callback is retained or invoked. Thus unregister
    // trivially has no callback in flight. No later plug is claimed here.
    return hdmi_edid_nub(nub) ? 0 : -1;
}
const N48DispOps4 gHdmiEdidOps={
    N48_DISP_OPS4_MAGIC,N48_DISP_ABI5,(uint32_t)sizeof(N48DispOps4),921u,0u,0u,
    op_snapshot,op_power,op_trace,hdmi_edid_row,hdmi_edid_set,hdmi_edid_state,
    nullptr,hdmi_edid_conn,hdmi_edid_watch,{nullptr}
};
