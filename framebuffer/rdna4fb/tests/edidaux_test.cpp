// Mock transport only: no IOKit, device opening, MMIO or actual AUX requests.
#include "../src/edidaux.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <functional>
#include <vector>
using namespace EdidAux;
struct Call { uint8_t action; uint32_t address; uint8_t length,value; std::vector<uint8_t> wire; };
struct Fake {
    std::array<uint8_t,CacheBytes> edid{};
    std::vector<Call> calls;
    uint8_t segment=0,offset=0,pendingValue=0; uint32_t pendingAddress=0;
    unsigned waits=0;uint8_t maxRead=16;
    // -99 selects normal emulation; any other value is the AUX reply code.
    std::function<int(Fake&,const Call&,uint8_t*,uint8_t*)> fault;
    Fake(unsigned extensions=2) {
        for(size_t block=0;block<MaxBlocks;++block) {
            for(size_t i=0;i<BlockBytes;++i) edid[block*BlockBytes+i]=static_cast<uint8_t>(block*19+i);
            edid[block*BlockBytes]=block==2?0x70:2;
        }
        edid[0]=edid[7]=0;for(unsigned i=1;i<7;++i)edid[i]=255;
        edid[126]=static_cast<uint8_t>(extensions);
        for(size_t block=0;block<MaxBlocks;++block) fix(block);
    }
    void fix(size_t block) {
        unsigned sum=0;for(size_t i=0;i<127;++i)sum+=edid[block*128+i];
        edid[block*128+127]=static_cast<uint8_t>(-sum);
    }
    void apply(uint32_t address,uint8_t value) {
        if(address==0x30)segment=value;
        else {assert(address==0x50);offset=value;}
    }
    static int transfer(void *opaque,uint8_t action,uint32_t address,
                        const uint8_t *data,uint8_t length,uint8_t *reply,
                        uint8_t capacity,uint8_t *actual) {
        auto &f=*static_cast<Fake*>(opaque);
        uint8_t wire[20];size_t bytes=0;
        assert(encodeRequest(action,address,data,length,wire,bytes));
        Call call{action,address,length,data&&length?data[0]:uint8_t(0),{wire,wire+bytes}};
        f.calls.push_back(call);*actual=0;
        if(action==0x40 && length==1) {f.pendingAddress=address;f.pendingValue=data[0];}
        if(f.fault) {int code=f.fault(f,call,reply,actual);if(code!=-99)return code;}
        if(length==0)return 0;
        if(action==0x40) {assert(length==1);f.apply(address,data[0]);return 0;}
        if(action==0x60) {
            assert(length==1 && bytes==4 && data==nullptr);
            f.apply(f.pendingAddress,f.pendingValue);assert(capacity>=1);
            reply[0]=1;*actual=1;return 0;
        }
        assert(action==0x50 && address==0x50 && capacity>=length);
        uint8_t count=std::min(length,f.maxRead);
        for(unsigned i=0;i<count;++i)reply[i]=f.edid[size_t(f.segment)*256+f.offset++];
        *actual=count;return 0;
    }
    static void delay(void *opaque,unsigned us) {assert(us==500);++static_cast<Fake*>(opaque)->waits;}
    Transport io() {return {this,transfer,delay};}
};
unsigned tests=0;
void test(const char *name,const std::function<void()> &body) {body();++tests;std::printf("PASS %s\n",name);}
bool allZero(const std::array<uint8_t,CacheBytes> &v) {return std::all_of(v.begin(),v.end(),[](uint8_t b){return b==0;});}
int main() {
    test("base and first extension omit segment pointer",[]{
        for(uint32_t block:{0u,1u}) {Fake f;uint8_t out[128];assert(readBlock(f.io(),block,out)==Status::Ok);
            assert(std::equal(out,out+128,f.edid.begin()+block*128));assert(f.calls.size()==10);
            assert(f.calls[0].address==0x50 && f.calls[0].value==block*128);
            for(const auto &c:f.calls)assert(c.address!=0x30);
            assert(f.calls.back().action==0x10 && f.calls.back().length==0);}
    });
    test("blocks2 and3 use segment1 and distinct offsets then restore0",[]{
        for(uint32_t block:{2u,3u}) {Fake f;uint8_t out[128];assert(readBlock(f.io(),block,out)==Status::Ok);
            assert(std::equal(out,out+128,f.edid.begin()+block*128));assert(f.calls.size()==13);
            assert(f.calls[0].action==0x40 && f.calls[0].address==0x30 && f.calls[0].value==1);
            assert(f.calls[1].address==0x50 && f.calls[1].value==(block&1)*128);
            for(unsigned i=2;i<10;++i)assert(f.calls[i].action==0x50);
            assert(f.calls[10].action==0x10 && f.calls[10].length==0);
            assert(f.calls[11].address==0x30 && f.calls[11].value==0);
            assert(f.calls[12].action==0 && f.calls[12].length==0 && f.segment==0);}
    });
    test("complete three-block cache is contiguous",[]{Fake f;std::array<uint8_t,CacheBytes> out;out.fill(0xa5);size_t size=0;uint32_t failed=99;
        assert(readComplete(f.io(),f.edid.data(),out.data(),out.size(),size,failed)==Status::Ok);
        assert(size==384 && failed==0 && std::equal(out.begin(),out.begin()+size,f.edid.begin()));
        assert(std::all_of(out.begin()+size,out.end(),[](uint8_t b){return b==0;}));});
    test("base-only and maximum supported cache",[]{for(unsigned ext:{0u,7u}) {Fake f(ext);std::array<uint8_t,CacheBytes> out{};size_t size;uint32_t failed;
        assert(readComplete(f.io(),f.edid.data(),out.data(),out.size(),size,failed)==Status::Ok);assert(size==(ext+1)*128);}});
    test("aliased base survives atomic cache replacement",[]{Fake f;std::array<uint8_t,CacheBytes> out=f.edid;size_t size;uint32_t failed;
        assert(readComplete(f.io(),out.data(),out.data(),out.size(),size,failed)==Status::Ok);
        assert(size==384 && failed==0);
        assert(std::equal(out.begin(),out.begin()+384,f.edid.begin()));});
    test("bad base checksum or header performs no AUX",[]{for(unsigned which:{0u,1u}) {Fake f;f.edid[which?0:20]^=1;if(which)f.fix(0);std::array<uint8_t,CacheBytes> out;out.fill(0xa5);size_t size=123;uint32_t failed;
        assert(readComplete(f.io(),f.edid.data(),out.data(),out.size(),size,failed)==Status::Header);assert(size==0 && allZero(out) && f.calls.empty());}});
    test("unsupported extension count refuses before AUX",[]{for(unsigned ext:{8u,255u}) {Fake f(ext);std::array<uint8_t,CacheBytes> out;out.fill(0xa5);size_t size=99;uint32_t failed;
        assert(readComplete(f.io(),f.edid.data(),out.data(),out.size(),size,failed)==Status::TooManyBlocks);assert(size==0 && allZero(out) && f.calls.empty());}});
    test("bad extension checksum leaves no partial cache",[]{Fake f;f.edid[256+20]^=1;std::array<uint8_t,CacheBytes> out;out.fill(0xa5);size_t size;uint32_t failed;
        assert(readComplete(f.io(),f.edid.data(),out.data(),out.size(),size,failed)==Status::Checksum);assert(size==0 && failed==2 && allZero(out) && f.segment==0);});
    test("short positive reads advance actual count with MOT",[]{Fake f;f.maxRead=7;uint8_t out[128];assert(readBlock(f.io(),2,out)==Status::Ok);
        assert(std::equal(out,out+128,f.edid.begin()+256));for(const auto &c:f.calls)if(c.address==0x50 && c.length && (c.action&0x10))assert(c.action==0x50);});
    test("zero-byte read stops and restores segment",[]{Fake f;f.maxRead=0;uint8_t out[128];std::fill(out,out+128,0xa5);
        assert(readBlock(f.io(),2,out)==Status::NoProgress);assert(f.segment==0 && std::all_of(out,out+128,[](uint8_t b){return b==0xa5;}));});
    test("oversize read response is rejected",[]{Fake f;f.fault=[](Fake&,const Call &c,uint8_t*,uint8_t *actual){if(c.action==0x50){*actual=c.length+1;return 0;}return -99;};uint8_t out[128];
        assert(readBlock(f.io(),2,out)==Status::ReplyShape);assert(f.segment==0);});
    test("AUX defer retries same pointer write",[]{Fake f;unsigned count=0;f.fault=[&](Fake&,const Call &c,uint8_t*,uint8_t*){if(c.action==0x40 && c.address==0x50 && count++<2)return 2;return -99;};uint8_t out[128];
        assert(readBlock(f.io(),0,out)==Status::Ok);assert(f.waits==2 && f.calls[0].wire==f.calls[1].wire && f.calls[1].wire==f.calls[2].wire);});
    test("I2C write defer polls status without repeating data",[]{Fake f;bool once=false;f.fault=[&](Fake&,const Call &c,uint8_t*,uint8_t*){if(c.action==0x40 && c.address==0x30 && c.value==1 && !once){once=true;return 8;}return -99;};uint8_t out[128];
        assert(readBlock(f.io(),2,out)==Status::Ok);assert(f.calls[1].action==0x60 && f.calls[1].wire==std::vector<uint8_t>({0x60,0,0x30,0}));});
    test("valid and invalid ACK M-byte counts",[]{for(uint8_t m:{uint8_t(0),uint8_t(1),uint8_t(2)}) {Fake f;f.fault=[m](Fake &f,const Call &c,uint8_t *reply,uint8_t *actual){if(c.action==0x40 && c.address==0x50){f.apply(c.address,c.value);reply[0]=m;*actual=1;return 0;}return -99;};uint8_t out[128];
        assert(readBlock(f.io(),0,out)==(m==1?Status::Ok:Status::ReplyShape));}});
    test("oversize write reply refuses",[]{Fake f;f.fault=[](Fake&,const Call &c,uint8_t*,uint8_t *actual){if(c.action==0x40 && c.address==0x50){*actual=2;return 0;}return -99;};uint8_t out[128];assert(readBlock(f.io(),0,out)==Status::ReplyShape);});
    test("read I2C defer retries without skipping bytes",[]{Fake f;bool once=false;f.fault=[&](Fake&,const Call &c,uint8_t*,uint8_t*){if(c.action==0x50 && !once){once=true;return 8;}return -99;};uint8_t out[128];assert(readBlock(f.io(),2,out)==Status::Ok);assert(std::equal(out,out+128,f.edid.begin()+256));});
    test("defer exhaustion is bounded and still closes",[]{Fake f;f.fault=[](Fake&,const Call &c,uint8_t*,uint8_t*){return c.length?2:-99;};uint8_t out[128];assert(readBlock(f.io(),0,out)==Status::DeferLimit);assert(f.calls.size()==Attempts+1 && f.waits==Attempts-1 && f.calls.back().length==0);});
    test("pathological short progress has total transaction bound",[]{Fake f;f.maxRead=1;uint8_t out[128];assert(readBlock(f.io(),0,out)==Status::Budget);assert(f.calls.size()==TransactionBudget+1 && f.calls.back().length==0);});
    test("failed segment write still attempts segment0 cleanup",[]{Fake f;f.fault=[](Fake &f,const Call &c,uint8_t*,uint8_t*){if(c.address==0x30 && c.length && c.value==1){f.segment=1;return -1;}return -99;};uint8_t out[128];assert(readBlock(f.io(),2,out)==Status::Transport);assert(f.segment==0 && f.calls.size()==4 && f.calls[2].value==0);});
    test("segment cleanup failure refuses otherwise complete block",[]{Fake f;f.fault=[](Fake&,const Call &c,uint8_t*,uint8_t*){if(c.action==0x40 && c.address==0x30 && c.value==0)return -1;return -99;};uint8_t out[128];std::fill(out,out+128,0xa5);assert(readBlock(f.io(),2,out)==Status::SegmentRestore);assert(out[0]==0xa5 && f.calls.back().length==0);});
    test("failed data STOP still restores segment and refuses",[]{Fake f;f.fault=[](Fake&,const Call &c,uint8_t*,uint8_t*){return c.action==0x10 && c.length==0?-1:-99;};uint8_t out[128];assert(readBlock(f.io(),2,out)==Status::Stop);assert(f.segment==0);});
    test("out-of-range block and small cache rejected before I/O",[]{Fake f;uint8_t out[128];for(uint32_t b:{8u,255u,0xffffffffu})assert(readBlock(f.io(),b,out)==Status::Argument);size_t size=99;uint32_t failed;assert(readComplete(f.io(),f.edid.data(),out,sizeof(out),size,failed)==Status::Argument);assert(size==0 && f.calls.empty());});
    test("DDC one-based bounds avoid multiplication overflow",[]{size_t off=99,len=99;assert(cachedBlockRange(3,384,256,off,len) && off==256 && len==128);assert(cachedBlockRange(1,384,7,off,len) && off==0 && len==7);for(uint32_t block:{0u,4u,0x2000000u,0xffffffffu})assert(!cachedBlockRange(block,384,128,off,len));assert(!cachedBlockRange(1,385,128,off,len));assert(!cachedBlockRange(1,CacheBytes+128,128,off,len));});
    test("wire serializer distinguishes status and rejects malformed requests",[]{uint8_t wire[20],value=1;size_t size;assert(encodeRequest(0x40,0x30,&value,1,wire,size) && size==5 && wire[4]==1);assert(encodeRequest(0x60,0x30,nullptr,1,wire,size) && size==4 && wire[3]==0);assert(encodeRequest(0x20,0x30,nullptr,0,wire,size) && size==3);assert(!encodeRequest(0x40,0x30,nullptr,1,wire,size));assert(!encodeRequest(0x70,0x30,nullptr,1,wire,size));assert(!encodeRequest(0x50,0x100000,nullptr,1,wire,size));assert(!encodeRequest(0x50,0x50,nullptr,17,wire,size));});
    test("existing native power write and read wire formats preserved",[]{
        uint8_t wire[20],power=1;size_t size;
        assert(encodeRequest(0x80,0x600,&power,1,wire,size));
        assert(std::vector<uint8_t>(wire,wire+size)==std::vector<uint8_t>({0x80,0x06,0,0,1}));
        assert(encodeRequest(0x90,0xabcde,nullptr,16,wire,size));
        assert(std::vector<uint8_t>(wire,wire+size)==std::vector<uint8_t>({0x9a,0xbc,0xde,0x0f}));
    });
    std::printf("%u pure transport/cache tests passed. No GPU access.\n",tests);
}
