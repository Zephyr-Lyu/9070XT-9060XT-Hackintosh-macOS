// Included within kernel_smu_704_boot.inc after smu_704_send.
// Additional opt-in only. The already-acknowledged driver DMA address is kept.
// No frequency/fan/power feature setter is added; only TABLE_SMU_METRICS reads.
static n48board::Report gBoardBootReport;
static uint32_t gBoardBootPublished;
static n48boardseries::Report gBoardBootSeries;
static uint32_t gBoardBootSeriesPublished;
struct SmuBoardBootIO {
 DeviceContext &dev;uint64_t epoch,offset;uint64_t deadline;
 bool owns(uint64_t e){
  return e==epoch && probe_now_us()<deadline && smu_704_current(dev) && g704Initializing &&
   g704PolicyAdmitted && gDriverTableBootAddress.acknowledged &&
   gDriverTableBootAddress.dev==&dev && gDriverTableBootAddress.bar0==dev.bar0 &&
   gDriverTableBootAddress.mc==g704Table && gDriverTableBootAddress.offset==offset &&
   __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)==epoch &&
   !smu_dp_policy_owned() && !smu_query_probe_owned();
 }
 uint64_t now(){return probe_now_us();}
 uint64_t serial(){return smu_traffic_serial();}
 bool prepare(uint32_t byte){
  if(!owns(epoch) || !dev.bar0 || !navi48_bar0_write_combined() ||
     byte>255 || offset>dev.bar0Size || n48board::RawBytes>dev.bar0Size-offset ||
     offset>dev.vramLimit || n48board::RawBytes>dev.vramLimit-offset ||
     RREG32(dev,n48dal::kPpsmcResp)!=1 || RREG32(dev,n48dal::kRegResp)!=1)return false;
  bar0_memset_vram(dev,offset,byte*0x01010101u,n48board::RawBytes);
  __asm__ __volatile__("mfence" ::: "memory");
  const volatile uint8_t*raw=dev.bar0+offset;
  for(unsigned i=0;i<n48board::RawBytes;++i)if(raw[i]!=byte)return false;
  return owns(epoch);
 }
 bool transfer(uint64_t end,n48board::Reply&out){
  out={};uint32_t dal[3]{};
  if(!owns(epoch) || now()>=end || RREG32(dev,n48dal::kPpsmcResp)!=1 ||
     RREG32(dev,n48dal::kRegResp)!=1 || serial()==UINT64_MAX)return false;
  probe_mailbox_snapshot(dev,dal,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
  if(!owns(epoch) || now()>=end)return false;
  smu_boot_dpm_before_ppsmc(PPSMC::TransferTableSmu2Dram,kSMUTableMetrics);
  smu_note_traffic();out.sent=1;
  WREG32(dev,n48dal::kPpsmcResp,0);
  WREG32(dev,n48dal::kPpsmcArg,kSMUTableMetrics);
  WREG32(dev,n48dal::kPpsmcMsg,PPSMC::TransferTableSmu2Dram);
  for(unsigned n=0;n<101;++n){
   if(!owns(epoch) || now()>=end)return false;
   out.response=RREG32(dev,n48dal::kPpsmcResp);
   if(out.response)break;
   IOSleep(1);
  }
  if(!owns(epoch) || now()>=end || out.response!=1 ||
     RREG32(dev,n48dal::kPpsmcMsg)!=PPSMC::TransferTableSmu2Dram)return false;
  out.value=RREG32(dev,n48dal::kPpsmcArg);
  uint32_t after[3]{};probe_mailbox_snapshot(dev,after,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
  for(unsigned n=0;n<3;++n)if(dal[n]!=after[n])return false;
  return owns(epoch);
 }
 bool copy(uint8_t*dst,uint32_t bytes){
  if(bytes!=n48board::RawBytes || !owns(epoch))return false;
  const volatile uint8_t*src=dev.bar0+offset;
  __asm__ __volatile__("mfence" ::: "memory");
  for(uint32_t n=0;n<bytes;++n)dst[n]=src[n];
  __asm__ __volatile__("mfence" ::: "memory");
  for(uint32_t n=0;n<bytes;++n)if(dst[n]!=src[n])return false;
  __asm__ __volatile__("mfence" ::: "memory");
  return owns(epoch);
 }
 bool pause(uint64_t us,uint64_t end){
  const auto start=now();if(start>=end || us>=end-start || us>1000000u)return false;
  const auto target=start+us;
  const auto maxPolls=us/1000u+2u;
  for(uint64_t n=0;n<maxPolls;++n){
   if(!owns(epoch) || now()<start || now()>=end)return false;
   if(now()>=target)return true;
   IOSleep(1);
  }return false;
 }
};
static bool smu_704_board_probe(DeviceContext&dev,const SmuScpmPolicy&scpm,
                                uint32_t fw,uint32_t abi,uint32_t lo,uint32_t hi){
 uint32_t option=0;
 if(!PE_parse_boot_argn("navi48-smu-board-capture",&option,sizeof(option)) || (option!=1 && option!=2))return true;
 if(gBoardBootReport.state!=n48board::State::Absent || gBoardBootSeries.state!=n48board::State::Absent ||
    !smu_704_current(dev)){SMU_LOG("board probe: refused before the read: report state %u, series state %u (0 = not yet read)",unsigned(gBoardBootReport.state),unsigned(gBoardBootSeries.state));return false;}
 const auto epoch=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
 const auto budget=option==2?n48boardseries::BudgetUs:n48board::BudgetUs;
 const auto start=probe_now_us();if(start>UINT64_MAX-budget)return false;
 const auto offset=gDriverTableBootAddress.offset;
 SmuBoardBootIO io{dev,epoch,offset,start+budget};
 const n48board::Profile profile{fw,abi,scpm.rawStatus,lo,hi,0,epoch};
 bool ok=false;
 if(option==2){
  ok=n48boardseries::acquire(io,gBoardBootSeries,profile);
  __atomic_store_n(&gBoardBootSeriesPublished,1u,__ATOMIC_RELEASE);
 }else{
  ok=n48board::acquire(io,gBoardBootReport,profile);
  __atomic_store_n(&gBoardBootPublished,1u,__ATOMIC_RELEASE);
 }
 // Transport uncertainty stops startup, retaining all pinned resources. A
 // complete but empty/stale sample is exported and does not alter704 policy.
 if(!ok){(void)smu_704_quarantine();return false;}
 return true;
}
const n48board::Report *smu_board_boot_record(){
 return __atomic_load_n(&gBoardBootPublished,__ATOMIC_ACQUIRE)?&gBoardBootReport:nullptr;
}
const n48boardseries::Report *smu_board_boot_series_record(){
 return __atomic_load_n(&gBoardBootSeriesPublished,__ATOMIC_ACQUIRE)?&gBoardBootSeries:nullptr;
}

// The legacy DPM reader requires the immediately preceding mailbox reply to
// be GetRunningSmuFeaturesHigh, with the exact high word passed to it. TABLE5
// replaces that reply. Re-read both feature words after a completed capture;
// never fake/restore mailbox contents or relax the reader's provenance check.
static bool smu_704_board_probe_then_features(DeviceContext&dev,const SmuScpmPolicy&scpm,
                                             uint32_t fw,uint32_t abi,uint32_t&lo,uint32_t&hi){
 if(!smu_704_board_probe(dev,scpm,fw,abi,lo,hi))return false;
 if(!smu_board_boot_record() && !smu_board_boot_series_record())return true; // opt-out preserves the original sequence
 lo=hi=0;
 if(smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo)!=kIOReturnSuccess)return false;
 if(smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi)!=kIOReturnSuccess)return false;
 return smu_704_current(dev) &&
        (lo&n48dpmem::BootRequiredFeatures)==n48dpmem::BootRequiredFeatures;
}
