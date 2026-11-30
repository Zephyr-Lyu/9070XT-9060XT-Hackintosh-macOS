// VCN57-BEGIN
#pragma once
#include "smu_dal_pure.h"
#include "smu_dp_fixed_policy.h"
namespace n48vcn57 {
// Exactly the fixed policy's qualified steady set; DP165 requires its opt-in.
inline bool steady(uint32_t raw,bool allow750) {
 return (raw==24u||raw==25u)&&n48fixed::dcfAccepted(n48dal::did_khz(4500000u,raw),allow750);
}
inline bool powered(uint32_t raw) {return (raw>=10u&&raw<=22u)||steady(raw,true);}
inline uint32_t did(uint32_t khz) {return khz==750000u?24u:khz==720000u?25u:0u;}
}
// VCN57-END
