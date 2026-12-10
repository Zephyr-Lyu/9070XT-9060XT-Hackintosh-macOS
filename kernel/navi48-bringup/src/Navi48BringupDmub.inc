// Navi48BringupDmub.inc — part of Navi48Bringup.cpp: the DMCUB firmware load through the PSP, the DMUB mailbox I/O for the display layer and the cold-light AUX check.
// ---- roadmap-4k160 D2: manual PSP LOAD_IP_FW of the DAL DMCUB firmware (see Navi48DmubPsp.h) ----
#include "Navi48DmubPsp.h"
#include "dcn41_dmub_boot.h"
#include "dcn/navi48_dmub_mode.h"
extern "C" {
extern const uint8_t fw_dcn_4_0_1_dmcub[];
extern const size_t  fw_dcn_4_0_1_dmcub_size;
}
static uint32_t gDmubPspRan = 0;              // 0 fresh, 1 running, 2 cached
static Navi48DmubPspReport gDmubPspCached{};
static void dmub_psp_snap(Navi48DmubSnap &s){
 // Read-only, the same registers the D1 census read (absolute dwords, DCN BASE_IDX 2 = 0x34c0).
 static const uint32_t a[15]={0x36b6u,0x36c0u,0x368eu,0x36a3u,0x36aau,0x3697u,0x3696u,0x367bu,
                              0x3656u,0x3675u,0x366du,0x368cu,0x36bau,0x368du,0x36bdu};
 uint32_t *o=&s.cntl; s={};
 if(!gBringup.dev||!gBringup.dev->rmmio)return;
 for(unsigned i=0;i<15;i++)o[i]=amdgpu::RREG32(*gBringup.dev,a[i]);
 s.valid=1;
}
static void dmub_psp_log_snap(const char*tag,const Navi48DmubSnap&s){
 N48LOG("DMUB PSP %s: valid %u CNTL %#x CNTL2 %#x SEC_CNTL %#x SCRATCH0 %#x SCRATCH7 %#x INBOX1 r/w %#x/%#x CW3_OFF %#x REGION4_OFF %#x CW0 off/top %#x/%#x faults if/ua/dw %#x/%#x/%#x timer %#x",
  tag,s.valid,s.cntl,s.cntl2,s.secCntl,s.scratch0,s.scratch7,s.inbox1Rptr,s.inbox1Wptr,s.cw3Offset,s.region4Offset,
  s.cw0Offset,s.cw0Top,s.instFetchFault,s.undefinedFault,s.dataWriteFault,s.timer);
}
bool navi48_dmub_psp_load(uint32_t op,uint64_t magic,Navi48DmubPspReport*out){
 if(!out)return false;
 if(op==0){
  if(__atomic_load_n(&gDmubPspRan,__ATOMIC_ACQUIRE)==2u)*out=gDmubPspCached;
  else{*out={};out->version=1;out->size=sizeof(*out);out->rc=6;}
  out->op=0;return true;
 }
 *out={};out->version=1;out->size=sizeof(*out);out->op=op;
 if(op!=1||magic!=NAVI48_DMUB_PSP_LOAD_MAGIC){out->rc=1;return true;}
 uint32_t expected=0;
 if(!__atomic_compare_exchange_n(&gDmubPspRan,&expected,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
  if(expected==2u)*out=gDmubPspCached;else out->rc=6;
  out->op=1;return true;
 }
 auto&r=gDmubPspCached;r={};r.version=1;r.size=sizeof(r);r.op=1;
 auto finish=[&](uint32_t rc){r.rc=rc;
  N48LOG("DMUB PSP load: rc %u stage %u parse %u ucode %#x meta %#x image %u stage_ret %#x psp_ret %#x staged %#llx tmr %#llx load_us %llu",
   rc,r.stage,r.parseErr,r.ucodeVersion,r.metaFwVersion,r.imageSize,(unsigned)r.stageRet,(unsigned)r.pspRet,
   (unsigned long long)r.stagedMc,(unsigned long long)r.tmrAddr,(unsigned long long)(r.loadNs/1000u));
  dmub_psp_log_snap("before",r.before);dmub_psp_log_snap("after",r.after);dmub_psp_log_snap("later",r.later);
  *out=r;__atomic_store_n(&gDmubPspRan,2u,__ATOMIC_RELEASE);return true;};
 r.stage=1;
 if(!gBringup.dev||!gBringup.dev->rmmio||!gBringup.psp.sosAlive||!gBringup.psp.ringCreated||!gBringup.psp.tmrSetUp)return finish(2);
 // The PSP halts the pre-OS DMCUB (778 live). Hold the DMUB exclusively for the whole operation.
 if(!n48dcn::dmubExclusiveBegin())return finish(6);
 struct DmubRelease{~DmubRelease(){n48dcn::dmubExclusiveEnd();}}dmubRelease;
 r.stage=2;
// VCN45-BEGIN
 n48psp::Guard pspOwner(true);
 if(!pspOwner.held)return finish(6);
// VCN45-END
 dcn41_dmub_fw fw{};
 r.parseErr=(uint32_t)dcn41_dmub_fw_parse(fw_dcn_4_0_1_dmcub,fw_dcn_4_0_1_dmcub_size,&fw);
 if(r.parseErr!=DCN41_DMUB_BOOT_OK)return finish(3);
 r.ucodeVersion=fw.ucode_version;r.metaFwVersion=fw.meta_fw_version;r.imageSize=fw.psp_image_size;
 if(fw.ucode_version!=0x0a005000u||fw.psp_image_size!=368032u)return finish(3);
 dmub_psp_snap(r.before);
 r.stage=3;
 uint64_t mc=0;
 r.stageRet=(int32_t)amdgpu::psp_fw_buf_stage(*gBringup.dev,gBringup.psp,fw.psp_image,fw.psp_image_size,&mc);
 if(r.stageRet!=kIOReturnSuccess||!mc)return finish(4);
 r.stagedMc=mc;
 r.stage=4;
 // From here the pre-OS ring may be gone even if the PSP reports an error: no DMUB user until a proven D3.
 n48dcn::dmubSetMode(n48dmubmode::Replaced,0,0);
 const uint64_t t0=dp_snapshot_now_ns();
 r.pspRet=(int32_t)amdgpu::psp_load_ip_fw(*gBringup.dev,gBringup.psp,mc,fw.psp_image_size,51u /* GFX_FW_TYPE_DMUB */);
 r.loadNs=dp_snapshot_now_ns()-t0;
 r.tmrAddr=gBringup.psp.tmr_fw_addr_by_type[51];
 dmub_psp_snap(r.after);
 IOSleep(100);
 dmub_psp_snap(r.later);
 r.stage=5;
 return finish(r.pspRet==kIOReturnSuccess?0u:5u);
}

// ---- roadmap-4k160 D3: start the DAL DMCUB firmware (see Navi48DmubBoot.h) ----
#include "Navi48DmubBoot.h"
static uint32_t gDmubBootRan = 0;             // 0 fresh, 1 running, 2 cached
static Navi48DmubBootReport gDmubBootCached{};
static amdgpu::VRAMAllocation gDmubFb{};      // kept for the whole boot once allocated
namespace {
struct DmubIo { uint64_t barBase; };          // BAR0 byte offset of the FB region
bool dmubIoRead(void*,uint32_t a,uint32_t*v){ if(!gBringup.dev||!gBringup.dev->rmmio||(uint64_t)a*4u>=gBringup.dev->rmmioSize)return false;
 *v=amdgpu::RREG32(*gBringup.dev,a);return true;}
bool dmubIoWrite(void*,uint32_t a,uint32_t v){ if(!gBringup.dev||!gBringup.dev->rmmio||(uint64_t)a*4u>=gBringup.dev->rmmioSize)return false;
 amdgpu::WREG32(*gBringup.dev,a,v);return true;}
void dmubIoDelay(void*,uint32_t us){ IODelay(us); }
bool dmubIoGuard(void*){ return gBringup.dev&&gBringup.dev->rmmio; }
bool dmubIoCopy(void*c,uint32_t off,const void*src,uint32_t n){ auto*io=static_cast<DmubIo*>(c);
 if(!gBringup.dev||!gBringup.dev->bar0||io->barBase+off+n>gBringup.dev->bar0Size)return false;
 amdgpu::bar0_memcpy_to_vram(*gBringup.dev,io->barBase+off,src,n);amdgpu::amdgpu_hdp_flush(*gBringup.dev);return true;}
bool dmubIoZero(void*c,uint32_t off,uint32_t n){ auto*io=static_cast<DmubIo*>(c);
 if(!gBringup.dev||!gBringup.dev->bar0||io->barBase+off+n>gBringup.dev->bar0Size||(off|n)&3u)return false;
 volatile uint32_t*d=reinterpret_cast<volatile uint32_t*>(gBringup.dev->bar0+io->barBase+off);
 for(uint32_t i=0;i<n/4u;i++)d[i]=0;OSSynchronizeIO();amdgpu::storeFence();/* 0.1.3 review: OSSynchronizeIO is empty on x86 and the stores are write-combined now */amdgpu::amdgpu_hdp_flush(*gBringup.dev);return true;}
// Pre-OS VBIOS window (CW3): MC from OFFSET/OFFSET_HIGH, size TOP-BASE+1. Read through MM_INDEX (top-of-VRAM, not BAR0).
bool dmubReadVbios(Navi48DmubBootReport&r,uint8_t*buf,uint32_t cap){
 auto&d=*gBringup.dev;
 const uint64_t mc=((uint64_t)amdgpu::RREG32(d,0x367cu)<<32)|amdgpu::RREG32(d,0x367bu);
 const uint32_t base=amdgpu::RREG32(d,0x3668u),top=amdgpu::RREG32(d,0x3670u);
 if(!(top&0x80000000u)||(top&0x1fffffffu)<base)return false;
 const uint32_t size=(top&0x1fffffffu)-base+1u;
 r.vbiosSrcMc=mc;r.vbiosSize=size;
 if(size<0x1000u||size>cap||(size&3u)||mc<gBringup.gmc.vram_start||mc+size>gBringup.gmc.vram_start+d.vramSizeBytes)return false;
 const uint64_t off=mc-gBringup.gmc.vram_start;
 const uint64_t t0=dp_snapshot_now_ns();
 for(uint32_t i=0;i<size/4u;i++){uint32_t v=amdgpu::RVRAM32_via_mm(d,off+i*4ull);memcpy(buf+i*4u,&v,4);}
 r.readNs=dp_snapshot_now_ns()-t0;
 memcpy(&r.vbiosSig,buf,4);
 const uint32_t len=(uint32_t)buf[2]*512u;r.vbiosImageLen=len;
 const uint32_t atom=(uint32_t)buf[0x48]|((uint32_t)buf[0x49]<<8);r.vbiosAtomOff=atom;
 if(atom+8u<=size)memcpy(&r.vbiosAtomSig,buf+atom+4u,4);
 uint8_t sum=0;for(uint32_t i=0;i<len&&i<size;i++)sum=(uint8_t)(sum+buf[i]);r.vbiosSum=sum;
 // 0x55 0xAA, an image length inside the window, and the AtomBIOS ROM header signature "ATOM"
 return buf[0]==0x55u&&buf[1]==0xAAu&&len&&len<=size&&atom+8u<=size&&memcmp(buf+atom+4u,"ATOM",4)==0;
}
}
bool navi48_dmub_boot(uint32_t op,uint64_t magic,Navi48DmubBootReport*out){
 if(!out)return false;
 if(op==0){
  if(__atomic_load_n(&gDmubBootRan,__ATOMIC_ACQUIRE)==2u)*out=gDmubBootCached;
  else{*out={};out->version=1;out->size=sizeof(*out);out->rc=6;}
  out->op=0;return true;
 }
 *out={};out->version=1;out->size=sizeof(*out);out->op=op;
 if((op!=1&&op!=2)||magic!=NAVI48_DMUB_BOOT_MAGIC){out->rc=1;return true;}
 if(op==1){
  uint32_t expected=0;
  if(!__atomic_compare_exchange_n(&gDmubBootRan,&expected,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
   if(expected==2u)*out=gDmubBootCached;else out->rc=6;
   out->op=1;return true;
  }
 }
 static Navi48DmubBootReport plan;Navi48DmubBootReport&r=(op==1)?gDmubBootCached:plan;
 r={};r.version=1;r.size=sizeof(r);r.op=op;
 uint8_t*vb=nullptr;const uint32_t vbCap=1u<<20;
 auto finish=[&](uint32_t rc){r.rc=rc;
  N48LOG("DMUB boot op %u: rc %u stage %u parse %u layout %u boot %u step %u w/r %u/%u stop %u/%u running %u/%u autoload %u scratch0 %#x fb %#llx size %u vbios %#llx size %u len %u sig %#x atom %#x/%#x sum %u read_us %llu boot_us %llu caps rptr %#x hdr %#x polls %u",
   op,rc,r.stage,r.parseErr,r.layoutErr,r.bootErr,r.bootStep,r.bootWrites,r.bootReads,r.stopPolls0,r.stopPolls1,r.wasRunning0,r.wasRunning1,
   r.autoloadPolls,r.scratch0Final,(unsigned long long)r.fbMc,r.fbSize,(unsigned long long)r.vbiosSrcMc,r.vbiosSize,r.vbiosImageLen,r.vbiosSig,
   r.vbiosAtomOff,r.vbiosAtomSig,r.vbiosSum,(unsigned long long)(r.readNs/1000u),(unsigned long long)(r.bootNs/1000u),r.capsRptr,r.capsHeaderBack,r.capsPolls);
  dmub_psp_log_snap("boot-before",r.before);dmub_psp_log_snap("boot-after",r.after);
  if(vb)IOFree(vb,vbCap);
  *out=r;if(op==1)__atomic_store_n(&gDmubBootRan,2u,__ATOMIC_RELEASE);return true;};
 r.stage=1;
 if(!gBringup.dev||!gBringup.dev->rmmio||!gBringup.dev->bar0||!gBringup.gmc.inited||!gBringup.gmc.vram_alloc.is_inited())return finish(2);
 if(op==1&&!(__atomic_load_n(&gDmubPspRan,__ATOMIC_ACQUIRE)==2u&&gDmubPspCached.rc==0))return finish(3);
 r.stage=2;
 dcn41_dmub_fw fw{};dcn41_dmub_layout lay{};
 r.parseErr=(uint32_t)dcn41_dmub_fw_parse(fw_dcn_4_0_1_dmcub,fw_dcn_4_0_1_dmcub_size,&fw);
 if(r.parseErr)return finish(4);
 r.stage=3;
 vb=static_cast<uint8_t*>(IOMalloc(vbCap));if(!vb)return finish(2);
 dmub_psp_snap(r.before);
 {   // The VBIOS window from the boot capture when it holds one (after S3 the firmware's CW3 window is gone); else from CW3 as before, and that copy is kept
  auto&st=n48bootcap::gStore;
  if(st.vbios&&st.vbiosSize&&st.vbiosSize<=vbCap){
   memcpy(vb,st.vbios,st.vbiosSize);r.vbiosSrcMc=0;r.vbiosSize=st.vbiosSize;r.vbiosImageLen=st.vbiosLen;memcpy(&r.vbiosSig,vb,4);
   const uint32_t atom=(uint32_t)vb[0x48]|((uint32_t)vb[0x49]<<8);r.vbiosAtomOff=atom;if(atom+8u<=st.vbiosSize)memcpy(&r.vbiosAtomSig,vb+atom+4u,4);
   uint8_t sum=0;for(uint32_t i=0;i<st.vbiosLen&&i<st.vbiosSize;i++)sum=(uint8_t)(sum+vb[i]);r.vbiosSum=sum;
   N48LOG("DMUB boot op %u: VBIOS window from the boot capture (source %u, %u bytes, image %u, fnv %#x), not from the firmware's CW3 window",op,st.vbiosSrc,st.vbiosSize,st.vbiosLen,st.vbiosFnv);
   uint32_t len2=0;if(!n48bootcap::vbios_valid(vb,st.vbiosSize,&len2))return finish(5);
  }else{
   if(!dmubReadVbios(r,vb,vbCap))return finish(5);
   if(op==1&&!st.vbios&&r.vbiosSize&&r.vbiosSize<=vbCap){   // keep this boot's copy (op 1 only: it is the serialised one): a later wake from S3 has no CW3 window to read it from
    if(uint8_t*keep=static_cast<uint8_t*>(IOMalloc(r.vbiosSize))){memcpy(keep,vb,r.vbiosSize);st.vbiosSize=r.vbiosSize;st.vbiosLen=r.vbiosImageLen;st.vbiosFnv=n48bootcap::fnv1a(keep,r.vbiosSize);st.vbiosSrc=2u;st.vbios=keep;
     N48LOG("DMUB boot op %u: VBIOS window kept in the boot capture (%u bytes, image %u, fnv %#x)",op,st.vbiosSize,st.vbiosLen,st.vbiosFnv);}
   }
  }
 }
 r.layoutErr=(uint32_t)dcn41_dmub_layout_calc(&fw,r.vbiosSize,&lay);
 if(r.layoutErr)return finish(4);
 r.fbSize=lay.fb_size;for(unsigned i=0;i<9;i++){r.win[i][0]=lay.win[i].base;r.win[i][1]=lay.win[i].top;}
 if(op==2)return finish(0);   // plan: nothing written
 if(!n48dcn::dmubExclusiveBegin())return finish(6);
 struct DmubRelease{~DmubRelease(){n48dcn::dmubExclusiveEnd();}}dmubRelease;
 if(n48dcn::dmubMode()!=n48dmubmode::Replaced)return finish(3);   // D2 must have handed the image over in this boot
 r.stage=4;
 if(!gDmubFb.gpu_va&&!gBringup.gmc.vram_alloc.alloc(lay.fb_size,0x10000u,&gDmubFb))return finish(7);
 r.fbMc=gDmubFb.gpu_va;
 if(gDmubFb.gpu_va<gBringup.gmc.vram_start||gDmubFb.gpu_va-gBringup.gmc.vram_start+lay.fb_size>gBringup.dev->bar0Size)return finish(7);
 r.stage=5;
 DmubIo ctx{gDmubFb.gpu_va-gBringup.gmc.vram_start};
 const dcn41_dmub_io io{&ctx,dmubIoRead,dmubIoWrite,dmubIoDelay,dmubIoGuard,dmubIoCopy,dmubIoZero};
 dcn41_dmub_boot_params p{};p.fb_gpu_base=gDmubFb.gpu_va;p.vbios=vb;p.vbios_size=r.vbiosSize;p.psp_version=0;
 p.stop_timeout_us=1000000u;p.autoload_timeout_us=100000u;
 dcn41_dmub_boot_report rep{};
 const uint64_t t0=dp_snapshot_now_ns();
 r.bootErr=(uint32_t)dcn41_dmub_boot_run(&io,&fw,&lay,&p,&rep);
 r.bootNs=dp_snapshot_now_ns()-t0;
 r.bootStep=rep.step;r.bootWrites=rep.writes;r.bootReads=rep.reads;r.autoloadPolls=rep.autoload_polls;
 r.stopPolls0=rep.stop_polls[0];r.stopPolls1=rep.stop_polls[1];r.wasRunning0=rep.was_running[0];r.wasRunning1=rep.was_running[1];
 r.scratch0Final=rep.scratch0_final;
 dmub_psp_snap(r.after);
 if(r.bootErr)return finish(8);
 // ONE DMUB_CMD__QUERY_FEATURE_CAPS (type 6, ret_status 1, payload 13) at inbox1 offset 0 (CW4 window = mailbox).
 r.stage=6;
 uint32_t cmd[16]={};cmd[0]=6u|(0u<<8)|(1u<<16)|(13u<<24);
 const uint64_t mbOff=ctx.barBase+lay.win[DCN41_DMUB_WIN_MAILBOX].base;
 amdgpu::bar0_memcpy_to_vram(*gBringup.dev,mbOff,cmd,sizeof(cmd));amdgpu::amdgpu_hdp_flush(*gBringup.dev);
 amdgpu::WREG32(*gBringup.dev,0x3696u,64u);   // INBOX1_WPTR
 uint32_t rp=0;unsigned polls=0;
 for(;polls<10000u;polls++){rp=amdgpu::RREG32(*gBringup.dev,0x3697u);if(rp==64u||rp>0x2000u)break;IODelay(10);}
 r.capsRptr=rp;r.capsPolls=polls;
 if(rp!=64u)return finish(9);
 const uint64_t mbVram=gDmubFb.gpu_va-gBringup.gmc.vram_start+lay.win[DCN41_DMUB_WIN_MAILBOX].base;
 r.capsHeaderBack=amdgpu::RVRAM32_via_mm(*gBringup.dev,mbVram);
 for(unsigned i=0;i<4;i++){uint32_t v=amdgpu::RVRAM32_via_mm(*gBringup.dev,mbVram+4u+i*4u);memcpy(r.capsData+i*4u,&v,4);}
 r.stage=7;
 // D4: only now may DMUB users adopt the DAL inbox, and only this one.
 n48dcn::dmubSetMode(n48dmubmode::Dal,gDmubFb.gpu_va+lay.win[DCN41_DMUB_WIN_MAILBOX].base,n48dmubmode::DalRingSize);
 return finish(0);
}

// (S3 resume inside the running driver, step 1) a NORMAL boot fills the same boot capture the S3 witness fills in the
// identify-only boot: the firmware-lit display state (census column "arm"), read once, before the ladder or the display code writes
// anything. The resume after a real S3 re-creates the display from it (dcn/navi48_coldlight.inc); the VBIOS window is kept by the
// DAL start (navi48_dmub_boot, op 1). Read only. Not in the late start (the witness took it in that boot).
void n48_bootcap_normal_boot(Navi48Bringup *drv) {
	auto &st = n48bootcap::gStore;
	if (!drv || !gBringup.dev || !gBringup.dev->rmmio || (st.colValid & 1u) || __atomic_load_n(&gS3LateStart, __ATOMIC_ACQUIRE) != 0u) return;
	uint32_t bad = 0, fnv = 2166136261u;
	for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) {
		const uint32_t dw = n48bootcap::census_dword(i);
		const uint32_t v = ((size_t)dw * 4u + 4u <= gBringup.dev->rmmioSize) ? gBringup.dev->rmmio[dw] : 0xffffffffu;
		st.col[n48bootcap::ColArm][i] = v;
		if (v == 0xffffffffu) bad++;
		for (uint32_t b = 0; b < 4u; b++) fnv = (fnv ^ ((v >> (8u * b)) & 0xffu)) * 16777619u;
	}
	st.colValid |= 1u << n48bootcap::ColArm;
	if (OSData *d = OSData::withBytes(st.col[n48bootcap::ColArm], sizeof st.col[n48bootcap::ColArm])) { drv->setProperty("Navi48,S3DcnArm", d); d->release(); }
	N48LOG("bootcap: normal boot: firmware-lit display state captured before the ladder: %u rows, %u unreadable, fnv 0x%08x (OTG0 control 0x%08x)",
	       n48bootcap::kCensusRows, bad, fnv, gBringup.dev->rmmio[0x34c0u + 0x1b43u]);
}
// The VBIOS window for a DAL firmware start after S3, kept NOW when nobody kept it yet. A boot with one foreign monitor never
// starts this driver's DAL firmware (the firmware's own DMUB serves the display), so navi48_dmub_boot never kept its copy; after a wake
// the firmware's CW3 window is gone and the start would stop at "DAL firmware start". Read only (the same read the start does: CW3's
// base / top / offset registers, then the window through MM_INDEX), twice, compared, validated. true = the store holds a VBIOS.
bool n48_bootcap_keep_vbios() {
	auto &st = n48bootcap::gStore;
	if (st.vbios && st.vbiosSize) return true;
	if (!gBringup.dev || !gBringup.dev->rmmio || !gBringup.gmc.inited) { N48LOG("bootcap: VBIOS window NOT kept: no device / memory controller"); return false; }
	if (__atomic_load_n(&gDmubBootRan, __ATOMIC_ACQUIRE) != 0u) { N48LOG("bootcap: VBIOS window NOT kept: this driver's DAL firmware start ran without keeping one"); return false; }
	const uint32_t cap = n48bootcap::kVbiosMax;
	uint8_t *a = static_cast<uint8_t *>(IOMalloc(cap)), *b = static_cast<uint8_t *>(IOMalloc(cap));
	bool ok = false; uint32_t size = 0, len = 0; const char *why = "no memory";
	for (unsigned k = 0; a && b && k < 3u && !ok; k++) {
		Navi48DmubBootReport ra {}, rb {};
		if (!dmubReadVbios(ra, a, cap) || !dmubReadVbios(rb, b, cap)) { why = "the firmware's CW3 window is not a readable VBIOS image"; continue; }
		if (ra.vbiosSize != rb.vbiosSize || memcmp(a, b, ra.vbiosSize) != 0) { why = "two reads of the window differ"; continue; }
		size = ra.vbiosSize;
		if (!n48bootcap::vbios_valid(a, size, &len)) { why = "the window does not hold a valid VBIOS image"; continue; }
		ok = true;
	}
	if (ok) {
		if (uint8_t *keep = static_cast<uint8_t *>(IOMalloc(size))) {
			memcpy(keep, a, size);
			st.vbiosSize = size; st.vbiosLen = len; st.vbiosFnv = n48bootcap::fnv1a(keep, size); st.vbiosSrc = 3u; st.vbios = keep;
			N48LOG("bootcap: VBIOS window kept for a DAL firmware start after S3 (%u bytes, image %u, fnv %#x; read at the sleep arming)", size, len, st.vbiosFnv);
		} else { ok = false; why = "no memory"; }
	}
	if (!ok) N48LOG("bootcap: VBIOS window NOT kept: %s", why);
	if (a) IOFree(a, cap);
	if (b) IOFree(b, cap);
	return ok;
}
// The census column taken after our ladder and the PSP load, directly before the DAL firmware start: reset column -> this
// one = what the ladder (PSP, SMU, GMC, rings) changed; this one -> the next = the DAL start. Read only; late start only.
void n48_coldlight_before_dal(Navi48Bringup *drv) {
	if (!drv || !gBringup.dev || !gBringup.dev->rmmio) return;
	auto &st = n48bootcap::gStore;
	for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) {
		const uint32_t dw = n48bootcap::census_dword(i);
		st.col[n48bootcap::ColPre][i] = ((size_t)dw * 4u + 4u <= gBringup.dev->rmmioSize) ? gBringup.dev->rmmio[dw] : 0xdeadbeefu;
	}
	st.colValid |= 1u << n48bootcap::ColPre;
	if (OSData *d = OSData::withBytes(st.col[n48bootcap::ColPre], sizeof st.col[n48bootcap::ColPre])) { drv->setProperty("Navi48,S3DcnPre", d); d->release(); }
}
// (S3 step 2, increment 1) what the DMCUB and the display registers say after our DAL firmware start in the late start with
// the cold light, on a DCN no firmware set up in this power cycle. Read only. The DMCUB words at 0 / 10 / 100 / 500 ms (does the
// firmware set hw_power_init_done, SCRATCH0 0x80, by itself?), the hub address translation the command transports use to locate the
// ring, and the third census column (does the firmware's own power init change display registers?). Late start only: a normal boot
// never calls this.
void n48_coldlight_after_dal(Navi48Bringup *drv, uint32_t rc, uint32_t stage) {
	if (!drv || !gBringup.dev || !gBringup.dev->rmmio) return;
	static const uint32_t kWaitMs[4] = { 0u, 10u, 90u, 400u };
	static const char *const kTag[4] = { "cold +0 ms", "cold +10 ms", "cold +100 ms", "cold +500 ms" };
	uint32_t scratch0[4] = {};
	for (unsigned i = 0; i < 4u; i++) {
		if (kWaitMs[i]) IOSleep(kWaitMs[i]);
		Navi48DmubSnap s {}; dmub_psp_snap(s); dmub_psp_log_snap(kTag[i], s); scratch0[i] = s.scratch0;
	}
	auto raw = [](uint32_t dword) -> uint32_t { return ((size_t)dword * 4u + 4u <= gBringup.dev->rmmioSize) ? gBringup.dev->rmmio[dword] : 0xdeadbeefu; };
	const uint32_t fbBase = raw(0x34c0u + 0x475u), fbTop = raw(0x34c0u + 0x476u), fbOff = raw(0x34c0u + 0x477u);
	N48LOG("coldlight: hub address translation DCN_VM_FB_LOCATION_BASE %#x TOP %#x OFFSET %#x; the driver's VRAM base %#llx (base << 24 = %#llx: %s)", fbBase, fbTop, fbOff,
	       (unsigned long long)gBringup.gmc.vram_start, (unsigned long long)((uint64_t)(fbBase & 0xFFFFFFu) << 24), ((uint64_t)(fbBase & 0xFFFFFFu) << 24) == gBringup.gmc.vram_start ? "equal" : "DIFFERENT");
	auto &st = n48bootcap::gStore;
	for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) st.col[n48bootcap::ColDal][i] = raw(n48bootcap::census_dword(i));
	st.colValid |= 1u << n48bootcap::ColDal;
	const uint32_t dWake = (st.colValid & 2u) ? n48bootcap::census_differ(st, n48bootcap::ColWake, n48bootcap::ColDal) : 0xFFFFFFFFu;
	const uint32_t dArm = (st.colValid & 1u) ? n48bootcap::census_differ(st, n48bootcap::ColArm, n48bootcap::ColDal) : 0xFFFFFFFFu;
	if (OSData *d = OSData::withBytes(st.col[n48bootcap::ColDal], sizeof st.col[n48bootcap::ColDal])) { drv->setProperty("Navi48,S3DcnDal", d); d->release(); }
	uint32_t dPre = 0xFFFFFFFFu, dOwn = 0u;      // across the DAL start itself, the boot op's own CW3 rows kept apart
	if (st.colValid & (1u << n48bootcap::ColPre)) {
		dPre = 0u;
		for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) if (st.col[n48bootcap::ColPre][i] != st.col[n48bootcap::ColDal][i]) { if (n48bootcap::census_bootop_row(i)) dOwn++; else dPre++; }
	}
	char note[400];
	snprintf(note, sizeof note, "level %u: DAL start rc %u stage %u; SCRATCH0 at 0/10/100/500 ms %#x %#x %#x %#x; FB location base %#x top %#x; census of %u rows: across the DAL start %u changed (+ %u CW3 rows the boot op wrote); after it %u differ from the reset column, %u from the firmware-lit column",
	         gS3LightLevel, rc, stage, scratch0[0], scratch0[1], scratch0[2], scratch0[3], fbBase, fbTop, n48bootcap::kCensusRows, dPre, dOwn, dWake, dArm);
	drv->setProperty("Navi48,ColdLight", note);
	N48LOG("coldlight: %s", note);
}

// (S3 step 2, cold light level 2) AUX on a DCN no firmware set up in this power cycle. After a power loss the DDC pads are
// back in their reset mode and AUX_CONTROL has lost its enable (census of 26 Nov: 0x01040000 against the firmware's 0x01n40101);
// the DAL firmware start restores the AUX DPHY words but not these. For the main connector's AUX channel and the second one:
// pads to AUX mode (DC_GPIO_DDCn_MASK bit 16, DC_GPIO_AUX_CTRL_5 I2C bit off: the reference driver's ddcPadMode), AUX_CONTROL = the
// word captured at boot, then DPCD 0x000-0x00f and 0x200-0x205 and the EDID base block through the existing AUX engine, compared
// with the EDID the framebuffer driver read at the cold boot. Raw BAR5 access on purpose: the display layer's allowlist is bound
// to the second connector's engine. Late start with the cold light only.
#include "dcn41_aux1.h"
#include "dcn/edidaux.hpp"
namespace {
struct ColdAux { uint32_t delta; dcn41_aux1_io io; dcn41_aux1_state st; };
inline bool cold_dw_ok(uint32_t dw) { return gBringup.dev && gBringup.dev->rmmio && (size_t)dw * 4u + 4u <= gBringup.dev->rmmioSize; }
bool coldAuxRead(void *p, uint32_t off, uint32_t *v) { const uint32_t dw = 0x34c0u + off + static_cast<ColdAux *>(p)->delta; if (!cold_dw_ok(dw)) return false; *v = gBringup.dev->rmmio[dw]; return *v != 0xffffffffu; }
bool coldAuxWrite(void *p, uint32_t off, uint32_t v) { const uint32_t dw = 0x34c0u + off + static_cast<ColdAux *>(p)->delta; if (!cold_dw_ok(dw)) return false; gBringup.dev->rmmio[dw] = v; return true; }
bool coldAuxGuard(void *) { return true; }
void coldAuxDelay(void *, uint32_t us) { if (us >= 1000u) IOSleep((us + 999u) / 1000u); else IODelay(us); }
int coldEdidXfer(void *p, uint8_t action, uint32_t address, const uint8_t *data, uint8_t length, uint8_t *reply, uint8_t capacity, uint8_t *actual) {
	ColdAux &c = *static_cast<ColdAux *>(p); uint8_t wire[20] = {}; size_t bytes = 0; unsigned n = 0;
	if (actual) *actual = 0;
	if (!EdidAux::encodeRequest(action, address, data, length, wire, bytes)) return -1;
	const int code = dcn41_aux1_raw(&c.io, &c.st, wire, (unsigned)bytes, reply, capacity, &n);
	if (actual) *actual = (uint8_t)n;
	return code;
}
void coldEdidDelay(void *, unsigned us) { if (us >= 1000u) IOSleep((us + 999u) / 1000u); else IODelay(us); }
}
void n48_coldlight_aux(Navi48Bringup *drv) {
	if (!drv || !gBringup.dev || !gBringup.dev->rmmio) return;
	auto raw = [](uint32_t dw) -> uint32_t { return cold_dw_ok(dw) ? gBringup.dev->rmmio[dw] : 0xdeadbeefu; };
	auto put = [](uint32_t dw, uint32_t v) { if (cold_dw_ok(dw)) gBringup.dev->rmmio[dw] = v; };
	auto &store = n48bootcap::gStore;
	IOService *pci = drv->getProvider();
	static char all[900]; all[0] = 0; size_t used = 0;      // single flight: the late start runs once
	static const char *const kKey[3] = { "EDID,AUX0", "EDID,AUX1", "EDID,AUX2" };
	for (uint32_t n = 1u; n <= 2u; n++) {      // AUX1 = the main connector on this board, AUX2 = the second DisplayPort connector
		const uint32_t dMask = 0x34c0u + 0x28d0u + 4u * n, dCtrl5 = 0x34c0u + 0x291du, offCtl = 0x16ceu + 0x1cu * (n - 1u), dCtl = 0x34c0u + offCtl;
		const uint32_t mask0 = raw(dMask), ctrl50 = raw(dCtrl5), ctl0 = raw(dCtl);
		uint32_t fwCtl = 0u; bool haveFw = false;
		if (store.colValid & 1u) for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) if (n48bootcap::kCensus[i].seg == 2u && n48bootcap::kCensus[i].off == offCtl) { fwCtl = store.col[n48bootcap::ColArm][i]; haveFw = true; break; }
		if (mask0 != 0xffffffffu && !(mask0 & (1u << 16))) put(dMask, mask0 | (1u << 16));      // AUX pad mode
		if (ctrl50 != 0xffffffffu && (ctrl50 & (1u << (12u + n)))) put(dCtrl5, ctrl50 & ~(1u << (12u + n)));      // not I2C mode
		if (haveFw && fwCtl != 0xffffffffu && ctl0 != fwCtl) put(dCtl, fwCtl);
		IOSleep(2);
		ColdAux c {}; c.delta = 0x1cu * (n - 1u);
		c.io = dcn41_aux1_io{ &c, coldAuxRead, coldAuxWrite, coldAuxGuard, coldAuxDelay };
		uint8_t caps[16] = {}, lane[6] = {}, edid[EdidAux::BlockBytes] = {}, ref[256] = {};
		const int rcCaps = (int)dcn41_aux1_transfer(&c.io, &c.st, true, false, 0x000u, caps, 16u);
		const int rcLane = rcCaps == DCN41_AUX_OK ? (int)dcn41_aux1_transfer(&c.io, &c.st, true, false, 0x200u, lane, 6u) : -1;
		const EdidAux::Transport tio { &c, coldEdidXfer, coldEdidDelay };
		EdidAux::Status es = rcCaps == DCN41_AUX_OK ? EdidAux::readBlock(tio, 0, edid) : EdidAux::Status::Transport;
		if (es == EdidAux::Status::Ok && !EdidAux::baseValid(edid)) es = EdidAux::Status::Header;
		const uint32_t refLen = pci ? nb_framebuffer_edid(pci, kKey[n], ref, sizeof ref) : 0u;
		const bool same = es == EdidAux::Status::Ok && refLen >= EdidAux::BlockBytes && memcmp(edid, ref, EdidAux::BlockBytes) == 0;
		char line[420];
		snprintf(line, sizeof line, "AUX%u: pads DDC%u_MASK %#x -> %#x, AUX_CTRL_5 %#x -> %#x, AUX_CONTROL %#x -> %#x (firmware %#x%s); DPCD rc %d (first error %u, status %#x): rev %02x max rate %02x lanes %02x; 0x200 rc %d: %02x %02x %02x %02x; EDID status %u, %s the framebuffer driver's copy (%u bytes), transfers %u",
		         n, n + 1u, mask0, raw(dMask), ctrl50, raw(dCtrl5), ctl0, raw(dCtl), fwCtl, haveFw ? "" : ": not in the capture", rcCaps, (unsigned)c.st.first_error, c.st.fail_status, caps[0], caps[1], caps[2],
		         rcLane, lane[0], lane[1], lane[2], lane[3], (unsigned)es, same ? "EQUAL to" : refLen ? "DIFFERENT from" : "no reference:", refLen, c.st.transfers);
		N48LOG("coldlight: %s", line);
		if (used + strlen(line) + 3u < sizeof all) { if (used) { all[used++] = ';'; all[used++] = ' '; } memcpy(all + used, line, strlen(line) + 1u); used += strlen(line); }
	}
	drv->setProperty("Navi48,ColdLightAux", all);
}
