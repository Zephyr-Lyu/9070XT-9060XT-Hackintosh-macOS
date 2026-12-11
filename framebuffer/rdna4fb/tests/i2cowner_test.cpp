#include "../src/i2cowner.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <functional>
#include <regex>
#include <string>
#include <vector>
#include <algorithm>
using namespace n48auxowner;
struct Call {uint8_t action;uint32_t address;std::vector<uint8_t> bytes;unsigned length;};
struct Mock {
 uint32_t gate=0,round=0;uint64_t time=0,next=0,serial=0,waited=0;
 bool live=true,power=true,old=false,failStop=false,wanted=true,cancelled=false;
 int code=0;unsigned shortRead=16,latency=10,position=0;
 std::vector<uint8_t> response{0x6e,0x88,2,0,0x10,0,0,0x64,0,0x3d,0xfd};
 std::vector<Call> calls;std::function<void(Mock&,unsigned)> during;
 std::function<void(Mock&)> between;
 const Lease *lease=nullptr;
 static int raw(void*p,uint8_t a,uint32_t addr,const uint8_t*d,uint8_t n,uint8_t*r,uint8_t cap,uint8_t*actual){
  auto&m=*static_cast<Mock*>(p);*actual=0;assert(m.gate&&m.lease);
  if((n||(a&0x40))&&m.lease->revoked())return -2;
  if(!demandAllows(!n&&!(a&0x40),true,m.wanted?160000:60000)){m.cancelled=true;return -2;}
  if(!m.power)return -1;
  Call c{a,addr,{},n};if(d)c.bytes.assign(d,d+n);
  m.calls.push_back(c);m.time+=m.latency;
  if(m.during)m.during(m,static_cast<unsigned>(m.calls.size()));
  if(!n&&!(a&0x40))return m.failStop?2:0;
  if(m.code)return m.code;
  if(a&0x10){*actual=static_cast<uint8_t>(std::min<unsigned>(n,m.shortRead));assert(*actual<=cap);
   for(unsigned i=0;i<*actual;++i)r[i]=m.response[m.position++%m.response.size()];}
  return 0;
 }
 I2cAux::Environment env(){return {{this,raw,[](void*p,unsigned u){static_cast<Mock*>(p)->time+=u;}},
  [](void*p)->uint64_t{return static_cast<Mock*>(p)->time;},[](void*,uint64_t){assert(false);return false;}};}
 static Status call(void*p,const Request&q,Reply&o){
  auto&m=*static_cast<Mock*>(p);o={};if(m.old)return Busy;
  if(!I2cOwner::valid(q)){o.status=Argument;return Ok;}
  if(!q.serial&&m.time<__atomic_load_n(&m.next,__ATOMIC_ACQUIRE)){o.status=Busy;return Ok;}
  Lease lock(m.gate);if(!lock){o.status=Busy;return Ok;}
  if(!continuation(q,m.serial,m.round,m.time,m.next)){o.status=Busy;return Ok;}
  if(!m.live||!m.power||!m.wanted){o.status=NotReady;return Ok;}
  if(!q.serial)++m.serial;
  m.lease=&lock;const bool closed=I2cOwner::execute(m.env(),q,o);m.lease=nullptr;
  o.round=m.round;o.serial=m.serial;if(m.cancelled)o.status=NotReady;
  if(!closed){lock.retain();o.status=NotReady;}
  if(lock.finish(m.time,m.next))o.status=NotReady;
  return Ok;
 }
 I2cOwner::Client client(){return {this,call,[](void*p,uint64_t us){auto&m=*static_cast<Mock*>(p);
  assert(m.gate==0);m.waited+=us;m.time+=us;if(m.between)m.between(m);return m.power;}};}
};
Request identity(){Request q;q.lease=7;q.generation=9;q.aux=0;return q;}
I2cAux::Request vcp(uint8_t*out){static const uint8_t send[]={0x51,0x82,1,0x10,0xac};
 return {1,2,0x6e,0x6f,0,0,0x51,send,out,5,13,30001};}
unsigned tests=0;
template<class F>void test(const char*s,F f){f();printf("ok %u - %s\n",++tests,s);}
int main(){
 uint8_t out[256]{};auto base=vcp(out);
 test("VCP exact bytes, first round zero, STOP before 40 ms delay and after reply",[&]{
  Mock m;I2cAux::Counts c;assert(I2cOwner::route(m.client(),identity(),base,c)==Ok);
  assert(c.sent==5&&c.received==11&&m.waited==40000&&!m.gate&&m.calls.size()==5);
  assert(m.calls[0].address==0x37&&m.calls[0].bytes==std::vector<uint8_t>({0x51,0x82,1,0x10,0xac}));
  assert(m.calls[1].action==0&&m.calls[2].length==2&&m.calls[3].length==9&&m.calls[4].action==0x10);
  assert(std::equal(m.response.begin(),m.response.end(),out));
 });
 test("request during round, old sibling and non-live state never reach AUX",[&]{
  for(unsigned mode=0;mode<4;++mode){Mock m;I2cAux::Counts c;if(mode==0)m.gate=1;if(mode==1)m.old=true;
   if(mode==2)m.live=false;if(mode==3)m.power=false;
   assert(I2cOwner::route(m.client(),identity(),base,c)!=Ok&&m.calls.empty());assert(m.gate==(mode==0?1u:0u));}
 });
 test("phase ABI malformed fields and fallback addresses fail without transfer",[&]{
  Request q=identity();q.sendType=1;q.sendAddress=0x6e;q.sendBytes=5;
  std::vector<Request> bad;auto add=[&](std::function<void(Request&)> f){auto b=q;f(b);bad.push_back(b);};
  add([](Request&r){r.version=2;});add([](Request&r){--r.size;});add([](Request&r){r.reserved=1;});
  add([](Request&r){r.lease=0;});add([](Request&r){r.generation=0;});add([](Request&r){r.aux=3;});
  add([](Request&r){r.sendBytes=257;});add([](Request&r){r.sendSubAddress=256;});
  add([](Request&r){r.attempts=33;});add([](Request&r){r.windowUs=100001;});
  add([](Request&r){r.round=1;});add([](Request&r){r.sendAddress=0x16e;});
  add([](Request&r){r.replyType=1;r.replyAddress=0x16f;r.replyBytes=13;});
  add([](Request&r){r.replyType=1;r.replyAddress=0x6f;r.replyBytes=13;}); // split phase required
  add([](Request&r){r.sendType=4;});
  for(const auto&b:bad){Mock m;Reply o;assert(Mock::call(&m,b,o)==Ok&&o.status==Argument&&m.calls.empty());}
 });
 test("round contention at every write/read/STOP stage closes before gate release",[&]{
  uint8_t bytes[33]{};auto r=base;r.send=bytes;r.sendBytes=33;r.replyBytes=33;r.sendType=3;r.replyType=1;r.delayUs=0;
  for(unsigned at=1;at<=7;++at){Mock m;I2cAux::Counts c;
   m.during=[at](Mock&x,unsigned n){if(n==at)assert(!roundTry(x.gate)&&x.gate==3u);};
   assert(I2cOwner::route(m.client(),identity(),r,c)==NotReady);
   assert(!m.gate&&m.calls.size()<=at+1&&!(m.calls.back().action&0x40)&&!m.calls.back().length);
   assert(m.next==m.time+500000);
  }
 });
 test("round before first primitive revokes lease; round after STOP still records backoff",[&]{
  for(bool early:{true,false}){uint32_t gate=0;uint64_t next=0;Lease l(gate);assert(l);
   if(early){assert(!roundTry(gate)&&gate==3);assert(l.revoked());}
   else assert(!roundTry(gate)&&gate==3);
   assert(l.finish(10,next)&&gate==0&&next==500010);}
 });
 test("mode demand during MOT aborts data but permits STOP, without quarantine",[&]{
  uint8_t bytes[33]{};auto r=base;r.send=bytes;r.sendBytes=33;r.sendType=3;r.replyType=1;r.delayUs=0;
  Mock m;I2cAux::Counts c;m.during=[](Mock&x,unsigned n){if(n==1)x.wanted=false;};
  assert(I2cOwner::route(m.client(),identity(),r,c)==NotReady&&!m.gate&&m.calls.size()==2);
  assert(!m.calls.back().length&&!(m.calls.back().action&0x40));
  auto q=identity();q.reserved=1;assert(!envelope(q)&&envelope(q,true)&&!I2cOwner::valid(q));
 });
 test("round during reply delay, even back to Live160, invalidates continuation",[&]{
  Mock m;I2cAux::Counts c;m.between=[](Mock&x){assert(__atomic_exchange_n(&x.gate,1u,__ATOMIC_ACQ_REL)==0);
   ++x.round;__atomic_store_n(&x.gate,0u,__ATOMIC_RELEASE);};
  assert(I2cOwner::route(m.client(),identity(),base,c)==Busy&&c.sent==5&&!c.received&&m.calls.size()==2);
 });
 test("power epoch change in delay cancels reply without AUX or held lease",[&]{
  Mock m;I2cAux::Counts c;m.between=[](Mock&x){x.power=false;};
  assert(I2cOwner::route(m.client(),identity(),base,c)==NotReady&&m.calls.size()==2&&!m.gate);
 });
 test("power loss mid-chain cannot grant LT when STOP cannot be proved",[&]{
  Mock m;I2cAux::Counts c;m.during=[](Mock&x,unsigned n){if(n==1)x.power=false;};
  assert(I2cOwner::route(m.client(),identity(),base,c)==NotReady&&m.gate!=0);
  assert(!roundTry(m.gate)); // round remains refused
 });
 test("DEFER storms bounded; a failed STOP retains exclusion until reboot",[&]{
  for(bool fail:{false,true}){Mock m;I2cAux::Counts c;m.code=8;m.failStop=fail;
   auto s=I2cOwner::route(m.client(),identity(),base,c);assert(s==(fail?NotReady:Timeout));
   assert(m.calls.size()==(fail?14u:8u)&&m.gate==(fail?2u:0u));
   assert(m.calls[1].action==0x60&&m.calls[1].bytes.empty());}
 });
 test("32 attempts and 100 ms window span BOTH phases, cleanup is bounded",[&]{
  auto r=base;r.replyType=1;r.replyBytes=256;
  {Mock m;m.shortRead=1;I2cAux::Counts c;assert(I2cOwner::route(m.client(),identity(),r,c)==Timeout);
   assert(c.received==29&&m.calls.size()==32&&!m.gate);}
  {Mock m;m.latency=21000;I2cAux::Counts c;assert(I2cOwner::route(m.client(),identity(),r,c)==Timeout);
   assert(m.time-m.waited<=100000+2*21000&&!m.gate);}
 });
 test("normal cooldown rejects application hammering; continuation is permitted",[&]{
  Mock m;I2cAux::Counts c;assert(I2cOwner::route(m.client(),identity(),base,c)==Ok);
  const auto n=m.calls.size();for(unsigned i=0;i<1800;++i)assert(I2cOwner::route(m.client(),identity(),base,c)==Busy);
  assert(m.calls.size()==n&&!m.gate);m.time=m.next;assert(I2cOwner::route(m.client(),identity(),base,c)==Ok);
 });
 test("stale serial, budget expansion and malformed sibling replies are refused",[&]{
  auto q=identity();q.serial=10;assert(!continuation(q,11,0,0,0));q.serial=11;q.round=1;assert(!continuation(q,11,0,0,0));
  for(unsigned kind=0;kind<3;++kind){I2cOwner::Client cl{&kind,[](void*p,const Request&,Reply&o){
   o={};o.status=Ok;switch(*static_cast<unsigned*>(p)){case 0:o.version=2;break;case 1:o.sent=256;break;default:o.attempts=33;}
   return Ok;},[](void*,uint64_t){return true;}};I2cAux::Counts c;assert(I2cOwner::route(cl,identity(),base,c)==Io);}
 });
 test("all 254 real trace requests replayed through production client and phase code",[&]{
  std::ifstream f("ref/trace-asus-quiet1.txt");
  if(!f){std::printf("# skip: the recorded trace ref/trace-asus-quiet1.txt is not in this tree, the replay did not run\n");return;}std::string line;unsigned count=0,accepted=0;
  const std::regex pat(R"(IOI2CSendRequest: sendType (\d+) addr (0x[0-9a-f]+) bytes (\d+) \[([^\]]*)\] \| replyType (\d+) addr (0x[0-9a-f]+) bytes (\d+) \| flags (0x[0-9a-f]+) sub ([0-9a-f]+)/([0-9a-f]+) delay (\d+))");
  while(std::getline(f,line)){std::smatch match;if(!std::regex_search(line,match,pat))continue;++count;
   auto u=[&](unsigned i,int radix=10){return static_cast<uint32_t>(std::stoul(match[i],nullptr,radix));};
   std::vector<uint8_t> send;const std::string data=match[4];for(size_t p=0;p+1<data.size();p+=3)send.push_back(static_cast<uint8_t>(std::stoul(data.substr(p,2),nullptr,16)));
   auto r=base;r.sendType=u(1);r.sendAddress=u(2,16);r.sendBytes=u(3);r.send=send.data();
   r.replyType=u(5);r.replyAddress=u(6,16);r.replyBytes=u(7);r.flags=u(8,16);
   r.sendSubAddress=static_cast<uint8_t>(u(9,16));r.replySubAddress=static_cast<uint8_t>(u(10,16));
   r.delayUs=(std::stoull(match[11])+999)/1000;assert(send.size()==r.sendBytes);
   Mock m;
   const bool caps=send.size()==6&&send[2]==0xf3;
   if(caps){m.response.assign(32,0x20);m.response[0]=0x6e;m.response[1]=0x9d;m.response[2]=0xe3;}
   if(r.replyAddress==0xa1){m.response.resize(128);for(unsigned i=0;i<128;++i)m.response[i]=static_cast<uint8_t>(i);}
   I2cAux::Counts c;auto checked=I2cAux::validate(r);auto result=I2cOwner::route(m.client(),identity(),r,c);
   if(checked==I2cAux::Result::Ok){assert(result==Ok);++accepted;assert(c.sent==r.sendBytes);
    assert(!m.gate&&!(m.calls.back().action&0x40));
    if(r.replyType==2)assert(c.received==(caps?32u:11u));else assert(c.received==r.replyBytes);
   }else assert(result==I2cOwner::status(checked)&&m.calls.empty());
  }
  assert(count==254);printf("trace: %u accepted with mocked replies, %u rejected by unchanged type/address policy\n",accepted,count-accepted);
 });
 printf("%u owner tests passed. Pure mocks; no IOKit or hardware access.\n",tests);
}
