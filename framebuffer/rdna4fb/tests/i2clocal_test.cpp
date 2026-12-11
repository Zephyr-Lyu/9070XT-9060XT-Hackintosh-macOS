#include "../src/i2clocal.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <functional>
#include <fstream>
#include <regex>
#include <string>
#include <thread>
#include <vector>
using namespace n48auxowner;
struct Local {
 uint32_t gate=0,round=0;
 uint64_t time=0,next=0,serial=0,epoch=7;
 LocalToken token{};
 bool old=false,ready=true,poison=false,dropRelease=false,releaseError=false;
 unsigned calls=0,stops=0,stopDefers=0;int dataCode=0;
 std::atomic<bool> open{false};
 std::function<void(unsigned)> during;
 std::function<void()> between,afterGrant;
 std::vector<unsigned> delays;
 std::vector<uint8_t> response{0x6e,0x88,2,0,0x10,0,0,0x64,0,0x3d,0xfd};
 unsigned position=0;
 struct Wire {uint8_t action;uint32_t address;std::vector<uint8_t> bytes;};
 std::vector<Wire> wire;
 static Status control(void*p,const Request&q,Reply&o){
  auto&m=*static_cast<Local*>(p);o={};assert(localEnvelope(q));
  if(m.old)return Unsupported;
  if(q.reserved==LocalAcquire){
   if(!q.serial&&m.time<m.next){o.status=Busy;return Ok;}
   Lease lease(m.gate);if(!lease){o.status=Busy;return Ok;}
   if(!m.ready||q.epoch!=m.epoch||!continuation(q,m.serial,m.round,m.time,m.next)){
    lease.finish(m.time,m.next);o.status=NotReady;return Ok;
   }
   m.token={++m.serial,q.epoch,q.aux,m.round};m.poison=false;
   o.status=Ok;o.serial=m.serial;o.round=m.round;lease.retain();
   if(m.afterGrant)m.afterGrant();return Ok;
  }
  if(!m.token.matches(q)||m.poison){o.status=NotReady;return Ok;}
  if(q.reserved==LocalPoison){m.poison=true;o.status=NotReady;return Ok;}
  if(q.reserved==LocalRelease){
   assert(!m.open);
   if(m.dropRelease)return NotReady;
   m.token.serial=0;
   o.status=finishLease(m.gate,m.time,m.next)?NotReady:Ok;
   return m.releaseError?NotReady:Ok;
  }
  o.status=(q.reserved==LocalCleanup||__atomic_load_n(&m.gate,__ATOMIC_ACQUIRE)==2)?Ok:NotReady;
  return Ok;
 }
 static int raw(void*p,uint8_t a,uint32_t addr,const uint8_t*data,uint8_t n,uint8_t*r,uint8_t cap,uint8_t*actual){
  auto&m=*static_cast<Local*>(p);*actual=0;
  assert(__atomic_load_n(&m.gate,__ATOMIC_ACQUIRE)>=2);
  Wire w{a,addr,{}};if(data)w.bytes.assign(data,data+n);m.wire.push_back(w);
  const bool stop=!n&&!(a&0x40);++m.calls;m.time+=21000;
  if(m.dataCode==-3)return -3;
  if(!stop)m.open=true;
  if(m.during)m.during(m.calls);
  if(stop){++m.stops;if(m.stops<=m.stopDefers)return 2;m.open=false;return 0;}
  if(m.dataCode)return m.dataCode;
  if(a&0x10){assert(n<=cap);*actual=n;for(unsigned i=0;i<n;++i)r[i]=m.response[m.position++%m.response.size()];}
  return 0;
 }
 I2cLocal::Client client(){return {this,control,[](void*p){return static_cast<Local*>(p)->ready;},
  {{this,raw,[](void*p,unsigned us){auto&m=*static_cast<Local*>(p);m.time+=us;m.delays.push_back(us);}},
   [](void*p)->uint64_t{return static_cast<Local*>(p)->time;},
   [](void*p,uint64_t us){auto&m=*static_cast<Local*>(p);assert(!m.open&&m.gate==0);m.time+=us;
    if(m.between)m.between();return m.ready;}}};}
 Status run(const I2cAux::Request&r,I2cAux::Counts&counts){
  auto c=client();Request q{};q.lease=1;q.generation=1;q.aux=0;q.epoch=epoch;
  // Longer multi-primitive fixtures use cheap primitives unless specifically testing time.
  I2cOwner::Client route{&c,[](void*p,const Request&q,Reply&o){return I2cLocal::phase(*static_cast<I2cLocal::Client*>(p),q,o);},
   [](void*p,uint64_t us){auto&e=static_cast<I2cLocal::Client*>(p)->env;return e.between(e.io.context,us);}};
  return I2cOwner::route(route,q,r,counts);
 }
};
unsigned tests=0;
template<class F>void test(const char*s,F f){f();printf("ok %u - local %s\n",++tests,s);}
int main(){
 uint8_t send[33]{},reply[33]{};I2cAux::Counts counts;
 const I2cAux::Request combined{3,1,0x6e,0x6f,0,0,0,send,reply,33,33,0};
 auto single=combined;single.sendType=1;single.replyType=0;single.replyBytes=0;single.sendBytes=5;
 test("real operation is immediately Busy; missing release waits exactly 300 ms in fake time",[&]{
  uint32_t real=1,observed=0;assert(!roundTry(real,&observed)&&observed==1);
  for(unsigned value:{1u,2u,3u}){uint32_t gate=value;uint64_t time=0;unsigned sleeps=0;
   assert(!roundAcquire(gate,[&]{return time;},[&](unsigned ms){++sleeps;time+=ms*1000;}));
   assert(time==(value==1?0u:300000u)&&sleeps==(value==1?0u:300u));assert(gate==(value==1?1u:3u));}
 });
 test("scheduler overshoot cannot acquire after deadline; second real operation stays immediate",[&]{
  uint32_t gate=2;uint64_t now=0;
  assert(!roundAcquire(gate,[&]{return now;},[&](unsigned){now=301000;gate=0;}));assert(gate==0);
  gate=2;now=0;unsigned sleeps=0;
  assert(!roundAcquire(gate,[&]{return now;},[&](unsigned){++sleeps;now+=1000;gate=1;}));assert(sleeps==1);
 });
 test("waiter enters during every primitive; STOP precedes its acquisition",[&]{
  for(unsigned at=1;at<=7;++at){
   Local m;std::thread waiter;std::atomic<bool> acquired{false},allowExit{false};
   m.during=[&](unsigned n){m.time-=20990; // 10 us deterministic primitives
    if(n!=at)return;
    waiter=std::thread([&]{
     const auto origin=std::chrono::steady_clock::now();
     bool ok=roundAcquire(m.gate,[&]{return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-origin).count());},
      [](unsigned ms){std::this_thread::sleep_for(std::chrono::milliseconds(ms));});
     assert(ok&&!m.open);acquired=true;
     while(!allowExit)std::this_thread::yield();
     __atomic_store_n(&m.gate,0u,__ATOMIC_RELEASE);
    });
    while(__atomic_load_n(&m.gate,__ATOMIC_ACQUIRE)!=3)std::this_thread::yield();
   };
   assert(m.run(combined,counts)==NotReady);
   while(!acquired)std::this_thread::yield();
   assert(!m.open&&m.stops==1&&m.calls<=at+1&&m.next==m.time+500000);
   for(unsigned n=0;n<1800;++n)assert(m.run(single,counts)==Busy);
   allowExit=true;waiter.join();
  }
 });
 test("lease-only ABI rejects malformed mode, version, sizes and data fields",[&]{
  Request q{};q.reserved=LocalAcquire;assert(localEnvelope(q));
  for(unsigned kind=0;kind<8;++kind){auto bad=q;
   switch(kind){case 0:bad.version=2;break;case 1:--bad.size;break;case 2:bad.reserved=7;break;
    case 3:bad.aux=3;break;case 4:bad.sendBytes=1;break;case 5:bad.lease=1;break;
    case 6:bad.round=1;break;case 7:bad.attempts=33;break;}
   assert(!localEnvelope(bad));}
 });
 test("old service never grants or executes; real operation refuses before raw",[&]{
  Local old;old.old=true;assert(old.run(single,counts)==Unsupported&&old.calls==0);
  Local active;active.gate=1;assert(active.run(single,counts)==Busy&&active.calls==0&&active.gate==1);
 });
 test("lease lost, stale token, mismatched epoch/port/round cannot release",[&]{
  Local m;m.dropRelease=true;assert(m.run(single,counts)==NotReady&&m.gate==2&&!m.open);
  Request q{};q.reserved=LocalRelease;q.serial=m.serial;q.epoch=m.epoch;
  for(unsigned kind=0;kind<4;++kind){auto bad=q;if(kind==0)++bad.serial;if(kind==1)++bad.epoch;if(kind==2)++bad.aux;if(kind==3)++bad.round;
   Reply o;assert(Local::control(&m,bad,o)==Ok&&o.status==NotReady&&m.gate==2);}
  uint64_t t=0;assert(!roundAcquire(m.gate,[&]{return t;},[&](unsigned ms){t+=ms*1000;}));assert(t==300000&&m.gate==3);
 });
 test("power epoch after grant releases untouched lease; mid-chain retains; delay cancels",[&]{
  Local early;early.afterGrant=[&]{early.ready=false;++early.epoch;};
  assert(early.run(single,counts)==NotReady&&!early.gate&&!early.calls);
  Local middle;middle.during=[&](unsigned n){if(n==1){middle.ready=false;++middle.epoch;}};
  assert(middle.run(combined,counts)==NotReady&&middle.gate==2&&middle.poison&&middle.calls==1);
  auto split=combined;split.sendType=1;split.sendBytes=5;split.replyBytes=5;split.delayUs=40000;
  Local delayed;delayed.between=[&]{delayed.ready=false;++delayed.epoch;};
  assert(delayed.run(split,counts)==NotReady&&delayed.calls==2&&!delayed.gate);
 });
 test("round in unlocked processing delay invalidates continuation before AUX",[&]{
  auto split=combined;split.sendType=1;split.sendBytes=5;split.replyBytes=5;split.delayUs=40000;
  Local m;m.between=[&]{assert(roundTry(m.gate));++m.round;__atomic_store_n(&m.gate,0u,__ATOMIC_RELEASE);};
  assert(m.run(split,counts)==NotReady&&m.calls==2&&!m.gate);
 });
 test("STOP retries six DEFERs then ACK; seventh DEFER is terminal",[&]{
  for(unsigned defer:{1u,6u,7u}){Local m;m.stopDefers=defer;
   auto result=m.run(single,counts);assert(result==(defer==7?NotReady:Ok));
   assert(m.stops==(defer==7?7u:defer+1)&&m.delays.size()==(defer==7?6u:defer));
   for(auto us:m.delays)assert(us==500);
   assert((m.gate!=0)==(defer==7));}
 });
 test("STOP spends shared budget, including the reserved last attempt",[&]{
  for(unsigned budget:{1u,2u,4u}){Local m;m.stopDefers=6;auto client=m.client();
   Request q{};q.lease=1;q.generation=1;q.epoch=m.epoch;q.sendType=1;q.sendAddress=0x6e;q.sendBytes=5;q.attempts=budget;
   Reply o;assert(I2cLocal::phase(client,q,o)==Ok);assert(m.calls<=budget);
   assert(m.stops==(budget==1?0u:budget-1));assert((m.gate!=0)==(budget>1));}
 });
 test("application busy arbiter returns Busy without release of another owner",[&]{
  Local m;m.dataCode=-3;assert(m.run(single,counts)==Busy&&!m.gate&&!m.open&&m.stops==0);
  assert(applicationEngineFree(0,1,0));
  for(uint32_t arb:{4u,8u,0x10000u,0x1000000u,UINT32_MAX})assert(!applicationEngineFree(arb,1,0));
  assert(!applicationEngineFree(0,0,0)&&!applicationEngineFree(0,1,1));
 });
 test("failed engine release is terminal even if cleanup later ACKs",[&]{
  Local m;m.dataCode=-4;assert(m.run(single,counts)==NotReady&&m.poison&&m.gate==2);
 });
 test("all 254 real trace requests replayed through production client and phase code",[&]{
  std::ifstream f("ref/trace-asus-quiet1.txt");
  if(!f){std::printf("# skip: the recorded trace ref/trace-asus-quiet1.txt is not in this tree, the replay did not run\n");return;}std::string line;unsigned count=0,accepted=0;
  const std::regex pat(R"(IOI2CSendRequest: sendType (\d+) addr (0x[0-9a-f]+) bytes (\d+) \[([^\]]*)\] \| replyType (\d+) addr (0x[0-9a-f]+) bytes (\d+) \| flags (0x[0-9a-f]+) sub ([0-9a-f]+)/([0-9a-f]+) delay (\d+))");
  while(std::getline(f,line)){std::smatch match;if(!std::regex_search(line,match,pat))continue;++count;
   auto u=[&](unsigned i,int radix=10){return static_cast<uint32_t>(std::stoul(match[i],nullptr,radix));};
   std::vector<uint8_t> send;const std::string data=match[4];for(size_t p=0;p+1<data.size();p+=3)send.push_back(static_cast<uint8_t>(std::stoul(data.substr(p,2),nullptr,16)));
   uint8_t out[256]{};auto r=single;r.reply=out;r.sendType=u(1);r.sendAddress=u(2,16);r.sendBytes=u(3);r.send=send.data();
   r.replyType=u(5);r.replyAddress=u(6,16);r.replyBytes=u(7);r.flags=u(8,16);
   r.sendSubAddress=static_cast<uint8_t>(u(9,16));r.replySubAddress=static_cast<uint8_t>(u(10,16));
   r.delayUs=(std::stoull(match[11])+999)/1000;assert(send.size()==r.sendBytes);
   Local m;m.during=[&](unsigned){m.time-=20990;};
   const bool caps=send.size()==6&&send[2]==0xf3;
   if(caps){m.response.assign(32,0x20);m.response[0]=0x6e;m.response[1]=0x9d;m.response[2]=0xe3;}
   if(r.replyAddress==0xa1){m.response.resize(128);for(unsigned i=0;i<128;++i)m.response[i]=static_cast<uint8_t>(i);}
   I2cAux::Counts c;auto checked=I2cAux::validate(r);auto result=m.run(r,c);
   if(checked==I2cAux::Result::Ok){assert(result==Ok);++accepted;assert(c.sent==r.sendBytes);
    assert(!m.gate&&!(m.wire.back().action&0x40));
    if(!r.flags&&r.sendBytes&&r.sendBytes<=16){assert(m.wire[0].address==r.sendAddress/2&&m.wire[0].bytes==send);}
    if(r.replyType==2)assert(c.received==(caps?32u:11u));else assert(c.received==r.replyBytes);
   }else assert(result==I2cOwner::status(checked)&&!m.calls);
  }
  assert(count==254);printf("trace: %u accepted with mocked replies, %u rejected by unchanged type/address policy\n",accepted,count-accepted);
 });
 printf("%u local lease tests passed; pure mocks only.\n",tests);
}
