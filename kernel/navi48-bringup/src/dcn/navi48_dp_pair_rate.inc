// roadmap-4k160 835 (A3): which fixed PAIR profile the 160-class engine runs: 160 (4K160 + HDMI165) or 120 (4K120 + HDMI165).
// Included inside n48dcn before the transport. `targetHz == 160` keeps meaning "the pair engine" everywhere (clock plan, HDMI
// pairing, deadlines, return); this value only selects what really depends on the rate: the forward register table
// (dcn41_dp120p_modeset_run), the stream target (MSA / VID), the receiver bandwidth check, and the measured / published rate.
// Everything else, including the snapshot family and the whole return, is the 160 path unchanged.
// gDpPairHz is written ONLY by dp160TrialRate() while it holds gDpLtBusy, before a transition starts; it is 160 for the first
// transition of a boot and for every tool call. gDpLiveHz = the pair rate that is live now (0 = none).
static uint32_t gDpPairHz=160u;
static uint32_t gDpLiveHz=0u;
static inline bool dpPair120(){return gDpPairHz==120u;}
// 837 (A4): a third pair rate, 144 (the monitor's 143.85 Hz timing). One place says what each rate means.
static inline bool dpPairValid(uint32_t hz){
 if(dp4kActive())return dp4kFindHz(hz)!=nullptr;
 return hz==160u||hz==120u||hz==144u;
}
static inline uint32_t dpPairStreamTarget(){
 if(dp4kActive())return gDpPairHz;
 return gDpPairHz==120u?1200u:gDpPairHz==144u?1440u:160u;
}
static inline uint32_t dpPairPixelKhz(){
 if(dp4kActive()){const auto*r=dp4kFindHz(gDpPairHz);return r?r->timing.pixelClockKHz:0u;}
 return gDpPairHz==120u?1097750u:gDpPairHz==144u?1277400u:1404370u;
}
