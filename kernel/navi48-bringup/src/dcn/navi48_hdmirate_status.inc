// HDMI42 CHECKPOINT: software-only status. Called only from the enabled,
// identity-checked HDMI EDID adapter. No model, admission or hardware access.
void hdmi_rate_checkpoint(Navi48DisplayNub *nub, uint32_t mode, int rc) {
    char status[256];
    snprintf(status,sizeof(status),
        "922 checkpoint from=1 to=%u plan=%s rc=%d now=1 measured=not-sampled restore=not-needed backend=unavailable",
        mode,mode==1u ? "no-op" : "refused",rc);
    nub->setProperty("Navi48,HdmiRate",status);
    FBLOG("HDMI rate: %s",status);
}
