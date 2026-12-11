// Pure mocked AUX transactions only; no IOKit, MMIO or device access.
#include "../src/dpcdaux.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <functional>
#include <vector>
using namespace DpcdAux;

struct Call { uint8_t action; uint32_t address; uint8_t size; };
struct Fake {
    std::array<uint8_t,128> edid{};
    std::array<uint8_t,16> rx{},extended{},dsc{};
    uint8_t fec=1,dprx=0x08,offset=0;
    unsigned delays=0;
    std::vector<Call> calls;
    // -99 selects normal operation, all other values are AUX reply codes.
    std::function<int(const Call&,uint8_t*,uint8_t*)> fault;
    explicit Fake(bool ext=false) {
        for(unsigned i=1;i<7;++i)edid[i]=255;
        edid[8]=0x06;edid[9]=0xb3;edid[18]=1;edid[19]=4;fix();
        rx[0]=0x14;rx[1]=0x1e;rx[2]=0xc4;rx[14]=ext?0x80:0;
        extended=rx;extended[2]=0x84;
        dsc[0]=1;dsc[1]=0x21;dsc[4]=0x20;dsc[11]=1;
    }
    void fix() {
        edid[127]=0;unsigned sum=0;for(auto byte:edid)sum+=byte;
        edid[127]=static_cast<uint8_t>(-sum);
    }
    static int transfer(void *opaque,uint8_t action,uint32_t address,const uint8_t *data,
                        uint8_t size,uint8_t *reply,uint8_t capacity,uint8_t *actual) {
        auto &f=*static_cast<Fake*>(opaque);
        Call c{action,address,size};f.calls.push_back(c);*actual=0;
        if(action==0x90) {
            assert(!data && size && size<=16 && capacity==size);
            uint8_t wire[20];size_t count=0;
            assert(EdidAux::encodeRequest(action,address,nullptr,size,wire,count));
            assert(count==4 && wire[0]==(0x90|(address>>16)) && wire[3]==size-1);
        }
        if(f.fault) {int code=f.fault(c,reply,actual);if(code!=-99)return code;}
        if(action==0x90) {
            const uint8_t *source=nullptr;
            if(address==ReceiverAddress && size==16)source=f.rx.data();
            else if(address==ExtendedReceiverAddress && size==16)source=f.extended.data();
            else if(address==DscAddress && size==16)source=f.dsc.data();
            else if(address==FecAddress && size==1)source=&f.fec;
            else if(address==DprxFeatureAddress && size==1)source=&f.dprx;
            assert(source);std::copy(source,source+size,reply);*actual=size;return 0;
        }
        // The final identity check uses the existing E-DDC readBlock path.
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
bool empty(const Snapshot &s) {
    for(const auto *bytes:{s.edidBase,s.receiver,s.extendedReceiver,s.dsc,s.fec}) {
        size_t n=bytes==s.edidBase?128:bytes==s.fec?1:16;
        for(size_t i=0;i<n;++i)if(bytes[i])return false;
    }
    return !s.hasExtended && !s.complete;
}
Snapshot poisoned() {
    Snapshot s{};std::fill(std::begin(s.edidBase),std::end(s.edidBase),0xa5);
    std::fill(std::begin(s.receiver),std::end(s.receiver),0xa5);
    s.hasExtended=s.complete=true;return s;
}

int main() {
    test("native ACK copies the exact block and has no STOP",[]{
        Fake f;uint8_t out[16]={};assert(readExact(f.io(),0,out,16)==Status::Ok);
        assert(std::equal(out,out+16,f.rx.begin()) && f.calls.size()==1 && !f.delays);
    });
    test("native DEFER retries identical address and length",[]{
        Fake f;unsigned attempts=0;
        f.fault=[&](const Call&,uint8_t *p,uint8_t *n){if(attempts++<2){p[0]=0xa5;*n=0;return 2;}return -99;};
        uint8_t out[16]={};assert(readExact(f.io(),0,out,16)==Status::Ok);
        assert(f.delays==2 && f.calls.size()==3 && std::equal(out,out+16,f.rx.begin()));
        for(const auto &c:f.calls)assert(c.action==0x90 && c.address==0 && c.size==16);
    });
    test("native DEFER exhaustion has seven calls and six delays",[]{
        Fake f;f.fault=[](const Call&,uint8_t*,uint8_t*){return 2;};uint8_t out[16];std::fill(out,out+16,0xa5);
        assert(readExact(f.io(),0,out,16)==Status::DeferLimit && f.calls.size()==Attempts && f.delays==Attempts-1);
        assert(std::all_of(out,out+16,[](uint8_t b){return b==0xa5;}));
    });
    test("native NACK transport and I2C reply codes never retry",[]{
        for(int code:{-1,1,3,4,8,10,15}) {Fake f;f.fault=[code](const Call&,uint8_t*,uint8_t*){return code;};uint8_t out[16]={};
            assert(readExact(f.io(),0,out,16)==Status::Transport && f.calls.size()==1 && !f.delays);}
    });
    test("native DEFER carrying payload is malformed",[]{
        Fake f;f.fault=[](const Call&,uint8_t*,uint8_t *n){*n=1;return 2;};uint8_t out[16]={};
        assert(readExact(f.io(),0,out,16)==Status::ReplyShape && f.calls.size()==1 && !f.delays);
    });
    test("zero short and oversize ACK do not expose partial data",[]{
        for(uint8_t n:{uint8_t(0),uint8_t(1),uint8_t(15),uint8_t(17),uint8_t(255)}) {Fake f;
            f.fault=[n](const Call&,uint8_t *p,uint8_t *actual){p[0]=0x12;*actual=n;return 0;};uint8_t out[16];std::fill(out,out+16,0xa5);
            assert(readExact(f.io(),0,out,16)==Status::ReplyShape && f.calls.size()==1);
            assert(std::all_of(out,out+16,[](uint8_t b){return b==0xa5;}));}
    });
    test("invalid sizes pointers and overflowing address ranges perform no I/O",[]{
        Fake f;uint8_t out[17]={};auto io=f.io();
        for(uint8_t size:{uint8_t(0),uint8_t(17),uint8_t(255)})assert(readExact(io,0,out,size)==Status::Argument);
        for(uint32_t address:{0x100000u,0xffffffffu})assert(readExact(io,address,out,1)==Status::Argument);
        assert(readExact(io,0xfffff,out,2)==Status::Argument);
        assert(readExact(io,0xffff1,out,16)==Status::Argument);
        assert(readExact(io,0,nullptr,16)==Status::Argument);
        io.transfer=nullptr;assert(readExact(io,0,out,16)==Status::Argument && f.calls.empty());
    });
    test("last valid native address and length boundary encode correctly",[]{
        Fake f;f.fault=[](const Call &c,uint8_t *p,uint8_t *n){assert(c.address+c.size-1==0xfffff);std::fill(p,p+c.size,0x5a);*n=c.size;return 0;};uint8_t out[16]={};
        assert(readExact(f.io(),0xfffff,out,1)==Status::Ok && out[0]==0x5a);
        assert(readExact(f.io(),0xffff0,out,16)==Status::Ok && out[15]==0x5a);
    });
    test("no extended flag reads only mandatory capabilities then identity",[]{
        Fake f;Snapshot s=poisoned();uint32_t failed=99;
        assert(collect(f.io(),f.edid.data(),s,failed)==Status::Ok && s.complete && !s.hasExtended && failed==0);
        assert(f.calls.size()==13 && f.calls[0].address==0 && f.calls[1].address==0x60 && f.calls[2].address==0x90);
        assert(std::equal(std::begin(s.edidBase),std::end(s.edidBase),f.edid.begin()));
        assert(std::equal(std::begin(s.receiver),std::end(s.receiver),f.rx.begin()));
        assert(std::all_of(std::begin(s.extendedReceiver),std::end(s.extendedReceiver),[](uint8_t b){return !b;}));
        assert(s.fec[0]==1 && f.calls[3].action==0x40 && f.calls.back().action==0x10);
    });
    test("extended flag requires the raw extended block before DSC",[]{
        Fake f(true);Snapshot s{};uint32_t failed;
        assert(collect(f.io(),f.edid.data(),s,failed)==Status::Ok && s.complete && s.hasExtended);
        assert(f.calls.size()==15 && f.calls[1].address==0x2200 && f.calls[2].address==0x60);
        assert(f.calls[4].address==DprxFeatureAddress && s.hasDprx && s.dprxFeatures==0x08);
        assert(std::equal(std::begin(s.extendedReceiver),std::end(s.extendedReceiver),f.extended.begin()));
    });
    test("the optional DPRX feature byte is read only with the extended flag and its failure is not a failed snapshot",[]{
        Fake plain;Snapshot s{};uint32_t failed;
        assert(collect(plain.io(),plain.edid.data(),s,failed)==Status::Ok && !s.hasDprx && !s.dprxFeatures);
        assert(std::none_of(plain.calls.begin(),plain.calls.end(),[](const Call &c){return c.address==DprxFeatureAddress;}));
        Fake f(true);s=Snapshot{};
        f.fault=[](const Call &c,uint8_t*,uint8_t*){return c.action==0x90 && c.address==DprxFeatureAddress?1:-99;};
        assert(collect(f.io(),f.edid.data(),s,failed)==Status::Ok && s.complete && s.hasExtended && !s.hasDprx && !s.dprxFeatures);
    });
    test("any mandatory or advertised block failure clears previous snapshot",[]{
        for(uint32_t address:{0u,0x2200u,0x60u,0x90u}) {Fake f(true);Snapshot s=poisoned();uint32_t failed=99;
            f.fault=[address](const Call &c,uint8_t*,uint8_t*){return c.action==0x90 && c.address==address?1:-99;};
            assert(collect(f.io(),f.edid.data(),s,failed)==Status::Transport && failed==address && empty(s));
            assert(std::none_of(f.calls.begin(),f.calls.end(),[](const Call &c){return c.action!=0x90;}));}
    });
    test("bad base header checksum or absent transport clears output before I/O",[]{
        for(unsigned which:{0u,1u,2u}) {Fake f;Snapshot s=poisoned();uint32_t failed;
            auto io=f.io();if(which==0){f.edid[0]=1;f.fix();}else if(which==1)f.edid[12]^=1;else io.transfer=nullptr;
            assert(collect(io,f.edid.data(),s,failed)==Status::Argument && empty(s) && f.calls.empty());}
        Fake f;Snapshot s=poisoned();uint32_t failed;assert(collect(f.io(),nullptr,s,failed)==Status::Argument && empty(s) && f.calls.empty());
    });
    test("aliased identity survives output reset",[]{
        Fake f;Snapshot s{};std::copy(f.edid.begin(),f.edid.end(),s.edidBase);uint32_t failed;
        assert(collect(f.io(),s.edidBase,s,failed)==Status::Ok && s.complete && s.edidBase[8]==0x06);
    });
    test("changed but checksum valid identity refuses complete capabilities",[]{
        Fake f;auto before=f.edid;f.edid[12]^=1;f.fix();Snapshot s=poisoned();uint32_t failed;
        assert(collect(f.io(),before.data(),s,failed)==Status::IdentityChanged && failed==IdentityAddress && empty(s));
    });
    test("identity read failure closes I2C and refuses capabilities",[]{
        Fake f;f.fault=[](const Call &c,uint8_t*,uint8_t*){return c.action==0x50?1:-99;};Snapshot s=poisoned();uint32_t failed;
        assert(collect(f.io(),f.edid.data(),s,failed)==Status::IdentityRead && failed==IdentityAddress && empty(s));
        assert(f.calls.back().action==0x10 && !f.calls.back().size);
    });
    test("identity checksum failure refuses capabilities",[]{
        Fake f;auto before=f.edid;f.edid[12]^=1;Snapshot s=poisoned();uint32_t failed;
        assert(collect(f.io(),before.data(),s,failed)==Status::IdentityRead && empty(s));
    });
    test("unsupported raw caps are evidence not successful qualification",[]{
        Fake f;f.rx.fill(0);f.dsc.fill(0);f.fec=0;Snapshot s{};uint32_t failed;
        assert(collect(f.io(),f.edid.data(),s,failed)==Status::Ok && s.complete);
        assert(s.receiver[0]==0 && s.dsc[0]==0 && s.fec[0]==0);
    });
    test("all native ranges remain reads and no capability control address is written",[]{
        Fake f(true);Snapshot s{};uint32_t failed;assert(collect(f.io(),f.edid.data(),s,failed)==Status::Ok);
        for(const auto &c:f.calls) {
            assert(c.action!=0x80);
            if(c.action==0x90)assert(c.address==0 || c.address==0x2200 || c.address==0x60 || c.address==0x90 || c.address==DprxFeatureAddress);
            else assert(c.address==0x50);
        }
    });
    std::printf("%u pure DPCD snapshot tests passed. No GPU access.\n",tests);
}
