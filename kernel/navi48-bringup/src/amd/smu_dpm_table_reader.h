#pragma once
#include "smu_boot_dpm.h"

// Six capability tables, in the existing boot order. This helper owns no
// transport, mailbox, lock, epoch or publication. Query must enforce those
// conditions BEFORE each request and AFTER each reply. There is no retry.
// Partial rows are diagnostic data only; callers must require complete and
// validate the capture identity/epoch/serial/deadline before publishing them.
namespace n48dpmreader {
constexpr uint32_t Clocks[6]={2u,3u,9u,6u,7u,1u};
constexpr uint32_t MaxQueries=6u*(1u+n48dpmem::MaxLevels);
enum class Failure { None, Query, Descriptor, Frequency, Table };
struct Result {
    bool complete=false;
    Failure failure=Failure::None;
    uint32_t clock=0,index=0,queryCalls=0;
};
inline const char*reason(Failure f){
    switch(f){case Failure::Descriptor:return "descriptor";
    case Failure::Frequency:return "frequency";case Failure::Table:return "table";
    case Failure::Query:return "query";default:return "none";}
}
template<class Query> Result read(Query&query,n48dpmem::BootTables&out){
    Result r;
    n48dpmem::Table*rows[]={&out.u,&out.f,&out.dcf,&out.disp,&out.dpp,&out.soc};
    for(auto row:rows)*row=n48dpmem::Table{};
    auto request=[&](uint32_t index,uint32_t&value){
        r.index=index;
        if(r.queryCalls>=MaxQueries){r.failure=Failure::Query;return false;}
        ++r.queryCalls; // a callback invocation is not evidence a message was sent
        if(!query((r.clock<<16)|index,value)){r.failure=Failure::Query;return false;}
        return true;
    };
    for(unsigned row=0;row<6;++row){
        r.clock=Clocks[row];auto&t=*rows[row];
        if(!request(255u,t.descriptor))return r;
        if(!n48dpmem::boot_descriptor_count(t.descriptor,t.count)){
            r.failure=Failure::Descriptor;return r;
        }
        for(uint32_t i=0;i<t.count;++i){
            uint32_t value=0;if(!request(i,value))return r;
            if(!n48dpmem::boot_level_mhz(value,t.mhz[i])||(i&&t.mhz[i]<t.mhz[i-1])){
                r.failure=Failure::Frequency;return r;
            }
        }
        if(!n48dpmem::boot_table_valid(t)){r.failure=Failure::Table;return r;}
    }
    r.complete=true;return r;
}
}
