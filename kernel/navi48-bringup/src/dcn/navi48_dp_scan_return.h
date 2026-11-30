#pragma once
#include "navi48_dp_pair_runtime.h"

// Retained under gScan.lock. Preserve the complete original slot identities,
// not a table reconstructed from a scanout address. Both tables remain owned;
// none of these operations releases a BO, writer gate or HDMI lease.
namespace n48dpscanreturn {
struct Original {
 n48scan::Table table{}, privateTable{};
 uint32_t generation=0,lease=0,pitch=0;
 uint64_t mc=0;
 bool captured=false,returning=false,restored=false;
 bool matches(uint32_t g,uint32_t l)const {
  return captured&&g&&l&&generation==g&&lease==l;
 }
 bool capture(const n48scan::Table&t,uint32_t g,uint32_t l,uint32_t p) {
  if(captured||!g||!l||p!=3840||t.pendActive)return false;
  const uint64_t front=t.front<n48scan::kMaxSlots&&t.s[t.front].used?
    t.s[t.front].mc:t.front==n48scan::kNoSlot?t.consoleMc:0;
  if(!front||!n48dppair::allocation(t,front,p))return false;
  table=t;generation=g;lease=l;pitch=p;mc=front;captured=true;return true;
 }
 bool end(n48dppair::Runtime&r,dcn41_dev&dev,n48scan::FcExt&fc,
          const n48scan::Table&t,uint32_t g,uint32_t l) {
  if(!matches(g,l)||restored||n48dppair::failed(r))return false;
  // Admission stays closed while the caller polls a genuine pending flip.
  returning=true;
  if(r.ended&&!r.live)return true;
  if(!n48dppair::end(r,dev,fc,t))return false;
  privateTable=t;return true;
 }
 bool resume(n48dppair::Runtime&r,dcn41_dev&dev,n48scan::Table&live,
             uint32_t g,uint32_t l,uint64_t originalMc,uint32_t p) {
  if(!matches(g,l)||!returning||restored||originalMc!=mc||p!=pitch||
     live.pendActive||table.pendActive||n48dppair::failed(r))return false;
  auto original=table;
  // Reads only HUBP0; HUBP3 is disabled after the single-pipe restore.
  if(!n48dppair::resume_single(r,dev,original,mc,pitch))return false;
  live=original;restored=true;return true;
 }
};
}
