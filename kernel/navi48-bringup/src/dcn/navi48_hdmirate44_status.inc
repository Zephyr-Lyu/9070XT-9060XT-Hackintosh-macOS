// 923 checkpoint status: inventory classification only. No hardware/model I/O.
// Both callers are inside the existing exact-one HDMI switch and nub gates.
void hdmi_rate44_status(Navi48DisplayNub *nub,const N48DispSnap &snap,uint32_t to,int rc,bool log) {
    n48he::Table inventory{};n48he::build(snap.edid,snap.edidLen,inventory);
    char text[1536];
    int used=snprintf(text,sizeof(text),"923 checkpoint published=1 candidates=[1:60000:base");
    unsigned id=1;
    if(inventory.preferredFits)for(unsigned i=0;i<inventory.count;++i){
        const auto &t=inventory.rows[i].t;
        if(Edid::sameTiming(t,n48he::kTyped))continue;
        const char *phase=uint64_t(t.pixelClockKHz)*1000ull==snap.pixHz?"phaseA-unqualified":"phaseB";
        if(used<0 || unsigned(used)>=sizeof(text))break;
        const int n=snprintf(text+used,sizeof(text)-unsigned(used),",%u:%u:%s",++id,t.refreshMilliHz(),phase);
        if(n<0 || unsigned(n)>=sizeof(text)-unsigned(used))break;used+=n;
    }
    if(used<0 || unsigned(used)>=sizeof(text))return;
    snprintf(text+used,sizeof(text)-unsigned(used),
        "] from=1 to=%u plan=%s rc=%d now=1 measured=not-sampled restore=not-needed backend=unavailable reason=main-shared-admission-unimplemented",
        to,to==1u?"no-op":"refused",rc);
    nub->setProperty("Navi48,HdmiRate",text);
    if(log)FBLOG("HDMI rate: %s",text);
}
