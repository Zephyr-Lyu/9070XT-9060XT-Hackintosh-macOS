// Included inside n48dcn, with DdcKextEnv and the existing DDC lock in scope.
// No SMU, firmware, timing, plane or SCDC writes. Register writes are solely
// the existing bounded DC_I2C read transport.
namespace {
uint32_t gHdmiEdidLatch=0u, gHdmiEdidOnce=0u, gHdmiEdidReady=0u;
n48he::Capture gHdmiEdidCapture{};
n48he::Table gHdmiEdidTable{};
}
void hdmiEdidLatch(uint32_t value) {
    uint32_t unread=0u;
    (void)__atomic_compare_exchange_n(&gHdmiEdidLatch,&unread,n48he::enabled(value)?2u:1u,false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
}
bool hdmiEdidOn() { return __atomic_load_n(&gHdmiEdidLatch,__ATOMIC_ACQUIRE)==2u; }
void hdmiEdidBoot(Navi48Bringup *owner,bool plugged) {
    if (!hdmiEdidOn() || !owner || __atomic_exchange_n(&gHdmiEdidOnce,1u,__ATOMIC_ACQ_REL)) return;
    owner->setProperty("Navi48,HdmiEdidBackend","921 inventory only: general clock/AVI/rollback owner unavailable; live rate requests refused");
    if (!plugged) { owner->setProperty("Navi48,HdmiEdidSummary","empty at boot; H2 is design only"); return; }
    // Binding only prepares the allow-list/device. It does not program a pipe.
    if (bind(owner) != 0u || !gDcn.dev || !__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE)) {
        owner->setProperty("Navi48,HdmiEdidSummary","read refused: DCN bind"); return;
    }
    {
        n48hdmilease::Admission admission(gHdmiLease);
        if (!admission || __atomic_exchange_n(&gDdcBusy,1u,__ATOMIC_ACQ_REL)) {
            owner->setProperty("Navi48,HdmiEdidSummary","read refused: DDC/HDMI busy (no retry)"); return;
        }
        DdcKextEnv env;
        n48he::acquire(env,gHdmiEdidCapture);
        ++gDdcSeq;
        __atomic_store_n(&gDdcBusy,0u,__ATOMIC_RELEASE);
    }
    const auto &c=gHdmiEdidCapture;
    n48he::build(c.raw,c.readBytes,gHdmiEdidTable);
    const auto &t=gHdmiEdidTable;
    if (c.readBytes) owner->setProperty("Navi48,HdmiEdid",gHdmiEdidCapture.raw,c.readBytes);
    char summary[256];
    snprintf(summary,sizeof(summary),"read=%u valid=%u status=%u/%u ext=%u preferred=%ux%u plane=1920x1080 preferredFits=%u TMDS<=%u kHz candidates=%u bootListed=%u backend=unavailable",
             c.readBytes,t.validBytes,c.status[0],c.status[1],(unsigned)t.extension,t.preferredW,t.preferredH,t.preferredFits?1u:0u,t.maxTmdsKHz,t.count,t.bootListed?1u:0u);
    owner->setProperty("Navi48,HdmiEdidSummary",summary);
    N48LOG("HDMI EDID 921: %s",summary);
    // Human-readable candidate list: no binary struct padding / host ABI in the
    // registry. This is intentionally not advertised as programmable modes.
    char rows[1536]; size_t used=0u; rows[0]=0;
    for (uint32_t i=0; i<t.count; ++i) {
        const auto &r=t.rows[i]; const auto &q=r.t;
        const int n=snprintf(rows+used,sizeof(rows)-used,"%s%ux%u@%u.%03uHz %ukHz total=%ux%u VIC=%u",i?"; ":"",q.hActive,q.vActive,q.refreshMilliHz()/1000u,q.refreshMilliHz()%1000u,q.pixelClockKHz,q.hTotal(),q.vTotal(),r.vic);
        if (n<0 || (size_t)n>=sizeof(rows)-used) break;
        used+=(size_t)n;
        N48LOG("HDMI EDID candidate %u: %ux%u %u.%03u Hz %u kHz VIC %u (not a qualified live mode)",i+1u,q.hActive,q.vActive,q.refreshMilliHz()/1000u,q.refreshMilliHz()%1000u,q.pixelClockKHz,r.vic);
    }
    owner->setProperty("Navi48,HdmiEdidCandidates",rows);
    __atomic_store_n(&gHdmiEdidReady,1u,__ATOMIC_RELEASE);
}
uint32_t hdmiEdidSnapshot(uint8_t out[256]) {
    if (!out) return N48DR_BAD_ARG;
    for (unsigned i=0; i<256u; ++i) out[i]=0u;
    if (!hdmiEdidOn() || !__atomic_load_n(&gHdmiEdidReady,__ATOMIC_ACQUIRE)) return N48DR_NO_DATA;
    return n48he::snapshot(gHdmiEdidCapture.raw,gHdmiEdidCapture.readBytes,out) ? N48DR_OK : N48DR_NO_DATA;
}
bool hdmiEdidMatchesBase(const uint8_t *base) {
    return base && hdmiEdidOn() && __atomic_load_n(&gHdmiEdidReady,__ATOMIC_ACQUIRE) &&
           gHdmiEdidTable.validBytes>=128u && memcmp(base,gHdmiEdidCapture.raw,128u)==0;
}
// hp2 (live hot-plug, stage P3 / H1): the HDMI monitor's EDID NOW, for the second-display slot's HDMI row (dcn/navi48_dp2_hdmi.inc). The same bounded DC_I2C
// transport, lease and DDC single-flight flag as the boot read; no latch, no once-guard, nothing published here. Returns N48DR_OK with *len = 128 or 256.
uint32_t hdmiEdidReadNow(uint8_t out[256], uint32_t *len, uint32_t line = 3u) {      // 0.1.110: line = the HDMI route's DDC line
    if (!out || !len || (line != 2u && line != 3u)) return N48DR_BAD_ARG;
    *len = 0u;
    for (unsigned i=0; i<256u; ++i) out[i]=0u;
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE)) return N48DR_NO_DEVICE;
    n48he::Capture *c = IONew(n48he::Capture, 1);
    if (!c) return N48DR_NO_DATA;
    *c = n48he::Capture{};
    uint32_t rc = N48DR_BUSY;
    {
        // hp2 (965): after the 160 Hz round went live the lease is presentation-only for the rest of the boot, and an ordinary admission is refused (964's card
        // trial: "HDMI EDID now: rc 12"). This read touches no pipe, only the DDC3 transport: the presentation admission (refused only while a transition has the
        // lease closed) is the right one; the DDC single-flight flag below still serialises the bus.
        n48hdmilease::Admission admission(gHdmiLease, true, true);
        if (admission && !__atomic_exchange_n(&gDdcBusy,1u,__ATOMIC_ACQ_REL)) {
            DdcKextEnv env;
            n48he::acquire(env,*c,line);
            ++gDdcSeq;
            __atomic_store_n(&gDdcBusy,0u,__ATOMIC_RELEASE);
            rc = N48DR_OK;
        }
    }
    if (rc == N48DR_OK) {
        if (c->readBytes >= 128u && Edid::baseBlockValid(c->raw,128u)) { memcpy(out,c->raw,c->readBytes > 256u ? 256u : c->readBytes); *len = c->readBytes > 256u ? 256u : c->readBytes; }
        else rc = N48DR_NO_DATA;
    }
    N48LOG("HDMI EDID now (DDC%u): rc %u, %u byte(s) read (block status %u / %u)", line, rc, c->readBytes, c->status[0], c->status[1]);
    IODelete(c, n48he::Capture, 1);
    return rc;
}
// hp3 (stage P3 / H2): one SCDC write to the HDMI monitor (TMDS_CONFIG 0x20 or the scrambler offset 2) over DDC3, for the slot's HDMI rate change. The same
// bounded DC_I2C engine, presentation admission and DDC single-flight flag as hdmiEdidReadNow; n48scdc::write_plan allows only those two offsets on line 3.
uint32_t hdmiScdcWrite(uint32_t offset, uint32_t value, uint32_t line = 3u) {      // 0.1.110: line = the HDMI route's DDC line
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE)) return N48DR_NO_DEVICE;
    n48dr_plan p;
    if (n48scdc::write_plan_route(line, offset, value, &p) != N48DR_OK) return N48DR_BAD_ARG;
    uint32_t rc = N48DR_BUSY;
    n48hdmilease::Admission admission(gHdmiLease, true, true);
    if (admission && !__atomic_exchange_n(&gDdcBusy,1u,__ATOMIC_ACQ_REL)) {
        DdcKextEnv env;
        const auto r = n48dr::i2c_xfer(env, line, p, 0);
        ++gDdcSeq;
        __atomic_store_n(&gDdcBusy,0u,__ATOMIC_RELEASE);
        rc = (r.status == N48DR_OK && r.released) ? N48DR_OK : (r.status != N48DR_OK ? r.status : N48DR_NO_DATA);
    }
    N48LOG("HDMI SCDC write (DDC%u): offset 0x%x value 0x%x -> rc %u", line, offset, value, rc);
    return rc;
}
