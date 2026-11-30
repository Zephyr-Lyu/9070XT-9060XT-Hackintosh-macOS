// clang++ -std=c++17 -Wall -Wextra -Werror tests/i2caux_test.cpp -o build/i2caux_test
#include "../src/i2caux.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
#include <functional>
#include <algorithm>
using namespace I2cAux;
struct Call { uint8_t action; uint32_t address; uint8_t length; std::vector<uint8_t> data; };
struct Fake {
    std::vector<Call> calls;
    std::vector<uint8_t> response{0x6e,0x88,0x02,0,0x10,0,0,100,0,50,0};
    std::function<int(const Call &)> fault;
    uint64_t clock=0,latency=0,waited=0;
    unsigned delays=0,position=0,maxRead=16;
    bool alive=true;
    static int transfer(void *p,uint8_t a,uint32_t addr,const uint8_t *data,uint8_t n,
                        uint8_t *reply,uint8_t cap,uint8_t *actual) {
        auto &f=*static_cast<Fake *>(p);
        f.clock+=f.latency;
        Call c{a,addr,n,{}};
        if(data) c.data.assign(data,data+n);
        f.calls.push_back(c);*actual=0;
        if(f.fault) { int code=f.fault(c);if(code) return code; }
        if((a&0x10) && n) {
            unsigned count=std::min<unsigned>(n,f.maxRead);
            assert(count<=cap);
            for(unsigned i=0;i<count;++i) reply[i]=f.response[f.position++%f.response.size()];
            *actual=count;
        }
        return 0;
    }
    Environment env() {
        return {{this,transfer,[](void *p,unsigned us){auto &f=*static_cast<Fake *>(p);f.clock+=us;++f.delays;}},
            [](void *p)->uint64_t{return static_cast<Fake *>(p)->clock;},
            [](void *p,uint64_t us){auto &f=*static_cast<Fake *>(p);f.clock+=us;f.waited+=us;return f.alive;}};
    }
};
unsigned tests=0;
template<class F> void test(const char *name,F f){f();++tests;std::printf("ok %u - %s\n",tests,name);}
int main() {
    const uint8_t getVcp[]={0x51,0x82,0x01,0x10,0xac};
    uint8_t reply[256]={};
    Request base{Simple,Simple,0x6e,0x6f,0,0,0,getVcp,reply,5,11,40000};
    test("VCP brightness wire sequence, STOP and processing delay",[&]{
        Fake f;Counts n;assert(execute(f.env(),base,n)==Result::Ok);
        assert(n.sent==5 && n.received==11 && f.waited==40000 && f.calls.size()==4);
        assert(f.calls[0].action==0x40 && f.calls[0].address==0x37 && f.calls[0].data==std::vector<uint8_t>(getVcp,getVcp+5));
        assert(f.calls[1].action==0 && f.calls[1].length==0);
        assert(f.calls[2].action==0x50 && f.calls[2].address==0x37 && f.calls[2].length==11);
        assert(f.calls[3].action==0x10 && f.calls[3].length==0);
        uint8_t checksum=0x6e;for(auto b:getVcp)checksum^=b;assert(!checksum);
    });
    test("I2C DEFER polls write status without replaying VCP command",[&]{
        Fake f;f.fault=[&](const Call &){return f.calls.size()==1?8:0;};Counts n;
        assert(execute(f.env(),base,n)==Result::Ok);
        assert(f.calls[1].action==0x60 && f.calls[1].length==5 && f.calls[1].data.empty() && f.delays==1);
    });
    test("AUX DEFER retries original bytes, read DEFER retries read",[&]{
        Fake f;unsigned writes=0,reads=0;
        f.fault=[&](const Call &c){if(c.action==0x40 && !writes++)return 2;if(c.action==0x50 && !reads++)return 8;return 0;};Counts n;
        assert(execute(f.env(),base,n)==Result::Ok && f.delays==2);
        assert(f.calls[0].data==f.calls[1].data);
    });
    test("NACK fails promptly, never replays a possibly accepted command",[&]{
        for(int code:{1,4}) {Fake f;f.fault=[&](const Call &c){return c.length?code:0;};Counts n;
            assert(execute(f.env(),base,n)==Result::NoDevice && n.sent==0 && n.received==0);
            assert(f.calls.size()==2 && !f.calls.back().length && !f.delays);}
    });
    test("DEFER exhaustion and bounded STOP",[&]{
        Fake f;f.fault=[](const Call &){return 2;};Counts n;
        assert(execute(f.env(),base,n)==Result::Timeout);
        assert(f.calls.size()==2*EdidAux::Attempts && f.delays==12 && f.waited==0);
    });
    test("16-byte chunks and combined repeated START without intervening STOP",[&]{
        uint8_t send[33]={};Fake f;Counts n;auto r=base;r.send=send;r.sendBytes=33;r.replyBytes=33;r.sendType=Combined;r.delayUs=0;
        assert(execute(f.env(),r,n)==Result::Ok && n.sent==33 && n.received==33);
        assert(f.calls.size()==7 && f.waited==0);
        for(unsigned i=0;i<6;++i)assert(f.calls[i].length==(i%3==2?1:16) && (f.calls[i].action&0x40));
        assert(f.calls.back().action==0x10 && !f.calls.back().length);
    });
    test("short ACK advances read pointer and total budget bounds tiny progress",[&]{
        Fake f;Counts n;f.maxRead=1;auto r=base;r.replyBytes=256;
        assert(execute(f.env(),r,n)==Result::Timeout && n.received<256);
        assert(f.calls.size()<=34 && !f.calls.back().length);
    });
    test("zero progress is an error with STOP",[&]{
        Fake f;Counts n;f.maxRead=0;assert(execute(f.env(),base,n)==Result::Io && n.received==0);
        assert(!f.calls.back().length);
    });
    test("elapsed transfer window bounds slow hardware independently of count",[&]{
        Fake f;Counts n;f.latency=21000;auto r=base;r.replyBytes=256;
        assert(execute(f.env(),r,n)==Result::Timeout);
        assert(f.clock<=TransferWindowUs+2*21000+40000 && !f.calls.back().length);
    });
    test("power or ownership change during reply delay cancels before read",[&]{
        Fake f;Counts n;f.alive=false;
        assert(execute(f.env(),base,n)==Result::Aborted && n.sent==5 && n.received==0 && f.calls.size()==2);
    });
    test("DDC embedded length, including null reply, never overruns capacity",[&]{
        Fake f;Counts n;auto r=base;r.replyType=DdcReply;
        assert(execute(f.env(),r,n)==Result::Ok && n.received==11);
        assert(f.calls[2].length==2 && f.calls[3].length==9);
        Fake small;small.response[1]=0xff;assert(execute(small.env(),r,n)==Result::Io && n.received==2);
        Fake nullReply;nullReply.response[1]=0x80;assert(execute(nullReply.env(),r,n)==Result::Ok && n.received==3);
    });
    test("STOP failure prevents reply and returns an error",[&]{
        Fake f;Counts n;f.fault=[](const Call &c){return c.length?0:4;};
        assert(execute(f.env(),base,n)==Result::Io && n.sent==5 && !n.received && f.calls.size()==2);
    });
    test("EDID offset and segment use 0x50 and 0x30 AUX addresses",[&]{
        uint8_t offset=128;auto r=base;r.send=&offset;r.sendBytes=1;r.sendAddress=0xa0;r.replyAddress=0xa1;r.sendType=Combined;r.replyBytes=128;r.delayUs=0;
        Fake f;Counts n;assert(execute(f.env(),r,n)==Result::Ok && f.calls[0].address==0x50 && f.calls[1].address==0x50);
        r.sendAddress=0x60;r.replyType=None;r.replyBytes=0;r.sendType=Simple;
        Fake segment;assert(execute(segment.env(),r,n)==Result::Ok && segment.calls[0].address==0x30);
    });
    test("combined subaddress read emits preamble with MOT",[&]{
        auto r=base;r.sendType=None;r.sendBytes=0;r.replyType=Combined;r.flags=SubAddress;r.replySubAddress=0x10;r.delayUs=0;
        Fake f;Counts n;assert(execute(f.env(),r,n)==Result::Ok && !n.sent && n.received==11);
        assert(f.calls[0].data==std::vector<uint8_t>({0x10}) && f.calls[0].action==0x40 && f.calls[1].action==0x50);
    });
    test("validation rejects malformed requests before any AUX access",[&]{
        std::vector<Request> bad;
        auto add=[&](std::function<void(Request &)> change){auto r=base;change(r);bad.push_back(r);};
        add([](Request &r){r.sendType=4;});add([](Request &r){r.replyType=UINT32_MAX;});
        add([](Request &r){r.flags=1;});add([](Request &r){r.sendBytes=257;});add([](Request &r){r.replyBytes=UINT32_MAX;});
        add([](Request &r){r.send=nullptr;});add([](Request &r){r.reply=nullptr;});
        add([](Request &r){r.sendType=None;});add([](Request &r){r.replyType=None;});
        add([](Request &r){r.sendAddress=0x37;});add([](Request &r){r.replyAddress=0x6e;});
        add([](Request &r){r.sendAddress=0x100;});add([](Request &r){r.replyAddress=0x101;});
        add([](Request &r){r.delayUs=MaxDelayUs+1;});add([](Request &r){r.delayUs=UINT64_MAX;});
        add([](Request &r){r.sendType=Combined;});add([](Request &r){r.replyBytes=0;});
        add([](Request &r){r.replyType=DdcReply;r.replyBytes=2;});
        add([](Request &r){r.reservedZero=false;});
        add([](Request &r){r.send=reinterpret_cast<const uint8_t *>(UINTPTR_MAX-2);});
        for(auto r:bad) {Fake f;Counts n;assert(execute(f.env(),r,n)!=Result::Ok && f.calls.empty() && !n.sent && !n.received);}
    });
    test("default DDC wait and maximum accepted wait",[&]{
        for(uint64_t delay:{uint64_t(0),MaxDelayUs}) {auto r=base;r.delayUs=delay;Fake f;Counts n;
            assert(execute(f.env(),r,n)==Result::Ok && f.waited==(delay?delay:40000));}
    });
    test("reply NACK preserves sent count and closes the read chain",[&]{
        Fake f;Counts n;f.fault=[](const Call &c){return c.action==0x50?4:0;};
        assert(execute(f.env(),base,n)==Result::NoDevice && n.sent==5 && !n.received);
        assert(f.calls.back().action==0x10 && !f.calls.back().length);
    });
    test("read-only and empty requests do not introduce a write or delay",[&]{
        auto r=base;r.sendType=None;r.sendBytes=0;Fake f;Counts n;
        assert(execute(f.env(),r,n)==Result::Ok && !n.sent && n.received==11 && !f.waited && f.calls.size()==2);
        r.replyType=None;r.replyBytes=0;Fake empty;
        assert(execute(empty.env(),r,n)==Result::Ok && empty.calls.empty());
    });
    test("write-only address probe has a bounded close",[&]{
        auto r=base;r.sendBytes=0;r.replyType=None;r.replyBytes=0;Fake f;Counts n;
        assert(execute(f.env(),r,n)==Result::Ok && f.calls.size()==2);
        assert(f.calls[0].action==0x40 && !f.calls[0].length && f.calls[1].action==0 && !f.calls[1].length);
    });
    std::printf("%u I2C model tests passed. No GPU access.\n",tests);
}
