// Pure transport mocks only: no IOKit, MMIO, or live display access.
#include "../src/dpcdrecheck.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <functional>
#include <vector>
using namespace DpcdRecheck;

struct Call { uint8_t action; uint32_t address; uint8_t size; };
struct Fake {
    std::array<uint8_t,128> edid{};
    uint8_t offset=0;
    unsigned delays=0,nativeCalls=0;
    std::vector<Call> calls;
    std::function<int(const Call&,uint8_t*,uint8_t*)> fault;
    Fake() {
        for(unsigned i=1;i<7;++i)edid[i]=255;
        edid[8]=6;edid[9]=0xb3;edid[18]=1;edid[19]=4;fix();
    }
    void fix() {
        edid[127]=0;unsigned sum=0;for(auto b:edid)sum+=b;
        edid[127]=static_cast<uint8_t>(-sum);
    }
    static int transfer(void *opaque,uint8_t action,uint32_t address,const uint8_t *data,
                        uint8_t size,uint8_t *reply,uint8_t capacity,uint8_t *actual) {
        auto &f=*static_cast<Fake*>(opaque);
        Call c{action,address,size};f.calls.push_back(c);*actual=0;
        if(action==0x90) {
            ++f.nativeCalls;
            assert(!data && size && size<=16 && capacity==size);
            uint8_t wire[20];size_t count=0;
            assert(EdidAux::encodeRequest(action,address,nullptr,size,wire,count));
            assert(count==4 && wire[0]==(0x90|(address>>16)) && wire[3]==size-1);
        }
        if(f.fault) {int code=f.fault(c,reply,actual);if(code!=-99)return code;}
        if(action==0x90) {
            for(unsigned i=0;i<size;++i)reply[i]=static_cast<uint8_t>(address+i);
            *actual=size;return 0;
        }
        // I2C offset+MOT+STOP are permitted only by the final EDID identity read.
        if(action==0x40) {assert(address==0x50 && size==1 && data);f.offset=data[0];return 0;}
        if(action==0x50) {
            assert(address==0x50 && !data && size && capacity>=size);
            for(unsigned i=0;i<size;++i)reply[i]=f.edid[f.offset++];
            *actual=size;return 0;
        }
        assert(action==0x10 && address==0x50 && !size);return 0;
    }
    static void delay(void *opaque,unsigned us) {assert(us==500);++static_cast<Fake*>(opaque)->delays;}
    EdidAux::Transport io() {return {this,transfer,delay};}
};
unsigned tests=0;
void test(const char *name,const std::function<void()> &body) {body();++tests;std::printf("PASS %s\n",name);}
void plan(const Snapshot &s) {
    assert(s.readCount==ReadCount);
    for(unsigned r=0;r<ReadCount;++r) {
        const auto &read=s.reads[r];
        assert(read.address==Requests[r].address && read.requested==Requests[r].length);
        assert(read.attemptCount>=1 && read.attemptCount<=DpcdAux::Attempts);
        for(unsigned a=0;a<read.attemptCount;++a) {
            const auto &attempt=read.attempts[a];
            assert(attempt.dataBytes==std::min(attempt.actual,read.requested));
            assert(attempt.dataBytes<=16);
            for(unsigned b=attempt.dataBytes;b<16;++b)assert(attempt.data[b]==0);
        }
    }
}
int main() {
    test("nine interleaved fixed reads precede final identity check",[]{
        Fake f;Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        assert(s.identity==Identity::Matched && f.nativeCalls==9 && f.calls.size()==19 && !f.delays);
        for(unsigned r=0;r<ReadCount;++r) {
            assert(f.calls[r].action==0x90 && f.calls[r].address==Requests[r].address && f.calls[r].size==Requests[r].length);
            assert(s.reads[r].status==DpcdAux::Status::Ok && s.reads[r].attemptCount==1);
        }
        assert(f.calls[9].action==0x40 && f.calls.back().action==0x10);
        assert(std::equal(s.edidBase,s.edidBase+128,f.edid.begin()));
        assert(std::equal(s.edidAfter,s.edidAfter+128,f.edid.begin()));
    });
    test("stable ff and zero replies are raw evidence without capability promotion",[]{
        for(uint8_t value:{uint8_t(0),uint8_t(255)}) {Fake f;
            f.fault=[value](const Call &c,uint8_t *p,uint8_t *n){
                if(c.action!=0x90)return -99;std::fill(p,p+c.size,value);*n=c.size;return 0;};
            Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
            for(const auto &r:s.reads){assert(r.status==DpcdAux::Status::Ok);for(unsigned b=0;b<r.requested;++b)assert(r.attempts[0].data[b]==value);}
        }
    });
    test("scalar and block disagreement is retained in sequence",[]{
        Fake f;f.fault=[](const Call &c,uint8_t *p,uint8_t *n){
            if(c.action!=0x90)return -99;std::fill(p,p+c.size,c.size==1?0xff:0x11);*n=c.size;return 0;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        assert(s.reads[1].attempts[0].data[0]==255 && s.reads[0].attempts[0].data[6]==0x11);
        assert(s.reads[2].attempts[0].data[0]==255 && s.reads[3].attempts[0].data[0]==0x11);
    });
    test("repeated same-size disagreement is retained",[]{
        Fake f;f.fault=[&](const Call &c,uint8_t *p,uint8_t *n){
            if(c.action!=0x90)return -99;std::fill(p,p+c.size,static_cast<uint8_t>(f.nativeCalls));*n=c.size;return 0;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        assert(s.reads[0].attempts[0].data[0]==1 && s.reads[5].attempts[0].data[0]==6);
    });
    test("one failed native read does not skip remaining reads or final identity",[]{
        Fake f;f.fault=[&](const Call &c,uint8_t*,uint8_t*){return c.action==0x90 && f.nativeCalls==1?-1:-99;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        assert(s.reads[0].status==DpcdAux::Status::Transport && s.reads[0].attempts[0].replyCode==-1);
        assert(static_cast<uint32_t>(s.reads[0].attempts[0].replyCode)==0xffffffffu);
        assert(s.reads[8].status==DpcdAux::Status::Ok && s.identity==Identity::Matched && f.nativeCalls==9);
    });
    test("all non-DEFER failures terminate their read without retry",[]{
        for(int code:{-1,1,3,4,8,10,15}) {Fake f;f.fault=[code](const Call &c,uint8_t*,uint8_t*){return c.action==0x90?code:-99;};
            Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
            for(const auto &r:s.reads)assert(r.status==DpcdAux::Status::Transport && r.attemptCount==1 && r.attempts[0].replyCode==code);
            assert(f.nativeCalls==9 && !f.delays && s.identity==Identity::Matched);
        }
    });
    test("short ACK bytes and reported counts remain diagnostic",[]{
        for(uint8_t actual:{uint8_t(0),uint8_t(1),uint8_t(15)}) {Fake f;
            f.fault=[actual](const Call &c,uint8_t *p,uint8_t *n){
                if(c.action!=0x90 || c.size!=16)return -99;std::fill(p,p+c.size,0xa5);*n=actual;return 0;};
            Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
            for(const auto &r:s.reads)if(r.requested==16) {
                assert(r.status==DpcdAux::Status::ReplyShape && r.attempts[0].actual==actual && r.attempts[0].dataBytes==actual);
                for(unsigned b=0;b<actual;++b)assert(r.attempts[0].data[b]==0xa5);
            }
        }
    });
    test("overlength ACK counts cannot overrun trace arrays",[]{
        for(uint8_t actual:{uint8_t(17),uint8_t(255)}) {Fake f;
            f.fault=[actual](const Call &c,uint8_t *p,uint8_t *n){
                if(c.action!=0x90)return -99;std::fill(p,p+c.size,0x5a);*n=actual;return 0;};
            Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
            for(const auto &r:s.reads)assert(r.status==DpcdAux::Status::ReplyShape && r.attempts[0].actual==actual && r.attempts[0].dataBytes==r.requested);
        }
    });
    test("transport-error payload is retained within actual-count bounds",[]{
        Fake f;f.fault=[](const Call &c,uint8_t *p,uint8_t *n){
            if(c.action!=0x90)return -99;std::fill(p,p+c.size,0xa3);*n=1;return -1;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        for(const auto &r:s.reads)assert(r.status==DpcdAux::Status::Transport && r.attempts[0].dataBytes==1 && r.attempts[0].data[0]==0xa3);
    });
    test("DEFER followed by ACK captures each response without stale payload",[]{
        Fake f;unsigned attempt=0;
        f.fault=[&](const Call &c,uint8_t *p,uint8_t *n){
            if(c.action!=0x90 || attempt++>=2)return -99;std::fill(p,p+c.size,0xee);*n=0;return 2;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        const auto &r=s.reads[0];assert(r.attemptCount==3 && r.status==DpcdAux::Status::Ok && f.delays==2);
        assert(r.attempts[0].replyCode==2 && !r.attempts[0].dataBytes && r.attempts[2].replyCode==0 && r.attempts[2].data[0]==0x60);
        assert(f.calls[0].address==f.calls[1].address && f.calls[1].address==f.calls[2].address);
    });
    test("ACK on seventh attempt is accepted",[]{
        Fake f;f.fault=[&](const Call &c,uint8_t*,uint8_t*){return c.action==0x90 && f.nativeCalls<=6?2:-99;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        assert(s.reads[0].attemptCount==7 && s.reads[0].status==DpcdAux::Status::Ok && f.delays==6);
    });
    test("nine exhausted DEFER reads have exactly 63 attempts and 54 delays",[]{
        Fake f;f.fault=[](const Call &c,uint8_t*,uint8_t*){return c.action==0x90?2:-99;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        assert(f.nativeCalls==63 && f.delays==54 && s.identity==Identity::Matched);
        for(const auto &r:s.reads)assert(r.status==DpcdAux::Status::DeferLimit && r.attemptCount==7);
    });
    test("DEFER carrying data is malformed and not retried",[]{
        Fake f;f.fault=[](const Call &c,uint8_t *p,uint8_t *n){if(c.action!=0x90)return -99;p[0]=0xdd;*n=1;return 2;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);
        for(const auto &r:s.reads)assert(r.status==DpcdAux::Status::ReplyShape && r.attemptCount==1 && r.attempts[0].data[0]==0xdd);
        assert(f.nativeCalls==9 && !f.delays);
    });
    test("changed valid EDID is recorded without suppressing read traces",[]{
        Fake f;auto base=f.edid;f.edid[10]=7;f.fix();Snapshot s{};
        assert(collect(f.io(),base.data(),s));plan(s);assert(s.identity==Identity::Changed);
        assert(std::equal(s.edidBase,s.edidBase+128,base.begin()) && std::equal(s.edidAfter,s.edidAfter+128,f.edid.begin()));
    });
    test("failed identity read keeps all nine traces and zero EDIDAfter",[]{
        Fake f;f.fault=[](const Call &c,uint8_t*,uint8_t*){return c.action==0x50?-1:-99;};
        Snapshot s{};assert(collect(f.io(),f.edid.data(),s));plan(s);assert(s.identity==Identity::ReadFailed);
        assert(std::all_of(s.edidAfter,s.edidAfter+128,[](uint8_t b){return b==0;}));
    });
    test("identity checksum failure rejects partial EDID",[]{
        Fake f;auto base=f.edid;f.edid[10]^=1;Snapshot s{};
        assert(collect(f.io(),base.data(),s));plan(s);assert(s.identity==Identity::ReadFailed);
        assert(std::all_of(s.edidAfter,s.edidAfter+128,[](uint8_t b){return b==0;}));
    });
    test("checksum-valid invalid identity header is not matched",[]{
        Fake f;auto base=f.edid;f.edid[0]=1;f.fix();Snapshot s{};
        assert(collect(f.io(),base.data(),s));plan(s);assert(s.identity==Identity::ReadFailed && s.edidAfter[0]==1);
    });
    test("invalid or absent input base performs no I/O and clears old trace",[]{
        for(unsigned invalid=0;invalid<3;++invalid) {Fake f;auto base=f.edid;
            if(invalid==1)base[10]^=1;if(invalid==2){base[0]=1;base[127]-=1;}
            Snapshot s{};s.readCount=9;s.reads[0].attemptCount=7;s.edidAfter[0]=255;
            assert(!collect(f.io(),invalid?base.data():nullptr,s));
            assert(s.identity==Identity::InvalidBase && !s.readCount && !s.reads[0].attemptCount && !s.edidAfter[0] && f.calls.empty());
        }
    });
    test("input alias of previous snapshot base remains supported",[]{
        Fake f;Snapshot s{};std::copy(f.edid.begin(),f.edid.end(),s.edidBase);
        assert(collect(f.io(),s.edidBase,s));plan(s);assert(s.identity==Identity::Matched);
    });
    test("missing transport records bounded failures without dereferencing null",[]{
        Fake f;Snapshot s{};auto io=f.io();io.transfer=nullptr;
        assert(collect(io,f.edid.data(),s));plan(s);assert(s.identity==Identity::ReadFailed && f.calls.empty());
        for(const auto &r:s.reads)assert(r.status==DpcdAux::Status::Transport && r.attemptCount==1 && r.attempts[0].replyCode==-1);
    });
    test("absent delay callback still respects DEFER attempt budget",[]{
        Fake f;f.fault=[](const Call &c,uint8_t*,uint8_t*){return c.action==0x90?2:-99;};auto io=f.io();io.delay=nullptr;
        Snapshot s{};assert(collect(io,f.edid.data(),s));plan(s);assert(f.nativeCalls==63 && !f.delays);
    });
    test("invalid helper requests do not access transport or buffers",[]{
        Fake f;Read r{};
        for(const Request &request:{Request{0,0},Request{0,17},Request{0,255},Request{0x100000,1},Request{0xfffff,2}}) {
            traceRead(f.io(),request,r);assert(r.status==DpcdAux::Status::Argument && !r.attemptCount && f.calls.empty());
        }
    });
    test("all native transactions use READ and exact requested wire length",[]{
        Fake f;Snapshot s{};assert(collect(f.io(),f.edid.data(),s));
        for(const auto &c:f.calls)assert(c.action==0x90 || c.action==0x40 || c.action==0x50 || c.action==0x10);
        assert(sizeof(Snapshot)<=2048);
    });
    std::printf("%u tests passed; Snapshot=%zu bytes\n",tests,sizeof(Snapshot));
}
