// Included inside amdgpu, after the normal sender and before smu_hw_init.
// The successful command order is the recovered 704 order. Admission and
// failures are stricter: this is one board/firmware's boot compatibility,
// not a new general power API or a claim of thermal qualification.
static const n48captureboot::Ticket *g704Ticket;
static const DeviceContext *g704Device;
static thread_t g704Thread;
static uint32_t g704Attempted;
static bool g704PolicyAdmitted;
static uint64_t g704Table;
static uint32_t g704LastResponse;
static bool g704ToolsAttempted;
static uint64_t g704ToolsMC;
static uint32_t g704ToolsSendingPhase; // 0=no permission, 1=high, 2=low
static bool g704IdleClampSending;
static const DeviceContext *g704IdleClampDevice;
static uint64_t g704IdleClampGeneration;
static bool g704IdleClampAck;
static bool g704ClampWaive;                          // 891: the switch (set before the ladder)
static bool g704ClampWaived;                         // ... and this boot's setup ran without the request
static const DeviceContext *g704ClampWaivedDevice;
static uint64_t g704ClampWaivedGeneration;
void smu_boot_clamp_waive(bool on) { g704ClampWaive=on; }
// 906: the GFX soft minimum (NVRAM navi48-gfxmin, set before the ladder; 0 = no request). Sent only on a boot whose maximum is waived,
// in the place and shape of the 200 MHz maximum (one request, then the two feature reads the next stage expects as predecessors).
static uint32_t g704GfxMinMHz;
static bool g704GfxMinSending;
static uint32_t g704GfxMinAcked, g704GfxMinResponse;
void smu_boot_gfx_min(uint32_t mhz) { g704GfxMinMHz=mhz; }
// REVIEW 958: a soft MINIMUM for FCLK (NVRAM navi48-fclkmin, MHz; 0 = no request), in the place and shape of the GFX minimum: one
// SetSoftMinByFreq with clock id 3, then the two feature reads the next stage expects. WHY (17 Nov 2026, card): this firmware runs
// FCLK fine-grained between 313 and 2400 MHz by activity (EARLY-DPM table), and the VCN's HEVC encode of a 4K picture takes 4 ms
// with the card busy and 11 - 43 ms after a few milliseconds of graphics idleness (H.264: 5 ms always). Linux pins FCLK at its
// maximum whenever the display configuration cannot switch it (DCN401 hard minimum on PPCLK_FCLK), which is this desk's case.
static uint32_t g704FclkMinMHz;
static bool g704FclkMinSending;
static uint32_t g704FclkMinAcked, g704FclkMinResponse;
void smu_boot_fclk_min(uint32_t mhz) { g704FclkMinMHz=mhz; }
uint32_t smu_boot_fclk_min_requested() { return g704FclkMinMHz; }
uint32_t smu_boot_fclk_min_acked() { return g704FclkMinAcked; }
uint32_t smu_boot_fclk_min_response() { return g704FclkMinResponse; }
// 0.1.95: RX 9060 XT (Navi 44) only, NVRAM navi48-n44mem (bit 0 = UCLK, bit 1 = FCLK; absent / 0 = no request): that clock is pinned at
// the top of its table with ONE hard minimum, in the place and shape of the FCLK soft minimum above. WHY (3 Dec 2026, tester's card,
// DP 2560x1440 60 Hz): the tester sequence enables every SMU feature and asks for no memory floor, so the firmware switches UCLK by
// load inside the vertical blank (462 us of blank against the 404 us p-state watermark the card's firmware left in the hub). The top
// rows of the picture (menu bar, tab strip) go dark for one refresh, the more often the more the page changes, while every frame the
// Metal bundle presents is intact (cblog L lines, 3021 frames). The RX 9070 XT ladder has held UCLK at its table maximum since 690.
// 0.1.95: off unless the switch is set. 0.1.96: UCLK is the default on Navi 44 (acknowledged on the tester's card, flicker gone);
// NVRAM navi48-n44mem=4 sends nothing.
static uint32_t g704MemFloorBits;
static bool g704MemFloorSending;
static uint32_t g704MemFloorParam;                          // the one SetHardMinByFreq parameter admitted while sending (0 = none)
static uint32_t g704MemFloorMHz[2], g704MemFloorMax[2], g704MemFloorResp[2];   // [0] UCLK [1] FCLK: acknowledged MHz, table maximum read, last response
void smu_boot_n44_mem_floor(uint32_t bits) { g704MemFloorBits=bits<=3u?bits:0u; }
uint32_t smu_boot_n44_mem_floor_requested() { return g704MemFloorBits; }
uint32_t smu_boot_n44_mem_floor_mhz(uint32_t i) { return i<2u?g704MemFloorMHz[i]:0u; }
uint32_t smu_boot_n44_mem_floor_max(uint32_t i) { return i<2u?g704MemFloorMax[i]:0u; }
uint32_t smu_boot_n44_mem_floor_response(uint32_t i) { return i<2u?g704MemFloorResp[i]:0u; }
// 0.1.97: RX 9060 XT (Navi 44) only, NVRAM navi48-n44disp, a TRIAL (never run on a card): 1 = ask the firmware for the range of the
// display clocks (DISPCLK 6, DPPCLK 7: GetMinDpmFreq / GetMaxDpmFreq, nothing changes); 2 = that, then one hard minimum of 600 MHz
// for each (one boot per arming: the value is deleted when it is read). WHY: the card's firmware leaves DISPCLK = DPPCLK = 272.7 MHz
// for the tester's 2560x1440 60 Hz (241.5 MHz) and the monitor's 75 Hz timing needs 302.13 MHz, so the main-rate list holds one mode
// ("the monitor offers no other rate"). The RX 9070 XT's floor chain (navi48-foreign-clk) is bound to PMFW 0x685000 and never runs
// here. 600 MHz is one of the two shapes that chain holds on the RX 9070 XT. Sent on the mailbox this sequence owns, where the UCLK
// hard minimum was acknowledged on the tester's card (3 Dec 2026); whether this firmware takes a display clock there is not known.
static uint32_t g704DispTrial;                              // 0 none, 1 queries, 2 queries + floors
static bool g704DispSending;
static uint32_t g704DispParam;                              // the one SetHardMinByFreq parameter admitted while sending (0 = none)
static uint32_t g704DispMin[2], g704DispMax[2], g704DispHeld[2], g704DispResp[2];   // [0] DISPCLK [1] DPPCLK
void smu_boot_n44_disp_trial(uint32_t v) { g704DispTrial=v<=2u?v:0u; }
// 0.1.110: the floor the DAL mailbox is asked for (NVRAM navi48-n44dispmhz, 600 .. 750; anything else = 600, what the tester's card has run
// since 0.1.99). WHY: 600 asked gives 620.689 MHz, and the display model lists a rate only when the clocks the card runs carry it:
// 2560x1440 at 144 Hz (604.25 MHz) fits, at 165 Hz (645 MHz) needs 666.667 MHz (tests/g2/edid_wide_test.cpp). 720 is the RX 9070 XT's
// floor (PMFW answers 720 or 750 there). A TRIAL: never run on an RX 9060 XT; hardware video beside it is not known.
static uint32_t g704DispWantMHz=600u;
void smu_boot_n44_disp_want(uint32_t mhz) { g704DispWantMHz=(mhz>=600u && mhz<=750u)?mhz:600u; }
uint32_t smu_boot_n44_disp_want_mhz() { return g704DispWantMHz; }
uint32_t smu_boot_n44_disp_trial_requested() { return g704DispTrial; }
uint32_t smu_boot_n44_disp_min(uint32_t i) { return i<2u?g704DispMin[i]:0u; }
uint32_t smu_boot_n44_disp_max(uint32_t i) { return i<2u?g704DispMax[i]:0u; }
uint32_t smu_boot_n44_disp_held(uint32_t i) { return i<2u?g704DispHeld[i]:0u; }
uint32_t smu_boot_n44_disp_response(uint32_t i) { return i<2u?g704DispResp[i]:0u; }
// 0.1.99: the same trial over the DAL mailbox (C2PMSG_52 / 51 / 74), the one Linux DCN401 asks DISPCLK / DPPCLK on (dcn401_smu_send_msg_with_param,
// dcn401_smu_set_hard_min_by_freq + dcn401_smu_wait_hard_min_status). The PPSMC mailbox answered the ranges and REFUSED the DISPCLK hard minimum on the
// tester's RX 9060 XT (response 0xff, kernel 0.1.98). Sent last in the boot sequence: nothing of the 704 chain follows it.
// flags: 1 started, 2 the mailbox did not answer in 2 s, 4 a message was answered not-OK, 8 a closing version query was sent to leave RESP = OK,
// 16 RESP is OK at the end, 32 the clock registers were readable before, 64 after.
struct N44Dal { uint32_t flags, msgs, lastResp, version, driverIf, header, desc, want, pstateResp, pstateSent; uint32_t max[2], maxResp[2], setResp[2], setReply[2], done[2], pollMs[2], khz[2][2]; };
static N44Dal g704Dal;
void smu_boot_n44_dal_report(char *out,size_t size) {
    if (!out || !size) return;
    const N44Dal &d=g704Dal;
    if (!(d.flags & 1u)) { snprintf(out,size,"not sent"); return; }
    snprintf(out,size,"flags %#x, %u message(s), last response %#x; firmware %#x, interface %#x, header %#x, DISPCLK table word %#x; "
             "DISPCLK: maximum %u MHz (response %#x), %u MHz asked: response %#x, reply %u, done %u after %u ms; "
             "DPPCLK: maximum %u MHz (response %#x), response %#x, reply %u, done %u after %u ms; "
             "clocks before %u / %u kHz, after %u / %u kHz; UCLK p-state allow 0: %s (response %#x)",
             d.flags,d.msgs,d.lastResp,d.version,d.driverIf,d.header,d.desc,
             d.max[0],d.maxResp[0],d.want,d.setResp[0],d.setReply[0],d.done[0],d.pollMs[0],
             d.max[1],d.maxResp[1],d.setResp[1],d.setReply[1],d.done[1],d.pollMs[1],
             d.khz[0][0],d.khz[0][1],d.khz[1][0],d.khz[1][1],d.pstateSent?"sent":"not sent",d.pstateResp);
}
// 908: power the media blocks down at boot (NVRAM navi48-mmoff=1, set before the ladder): PowerDownJpeg, then PowerDownVcn, parameter 0,
// as Linux does on this card. This driver has no user of either block. Acked: bit 0 JPEG, bit 1 VCN.
static bool g704MmOff, g704MmOffSending;
static uint32_t g704MmOffAcked, g704MmOffResponses;
void smu_boot_mm_off(bool on) { g704MmOff=on; }
// 912: VCN stage 3 (navi48-vcn=3): ONE PowerUpVcn, instance 0 (parameter 0 << 16), at the same point of the boot sequence as the
// media power-down above and in its shape (the feature reads the next stage expects follow). Never together with the power-down.
// 913: the block does NOT stay powered: PowerUpVcn, then the VCN stage hook (firmware LOAD, DPG start, ring test, DPG stop: all PSP
// and VCN register work, no SMU message), then PowerDownVcn of the same instance, all here. 912 left VCN powered for the whole boot
// and the 160 Hz round's DCF precondition (smu_dp_fixed_policy.h: CLK0 PLL + DCF divider read) refused. The CLK0 PLL request and the
// two DFS dividers that precondition reads are logged before the power-up, after it, and after the power-down (reads only).
static bool g704VcnOn, g704VcnOnSending;
static uint32_t g704VcnOnAcked, g704VcnOnResponse, g704VcnOffAcked, g704VcnOffResponse;
static void (*g704VcnHook)(void *);
static void *g704VcnHookCtx;
void smu_boot_vcn_on(bool on) { g704VcnOn=on; }
void smu_boot_vcn_hook(void (*fn)(void *),void *ctx) { g704VcnHook=fn; g704VcnHookCtx=ctx; }
uint32_t smu_boot_vcn_off_acked() { return g704VcnOffAcked; }
uint32_t smu_boot_vcn_on_acked() { return g704VcnOnAcked; }
uint32_t smu_boot_vcn_on_response() { return g704VcnOnResponse; }
bool smu_boot_mm_off_requested() { return g704MmOff; }
uint32_t smu_boot_mm_off_acked() { return g704MmOffAcked; }
uint32_t smu_boot_mm_off_responses() { return g704MmOffResponses; }
uint32_t smu_boot_gfx_min_requested() { return g704GfxMinMHz; }
uint32_t smu_boot_gfx_min_acked() { return g704GfxMinAcked; }
uint32_t smu_boot_gfx_min_response() { return g704GfxMinResponse; }
bool smu_boot_idle_clamp_waived(const DeviceContext &dev) {
    SmuSeq sequence;
    if (!sequence.held || !g704ClampWaived || g704ClampWaivedDevice!=&dev ||
        !dev.smuOnline || __atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) return false;
    const auto epoch=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
    return epoch && epoch!=UINT64_MAX && epoch==g704ClampWaivedGeneration && epoch==dev.smuMetrics.activeGeneration;
}
uint32_t smu_boot_idle_clamp_mhz(const DeviceContext &dev) {
    SmuSeq sequence;
    if (!sequence.held || !g704IdleClampAck || g704IdleClampDevice!=&dev ||
        !dev.smuOnline || __atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) return 0;
    const auto epoch=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
    return epoch && epoch!=UINT64_MAX && epoch==g704IdleClampGeneration &&
        epoch==dev.smuMetrics.activeGeneration ? 200u : 0u;
}
bool smu_boot_clock_policy_known(const DeviceContext &dev) { return smu_boot_idle_clamp_mhz(dev)==200u || smu_boot_idle_clamp_waived(dev); }
bool smu_704_boot_blocked() {
    return __atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)!=0;
}

static bool smu_704_requested(const DeviceContext &dev) {
    // All ticket accesses occur under SmuSeq. Check thread before dereference.
    return g704Ticket && g704Thread==current_thread() && g704Device==&dev;
}
static bool smu_704_current(const DeviceContext &dev) {
    return smu_704_requested(dev) &&
        __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)==current_thread() && gSmuDepth &&
        g704Ticket->current(&dev,reinterpret_cast<uintptr_t>(current_thread())) &&
        !__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE);
}
static bool smu_704_legacy_guard(const DeviceContext &dev) {
    // Keep legacy behavior outside this new scope. During compatibility init,
    // cancellation must also stop the old raw table/floor and DAL writers.
    return !g704Initializing || smu_704_current(dev);
}
Smu704BootScope::Smu704BootScope(const DeviceContext &dev,
        const n48captureboot::Ticket &ticket,bool enabled) {
    if (!enabled || !ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread()))) return;
    SmuSeq sequence;
    if (!sequence.held || g704Ticket || g704Attempted ||
        !ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread()))) return;
    g704Ticket=&ticket;g704Device=&dev;g704Thread=current_thread();active=true;
}
Smu704BootScope::~Smu704BootScope() {
    if (!active) return;
    SmuSeq sequence;
    // A successful constructor established the persistent shared mutex.
    if (sequence.held && g704Thread==current_thread()) {
        g704Ticket=nullptr;g704Device=nullptr;g704Thread=nullptr;
    }
}
struct Smu704InitAttempt {
    bool admitted{};
    Smu704InitAttempt(const DeviceContext &dev,bool wanted) {
        if (wanted && smu_704_current(dev) && !g704Initializing &&
            OSCompareAndSwap(0u,1u,&g704Attempted)) {
            g704Initializing=true;admitted=true;
        }
    }
    ~Smu704InitAttempt() {
        if (admitted) { g704Initializing=false;g704PolicyAdmitted=false;g704Table=0; }
    }
};
static bool smu_704_terminal(uint32_t r) {
    return r==SMUResp::OK || r==SMUResp::Failed || r==SMUResp::UnknownCmd ||
        r==SMUResp::CmdRejectedPrereq || r==SMUResp::CmdRejectedBusy;
}
static kern_return_t smu_704_quarantine() {
    __atomic_store_n(&g704Blocked,1u,__ATOMIC_RELEASE);
    smu_boot_dpm_invalidate();return kIOReturnNotReady;
}
static kern_return_t smu_704_send(const DeviceContext &dev,uint32_t msg,
        uint32_t param,uint32_t *reply) {
    g704LastResponse=0;
    if (!g704Initializing || !smu_704_current(dev) || smu_dp_policy_owned() ||
        smu_query_probe_owned()) return kIOReturnNotPermitted;
    bool allowed=(msg==PPSMC::TestMessage && param==0xabcd0001u) ||
        ((msg==PPSMC::GetSmuVersion || msg==PPSMC::GetDriverIfVersion) && !param);
    if (g704PolicyAdmitted) allowed=allowed ||
        ((msg==PPSMC::UseDefaultPPTable || msg==PPSMC::RunDcBtc ||
          msg==PPSMC::NotifyPowerSource || msg==PPSMC::EnableAllSmuFeatures ||
          msg==PPSMC::GetRunningSmuFeaturesLow || msg==PPSMC::GetRunningSmuFeaturesHigh) && !param) ||
        (msg==PPSMC::SetDriverDramAddrHigh && param==uint32_t(g704Table>>32)) ||
        (msg==PPSMC::SetDriverDramAddrLow && param==uint32_t(g704Table));
    // Restore only the existing idle-clamp request, inside the validated
    // private setup. This does not open the general power sender or admit
    // arbitrary GFX/display/memory clocks at runtime.
    if (g704PolicyAdmitted && g704IdleClampSending &&
        msg==PPSMC::SetSoftMaxByFreq && param==200u) allowed=true;
    // 906: the one GFX soft minimum of this boot (clock id 0 in the upper half, MHz in the lower: the same encoding as the 200 above)
    // 908: the two media power-down requests of this boot, parameter 0 only
    if (g704PolicyAdmitted && g704VcnOnSending && !param &&
        (msg==PPSMC::PowerUpVcn || msg==PPSMC::PowerDownVcn)) allowed=true;   // 912 power-up; 913 the power-down of the same boot
    if (g704PolicyAdmitted && g704MmOffSending && !param &&
        (msg==PPSMC::PowerDownJpeg || msg==PPSMC::PowerDownVcn)) allowed=true;
    if (g704PolicyAdmitted && g704GfxMinSending && g704GfxMinMHz && !(g704GfxMinMHz>>16) &&
        msg==PPSMC::SetSoftMinByFreq && param==g704GfxMinMHz) allowed=true;
    // REVIEW 958: the one FCLK soft minimum of this boot (clock id 3)
    if (g704PolicyAdmitted && g704FclkMinSending && g704FclkMinMHz && !(g704FclkMinMHz>>16) &&
        msg==PPSMC::SetSoftMinByFreq && param==((3u<<16)|g704FclkMinMHz)) allowed=true;
    // 0.1.95: the Navi 44 memory floor: the table maximum of UCLK (2) / FCLK (3) is asked, then the one hard minimum built from the answer
    if (g704PolicyAdmitted && g704MemFloorSending &&
        ((msg==PPSMC::GetMaxDpmFreq && (param==(2u<<16) || param==(3u<<16))) ||
         (msg==PPSMC::SetHardMinByFreq && g704MemFloorParam && param==g704MemFloorParam))) allowed=true;
    // 0.1.97: the Navi 44 display clock trial: the range of DISPCLK (6) / DPPCLK (7), then the one 600 MHz hard minimum of each
    if (g704PolicyAdmitted && g704DispSending &&
        (((msg==PPSMC::GetMinDpmFreq || msg==PPSMC::GetMaxDpmFreq) && (param==(6u<<16) || param==(7u<<16))) ||
         (msg==PPSMC::SetHardMinByFreq && g704DispParam && param==g704DispParam))) allowed=true;
    if (g704PolicyAdmitted && g704ToolsAttempted && g704ToolsMC &&
        ((g704ToolsSendingPhase==1u && msg==PPSMC::SetToolsDramAddrHigh &&
          param==uint32_t(g704ToolsMC>>32)) ||
         (g704ToolsSendingPhase==2u && msg==PPSMC::SetToolsDramAddrLow &&
          param==uint32_t(g704ToolsMC)))) allowed=true;
    if (!allowed) return kIOReturnNotPermitted;
    if (!dev.ip.isResolved(IPBlock::MP1,1) || !dev.rmmio ||
        SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_66)!=n48dal::kPpsmcMsg ||
        SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_82)!=n48dal::kPpsmcArg ||
        SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_90)!=n48dal::kPpsmcResp)
        return kIOReturnNoDevice;
    const uint32_t regs[]={n48dal::kPpsmcMsg,n48dal::kPpsmcArg,n48dal::kPpsmcResp,
        n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp};
    for (auto reg:regs) if (uint64_t(reg)*4+4>dev.rmmioSize) return kIOReturnNoDevice;
    uint32_t dal[3]{};probe_mailbox_snapshot(dev,dal,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
    if (__atomic_load_n(&gPpsmcEarlyPending,__ATOMIC_ACQUIRE) ||
        !smu_704_terminal(RREG32(dev,n48dal::kPpsmcResp)) || dal[2]!=SMUResp::OK ||
        smu_traffic_serial()==UINT64_MAX) return smu_704_quarantine();
    if (!smu_704_current(dev)) return kIOReturnNotReady;
    const auto serial=smu_traffic_serial();
    const auto rc=smu_send_msg_with_param_body(dev,msg,param,reply);
    g704LastResponse=RREG32(dev,n48dal::kPpsmcResp);
    uint32_t after[3]{};probe_mailbox_snapshot(dev,after,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
    if (!smu_704_current(dev) || !smu_704_terminal(g704LastResponse) ||
        rc==kIOReturnTimeout || smu_traffic_serial()!=serial+1 ||
        RREG32(dev,n48dal::kPpsmcMsg)!=msg ||
        (reply && RREG32(dev,n48dal::kPpsmcArg)!=*reply) ||
        after[0]!=dal[0] || after[1]!=dal[1] || after[2]!=dal[2]) return smu_704_quarantine();
    return rc;
}

// 0.1.99: one DAL message, as Linux dcn401_smu_send_msg_with_param: clear RESP, write the argument, write the message, wait for RESP (2 s at most).
// Returns RESP (0 = no answer). Used by smu_704_n44_dal_trial only.
static uint32_t smu_704_dal_raw(const DeviceContext &dev,uint32_t msg,uint32_t param,uint32_t *arg) {
    WREG32(dev,n48dal::kRegResp,0); WREG32(dev,n48dal::kRegArg,param); WREG32(dev,n48dal::kRegMsg,msg);
    smu_note_traffic(); g704Dal.msgs++;
    uint32_t resp=0;
    for (uint32_t i=0;i<3000u;i++) {                             // 1000 x 10 us, then 2000 x 1 ms
        resp=RREG32(dev,n48dal::kRegResp);
        if (resp) break;
        if (i<1000u) IODelay(10); else IOSleep(1);
    }
    if (arg) *arg=resp && resp!=0xFFFFFFFFu?RREG32(dev,n48dal::kRegArg):0u;
    g704Dal.lastResp=resp;
    if (!resp || resp==0xFFFFFFFFu) g704Dal.flags|=2u; else if (resp!=n48dal::kRespOk) g704Dal.flags|=4u;
    return resp;
}
static void smu_704_n44_dal_trial(const DeviceContext &dev) {
    N44Dal &d=g704Dal;
    const uint32_t regs[]={n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp,n48dal::kRegPllReq,n48dal::kRegDfs0,n48dal::kRegDfs1,n48dal::kRegDentist};
    for (auto reg:regs) if (!dev.rmmio || uint64_t(reg)*4+4>dev.rmmioSize) { SMU_LOG("704-compat Navi 44 DAL trial: not sent (a register is outside the mapping)"); return; }
    if (RREG32(dev,n48dal::kRegResp)!=n48dal::kRespOk || !smu_704_terminal(RREG32(dev,n48dal::kPpsmcResp))) {
        SMU_LOG("704-compat Navi 44 DAL trial: not sent (DAL response register %#x, PPSMC %#x)", RREG32(dev,n48dal::kRegResp), RREG32(dev,n48dal::kPpsmcResp));
        return;
    }
    auto clocks=[&](uint32_t i) {
        const auto c=n48dal::decode_clocks(RREG32(dev,n48dal::kRegPllReq),RREG32(dev,n48dal::kRegDfs0),RREG32(dev,n48dal::kRegDfs1),RREG32(dev,n48dal::kRegDentist));
        d.khz[i][0]=c.dispKhz; d.khz[i][1]=c.dppKhz;
        if (c.ok) d.flags|=i?64u:32u;
        SMU_LOG("704-compat Navi 44 DAL trial: clocks %s: DISPCLK %u kHz (divider word %#x), DPPCLK %u kHz (%#x), VCO %u kHz, DENTIST agrees %u, change done %u",
                i?"after":"before", c.dispKhz, c.dispDid, c.dppKhz, c.dppDid, c.vcoKhz, c.dentAgree?1u:0u, c.chgDone?1u:0u);
    };
    d.flags=1u;
    clocks(0u);
    auto alive=[&]() { return !(d.flags & 2u); };
    // the three version queries and the DISPCLK table word: nothing changes
    uint32_t r=smu_704_dal_raw(dev,n48dal::kMsgGetSmuVersion,0u,&d.version);
    bool ok=r==n48dal::kRespOk;
    if (alive()) smu_704_dal_raw(dev,n48dal::kMsgGetDriverIfVersion,0u,&d.driverIf);
    if (alive()) smu_704_dal_raw(dev,n48dal::kMsgGetMsgHeaderVersion,0u,&d.header);
    if (alive()) smu_704_dal_raw(dev,n48dal::kMsgGetDpmFreqByIndex,(n48dal::kClkDispclk<<16)|n48dal::kIndexAll,&d.desc);
    for (uint32_t i=0;i<2u && alive();i++) {
        uint32_t v=0;
        d.maxResp[i]=smu_704_dal_raw(dev,n48dal::kMsgGetDcModeMaxDpmFreq,(n48dal::kClkDispclk+i)<<16,&v);
        if (d.maxResp[i]==n48dal::kRespOk) d.max[i]=n48dal::norm_mhz(v);
    }
    SMU_LOG("704-compat Navi 44 DAL trial: firmware %#x (response %#x), interface %#x, header %#x, DISPCLK table word %#x; maximum DISPCLK %u MHz (response %#x), DPPCLK %u MHz (response %#x)",
            d.version, r, d.driverIf, d.header, d.desc, d.max[0], d.maxResp[0], d.max[1], d.maxResp[1]);
    // the request: 600 MHz, or the maximum this mailbox names when that is lower (never below 320 MHz: 75 Hz needs 302.13 MHz)
    uint32_t want=g704DispWantMHz;      // 600, or NVRAM navi48-n44dispmhz (0.1.110)
    for (uint32_t i=0;i<2u;i++) if (d.max[i] && d.max[i]<want) want=d.max[i];
    if (!ok || !alive() || want<320u) {
        SMU_LOG("704-compat Navi 44 DAL trial: no hard minimum asked (%s)", !alive()?"the mailbox stopped answering":!ok?"the version query was not answered OK":"the maximum is below 320 MHz");
    } else {
        d.want=want;
        for (uint32_t i=0;i<2u && alive();i++) {                    // DISPCLK first, then DPPCLK; a refusal ends it
            const uint32_t clk=n48dal::kClkDispclk+i;
            d.setResp[i]=smu_704_dal_raw(dev,n48dal::kMsgSetHardMinByFreq,n48dal::param_hardmin(clk,want),&d.setReply[i]);
            if (d.setResp[i]!=n48dal::kRespOk) {
                SMU_LOG("704-compat Navi 44 DAL trial: %s hard minimum %u MHz NOT acknowledged (response %#x); nothing more is asked", i?"DPPCLK":"DISPCLK", want, d.setResp[i]);
                break;
            }
            uint32_t ms=0; bool done=false;
            for (;ms<1000u && alive();ms++) {                       // ReturnHardMinStatus: bit clk = done (1 s at most, every 1 ms)
                uint32_t st=0;
                if (smu_704_dal_raw(dev,n48dal::kMsgReturnHardMinStatus,0u,&st)!=n48dal::kRespOk) break;
                if (st & (1u<<clk)) { done=true; break; }
                IOSleep(1);
            }
            d.done[i]=done?1u:0u; d.pollMs[i]=ms;
            SMU_LOG("704-compat Navi 44 DAL trial: %s hard minimum %u MHz acknowledged (reply %u); reported done: %s after %u ms", i?"DPPCLK":"DISPCLK", want, d.setReply[i],
                    done?"yes":"NO", ms);
            if (done) g704DispHeld[i]=want; else break;
        }
    }
    // 0.1.103: DALSMC_MSG_SetUclkPstateAllow (0x1A) = 0, as Linux dcn401_update_clocks does when the display cannot hide a UCLK switch
    // (p_state_change_support false): first the UCLK hard minimum at its maximum (here the 704 memory floor, PPSMC), then "not allowed".
    // Why: at 75 Hz on the tester's 2560 x 1440 monitor (3 Dec 2026) the vertical blank is 41 lines x 9.0 us = 369 us, shorter than the
    // 404 us UCLK p-state watermark; PowerUpVcn was then not answered within 6 s (SMU-uncertain, all video in software), while at 60 Hz
    // (462 us) on the same boot settings it was. Sent only when the UCLK floor was acknowledged on this boot.
    if (alive() && g704MemFloorMHz[0] && d.setResp[0]==n48dal::kRespOk) {
        constexpr uint32_t kMsgSetUclkPstateAllow=0x1Au;
        d.pstateSent=1u;
        d.pstateResp=smu_704_dal_raw(dev,kMsgSetUclkPstateAllow,0u,nullptr);
        SMU_LOG("704-compat Navi 44 DAL trial: UCLK p-state switching NOT allowed (SetUclkPstateAllow 0): response %#x (UCLK floor %u MHz)",
                d.pstateResp, g704MemFloorMHz[0]);
    } else SMU_LOG("704-compat Navi 44 DAL trial: SetUclkPstateAllow not sent (UCLK floor %u MHz, DISPCLK response %#x)", g704MemFloorMHz[0], d.setResp[0]);
    IOSleep(20);
    clocks(1u);
    // every later sender of this driver requires RESP = OK on this mailbox: after a not-OK answer one version query brings it back
    if (alive() && RREG32(dev,n48dal::kRegResp)!=n48dal::kRespOk) { uint32_t v=0; smu_704_dal_raw(dev,n48dal::kMsgGetSmuVersion,0u,&v); d.flags|=8u; }
    if (RREG32(dev,n48dal::kRegResp)==n48dal::kRespOk) d.flags|=16u;
    SMU_LOG("704-compat Navi 44 DAL trial: finished, flags %#x, %u message(s), response register now %#x", d.flags, d.msgs, RREG32(dev,n48dal::kRegResp));
}

#include "kernel_smu_board_probe.inc"
#include "kernel_smu_zero_rpm_probe.inc"

// Boot-only Linux initialization parity experiment. This supplies a separate
// logging destination; it neither transfers TABLE5 nor proves DPM liveness.
// The parent holds SmuSeq and the one-shot exact-board startup ticket. There
// is deliberately no cleanup write: after either half is sent, firmware may
// retain an address, so the fixed VRAM reservation must survive any failure.
static kern_return_t smu_704_setup_tools(const DeviceContext &dev,
                                       const n48smutools::Plan &planned) {
    if (!g704Initializing || !g704PolicyAdmitted || !smu_704_current(dev) ||
        g704ToolsAttempted || !dev.bar0 || !navi48_bar0_write_combined())
        return kIOReturnNotPermitted;
    n48smutools::Plan checked;
    if (!n48smutools::plan(dev.vramBase,dev.vramMcBase,dev.bar0Size,
                          dev.vramLimit,dev.vramSizeBytes,checked) ||
        checked.offset!=planned.offset || checked.mc!=planned.mc)
        return kIOReturnNoSpace;
    g704ToolsAttempted=true;
    g704ToolsMC=checked.mc;
    // Existing WC helper ends with sfence. Firmware owns the contents after
    // publication; no CPU readback or guessed parser is added to this path.
    bar0_memset_vram(dev,checked.offset,0u,n48smutools::Bytes);
    const auto before=smu_traffic_serial();
    g704ToolsSendingPhase=1u;
    auto rc=smu_704_send(dev,PPSMC::SetToolsDramAddrHigh,
                       uint32_t(checked.mc>>32),nullptr);
    g704ToolsSendingPhase=0;
    if (rc!=kIOReturnSuccess) return rc;
    g704ToolsSendingPhase=2u;
    rc=smu_704_send(dev,PPSMC::SetToolsDramAddrLow,uint32_t(checked.mc),nullptr);
    g704ToolsSendingPhase=0;
    if (rc!=kIOReturnSuccess) return rc;
    if (before>UINT64_MAX-2 || smu_traffic_serial()!=before+2 || !smu_704_current(dev))
        return smu_704_quarantine();
    SMU_LOG("704-compat tools: MC=%#llx bytes=%u high+low acknowledged; reserved until reboot; runtime liveness untested",
            (unsigned long long)checked.mc,(unsigned)n48smutools::Bytes);
    return kIOReturnSuccess;
}

#include "kernel_smu_fixed_memory_boot.inc"

static kern_return_t smu_704_setup(DeviceContext &dev,const SmuScpmPolicy &scpm,
        uint32_t pmfw,uint32_t driverIf) {
    if (!smu_704_current(dev) || !g704Initializing) return kIOReturnNotPermitted;
    const auto &gc=dev.ip.version[(int)IPBlock::GC];
    // 0x40000000 is an observed opaque SCPM value, NOT a decoded enum.
    // As in the working 704 trace, any mask setters are omitted entirely.
    // 979 / 981 (rc4i..rc4k, re-created from the binary): the Navi 44 identity of the tester steps beside the proven Navi 48 one. Same
    // driver interface (0x33) and the same opaque SCPM value on both; the card profile chosen in probe() must agree with the firmware.
    const bool n48=pmfw==0x00685000u && card().kind==CardKind::Navi48 && gc.major==12 && gc.minor==0 && gc.rev==1;
    const bool n44=pmfw==0x00664700u && card().kind==CardKind::Navi44 && gc.major==12 && gc.minor==0 && gc.rev==0;
    if (driverIf!=0x33u || !(n48 || n44) || !scpm.entryRead || scpm.rawStatus!=0x40000000u) {
        SMU_LOG("704-compat: identity refused: %s PMFW %#x driver-IF %#x GC %u.%u.%u SCPM read %u raw %#x",card().chip,pmfw,driverIf,
                gc.major,gc.minor,gc.rev,scpm.entryRead ? 1u : 0u,scpm.rawStatus);
        return kIOReturnUnsupported;
    }
    if (n44) SMU_LOG("704-compat: Navi 44 tester sequence: driver table address, UseDefaultPPTable, RunDcBtc, NotifyPowerSource, EnableAllSmuFeatures, then %s; fans and limits stay with the card's own firmware",g704ClampWaive ? "NO GFX maximum (navi48-gfxmax: the firmware picks the clock by load)" : "the 200 MHz GFX maximum");
    uint32_t raw=0,ping=0;
    PE_parse_boot_argn("navi48-smu",&raw,sizeof(raw));
    PE_parse_boot_argn("rdna4-smuping",&ping,sizeof(ping));
    if (raw || ping) return kIOReturnNotPermitted;
    uint32_t fixedMemory=0;
    PE_parse_boot_argn("navi48-smu-fixed-memory",&fixedMemory,sizeof(fixedMemory));
    if(fixedMemory>1u || (fixedMemory && !smu_boot_dpm_enabled()))return kIOReturnBadArgument;
    if (!dev.bar0 || !navi48_bar0_write_combined() || !dev.vramMcBase ||
        dev.vramBase>UINT64_MAX-kSMUDriverTableVRAMOffset) return kIOReturnNoSpace;
    const uint64_t off=dev.vramBase+kSMUDriverTableVRAMOffset;
    if ((off&0xfffu) || off>UINT64_MAX-kSMUDriverTableSize ||
        off+kSMUDriverTableSize>dev.bar0Size || off+kSMUDriverTableSize>dev.vramLimit ||
        off+kSMUDriverTableSize>dev.vramSizeBytes || dev.vramMcBase>UINT64_MAX-off ||
        dev.vramMcBase+off>UINT64_MAX-kSMUDriverTableSize || ((dev.vramMcBase+off)&0xfffu))
        return kIOReturnNoSpace;
    uint32_t tools=0; // Experimental opt-in. Existing boot profile stays off.
    PE_parse_boot_argn("navi48-smu-tools",&tools,sizeof(tools));
    if (tools>1u) return kIOReturnBadArgument;
    n48smutools::Plan toolsPlan;
    if (tools && !n48smutools::plan(dev.vramBase,dev.vramMcBase,dev.bar0Size,
                                  dev.vramLimit,dev.vramSizeBytes,toolsPlan))
        return kIOReturnNoSpace;
    gDriverTableBootAddress.acknowledged=false;
    uint32_t confirmed=0;
    auto rc=smu_704_send(dev,PPSMC::GetDriverIfVersion,0,&confirmed);
    if (rc!=kIOReturnSuccess) return rc;
    if (confirmed!=driverIf || !smu_704_current(dev)) return kIOReturnUnsupported;
    // All geometry validated before the first VRAM write. Never accept an
    // arbitrary caller-supplied DMA address in this compatibility path.
    bar0_memset_vram(dev,off,0u,kSMUDriverTableSize);
    g704Table=dev.vramMcBase+off;g704PolicyAdmitted=true;
    const auto addressSerial=smu_traffic_serial();
    rc=smu_704_send(dev,PPSMC::SetDriverDramAddrHigh,uint32_t(g704Table>>32),nullptr);
    if (rc!=kIOReturnSuccess) return rc;
    rc=smu_704_send(dev,PPSMC::SetDriverDramAddrLow,uint32_t(g704Table),nullptr);
    if (rc!=kIOReturnSuccess) return rc;
    if (addressSerial>UINT64_MAX-2 || smu_traffic_serial()!=addressSerial+2) return smu_704_quarantine();
    gDriverTableBootAddress={&dev,dev.bar0,g704Table,off,smu_traffic_serial(),true,
        __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE),pmfw,driverIf,scpm.rawStatus};
    if (tools) {
        rc=smu_704_setup_tools(dev,toolsPlan);
        // Even a terminal rejection stops this experiment. Do not continue
        // to EnableAll or fall back to a possibly half-programmed address.
        if (rc!=kIOReturnSuccess) { smu_704_quarantine();return rc; }
    }
    rc=smu_704_send(dev,PPSMC::UseDefaultPPTable,0,nullptr);
    if (rc!=kIOReturnSuccess) return rc;
    rc=smu_704_send(dev,PPSMC::RunDcBtc,0,nullptr);
    if (rc!=kIOReturnSuccess) return rc;
    rc=smu_704_send(dev,PPSMC::NotifyPowerSource,PPSMCPowerSource::AC,nullptr);
    // The saved successful board trace returns FF for AC notification. Only
    // that completed rejection is non-fatal; never ignore a pending request.
    if (rc!=kIOReturnSuccess && !(rc==kIOReturnError && g704LastResponse==SMUResp::Failed)) return rc;
    rc=smu_704_send(dev,PPSMC::EnableAllSmuFeatures,0,nullptr);
    if (rc!=kIOReturnSuccess) return rc;
    uint32_t lo=0,hi=0;
    rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo);
    if (rc!=kIOReturnSuccess) return rc;
    rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi);
    if (rc!=kIOReturnSuccess) return rc;
    SMU_LOG("704-compat: features after EnableAllSmuFeatures: low %#x high %#x (required %#x)",lo,hi,(uint32_t)n48dpmem::BootRequiredFeatures);   // 981
    if ((lo & n48dpmem::BootRequiredFeatures)!=n48dpmem::BootRequiredFeatures) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
    uint32_t idleClamp=1;
    PE_parse_boot_argn("navi48-idle-clamp",&idleClamp,sizeof(idleClamp));
    // 891: the GFX maximum request is waived for this boot (NVRAM navi48-gfxmax=1, one boot per arming). 981: a Navi 44 tester step always
    // had the 200 MHz maximum. 0.1.7: the same switch waives it on Navi 44 too (RDNA4 Settings "Step 5"); without the switch still 200 MHz.
    if (g704ClampWaive) idleClamp=0u; else if (n44) idleClamp=1u;
    // OD import can replace firmware clock policy. Publish the idle-clamp
    // acknowledgement only after all optional OD writes have completed.
    // Retain the original preflight before allowing any fan-table upload.
    if (idleClamp && (!(lo & (1u<<1)) || !smu_704_current(dev) || g704IdleClampAck))
        { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
    if (!smu_zero_rpm_capture_then_features(dev,scpm,pmfw,driverIf,lo,hi)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
    if (idleClamp) {
        // FEATURE_DPM_GFXCLK_BIT=1 in the AMD SMU14 reference. This profile
        // was already bound to the exact firmware, IF, GC and private board
        // ticket above. No clock inference from the metrics projection.
        if (!(lo & (1u<<1)) || !smu_704_current(dev) || g704IdleClampAck)
            { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
        g704IdleClampSending=true;
        rc=smu_704_send(dev,PPSMC::SetSoftMaxByFreq,200u,nullptr);
        g704IdleClampSending=false;
        if (rc!=kIOReturnSuccess) return rc;
        // The legacy DPM preflight requires the immediate predecessor to be
        // feature-high. Refresh real values even when board capture is off.
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo);
        if (rc!=kIOReturnSuccess) return rc;
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi);
        if (rc!=kIOReturnSuccess) return rc;
        if ((lo & (n48dpmem::BootRequiredFeatures | (1u<<1)))!=
            (n48dpmem::BootRequiredFeatures | (1u<<1)) || !smu_704_current(dev))
            { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
        g704IdleClampDevice=&dev;
        g704IdleClampGeneration=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
        g704IdleClampAck=true;
        SMU_LOG("704-compat idle clamp: GFX soft maximum200 MHz acknowledged after optional OD policy and before metrics/engine startup; actual clock and temperature not inferred");
    } else if (g704ClampWaive) {
        // 891: no request was sent. The record is bound to this setup's metrics generation exactly like the acknowledgement above.
        g704ClampWaivedDevice=&dev;
        g704ClampWaivedGeneration=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
        g704ClampWaived=true;
        SMU_LOG("704-compat idle clamp: WAIVED (navi48-gfxmax): no GFX soft maximum requested; the firmware picks the GFX clock by load");
        if (g704GfxMinMHz && (lo & (1u<<1)) && smu_704_current(dev)) {      // 906: FEATURE_DPM_GFXCLK is on
            g704GfxMinSending=true;
            rc=smu_704_send(dev,PPSMC::SetSoftMinByFreq,g704GfxMinMHz,nullptr);
            g704GfxMinSending=false;
            g704GfxMinResponse=g704LastResponse;
            if (__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) return rc==kIOReturnSuccess?kIOReturnNotReady:rc;      // the sender quarantined itself
            const bool acked=rc==kIOReturnSuccess;
            // as after the 200 MHz maximum: the next stage requires feature-high as its immediate predecessor
            rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo);
            if (rc!=kIOReturnSuccess) return rc;
            rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi);
            if (rc!=kIOReturnSuccess) return rc;
            if ((lo & n48dpmem::BootRequiredFeatures)!=n48dpmem::BootRequiredFeatures || !smu_704_current(dev)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
            if (acked) g704GfxMinAcked=g704GfxMinMHz;
            SMU_LOG("704-compat GFX soft minimum: %u MHz %s (response %#x); a rejected request leaves the firmware's own minimum",
                    g704GfxMinMHz, acked?"acknowledged":"NOT acknowledged", g704GfxMinResponse);
        }
    }
    if (g704FclkMinMHz && (lo & (1u<<4)) && smu_704_current(dev)) {      // REVIEW 958: FEATURE_DPM_FCLK (bit 4) is on
        g704FclkMinSending=true;
        rc=smu_704_send(dev,PPSMC::SetSoftMinByFreq,(3u<<16)|g704FclkMinMHz,nullptr);
        g704FclkMinSending=false;
        g704FclkMinResponse=g704LastResponse;
        if (__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) return rc==kIOReturnSuccess?kIOReturnNotReady:rc;      // the sender quarantined itself
        const bool acked=rc==kIOReturnSuccess;
        // as after the GFX minimum: the next stage requires feature-high as its immediate predecessor
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo);
        if (rc!=kIOReturnSuccess) return rc;
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi);
        if (rc!=kIOReturnSuccess) return rc;
        if ((lo & n48dpmem::BootRequiredFeatures)!=n48dpmem::BootRequiredFeatures || !smu_704_current(dev)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
        if (acked) g704FclkMinAcked=g704FclkMinMHz;
        SMU_LOG("704-compat FCLK soft minimum: %u MHz %s (response %#x); a rejected request leaves the firmware's own minimum",
                g704FclkMinMHz, acked?"acknowledged":"NOT acknowledged", g704FclkMinResponse);
    }
    if (!n44) g704MemFloorBits=0u;                              // 0.1.96: the default request exists on a Navi 44 card only
    if (n44 && g704MemFloorBits && smu_704_current(dev)) {      // 0.1.95: see g704MemFloorBits
        for (uint32_t i=0;i<2u;i++) {
            if (!(g704MemFloorBits & (1u<<i))) continue;
            const uint32_t clk=2u+i;                              // PPCLK_UCLK 2, PPCLK_FCLK 3 (smu14_driver_if_v14_0.h)
            if (!(lo & (1u<<(3u+i)))) {                           // FEATURE_DPM_UCLK 3, FEATURE_DPM_FCLK 4
                SMU_LOG("704-compat Navi 44 memory floor: %s is not switched by this firmware (feature off); nothing to pin", i?"FCLK":"UCLK");
                continue;
            }
            uint32_t maxMHz=0; bool acked=false;
            g704MemFloorSending=true; g704MemFloorParam=0u;
            rc=smu_704_send(dev,PPSMC::GetMaxDpmFreq,clk<<16,&maxMHz);
            g704MemFloorResp[i]=g704LastResponse;
            if (rc==kIOReturnSuccess && !__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) {
                g704MemFloorMax[i]=maxMHz;
                if (maxMHz>=300u && maxMHz<=4000u && smu_704_current(dev)) {
                    g704MemFloorParam=(clk<<16)|maxMHz;
                    rc=smu_704_send(dev,PPSMC::SetHardMinByFreq,g704MemFloorParam,nullptr);
                    g704MemFloorResp[i]=g704LastResponse;
                    acked=rc==kIOReturnSuccess;
                }
            }
            g704MemFloorSending=false; g704MemFloorParam=0u;
            if (__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) return rc==kIOReturnSuccess?kIOReturnNotReady:rc;      // the sender quarantined itself
            if (acked) g704MemFloorMHz[i]=maxMHz;
            SMU_LOG("704-compat Navi 44 memory floor: %s table maximum %u MHz, hard minimum %s (response %#x); a rejected request leaves the firmware's own switching",
                    i?"FCLK":"UCLK", maxMHz, acked?"acknowledged":"NOT acknowledged", g704MemFloorResp[i]);
        }
        // as after the FCLK minimum: the next stage requires feature-high as its immediate predecessor
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo);
        if (rc!=kIOReturnSuccess) return rc;
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi);
        if (rc!=kIOReturnSuccess) return rc;
        if ((lo & n48dpmem::BootRequiredFeatures)!=n48dpmem::BootRequiredFeatures || !smu_704_current(dev)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
    }
    if (!n44) g704DispTrial=0u;
    if (n44 && g704DispTrial && smu_704_current(dev)) {      // 0.1.97: see g704DispTrial
        const uint32_t kFloorMHz=600u;
        bool usable=true;
        for (uint32_t i=0;i<2u && usable;i++) {                // the range first, for both clocks: nothing changes
            const uint32_t clk=6u+i;                              // PPCLK_DISPCLK 6, PPCLK_DPPCLK 7 (smu14_driver_if_v14_0.h)
            uint32_t lowMHz=0,highMHz=0;
            g704DispSending=true; g704DispParam=0u;
            rc=smu_704_send(dev,PPSMC::GetMinDpmFreq,clk<<16,&lowMHz);
            g704DispResp[i]=g704LastResponse;
            const bool lowOk=rc==kIOReturnSuccess;
            bool highOk=false;
            if (!__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE) && smu_704_current(dev)) {
                rc=smu_704_send(dev,PPSMC::GetMaxDpmFreq,clk<<16,&highMHz);
                g704DispResp[i]=g704LastResponse;
                highOk=rc==kIOReturnSuccess;
            }
            g704DispSending=false;
            if (__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) return rc==kIOReturnSuccess?kIOReturnNotReady:rc;      // the sender quarantined itself
            if (lowOk) g704DispMin[i]=lowMHz;
            if (highOk) g704DispMax[i]=highMHz;
            SMU_LOG("704-compat Navi 44 display clock trial: %s range %u .. %u MHz (%s, last response %#x)", i?"DPPCLK":"DISPCLK", lowMHz, highMHz,
                    lowOk&&highOk?"answered":"NOT answered", g704DispResp[i]);
            if (!highOk || highMHz<kFloorMHz || highMHz>=65535u) usable=false;
        }
        // 0.1.99: no hard minimum on this mailbox any more (DISPCLK was answered 0xff on the card): the request goes over the DAL mailbox at the end
        // as after the FCLK minimum: the next stage requires feature-high as its immediate predecessor
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo);
        if (rc!=kIOReturnSuccess) return rc;
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi);
        if (rc!=kIOReturnSuccess) return rc;
        if ((lo & n48dpmem::BootRequiredFeatures)!=n48dpmem::BootRequiredFeatures || !smu_704_current(dev)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
    }
    if (g704MmOff && smu_704_current(dev)) {      // 908: before the board probe, i.e. before any snapshot the later stages keep
        g704MmOffSending=true;
        rc=smu_704_send(dev,PPSMC::PowerDownJpeg,0,nullptr);
        const bool jpeg=rc==kIOReturnSuccess; g704MmOffResponses=g704LastResponse & 0xffu;
        bool vcn=false;
        if (!__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) {
            rc=smu_704_send(dev,PPSMC::PowerDownVcn,0,nullptr);
            vcn=rc==kIOReturnSuccess; g704MmOffResponses|=(g704LastResponse & 0xffu)<<8;
        }
        g704MmOffSending=false;
        if (__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }      // the sender quarantined itself
        // the next stage requires feature-high as its immediate predecessor
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo);
        if (rc!=kIOReturnSuccess) return rc;
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi);
        if (rc!=kIOReturnSuccess) return rc;
        if ((lo & n48dpmem::BootRequiredFeatures)!=n48dpmem::BootRequiredFeatures || !smu_704_current(dev)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
        g704MmOffAcked=(jpeg?1u:0u)|(vcn?2u:0u);
        SMU_LOG("704-compat media power-down: JPEG %s, VCN %s (responses %#x); features now %#x / %#x",
                jpeg?"acknowledged":"NOT acknowledged", vcn?"acknowledged":"NOT acknowledged", g704MmOffResponses, lo, hi);
    }
    if (g704VcnOn && !g704MmOff && smu_704_current(dev)) {      // 912: before the board probe, as the media power-down
        const bool clocksReadable=dev.rmmio && dev.rmmioSize/4>0x16e72u;
        uint32_t pll[3]={0,0,0}, didA[3]={0,0,0}, didB[3]={0,0,0};      // CLK0_CLK_PLL_REQ 0x16e37, DFS dividers 0x16e6f / 0x16e72
        auto clocks=[&](unsigned i) { if (clocksReadable) { pll[i]=RREG32(dev,0x16e37u); didA[i]=RREG32(dev,0x16e6fu); didB[i]=RREG32(dev,0x16e72u); } };
        clocks(0);
        g704VcnOnSending=true;
        rc=smu_704_send(dev,PPSMC::PowerUpVcn,0,nullptr);
        const bool vcn=rc==kIOReturnSuccess; g704VcnOnResponse=g704LastResponse & 0xffu;
        g704VcnOnAcked=vcn?1u:0u;
        clocks(1);
        bool vcnDown=false;
        if (vcn && !__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) {
            if (g704VcnHook) g704VcnHook(g704VcnHookCtx);       // 913: no SMU message in there
            if (smu_704_current(dev)) {
                rc=smu_704_send(dev,PPSMC::PowerDownVcn,0,nullptr);
                vcnDown=rc==kIOReturnSuccess; g704VcnOffResponse=g704LastResponse & 0xffu;
            }
        }
        g704VcnOnSending=false;
        g704VcnOffAcked=vcnDown?1u:0u;
        clocks(2);
        if (__atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }      // the sender quarantined itself
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo);
        if (rc!=kIOReturnSuccess) return rc;
        rc=smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi);
        if (rc!=kIOReturnSuccess) return rc;
        if ((lo & n48dpmem::BootRequiredFeatures)!=n48dpmem::BootRequiredFeatures || !smu_704_current(dev)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
        SMU_LOG("704-compat VCN power-up (stage 3): %s (response %#x); power-down: %s (response %#x); features now %#x / %#x",
                vcn?"acknowledged":"NOT acknowledged", g704VcnOnResponse, vcnDown?"acknowledged":"NOT acknowledged", g704VcnOffResponse, lo, hi);
        SMU_LOG("704-compat VCN clocks (readable %u): CLK0 PLL request / DFS 0x16e6f / DFS 0x16e72: before %#x / %#x / %#x, VCN on %#x / %#x / %#x, "
                "after power-down %#x / %#x / %#x", clocksReadable?1u:0u, pll[0],didA[0],didB[0], pll[1],didA[1],didB[1], pll[2],didA[2],didB[2]);
    }
    if (!smu_704_board_probe_then_features(dev,scpm,pmfw,driverIf,lo,hi)) { SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
    // Legacy probes require online. This provisional state is private under
    // the startup gate and shared mutex; every failure below clears it.
    dev.smuOnline=true;
    SmuSeq sequence;
    smu_early_uclk_probe(dev,pmfw,driverIf,true,lo,hi,sequence);
    auto healthy=[&]() { return smu_704_current(dev) && !smu_query_probe_owned() &&
        !__atomic_load_n(&gPpsmcEarlyPending,__ATOMIC_ACQUIRE) && !smu_early_dal_blocked(); };
    if (!healthy()) { dev.smuOnline=false;return smu_704_quarantine(); }
    // Preserve the existing HDMI165 no-switch floor; no inferred frequency.
    if (smu_boot_dpm_enabled() && !smu_boot_uclk_floor_mhz()) {
        dev.smuOnline=false;{ SMU_LOG("704-compat: NOT READY at kernel_smu_704_boot.inc:%d", __LINE__); return kIOReturnNotReady; }
    }
    smu_early_dal_probe(dev,pmfw,driverIf,true,lo,sequence);
    if(fixedMemory && healthy()) {
        rc=smu_704_setup_fixed_memory(dev,fixedMemory);
        if(rc!=kIOReturnSuccess) { dev.smuOnline=false;smu_704_quarantine();return rc; }
    }
    dev.smuOnline=false;
    if (!healthy()) return smu_704_quarantine();
    if (n44 && g704DispTrial==2u && smu_704_current(dev)) smu_704_n44_dal_trial(dev);      // 0.1.99: see g704Dal
    SMU_LOG("704-compat: IF33 boot sequence completed; firmware policy retained; telemetry layout and thermal readiness unverified");
    return kIOReturnSuccess;
}
