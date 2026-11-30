#include "vcn_firmware.h"
#include "vcn_discovery.h"
#include "vcn_ring.h"
#include "vcn_regs_5_0_0.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>
using namespace n48vcn;
static void put16(std::vector<uint8_t>&b,size_t p,uint16_t v){b[p]=v;b[p+1]=v>>8;}
static void put32(std::vector<uint8_t>&b,size_t p,uint32_t v){put16(b,p,v);put16(b,p+2,v>>16);}
static uint16_t sum(const std::vector<uint8_t>&b,size_t lo,size_t hi){uint16_t s=0;for(size_t i=lo;i<hi;i++)s+=b[i];return s;}
static void checksums(std::vector<uint8_t>&b){put16(b,14,sum(b,64,256));put16(b,8,sum(b,10,b.size()));}
static std::vector<uint8_t> discovery(){
 std::vector<uint8_t>b(512);put32(b,0,0x28211407);put16(b,4,1);put16(b,6,3);put16(b,10,512);
 put16(b,12,64);put16(b,16,192);put32(b,64,0x53445049);put16(b,68,3);put16(b,70,192);
 put16(b,76,1);put16(b,80,144);put16(b,146,2);
 for(unsigned i=0;i<2;i++){size_t p=148+20*i;put16(b,p,12);b[p+2]=i;b[p+3]=3;b[p+4]=5;
  for(unsigned j=0;j<3;j++)put32(b,p+8+4*j,0x1000+0x100*j+0x1000*i);}
 checksums(b);return b;
}
struct Mock {
 std::map<uint32_t,uint32_t> reg;
 unsigned reads=0,writes=0,power=0,routes=0,delay=0,mem=0,flush=0;
 bool accept=true,current=true,profile=true,ready=true,advance=true,published=false,staticPG=false;
 bool registerWptr=false;   // 912
 bool dpg=false,sramOk=true;unsigned sram=0;std::vector<uint32_t> table;   // 913
 std::map<uint64_t,std::vector<uint32_t>> memw;uint32_t lastW=0,fenceVal=0;bool ibAdvance=true;unsigned fenceReads=0;   // 914
 unsigned revokeAt=0;
 // 914: the firmware's part of a job: the slot that ends at `w` carries IB + FENCE; write the fence's sequence number
 void execute(uint32_t w){if(w<=64||!ibAdvance)return;auto it=memw.find(0x3000000+uint64_t(w-64)*4);if(it!=memw.end()&&it->second.size()==64&&it->second[5]==3)fenceVal=it->second[8];}
 uint32_t base=0x1000;
 std::vector<unsigned> events;
 RingIO io(){return {this,
 [](void*p,unsigned i){auto&m=*(Mock*)p;m.power++;m.events.push_back(1);assert(i==0);return m.accept;},
 [](void*p){auto&m=*(Mock*)p;return m.current && (!m.revokeAt||m.writes<m.revokeAt);},
 [](void*p){auto&m=*(Mock*)p;m.events.push_back(5);return m.profile;},
 [](void*p,unsigned i,uint32_t range,uint32_t db,uint32_t trap,uint32_t poison){auto&m=*(Mock*)p;m.routes++;m.events.push_back(2);assert(i==0&&range==0x100&&db==0x102&&trap==119&&poison==160);return true;},
 [](void*p,uint32_t a,uint32_t*v){auto&m=*(Mock*)p;m.reads++;
  if(a==m.base+regUVD_STATUS){*v=m.ready?2:0;return true;}
  if(a==m.base+regUVD_RB_RPTR&&m.published){*v=m.advance?m.lastW:0;return true;}
  if(m.dpg&&a==m.base+regUVD_RB_WPTR&&m.published){*v=m.lastW;return true;}   // 913: the hardware's copy of the doorbell value
  *v=m.reg[a];return true;},
 [](void*p,uint32_t a,uint32_t v){auto&m=*(Mock*)p;m.writes++;m.reg[a]=v;
  if(m.registerWptr&&a==m.base+regUVD_RB_WPTR&&v>=64&&v%64==0){m.published=true;m.lastW=v;m.events.push_back(4);m.execute(v);}   // 912: doorbell-free publication
  if(a==m.base+regUVD_IPX_DLDO_CONFIG&&m.staticPG){
   uint32_t st=0;
   if(v==(2u<<UVD_IPX_DLDO_CONFIG__ONO3_PWR_CONFIG__SHIFT))st=1u<<UVD_IPX_DLDO_STATUS__ONO3_PWR_STATUS__SHIFT;
   if(v==(2u<<UVD_IPX_DLDO_CONFIG__ONO4_PWR_CONFIG__SHIFT))st=1u<<UVD_IPX_DLDO_STATUS__ONO4_PWR_STATUS__SHIFT;
   if(v==(2u<<UVD_IPX_DLDO_CONFIG__ONO5_PWR_CONFIG__SHIFT))st=1u<<UVD_IPX_DLDO_STATUS__ONO5_PWR_STATUS__SHIFT;
   m.reg[m.base+regUVD_IPX_DLDO_STATUS]=st;
  }return true;},
 [](void*p,uint64_t mc,const uint8_t*b,uint32_t n){auto&m=*(Mock*)p;m.mem++;assert(mc==0x20a0000&&n==24&&b[0]==4&&b[16]==1&&b[17]==0);return true;},
 [](void*p,uint64_t mc,uint8_t mode){auto&m=*(Mock*)p;m.mem++;assert(mc==0x20a0000&&(mode==0||mode==1||(m.dpg&&mode==2)));return true;},
 [](void*p,uint64_t mc,const uint32_t*b,uint32_t n){auto&m=*(Mock*)p;m.mem++;m.events.push_back(3);assert(mc==0x3000000&&n==64&&b[0]==1);for(unsigned i=1;i<n;i++)assert(b[i]==0);return true;},
 [](void*p,uint32_t db,uint32_t w){auto&m=*(Mock*)p;m.published=true;m.lastW=w;m.events.push_back(4);assert(db==0x102&&m.flush>=4&&(w==64||(m.dpg&&(w==128||w==192))));m.execute(w);return true;},
 [](void*p){((Mock*)p)->flush++;return true;},
 [](void*p,unsigned us){((Mock*)p)->delay+=us;}
 };}
};
static RingResources resources(){
 RingResources r={};for(auto &b:r.bases)b=0x1000;r.numBases=16;r.mmioBytes=0x100000;
 r.tmr=0x1000000;r.workspace=0x2000000;r.ring=0x3000000;r.cacheBytes=442368;r.ringBytes=2048;
 r.doorbellBaseQword=0x80;r.allocationsPinned=r.tmrQualified=r.mmhubQualified=r.workspaceZeroed=true;return r;
}
int main(int argc,char**argv){
 assert(argc==2);std::ifstream in(argv[1],std::ios::binary);assert(in);
 std::vector<uint8_t>b((std::istreambuf_iterator<char>(in)),{});Firmware f={};
 assert(validate(b.data(),b.size(),f)==FirmwareError::Ok);
 assert(f.fileBytes==440400&&f.headerBytes==32&&f.headerMajor==1&&f.headerMinor==0);
 assert(f.ipMajor==5&&f.ipMinor==0&&f.version==0x0910d021&&f.payloadBytes==440144&&f.payloadOffset==256);
 assert(f.crc==0x40afee75&&f.stagingBytes==442368&&f.cacheBytes==442368);
 printf("real blob: %u bytes, payload %u at %u, CRC %#x, ucode %#x\n",f.fileBytes,f.payloadBytes,f.payloadOffset,f.crc,f.version);
 for(size_t n=0;n<32;n++){assert(validate(b.data(),n,f)!=FirmwareError::Ok);assert(f.fileBytes==0);}
 assert(validate(nullptr,b.size(),f)==FirmwareError::Missing);
 auto corrupt=[&](unsigned pos,uint32_t value,FirmwareError expected){auto c=b;put32(c,pos,value);assert(validate(c.data(),c.size(),f)==expected);assert(f.payloadBytes==0);};
 corrupt(0,UINT32_MAX,FirmwareError::FileSize);corrupt(4,256,FirmwareError::HeaderSize);
 corrupt(8,2,FirmwareError::HeaderVersion);corrupt(8,0x10001,FirmwareError::HeaderVersion);
 corrupt(12,4,FirmwareError::IPVersion);corrupt(20,0,FirmwareError::PayloadRange);
 corrupt(20,UINT32_MAX,FirmwareError::PayloadRange);corrupt(24,UINT32_MAX,FirmwareError::PayloadRange);
 corrupt(24,16,FirmwareError::PayloadRange);corrupt(28,0,FirmwareError::CRC);
 for(size_t p: {size_t(256),size_t(257),b.size()/2,b.size()-1}){auto c=b;c[p]^=1;assert(validate(c.data(),c.size(),f)==FirmwareError::CRC);}
 {auto c=b;c.pop_back();put32(c,0,c.size());put32(c,20,440143);assert(validate(c.data(),c.size(),f)==FirmwareError::Alignment);}
 {auto c=b;c.push_back(0);assert(validate(c.data(),c.size(),f)==FirmwareError::FileSize);}
 assert(!strcmp(firmwareName(5,0,0),"amdgpu/vcn_5_0_0.bin"));
 assert(!strcmp(firmwareName(5,0,0xc1),"amdgpu/vcn_5_0_1.bin"));assert(!firmwareName(5,0,2));assert(!firmwareName(4,0,0));
 assert(firmwareType(0)==13&&firmwareType(1)==58&&!firmwareType(2));
 uint32_t a=0;assert(registerAddress(0x1000,0x123,0x10000,a)&&a==0x1123);
 assert(!registerAddress(UINT32_MAX,1,UINT64_MAX,a));assert(!registerAddress(0x1000,0,0x4000,a));assert(!registerAddress(0,0,UINT64_MAX,a));
 auto d=discovery();Discovery info={};assert(!discover(d.data(),d.size(),info));assert(info.count==2&&info.instance[1].ip.instance==1);
 // Reviewer (909): no HARVEST_INFO table (offset 0) -> Linux harvests nothing: both active.
 assert(info.harvestTable==0&&info.instance[0].harvest==Harvest::Active&&info.instance[1].harvest==Harvest::Active&&!loadEligibility(info));
 info.instance[0].harvest=Harvest::Unknown;assert(!strcmp(loadEligibility(info),"harvest-unknown"));
 for(auto &v:info.instance)v.harvest=Harvest::Active;assert(!loadEligibility(info));
 {// a verified table at byte 300 (136 bytes): DMU entry, VCN instance 1, terminator, then a VCN instance 0 entry that must be ignored
  auto table=[&](std::vector<uint8_t> c,std::initializer_list<std::pair<unsigned,unsigned>> list,bool fix=true){
   put16(c,28,300);put16(c,32,136);put32(c,300,0x56524148);put32(c,304,7);size_t at=308;
   for(auto e:list){put16(c,at,e.first);c[at+2]=e.second;at+=4;}
   if(fix){put16(c,30,sum(c,300,436));put16(c,8,sum(c,10,c.size()));}return c;};
  Discovery h={};auto c=table(d,{{271,0},{12,1},{0,0},{12,0}});assert(!discover(c.data(),c.size(),h));
  assert(h.harvestTable==1&&h.harvestVersion==7&&h.instance[0].harvest==Harvest::Active&&h.instance[1].harvest==Harvest::Harvested&&!loadEligibility(h));
  c=table(d,{{12,0},{12,1}});assert(!discover(c.data(),c.size(),h)&&!strcmp(loadEligibility(h),"all-instances-harvested"));
  c=table(d,{{12,5}});assert(!discover(c.data(),c.size(),h)&&h.instance[0].harvest==Harvest::Active&&h.instance[1].harvest==Harvest::Active);
  {std::vector<uint8_t> f=d;put16(f,28,300);put16(f,32,136);put32(f,300,0x56524148);for(unsigned i=0;i<32;i++){put16(f,308+4*i,40);}
   put16(f,30,sum(f,300,436));put16(f,8,sum(f,10,f.size()));assert(!discover(f.data(),f.size(),h)&&h.harvestTable==1&&!loadEligibility(h));}
  c=table(d,{{12,1}});c[300]^=1;put16(c,30,sum(c,300,436));put16(c,8,sum(c,10,c.size()));assert(!strcmp(discover(c.data(),c.size(),h),"harvest-table-signature"));
  c=table(d,{{12,1}});put16(c,30,uint16_t(sum(c,300,436)+1));put16(c,8,sum(c,10,c.size()));assert(!strcmp(discover(c.data(),c.size(),h),"harvest-table-checksum"));
  c=table(d,{{12,1}});put16(c,28,400);put16(c,8,sum(c,10,c.size()));assert(!strcmp(discover(c.data(),c.size(),h),"harvest-table-range"));
  c=table(d,{{12,1}});put16(c,28,376);put16(c,30,sum(c,376,512));put16(c,8,sum(c,10,c.size()));assert(!strcmp(discover(c.data(),c.size(),h),"harvest-table-signature"));
 }
 info.instance[1].ip.revision=1;assert(!strcmp(loadEligibility(info),"embedded-blob-does-not-match-measured-ip"));
 info.instance[1].ip.revision=0;for(auto &v:info.instance)v.harvest=Harvest::Harvested;assert(!strcmp(loadEligibility(info),"all-instances-harvested"));
 {auto c=d;c[170]=0;checksums(c);assert(!strcmp(discover(c.data(),c.size(),info),"duplicate-instance"));}
 {auto c=d;c[151]=255;checksums(c);assert(discover(c.data(),c.size(),info));}
 {auto c=d;put16(c,68,4);checksums(c);assert(!strcmp(discover(c.data(),c.size(),info),"unsupported-ip-table-version"));}
 for(size_t n=0;n<512;n++)assert(discover(d.data(),n,info));
 {auto c=d;c[170]=2;checksums(c);assert(!discover(c.data(),c.size(),info));info.instance[0].harvest=Harvest::Active;assert(!strcmp(loadEligibility(info),"unsupported-instance-number"));}
 {auto c=d;c[200]^=1;assert(discover(c.data(),c.size(),info));}
 {auto c=d;c[200]^=1;put16(c,8,sum(c,10,c.size()));assert(!strcmp(discover(c.data(),c.size(),info),"ip-table-checksum"));}
 uint32_t packet[64];ringTestPacket(packet);assert(packet[0]==1);for(unsigned i=1;i<64;i++)assert(packet[i]==0);
 uint8_t shared[24];sharedHeader(shared);for(unsigned i=0;i<24;i++)assert(shared[i]==(i==0?4:i==16?1:0));
 {Mock m;auto r=resources();r.mmhubQualified=false;auto o=startAndTest(r,m.io());assert(o.error==RingError::Prerequisite&&!m.power&&!m.writes&&!m.reads);}
 {Mock m;auto r=resources();for(auto &b:r.bases)b=UINT32_MAX;auto o=startAndTest(r,m.io());assert(o.error==RingError::Address&&!m.power&&!m.writes&&!m.reads);}
 {Mock m;auto r=resources();r.workspace=r.tmr;assert(startAndTest(r,m.io()).error==RingError::Address&&!m.power);}
 {Mock m;auto r=resources();r.doorbellBaseQword=UINT32_MAX;assert(startAndTest(r,m.io()).error==RingError::Address&&!m.power);}
 {Mock m;auto r=resources();r.workspaceZeroed=false;assert(startAndTest(r,m.io()).error==RingError::Prerequisite&&!m.power);}
 {Mock m;m.profile=false;auto o=startAndTest(resources(),m.io());assert(o.error==RingError::Owner&&o.bootReady&&!m.published);}
 {Mock m;m.accept=false;auto o=startAndTest(resources(),m.io());assert(o.error==RingError::Owner&&m.power==1&&!m.writes&&!m.reads&&!m.routes);}
 {// 912: no doorbell: DB_CTRL written 0, no routes call, the write pointer goes to UVD_RB_WPTR, publish callback never used
  Mock m;m.registerWptr=true;auto r=resources();r.useDoorbell=false;r.doorbellBaseQword=UINT32_MAX;   // doorbell base ignored when unused? no: still range-checked
  auto o=startAndTest(r,m.io());assert(o.error==RingError::Address);   // the existing range check stays in force
  Mock n;n.registerWptr=true;auto r2=resources();r2.useDoorbell=false;
  auto o2=startAndTest(r2,n.io());
  assert(o2.error==RingError::Ok&&o2.bootReady&&o2.rptrAfter==64&&o2.wptr==64&&!n.routes&&n.reg[n.base+regVCN_RB1_DB_CTRL]==0);
 }
 {Mock m;auto o=startAndTest(resources(),m.io());assert(o.error==RingError::Ok&&o.bootReady&&o.quarantine&&o.rptrBefore==0&&o.rptrAfter==64&&o.wptr==64);assert(m.events==std::vector<unsigned>({1,2,5,3,4}));
  assert(m.reg[m.base+regUVD_VCPU_CACHE_SIZE0]==442368);assert(m.reg[m.base+regUVD_VCPU_NONCACHE_SIZE0]==4096);assert(m.reg[m.base+regUVD_RB_SIZE]==512);}
 {Mock m;m.staticPG=true;auto r=resources();r.staticPG=true;assert(startAndTest(r,m.io()).error==RingError::Ok);}
 {Mock m;m.ready=false;auto o=startAndTest(resources(),m.io());assert(o.error==RingError::BootTimeout&&o.quarantine&&m.delay==1000000&&!m.published);}
 {Mock m;m.advance=false;auto o=startAndTest(resources(),m.io());assert(o.error==RingError::RingTimeout&&o.quarantine&&m.delay==10000&&m.power==1);}
 {Mock m;m.reg[m.base+regUVD_IPX_DLDO_STATUS]=UINT32_MAX-1;auto o=startAndTest(resources(),m.io());assert(o.error==RingError::PowerTimeout&&m.delay==10000&&!m.published);}
 {Mock m;m.revokeAt=3;auto o=startAndTest(resources(),m.io());assert(o.error==RingError::Owner&&m.writes==3&&!m.published);}
 // ---- 913: DPG start through the PSP register table (what Linux runs on this card) ----
 auto dpgResources=[]{auto r=resources();for(auto &b:r.bases)b=0x7e00;r.sram=0x4000000;r.gbAddrConfig=0x8200545;return r;};
 auto dpgIO=[](Mock &m){m.dpg=true;m.base=0x7e00;auto io=m.io();
  io.sramApply=[](void*p,uint64_t mc,const uint32_t*t,uint32_t n){auto&m=*(Mock*)p;m.sram++;m.events.push_back(6);assert(mc==0x4000000&&n==46);m.table.assign(t,t+n);return m.sramOk;};
  return io;};
 {uint32_t t[128];auto r=dpgResources();assert(dpgTable(r,t)==46);
  // video range: internal = register - 0x100 (dword 0x7f00 is internal 0); always-on range: internal = 0xc000 + register
  assert(t[0]==regUVD_VCPU_CNTL-0x100&&t[1]==0x1ff00200);assert(t[2]==regUVD_MASTINT_EN-0x100&&t[3]==0);
  assert(t[4]==regUVD_LMI_CTRL-0x100&&t[5]==0x00307308);
  assert(t[6]==regUVD_LMI_VCPU_CACHE_64BIT_BAR_LOW-0x100&&t[7]==0&&t[9]==0&&t[11]==0&&t[13]==0);   // firmware window: PSP's
  assert(t[12]==regUVD_VCPU_CACHE_SIZE0-0x100);
  assert(t[15]==0&&t[17]==0&&t[19]==0&&t[20]==regUVD_VCPU_CACHE_SIZE1-0x100&&t[21]==0x20000);       // stack: address PSP's, size ours
  assert(t[22]==regUVD_LMI_VCPU_CACHE2_64BIT_BAR_LOW-0x100&&t[23]==0x2020000&&t[25]==0&&t[27]==0&&t[29]==0x80000);
  assert(t[30]==regUVD_LMI_VCPU_NC0_64BIT_BAR_LOW-0x100&&t[31]==0x20a0000&&t[33]==0&&t[35]==0&&t[37]==0x1000);
  assert(t[38]==0xc000+regUVD_GFX10_ADDR_CONFIG&&t[39]==0x8200545);
  assert(t[40]==regUVD_VCPU_CNTL-0x100&&t[41]==0x0ff00200);assert(t[42]==regUVD_LMI_CTRL2-0x100&&t[43]==(0x1fu<<17));
  assert(t[44]==regUVD_MASTINT_EN-0x100&&t[45]==2);
  auto bad=resources();bad.sram=0x4000000;assert(dpgTable(bad,t)==0);}          // bases outside the VCN ranges: no table
 {Mock m;auto io=dpgIO(m);auto o=startDpgAndTest(dpgResources(),io);
  assert(o.error==RingError::Ok&&o.sramApplied&&o.bootReady&&o.stopped&&o.tableDwords==46&&o.rptrBefore==0&&o.rptrAfter==64&&o.wptr==64&&o.waitedUs==0);
  assert(m.events==std::vector<unsigned>({1,2,6,5,3,4}));assert(m.table.size()==46&&m.sram==1&&m.power==1);
  assert(o.powerAfterStart==0x105&&o.powerAfterTest==0x105&&o.powerAfterStop==0x101&&m.reg[m.base+regUVD_POWER_STATUS]==0x101);
  assert(m.reg[m.base+regVCN_RB1_DB_CTRL]==((0x102u<<2)|0x40000000u)&&m.reg[m.base+regUVD_RB_SIZE]==512);
  assert(m.reg[m.base+regUVD_RB_BASE_LO]==0x3000000&&(m.reg[m.base+regVCN_RB_ENABLE]&4)&&o.stopRptr==64&&o.stopWptr==64);
  // nothing of the static path: no tile request, no direct write of a table register
  assert(!m.reg.count(m.base+regUVD_IPX_DLDO_CONFIG)&&!m.reg.count(m.base+regUVD_VCPU_CNTL)&&!m.reg.count(m.base+regUVD_LMI_VCPU_CACHE_64BIT_BAR_LOW));}
 {Mock m;auto io=dpgIO(m);m.sramOk=false;auto o=startDpgAndTest(dpgResources(),io);     // PSP refuses the table: no ring work, the stop still runs
  assert(o.error==RingError::Sram&&!o.sramApplied&&!o.bootReady&&!m.published&&m.power==1&&o.powerAfterStop==0x101&&o.stopped);
  assert(!m.reg.count(m.base+regUVD_RB_BASE_LO));}
 {Mock m;auto io=dpgIO(m);m.advance=false;auto o=startDpgAndTest(dpgResources(),io);    // the read pointer never moves
  assert(o.error==RingError::RingTimeout&&o.waitedUs==500000&&o.sramApplied&&m.published&&!o.stopped&&o.powerAfterStop==0x101);}
 {Mock m;auto io=dpgIO(m);io.sramApply=nullptr;auto o=startDpgAndTest(dpgResources(),io);assert(o.error==RingError::Prerequisite&&!m.power&&!m.writes&&!m.reads);}
 {Mock m;auto io=dpgIO(m);auto r=dpgResources();r.sram=0;assert(startDpgAndTest(r,io).error==RingError::Prerequisite&&!m.power);}
 {Mock m;auto io=dpgIO(m);auto r=dpgResources();r.sram=r.ring;assert(startDpgAndTest(r,io).error==RingError::Address&&!m.power);}
 {Mock m;auto io=dpgIO(m);auto r=resources();r.sram=0x4000000;assert(startDpgAndTest(r,io).error==RingError::Address&&!m.power&&!m.writes);}   // bases not VCN's
 {Mock m;auto io=dpgIO(m);m.accept=false;auto o=startDpgAndTest(dpgResources(),io);assert(o.error==RingError::Owner&&m.power==1&&!m.writes&&!m.reads&&!m.routes&&!m.sram);}
 {Mock m;auto io=dpgIO(m);m.profile=false;auto o=startDpgAndTest(dpgResources(),io);assert(o.error==RingError::Owner&&o.sramApplied&&!m.published&&o.stopped);}
 {Mock m;auto io=dpgIO(m);m.registerWptr=true;auto r=dpgResources();r.useDoorbell=false;auto o=startDpgAndTest(r,io);
  assert(o.error==RingError::Ok&&!m.routes&&m.reg[m.base+regVCN_RB1_DB_CTRL]==0&&o.stopped);}
 // ---- 914: the kernel IB test (decoder create / destroy message, IB + fence per job) ----
 {uint32_t m[14];decoderMessage(false,1,m);const uint32_t c[14]={0x28,0x38,1,0,1,0,1,0x28,0x10,0,7,0,0x780,0x440};assert(!memcmp(m,c,sizeof c));
  decoderMessage(true,1,m);const uint32_t d[14]={0x28,0x18,0,2,1,0,0,0,0,0,0,0,0,0};assert(!memcmp(m,d,sizeof d));
  uint32_t ib[72];assert(testIb(0x123456789000ull,ib)==43);
  assert(ib[0]==0x10&&ib[1]==0x30000002&&ib[3]==39&&ib[4]==0x10&&ib[5]==0x30000001&&ib[6]==3&&ib[7]==156&&ib[8]==140&&ib[9]==1);
  assert(ib[10]==1&&ib[11]==0x1234&&ib[12]==0x56789000);for(unsigned i=13;i<72;i++)assert(ib[i]==0);
  uint32_t sum=0;for(unsigned i=4;i<43;i++)sum+=ib[i];assert(ib[2]==sum);
  uint32_t k[64];ibPacket(k,0,0xa00000000ull+0x2000,43,0xb00000000ull+0x3000,7);
  const uint32_t e[11]={2,0,0x2000,0xa,43,3,0x3000,0xb,7,4,1};assert(!memcmp(k,e,sizeof e));for(unsigned i=11;i<64;i++)assert(k[i]==0);}
 auto ibResources=[&]{auto r=dpgResources();r.ringBytes=4096;r.ibArea=0x5000000;return r;};
 auto ibIO=[&](Mock &m){auto io=dpgIO(m);
  io.memWrite=[](void*p,uint64_t mc,const uint32_t*w,uint32_t n){auto&m=*(Mock*)p;m.memw[mc].assign(w,w+n);return true;};
  io.memRead32=[](void*p,uint64_t mc,uint32_t*v){auto&m=*(Mock*)p;assert(mc==0x5003000);m.fenceReads++;*v=m.fenceVal;return true;};
  return io;};
 {Mock m;auto io=ibIO(m);auto o=startDpgAndTest(ibResources(),io);
  assert(o.error==RingError::Ok&&o.ibTested&&o.ibOk&&o.ibJobs==2&&o.ibFence[0]==1&&o.ibFence[1]==2&&o.wptr==192&&o.stopped&&o.stopRptr==192&&o.stopWptr==192);
  assert(m.memw[0x5002000].size()==72&&m.memw[0x5002000][12]==0x5000000&&m.memw[0x5000000].size()==14&&m.memw[0x5000000][1]==0x18);   // the destroy message was last
  assert(m.memw[0x3000000+256][8]==1&&m.memw[0x3000000+512][8]==2&&m.memw[0x3000000+256][2]==0x5002000&&m.memw[0x3000000+256][6]==0x5003000);
  assert(m.reg[m.base+regUVD_RB_SIZE]==1024);}
 {Mock m;auto io=ibIO(m);m.ibAdvance=false;auto o=startDpgAndTest(ibResources(),io);        // the firmware never writes the fence
  assert(o.error==RingError::IbTimeout&&o.ibTested&&!o.ibOk&&o.ibJobs==1&&o.ibWaitedUs[0]==1000000&&o.wptr==128&&m.fenceReads==10000&&o.powerAfterStop==0x101);}
 {Mock m;auto io=ibIO(m);m.advance=false;auto o=startDpgAndTest(ibResources(),io);assert(o.error==RingError::RingTimeout&&!o.ibTested&&m.memw.empty());}   // no IB test after a failed ring test
 {Mock m;auto io=ibIO(m);io.memRead32=nullptr;assert(startDpgAndTest(ibResources(),io).error==RingError::Prerequisite&&!m.power);}
 {Mock m;auto io=ibIO(m);auto r=ibResources();r.ringBytes=2048;assert(startDpgAndTest(r,io).error==RingError::Prerequisite&&!m.power);}
 {Mock m;auto io=ibIO(m);auto r=ibResources();r.ibArea=r.workspace+0x1000;assert(startDpgAndTest(r,io).error==RingError::Address&&!m.power);}
 {Mock m;auto io=ibIO(m);m.registerWptr=true;auto r=ibResources();r.useDoorbell=false;auto o=startDpgAndTest(r,io);assert(o.error==RingError::Ok&&o.ibOk&&o.wptr==192&&!m.routes);}
 {Mock m;auto io=dpgIO(m);auto o=startDpgAndTest(dpgResources(),io);assert(o.error==RingError::Ok&&!o.ibTested&&m.memw.empty());}   // stage 3 unchanged
 printf("validator corruption, discovery bounds, firmware selection, static start, DPG table / start / stop, decoder IB test, owner denial/revocation, bounded timeout and ring packet tests passed\n");
}
