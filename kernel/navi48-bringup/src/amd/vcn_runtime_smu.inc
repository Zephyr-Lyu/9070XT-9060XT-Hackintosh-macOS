// Included inside amdgpu after probe_response_rc / probe_mailbox_snapshot.
// Dedicated owner transport: never extends the generic PPSMC allowlist.
n48vcnrt::Code vcnrtSend(const DeviceContext&dev,bool up,uint32_t&response,uint32_t&sent) {
 using n48vcnrt::Code;
 response=0;sent=0;
// VCN48-BEGIN
 if(!n48vcnrt::enabled()||!n48vcnrt::powerReserved()||!vcnrtOwnerHeld()||
#if 0
// VCN48-END
 if(!n48vcnrt::enabled()||!n48vcnrt::reserved()||!vcnrtOwnerHeld()||
// VCN48-BEGIN
#endif
// VCN48-END
    __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=current_thread())return Code::Owner;
 // The unchanged pre-existing predicate, excluding only our reservation.
 if(smu_dp_policy_owned()||vcnrtOtherSmuOwner())return Code::Owner;
 if(!dev.smuOnline||!dev.ip.isResolved(IPBlock::MP1,1))return Code::Device;
 const uint32_t msg=up?0x2au:0x2bu; // PPSMC PowerUpVcn / PowerDownVcn, instance 0 << 16
 const uint32_t mr=SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_66);
 const uint32_t ar=SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_82);
 const uint32_t rr=SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_90);
 if(mr!=n48dal::kPpsmcMsg||ar!=n48dal::kPpsmcArg||rr!=n48dal::kPpsmcResp)return Code::Device;
 const uint32_t regs[]={mr,ar,rr,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp};
 for(auto r:regs)if(!dev.rmmio||uint64_t(r)*4+4>dev.rmmioSize)return Code::Device;
 uint32_t dal[3],after[3];
 probe_mailbox_snapshot(dev,dal,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
 response=RREG32(dev,rr);
 // 0.1.9: the display (DAL) mailbox must be idle. "Idle" was "its response word reads OK", which is what it reads after the boot's DAL
 // messages on Navi 48. A card whose boot never used that mailbox (Navi 44 tester steps: no early DAL) may still show the reset state,
 // all three words zero: nobody has a request in it, so that counts as idle too. A zero response with a message word set stays refused.
 const bool dalIdle=dal[2]==SMUResp::OK||(dal[0]==0u&&dal[1]==0u&&dal[2]==0u);
 if(response!=SMUResp::OK||!dalIdle)return Code::Mailbox;
 const uint64_t serial=smu_traffic_serial(),begin=probe_now_us();
 if(serial==UINT64_MAX||begin>UINT64_MAX-1000000ull)return Code::Mailbox;
 const uint64_t deadline=begin+1000000ull;
 sent=1;smu_note_traffic();
 WREG32(dev,rr,0);WREG32(dev,ar,0);WREG32(dev,mr,msg);
 // One request, no retry, hard poll-count and wall-clock bounds.
 for(unsigned i=0;i<1000;++i){response=RREG32(dev,rr);if(response||probe_now_us()>=deadline)break;IOSleep(1);}
 probe_mailbox_snapshot(dev,after,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
 bool ok=response==SMUResp::OK&&probe_now_us()<deadline&&smu_traffic_serial()==serial+1&&
         RREG32(dev,mr)==msg&&RREG32(dev,rr)==response;
 for(unsigned i=0;i<3;++i)ok=ok&&dal[i]==after[i];
 SMU_LOG("VCNRT PPSMC msg=%x param=0 sent=1 response=%x elapsed_us=%llu serial=%llu->%llu unchanged_DAL=%u",
         msg,response,(unsigned long long)(probe_now_us()-begin),(unsigned long long)serial,
         (unsigned long long)smu_traffic_serial(),(dal[0]==after[0]&&dal[1]==after[1]&&dal[2]==after[2])?1u:0u);
 if(!ok){smu_boot_dpm_invalidate();return Code::Transport;}
 return Code::Ok;
}
