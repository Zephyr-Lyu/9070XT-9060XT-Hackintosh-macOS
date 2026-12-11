#pragma once
#include "smu_dpm_table_reader.h"
#include "display_memory_state.h"
#include "smu_dal_pure.h"
#include "../Navi48OwnedClockABI.h"

// One owned NumOfDisplays -> ACK -> fresh capability-table transaction.
// This is not a frequency/policy request and is not called by the boot path.
// Parts must retain the display reservation and the shared SMU lock throughout
// run(). Its view() is CPU-only and must prove ALL physical streams, including
// GOP/firmware streams, rather than infer coverage from the native observer.
namespace n48refresh {
constexpr uint64_t BudgetUs=1000000;
constexpr uint32_t MaxMessages=1u+4u+n48dpmreader::MaxQueries;
enum class Channel { Dal, Ppsmc };
enum class Phase { Fresh, Refused, Notification, Identity, Tables, Complete, Failed };
enum class Fault { None, Context, Mailbox, Deadline, Rejected, Provenance, Identity, Table, Observer };
struct View {
    n48dm::Scope scope{};
    uintptr_t mapping=0; uint64_t mappingBytes=0;
    uint64_t generation=0,epoch=0,leaseSerial=0,deadlineUs=0;
    uint32_t owner=0,active=0,prepared=0,physical=0,pipes[3]{};
    bool completeCoverage=false,exclusive=false,online=false,quarantined=true;
    bool qualified=false,notification=false,ack=false;
};
inline bool topology(const View&v){
    if(!v.completeCoverage||!v.active||(v.active&~7u)||v.active!=v.prepared||
       !v.physical||(v.physical&~15u))return false;
    uint32_t unionMask=0;
    for(unsigned i=0;i<3;++i){
        if(!(v.active&(1u<<i))){if(v.pipes[i])return false;continue;}
        if(!n48dm::valid_pipes(i,v.pipes[i])||(unionMask&v.pipes[i]))return false;
        unionMask|=v.pipes[i];
    }
    return unionMask==v.physical;
}
inline bool usable(const View&v){
    return v.scope.device&&v.scope.boot&&v.scope.boot!=UINT64_MAX&&v.mapping&&
        v.mappingBytes>=uint64_t(n48dal::kPpsmcResp)*4u+4u&&v.generation&&
        v.epoch&&v.epoch!=UINT64_MAX&&v.owner&&v.leaseSerial&&
        v.exclusive&&v.online&&!v.quarantined&&topology(v);
}
inline bool same(const View&a,const View&b){
    if(!usable(b)||!n48dm::same(a.scope,b.scope)||a.mapping!=b.mapping||
       a.mappingBytes!=b.mappingBytes||a.generation!=b.generation||a.epoch!=b.epoch||
       a.owner!=b.owner||a.leaseSerial!=b.leaseSerial||a.deadlineUs!=b.deadlineUs||a.active!=b.active||
       a.prepared!=b.prepared||a.physical!=b.physical)return false;
    for(unsigned i=0;i<3;++i)if(a.pipes[i]!=b.pipes[i])return false;
    return true;
}
struct Mailbox { uint32_t msg=0,arg=0,resp=0; };
inline bool same(Mailbox a,Mailbox b){return a.msg==b.msg&&a.arg==b.arg&&a.resp==b.resp;}
struct Report {
    Phase phase=Phase::Fresh,failedAt=Phase::Fresh; Fault fault=Fault::None;
    uint32_t messages=0,queries=0,response=0,clock=0,index=0;
    bool notificationSent=false,notificationAck=false,published=false;
};
struct Observation {
    uint64_t epochBefore=0,epochAfter=0,serialBefore=0,serialAfter=0;
    bool copied=false,quarantined=false;
    n48dpmem::BootTables tables{};
    Navi48OwnedClockMessage trace[MaxMessages]{};
    void reset(){
        // A value-initialized temporary here occupies almost 4 KiB in the
        // kernel build. Copy immutable storage directly into the caller's
        // buffer instead; nested refresh entries must not stack those copies.
        static const Observation empty{};
        *this=empty;
    }
};
static_assert(MaxMessages==NAVI48_OWNED_CLOCK_MAX_MESSAGES,"trace bound");
// Receipt never grants a UCLK floor, thermal qualification or 720 MHz. It is
// valid only for the original still-held display lease and exact traffic serial.
class Capture {
    View owner{}; n48dpmem::BootTables tables{}; bool ready=false;
    template<class Parts> friend class Transition;
public:
    void reset(){
        // Preserve View's nonzero defaults without an automatic Capture copy.
        static const Capture empty{};
        *this=empty;
    }
    bool copy(const View&current,uint64_t serial,n48dpmem::BootTables&out)const{
        out={};
        if(!ready||!same(owner,current)||!current.notification||!current.ack||
           serial!=tables.serial)return false;
        out=tables;return true;
    }
};
template<class Parts> class Transition {
    Parts*p=nullptr; Report r{}; View expected{}; Capture capture{};
    Observation*observation=nullptr;n48dpmem::BootTables tables{};
    uint64_t serial=0,last=0,deadline=0; Mailbox previous[2]{};
    static uint32_t msgreg(Channel c){return c==Channel::Dal?n48dal::kRegMsg:n48dal::kPpsmcMsg;}
    static uint32_t argreg(Channel c){return c==Channel::Dal?n48dal::kRegArg:n48dal::kPpsmcArg;}
    static uint32_t respreg(Channel c){return c==Channel::Dal?n48dal::kRegResp:n48dal::kPpsmcResp;}
    Mailbox read(Channel c){return {p->read(msgreg(c)),p->read(argreg(c)),p->read(respreg(c))};}
    bool fail(Fault f){
        r.failedAt=r.phase;r.phase=r.messages?Phase::Failed:Phase::Refused;r.fault=f;
        capture.reset();
        if(observation){observation->tables=tables;observation->copied=false;}
        // A request already sent cannot be undone. Retain exclusion, never
        // reset a mailbox, replay a command or retag the boot cache.
        if(r.messages)p->retain_failure();
        return false;
    }
    bool guard(){
        View v{};
        if(!p->view(v)||!same(expected,v)||v.notification!=expected.notification||
           v.ack!=expected.ack||p->serial()!=serial)return fail(Fault::Context);
        const auto now=p->now();
        if(now<last||now>=deadline)return fail(Fault::Deadline);
        last=now;return true;
    }
    bool request(Channel c,uint32_t message,uint32_t param,uint32_t&value){
        value=0;
        if(r.messages>=MaxMessages||!guard())return false;
        if(!p->hardware_current())return fail(Fault::Context);
        if(!guard())return false;
        const unsigned slot=c==Channel::Dal?0u:1u;
        if(!same(previous[0],read(Channel::Dal))||!same(previous[1],read(Channel::Ppsmc)))
            return fail(Fault::Provenance);
        // Validate immediately before the first write, after snapshot reads.
        if(!guard()||serial==UINT64_MAX)return false;
        Navi48OwnedClockMessage*entry=observation?&observation->trace[r.messages]:nullptr;
        const auto sentAt=last;
        if(entry)*entry={(uint32_t)c,message,param,0,0,0,1u,0};
        p->note_traffic();++serial;++r.messages;
        if(c==Channel::Dal)r.notificationSent=true;
        p->write(respreg(c),0);p->write(argreg(c),param);p->write(msgreg(c),message);
        uint32_t response=0;
        for(;;){
            response=p->read(respreg(c));
            const auto now=p->now();
            r.response=response;
            if(entry){entry->response=response;if(response)entry->flags|=2u;
                const auto duration=now>=sentAt?now-sentAt:UINT64_MAX;
                entry->elapsed_us=duration>UINT32_MAX?UINT32_MAX:(uint32_t)duration;}
            if(now<last||now>=deadline)return fail(Fault::Deadline);
            last=now;
            if(response)break;
            p->sleep_ms();
        }
        r.response=response;
        // Completion belongs to this transaction only if both channels and
        // all CPU provenance still agree. A late reply is never accepted.
        const auto reply=read(c);
        if(entry){entry->reply_message=reply.msg;entry->reply_argument=reply.arg;}
        if(!guard())return false;
        if(reply.msg!=message||reply.resp!=response||
           !same(previous[1u-slot],read(c==Channel::Dal?Channel::Ppsmc:Channel::Dal)))
            return fail(Fault::Provenance);
        if(entry)entry->flags|=4u;
        if(response!=1u)return fail(Fault::Rejected);
        if(!p->hardware_current())return fail(Fault::Context);
        if(!guard())return false;
        if(entry)entry->flags|=8u;
        previous[slot]=reply;value=reply.arg;return true;
    }
public:
    Transition()=default;
    explicit Transition(Parts&parts,Observation*record=nullptr):p(&parts),observation(record){}
    void reset(Parts&parts,Observation*record=nullptr){
        p=&parts;r={};expected={};capture.reset();observation=record;
        __builtin_memset(&tables,0,sizeof(tables));
        serial=0;last=0;deadline=0;previous[0]={};previous[1]={};
    }
    const Report&report()const{return r;}
    const Capture&receipt()const{return capture;}
    bool run(){
        if(!p||r.phase!=Phase::Fresh)return false;
        if(!p->view(expected)||!usable(expected)||!expected.qualified||
           expected.notification||expected.ack||expected.epoch>=UINT64_MAX-1u)
            return fail(Fault::Context);
        serial=p->serial();last=p->now();
        if(!serial||serial>UINT64_MAX-MaxMessages||last>UINT64_MAX-BudgetUs)
            return fail(Fault::Context);
        deadline=last+BudgetUs;
        if(expected.deadlineUs&&expected.deadlineUs<deadline)deadline=expected.deadlineUs;
        if(deadline<=last)return fail(Fault::Deadline);
        previous[0]=read(Channel::Dal);previous[1]=read(Channel::Ppsmc);
        if(previous[0].resp!=1u||previous[1].resp!=1u)return fail(Fault::Mailbox);
        if(!guard())return false;
        r.phase=Phase::Notification;
        if(!p->hardware_current())return fail(Fault::Context);
        if(!guard())return false;
        // Invalidates the boot epoch BEFORE the notification, even if an
        // asynchronous cancellation prevents the subsequent firmware write.
        if(!p->begin_notification(expected,n48dm::count(expected.active)))return fail(Fault::Observer);
        ++expected.epoch;expected.notification=true;expected.qualified=false;
        uint32_t value=0;
        if(!request(Channel::Dal,0x0eu,n48dm::count(expected.active),value))return false;
        if(!p->acknowledge(expected))return fail(Fault::Observer);
        expected.ack=true;r.notificationAck=true;
        if(!guard())return false;
        tables.epoch=expected.epoch;
        r.phase=Phase::Identity;
        if(!request(Channel::Ppsmc,2u,0,tables.firmware))return false;
        if(tables.firmware!=0x685000u)return fail(Fault::Identity);
        if(!request(Channel::Ppsmc,3u,0,tables.driverIf))return false;
        if(tables.driverIf!=0x33u)return fail(Fault::Identity);
        if(!request(Channel::Ppsmc,12u,0,tables.featuresLo))return false;
        if((tables.featuresLo&n48dpmem::BootRequiredFeatures)!=n48dpmem::BootRequiredFeatures)
            return fail(Fault::Identity);
        if(!request(Channel::Ppsmc,13u,0,tables.featuresHi))return false;
        r.phase=Phase::Tables;
        auto query=[&](uint32_t param,uint32_t&out){return request(Channel::Ppsmc,0x1fu,param,out);};
        const auto result=n48dpmreader::read(query,tables);
        r.queries=result.queryCalls;r.clock=result.clock;r.index=result.index;
        if(!result.complete){if(r.fault==Fault::None)return fail(Fault::Table);return false;}
        tables.serial=serial;tables.capturedUs=last;
        if(!n48dpmem::valid_boot_tables(tables))return fail(Fault::Table);
        if(!guard())return false;
        if(!p->hardware_current())return fail(Fault::Context);
        if(!guard())return false;
        if(!p->publish(expected,tables.serial))return fail(Fault::Observer);
        if(!guard())return false;
        capture.owner=expected;capture.tables=tables;capture.ready=true;
        if(observation)observation->tables=tables;
        r.published=true;r.phase=Phase::Complete;return true;
    }
};
}
