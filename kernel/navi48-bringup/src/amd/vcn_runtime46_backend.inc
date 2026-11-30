// VCN46-BEGIN
// Included in vcn_runtime45.cpp inside n48vcnrt, after its Backend callbacks.
// Only the operation busy holder touches these; allocation records never free.
static amdgpu::VRAMAllocation decodeAreas[6]{};
static ResourceState decodePinned{};
static uint32_t decodeRetained=0,decodeAttempted=0;
static uint64_t decodeAddress[6]={};
static uint8_t tight46[n48vcn46::TightBytes]={};
static uint32_t scratch46[1024]={};
static n48vcn46::Parsed parsed46{};
Code decodeResources(amdgpu::BringupContext&ctx,Report&r){
 struct A {amdgpu::BringupContext&ctx;Code allocate(){return allocate46(ctx,decodeAreas);}} a{ctx};
 const auto c=onceResources(decodePinned,reinterpret_cast<uintptr_t>(&ctx),a);
 uint32_t mask=0;
 for(unsigned i=0;i<6;++i){
  if(decodeAreas[i].size)mask|=1u<<i;
  __atomic_store_n(&decodeAddress[i],decodeAreas[i].gpu_va,__ATOMIC_RELEASE);
 }
 __atomic_store_n(&decodeRetained,mask,__ATOMIC_RELEASE);r.decode.retainedMask=mask;
 return c;
}
static bool mem46(Backend&b,uint64_t mc,uint32_t n){
 if(!n||!current(&b)||mc<b.dev.vramMcBase||!n48psp::span(mc-b.dev.vramMcBase,n,b.dev.bar0Size))return false;
 for(const auto&a:decodeAreas)if(mc>=a.gpu_va&&n48psp::span(mc-a.gpu_va,n,a.size))return true;
 return mc>=areas[1].gpu_va&&n48psp::span(mc-areas[1].gpu_va,n,areas[1].size); // ring only
}
static bool write46(void*p,uint64_t mc,const void*src,uint32_t n){
 auto&b=*static_cast<Backend*>(p);if(!src||!mem46(b,mc,n))return false;
 amdgpu::bar0_memcpy_to_vram(b.dev,mc-b.dev.vramMcBase,src,n);return true;
}
static bool read46(void*p,uint64_t mc,void*dst,uint32_t n){
 auto&b=*static_cast<Backend*>(p);if(!dst||!mem46(b,mc,n))return false;
 auto*out=static_cast<uint8_t*>(dst);
 // BAR0 is the existing uncached CPU aperture. Volatile reads after the HDP
 // flush in run(), no new mapping and no pageable/device-owned CPU pointer.
 for(uint32_t i=0;i<n;++i)out[i]=b.dev.bar0[mc-b.dev.vramMcBase+i];
 return true;
}
static bool kick46(void*p,uint32_t wptr){
 uint32_t a=0;return wptr<=384&&n48vcn::registerAddress(resource.bases[regUVD_RB_WPTR_BASE_IDX],regUVD_RB_WPTR,resource.mmioBytes,a)&&write(p,a,wptr);
}
static bool status46(void*p,uint32_t*out){
 const uint32_t offsets[]={regUVD_STATUS,regUVD_POWER_STATUS,regUVD_VCPU_CNTL,regUVD_RB_RPTR};
 const uint32_t segments[]={regUVD_STATUS_BASE_IDX,regUVD_POWER_STATUS_BASE_IDX,regUVD_VCPU_CNTL_BASE_IDX,regUVD_RB_RPTR_BASE_IDX};
 for(unsigned i=0;i<4;++i){uint32_t a=0;if(!n48vcn::registerAddress(resource.bases[segments[i]],offsets[i],resource.mmioBytes,a)||!read(p,a,&out[i])||out[i]==UINT32_MAX)return false;}
 return true;
}
static uint64_t time46(void*){uint64_t t=0,n=0;clock_get_uptime(&t);absolutetime_to_nanoseconds(t,&n);return n/1000ull;}
static bool work46(void*p,const n48vcn::RingResources&,n48vcn::RingResult&o){
 auto&b=*static_cast<Backend*>(p);
 n48vcn46::Resources r{decodeAreas[0].gpu_va,decodeAreas[1].gpu_va,decodeAreas[2].gpu_va,decodeAreas[3].gpu_va,
  decodeAreas[4].gpu_va,decodeAreas[5].gpu_va,areas[1].gpu_va};
 n48vcn46::IO io{p,current,write46,read46,flush,kick46,status46,delay,time46};
 return n48vcn46::run(r,io,tight46,scratch46,parsed46,b.r.decode,o.wptr);
}
Code decodeTest(amdgpu::BringupContext&ctx,Report&r){
 if(!decodePinned.ready||decodePinned.context!=reinterpret_cast<uintptr_t>(&ctx)||!current(nullptr))return Code::Resources;
 Backend b{*ctx.dev,ctx.psp,r};
 r.decode.parseError=n48vcn46::parse(n48vcn46::Fixture,sizeof n48vcn46::Fixture,parsed46);
 if(r.decode.parseError!=n48vcn46::ParseError::Ok){r.decode.error=n48vcn46::Error::Parse;return Code::DecodeFailed;}
 for(const auto&a:decodeAreas)for(uint64_t off=0;off<a.size;off+=4096)
  if(!write46(&b,a.gpu_va+off,zero,4096))return Code::Resources;
 if(!flush(&b))return Code::Resources;
 resource.ibArea=0;
 n48vcn::RingIO io{&b,power,current,current,unusedRoutes,read,write,shared,mode,words,unusedPublish,flush,delay,table,words,fence};
 io.work=work46;r.test.phase=4;
 r.test.ring=n48vcn::startDpgAndTest(resource,io);r.test.phase=5;
 if(n48psp::poisoned())return Code::PspUncertain;
 if(!r.test.ring.stopped)return Code::StopFailed;
 if(r.test.ring.error!=n48vcn::RingError::Ok||r.decode.error!=n48vcn46::Error::Ok||r.decode.matched!=3)return Code::DecodeFailed;
 r.test.phase=6;return Code::Ok;
}
void cached46(Report&r){
 r.decode.retainedMask=__atomic_load_n(&decodeRetained,__ATOMIC_ACQUIRE);
 for(unsigned i=0;i<6;++i)r.decode.addresses[i]=__atomic_load_n(&decodeAddress[i],__ATOMIC_ACQUIRE);
 r.decode.attempted=__atomic_fetch_or(&decodeAttempted,r.decode.attempted,__ATOMIC_ACQ_REL)|r.decode.attempted;
}
// VCN46-END
