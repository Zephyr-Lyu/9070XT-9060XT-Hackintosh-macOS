#pragma once
#include "smu_board_series.h"

// A completed private-start capture can admit another diagnostic READ.
// MetricsCounter's monotonicity is not known for IF33 and is not a transport
// receipt. This helper grants neither live sensor validity nor clock policy.
// Keep the original report and observation enum unchanged for existing readers.
namespace n48boardref {
template<class Report> bool diagnostic_reference(const Report&r){
 constexpr unsigned count=sizeof(r.samples)/sizeof(r.samples[0]);
 static_assert(count==2||count==4,"known private capture layouts only");
 constexpr uint64_t budget=count==4?n48boardseries::BudgetUs:n48board::BudgetUs;
 if(r.version!=(count==4?2u:1u)||r.bytes!=sizeof(r)||r.reserved||
    r.state!=n48board::State::Captured||r.failure!=n48board::Failure::None||
    r.count!=count||r.attempted!=1||
    (r.observation!=n48board::Observation::AdvancingCandidate&&r.observation!=n48board::Observation::Counter)||
    r.profile.firmware!=0x685000||r.profile.driverIf!=0x33||r.profile.scpm!=0x40000000||
    r.profile.reserved||!r.profile.epoch||!(r.profile.featuresLo&2u)||
    !r.startUs||r.endUs<r.startUs||r.endUs-r.startUs>=budget||
    !r.serialStart||r.serialStart>UINT64_MAX-count||r.serialEnd!=r.serialStart+count)return false;
 uint64_t copied=r.startUs;
 for(unsigned i=0;i<count;++i){
  const auto&s=r.samples[i];
  const uint64_t minimum=count==4?n48boardseries::AtUs[i]:(i?n48board::SeparationUs:0);
  if(s.sentUs<copied||s.copiedUs<s.sentUs||s.copiedUs>r.endUs||
     s.sentUs-r.startUs<minimum||(count==2&&i&&s.sentUs-copied<n48board::SeparationUs)||
     s.reply.sent!=1||s.reply.response!=1||s.reply.reserved||
     s.serial!=r.serialStart+i+1||s.poison!=((i&1u)?0x5au:0xa5u)||
     s.changedEnd!=n48board::ExternalBytes)return false;
  uint32_t changed=0;
  for(unsigned j=0;j<n48board::RawBytes;++j)if(s.raw[j]!=s.poison)changed=j+1;
  if(changed!=n48board::ExternalBytes||!n48board::plausible(n48board::project(s.raw)))return false;
  copied=s.copiedUs;
 }
 return true;
}
}
