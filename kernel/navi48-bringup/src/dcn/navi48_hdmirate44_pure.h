// HDMI44 / 923 CHECKPOINT. Deliberately host-only until live main/shared-state
// admission and the complete stage-image audit are finished. No kernel adapter.
#ifndef N48_HDMIRATE44_PURE_H
#define N48_HDMIRATE44_PURE_H
#ifndef N48_HDMI44_HOST_TEST
#error HDMI44 has no qualified runtime adapter; do not publish these candidates
#endif
#include "navi48_hdmirate_pure.h"
namespace n48hr44 {
enum class RowState { Base, Eligible, PhaseB, DmlNo };
struct Table {
    n48hr::Table candidates;
    RowState state[n48hr::kMaxModes];
    uint32_t eligible[n48hr::kMaxModes], count;
};
// IDs remain candidate IDs. This is an eligibility table, NOT the live nub's
// table: neither this function nor DML support grants hardware permission.
template<class Admit> bool table(const N48DispSnap &s, Admit &admit, Table &out) {
    out={};
    if (!n48hr::build_table(s,out.candidates)) return false;
    out.state[0]=RowState::Base; out.eligible[out.count++]=1;
    for (unsigned i=1;i<out.candidates.count;++i) {
        const auto &m=out.candidates.modes[i];
        if (m.row.pixHz!=s.pixHz) out.state[i]=RowState::PhaseB;
        else if (!admit(m)) out.state[i]=RowState::DmlNo;
        else { out.state[i]=RowState::Eligible; out.eligible[out.count++]=m.row.id; }
    }
    return true;
}

// DML support does not mean that its new recommendations may be ignored.
// This conservative audit compares each named main/global field, with no
// structure padding and no unchecked memcmp. A difference is not a proof that
// hardware needs a change, but it DOES require a live-state sufficiency proof.
enum Audit : uint32_t { MainSync=1, MainPipe=2, SharedClocks=4, SharedWatermarks=8 };
inline bool pipe_equal(const n48dml_pipe &a,const n48dml_pipe &b) {
#define N48_H44_EQ(f) if(a.f!=b.f)return false
    N48_H44_EQ(det_size); N48_H44_EQ(refcyc_per_htotal); N48_H44_EQ(refcyc_h_blank_end);
    N48_H44_EQ(dlg_vblank_end); N48_H44_EQ(min_dst_y_next_start); N48_H44_EQ(dst_y_prefetch);
    N48_H44_EQ(vratio_prefetch); N48_H44_EQ(ref_freq_to_pix_freq); N48_H44_EQ(refcyc_per_line_delivery_l);
    N48_H44_EQ(refcyc_per_line_delivery_pre_l); N48_H44_EQ(dst_y_after_scaler); N48_H44_EQ(refcyc_x_after_scaler);
    N48_H44_EQ(vready_after_vcount0); N48_H44_EQ(min_ttu_vblank); N48_H44_EQ(qos_level_low_wm);
    N48_H44_EQ(qos_level_high_wm); N48_H44_EQ(refcyc_per_req_delivery_l);
    N48_H44_EQ(refcyc_per_req_delivery_pre_l); N48_H44_EQ(swath_height_l); N48_H44_EQ(chunk_size_l);
#undef N48_H44_EQ
    return true;
}
inline uint32_t audit(const n48dml_out &a,const n48dml_out &b) {
    uint32_t r=0; const auto &x=a.stream[0], &y=b.stream[0];
    if (x.num_odms!=y.num_odms || x.num_dpps!=y.num_dpps || x.dppclk_khz!=y.dppclk_khz ||
        x.vstartup_lines!=y.vstartup_lines || x.vupdate_offset_pixels!=y.vupdate_offset_pixels ||
        x.vupdate_width_pixels!=y.vupdate_width_pixels || x.vready_offset_pixels!=y.vready_offset_pixels ||
        x.pstate_keepout_start_lines!=y.pstate_keepout_start_lines) r|=MainSync;
    for(unsigned i=0;i<2;++i) if(!pipe_equal(x.pipe[i],y.pipe[i]))r|=MainPipe;
    if(a.dispclk_khz!=b.dispclk_khz || a.dpprefclk_khz!=b.dpprefclk_khz || a.dcfclk_khz!=b.dcfclk_khz ||
       a.fclk_khz!=b.fclk_khz || a.deepsleep_dcfclk_khz!=b.deepsleep_dcfclk_khz)r|=SharedClocks;
    if(a.wm_urgent!=b.wm_urgent || a.wm_sr_enter!=b.wm_sr_enter || a.wm_sr_exit!=b.wm_sr_exit ||
       a.wm_frac_urg_bw_nom!=b.wm_frac_urg_bw_nom)r|=SharedWatermarks;
    return r;
}

// Task 42's forty fields plus H_TIMING_CNTL and the stage's DSCL blank edges.
// These are the known raster-derived fields, not a claim that the stage audit
// is complete: notably VBLANK_PARAMETERS and chroma-prefetch need reconciliation.
constexpr unsigned kFields=43;
constexpr n48hdmiregs::Field extra[] = {
    {0x50eeu,0x103u,0,0},       // H_TIMING_DIV_MODE + MANUAL; n48d2_otg_compute
    {0x44b2u,0x1fff1fffu,0,0}, // DSCL2_OTG_H_BLANK; n48d2_fixed
    {0x44b3u,0x1fff1fffu,0,0}, // DSCL2_OTG_V_BLANK; n48d2_fixed
};
inline n48hdmiregs::Field field(unsigned i) { return i<40?n48hdmiregs::kFields[i]:extra[i-40]; }
struct Image { uint32_t bits[kFields]; bool valid; };
inline bool valid(const Image &x) {
    if(!x.valid)return false;
    for(unsigned i=0;i<kFields;++i)if(x.bits[i]&~field(i).mask)return false;
    return true;
}
inline bool image(const n48hr::Image &dml,const Edid::DetailedTiming &t,Image &out) {
    out={};
    if(!n48he::allowed(t,340000,Edid::RangeLimits{}) || !t.vSyncOffset ||
       t.hTotal()>8191 || t.vTotal()>8191)return false;
    for(unsigned i=0;i<40;++i)out.bits[i]=dml.bits[i];
    out.bits[40]=((t.hTotal()|t.hActive|t.hSyncOffset|t.hSyncWidth)&1u)?0x100u:0u;
    out.bits[41]=(t.hTotal()-t.hSyncOffset)|((t.hTotal()-t.hSyncOffset-t.hActive)<<16);
    out.bits[42]=(t.vTotal()-t.vSyncOffset)|((t.vTotal()-t.vSyncOffset-t.vActive)<<16);
    out.valid=true;
    if(!valid(out)){out={};return false;}
    return true;
}
inline bool raster(const Image &x,const Edid::DetailedTiming &t) {
    if(!valid(x))return false;
    n48hr::Image raw{};
    n48dml_stream_out m{}; m.num_dpps=m.num_odms=1; m.dppclk_khz=1;
    m.vstartup_lines=1; m.pipe[0].refcyc_per_htotal=1;
    if(!n48hr::image(m,t,1,raw))return false;
    Image expected{}; if(!image(raw,t,expected))return false;
    for(unsigned i=24;i<kFields;++i) {
        if(i==39)continue; // FP2 depends on the captured VSTARTUP, not a new model.
        if(x.bits[i]!=expected.bits[i])return false;
    }
    const uint32_t blank=t.vTotal()-t.vSyncOffset-t.vActive+1u;
    const uint32_t startup=x.bits[19];
    return x.bits[39]==(startup>blank?startup-blank:0u);
}
template<class IO> bool capture(IO &io,Image &out) {
    out={}; Image x{};
    for(unsigned pass=0;pass<2;++pass)for(unsigned i=0;i<kFields;++i) {
        uint32_t v=0; const auto f=field(i);
        if(!io.guard() || !io.read(f.reg,v) || v==UINT32_MAX)return false;
        if(!pass)x.bits[i]=v&f.mask;
        else if((v&f.mask)!=x.bits[i])return false;
    }
    x.valid=true; if(!io.guard() || !valid(x))return false; out=x;return true;
}
constexpr uint32_t kDb=0x511c, kLock=0x5149, kSel=0x5150, kPending=0x515e;
constexpr uint32_t kPosition=0x510a,kFrame=0x510d;
constexpr uint32_t kDbPending=0x231,kDbMode=0x03000000,kSelMask=0x0e000000;
struct Controls { uint32_t db,lock,sel,pipe; };
inline bool usable(const Controls &c) {
    return c.db!=UINT32_MAX && c.lock!=UINT32_MAX && c.sel!=UINT32_MAX && c.pipe!=UINT32_MAX &&
        !(c.db&(kDbPending|0x100u)) && !(c.lock&0x101u) && !(c.pipe&0x10u) &&
        ((c.db&kDbMode)==0 || (c.db&kDbMode)==0x02000000u);
}
enum class Op { Update, Poll, Blank, Frames };
struct Step { Op op; uint32_t reg,mask,bits,zero,limit; };
struct Plan { Step step[64]; unsigned count; Image image; Edid::DetailedTiming timing; };
struct Pair { Plan target,back; bool valid; };
inline bool plan(const Image &x,const Edid::DetailedTiming &t,const Controls &c,Plan &p) {
    p={}; if(!usable(c) || !raster(x,t))return false;
    auto add=[&](Op o,uint32_t r,uint32_t mask,uint32_t bits,uint32_t zero,uint32_t limit) {
        p.step[p.count++]={o,r,mask,bits,zero,limit};
    };
    // Unstick OUR possibly pending partial request before an absolute replay.
    // A caller must prove sole ownership; this sequence cannot steal a lock.
    add(Op::Update,kLock,1,0,0x100,0);
    add(Op::Poll,kLock,0x101,0,0,5000);
    add(Op::Poll,kDb,kDbPending,0,0,100000);
    add(Op::Poll,kPending,0x10,0,0,100000);
    add(Op::Blank,0,0,0,0,100000); // uses live blank edges, not target edges
    add(Op::Update,kSel,kSelMask,0x04000000,0,0);
    add(Op::Update,kLock,1,1,0x100,0);
    add(Op::Poll,kLock,0x101,0x101,0,5000);
    add(Op::Update,kDb,kDbMode,0x02000000,kDbPending,0);
    for(unsigned i=0;i<kFields;++i) {
        const auto f=field(i);
        // Never echo either HUBP W1C bit (UNDERFLOW_CLEAR/TIMEOUT_CLEAR).
        add(Op::Update,f.reg,f.mask,x.bits[i],f.write_zero|(f.reg==0x3c6c?0x04000000u:0u),0);
    }
    add(Op::Update,kLock,1,0,0x100,0);
    add(Op::Poll,kLock,0x101,0,0,5000);
    add(Op::Poll,kDb,kDbPending,0,0,100000);
    add(Op::Poll,kPending,0x10,0,0,100000);
    add(Op::Frames,kFrame,0,2,0,150000);
    add(Op::Update,kDb,kDbMode,c.db&kDbMode,kDbPending,0);
    add(Op::Update,kSel,kSelMask,c.sel&kSelMask,0,0);
    p.image=x;p.timing=t;return p.count<=64;
}
inline bool plans(const Image &captured,const Edid::DetailedTiming &from,const Image &target,
                  const Edid::DetailedTiming &to,const Controls &c,Pair &p) {
    p={};
    if(from.pixelClockKHz!=to.pixelClockKHz || from.hActive!=to.hActive || from.vActive!=to.vActive ||
       !plan(target,to,c,p.target) || !plan(captured,from,c,p.back)){p={};return false;}
    p.valid=true;return true;
}
// IO: guard/read/write/now_us/delay_us. No IOKit, physical addresses, firmware,
// allocator, clock sender or admission implementation is supplied by this file.
enum class Failure { None, Guard, Readback, Timeout, Write, Plan, Measure };
struct Run { Failure failure; unsigned step; bool mutated; };
template<class IO> bool poll(IO &io,uint32_t reg,uint32_t mask,uint32_t bits,uint32_t limit,Run &r) {
    const uint64_t start=io.now_us();
    for(unsigned n=0;n<limit/10u+2u;++n) {
        uint32_t v=0;
        if(!io.guard()){r.failure=Failure::Guard;return false;}
        if(!io.read(reg,v)||v==UINT32_MAX){r.failure=Failure::Readback;return false;}
        if((v&mask)==bits)return true;
        const uint64_t now=io.now_us();if(now<start||now-start>=limit)break;
        io.delay_us(10);
    }
    r.failure=Failure::Timeout;return false;
}
template<class IO> bool execute(IO &io,const Plan &p,Run &r) {
    r={};if(!p.count||p.count>64||!raster(p.image,p.timing)){r.failure=Failure::Plan;return false;}
    for(unsigned i=0;i<p.count;++i){r.step=i;const auto &s=p.step[i];
        if(!io.guard()){r.failure=Failure::Guard;return false;}
        if(s.op==Op::Poll){if(!poll(io,s.reg,s.mask,s.bits,s.limit,r))return false;continue;}
        if(s.op==Op::Update){
            uint32_t v=0,back=0;
            if(!io.read(s.reg,v)||v==UINT32_MAX){r.failure=Failure::Readback;return false;}
            r.mutated=true; // mark before a write that could fail after landing
            if(!io.write(s.reg,((v&~s.mask)|s.bits)&~s.zero)){r.failure=Failure::Write;return false;}
            if(!io.read(s.reg,back)||back==UINT32_MAX||(back&s.mask)!=s.bits){r.failure=Failure::Readback;return false;}
            continue;
        }
        uint32_t begin=0,blank=0;
        if(!io.read(kFrame,begin)||begin==UINT32_MAX||!io.read(0x50f8,blank)||blank==UINT32_MAX){r.failure=Failure::Readback;return false;}
        const uint64_t start=io.now_us(); bool sawActive=false,ok=false;
        for(unsigned n=0;n<s.limit/50u+2u;++n){
            uint32_t v=0;if(!io.guard()){r.failure=Failure::Guard;return false;}
            if(!io.read(s.op==Op::Frames?kFrame:kPosition,v)||v==UINT32_MAX){r.failure=Failure::Readback;return false;}
            if(s.op==Op::Frames){if(((v-begin)&0xffffffu)>=s.bits){ok=true;break;}}
            else {const uint32_t line=v&0x7fffu;const bool inBlank=line>=(blank&0x7fff)||line<((blank>>16)&0x7fff);
                if(!inBlank)sawActive=true;if(sawActive&&inBlank){ok=true;break;}}
            const uint64_t now=io.now_us();if(now<start||now-start>=s.limit)break;io.delay_us(50);
        }
        if(!ok){r.failure=Failure::Timeout;return false;}
    }
    for(unsigned i=0;i<kFields;++i){uint32_t v=0;const auto f=field(i);
        if(!io.guard()||!io.read(f.reg,v)||v==UINT32_MAX||(v&f.mask)!=p.image.bits[i]){r.failure=Failure::Readback;return false;}}
    return true;
}
struct Sample { uint32_t mhz,frames; uint64_t us; bool readback; };
constexpr uint32_t mhz(const Edid::DetailedTiming &t) {
    return t.hTotal()&&t.vTotal()?uint32_t(uint64_t(t.pixelClockKHz)*1000000ull/(uint64_t(t.hTotal())*t.vTotal())):0;
}
inline bool measured(uint32_t expect,const Sample &s) {
    const uint32_t diff=s.mhz>expect?s.mhz-expect:expect-s.mhz;
    return expect && s.frames>=2 && s.us>=300000 && s.us<=500000 && diff<=expect/50u; // 2 percent
}
// Frame-edge aligned samples: <=500 us uncertainty at each endpoint, >=300 ms.
// Scheduling delays beyond the bound fail instead of widening the tolerance.
template<class IO> bool edge(IO &io,uint32_t &frame,uint64_t &stamp,bool &readback) {
    const uint64_t start=io.now_us();uint64_t previous=start;uint32_t old=0;
    if(!io.read(kFrame,old)||old==UINT32_MAX){readback=true;return false;}
    for(unsigned n=0;n<1001;++n){io.delay_us(100);uint32_t cur=0;const uint64_t before=io.now_us();
        if(!io.guard())return false;
        if(!io.read(kFrame,cur)||cur==UINT32_MAX){readback=true;return false;}
        const uint64_t now=io.now_us();if(now<before||before<previous||now<start||now-start>100000)return false;
        if(cur!=old){if(((cur-old)&0xffffffu)!=1 || now-previous>500)return false;frame=cur;stamp=(previous+now)/2;return true;}
        previous=before;old=cur;
    }return false;
}
template<class IO> bool measure(IO &io,uint32_t expect,Sample &s) {
    s={};uint32_t first=0,last=0;uint64_t t0=0,t1=0;
    if(!edge(io,first,t0,s.readback))return false;io.delay_us(300000);
    if(!edge(io,last,t1,s.readback)||t1<=t0)return false;
    s.frames=(last-first)&0xffffffu;s.us=t1-t0;
    s.mhz=uint32_t(uint64_t(s.frames)*1000000000ull/s.us);
    return measured(expect,s);
}
enum class Prepare { Ready, Refused, Readback };
struct State { uint32_t now; bool latched; };
struct Request { uint32_t from,to,now; int rc; Failure failure; Sample target,back; bool restored,latched; };
// Env owns admission, plans and the captured restore image. The host tests
// supply it; there is intentionally NO real-register Env anywhere in the kext.
// prepare must validate both directions before execute; leave keeps all buffers.
template<class Env> Request request(Env &e,State &s,uint32_t to) {
    Request r{};r.from=r.now=s.now;r.to=to;r.rc=N48_SMR_REFUSED;
    if(!e.enabled())return r;
    if(s.latched){r.latched=true;r.rc=N48_SMR_FAILED;return r;}
    if(!e.enter()){r.rc=N48_SMR_BUSY;return r;}
    if(to==s.now){r.rc=N48_SMR_OK;e.leave();return r;}
    Pair pair{};
    const Prepare prepared=e.prepare(s.now,to,pair);
    if(prepared!=Prepare::Ready||!pair.valid||!e.validate(pair.target)||!e.validate(pair.back)){
        r.failure=prepared==Prepare::Readback?Failure::Readback:Failure::Plan;
        if(prepared==Prepare::Readback){s.latched=true;r.latched=true;r.rc=N48_SMR_FAILED;}
        e.leave();return r;
    }
    Run x{};bool ok=execute(e,pair.target,x);
    if(ok){ok=measure(e,mhz(pair.target.timing),r.target);if(!ok)x.failure=r.target.readback?Failure::Readback:Failure::Measure;}
    if(ok){s.now=to;r.now=to;r.rc=N48_SMR_OK;}
    else {
        r.failure=x.failure;
        // A mismatched readback always retires this engine, even if restored.
        if(x.failure==Failure::Readback)s.latched=true;
        if(x.mutated){Run b{};const bool wrote=execute(e,pair.back,b);
            const bool sampled=wrote&&measure(e,mhz(pair.back.timing),r.back);
            r.restored=wrote&&sampled;
            if(r.restored)r.rc=N48_SMR_RESTORED;
            else {s.latched=true;s.now=0;r.now=0;r.rc=N48_SMR_FAILED;}
        }
    }
    r.latched=s.latched;e.leave();return r;
}
}
#endif
