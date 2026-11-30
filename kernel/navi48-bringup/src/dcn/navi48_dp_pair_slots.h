#pragma once
#include "navi48_scanout_pure.h"
#include "navi48_dp_pair_present.h"
// Adapter for the actual scanout Table, host-only until all runtime callers are converted.
// Hold means retain pins; it does NOT request an automatic console/mode restore.
namespace n48dppair {
inline bool reusable(const n48scan::Table &t,unsigned slot,const Sample &s,bool faulted) {
    if(faulted || !s.valid || s.pending0 || s.pending3)return false;
    return n48scan::slot_reusable(t,slot,s.earliest0,true) &&
           n48scan::slot_reusable(t,slot,s.earliest3,true) &&
           (slot<n48scan::kMaxSlots && (!t.s[slot].used ||
            (t.s[slot].mc!=s.address0 && t.s[slot].mc!=s.address3)));
}
struct DropPlan { uint8_t drop; bool hold; };
inline DropPlan drop_plan(const n48scan::Table &t,uint8_t requested,const Sample &s,bool faulted) {
    // All-or-nothing across the buffer's registered slots.
    for(unsigned i=0;i<n48scan::kMaxSlots;++i)
        if((requested&(1u<<i)) && !reusable(t,i,s,faulted))return {0,true};
    return {requested,false};
}
}
