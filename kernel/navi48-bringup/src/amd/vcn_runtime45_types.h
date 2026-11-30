// VCN45-BEGIN
#pragma once
#include "vcn_ring.h"
#include "psp_owner_pure.h"
namespace n48vcnrt {
struct TestEvidence {
 n48vcn::RingResult ring;
 n48psp::Evidence fw,table;
 uint64_t addresses[4],tmr;
 uint32_t retainedMask,attempted,elapsedUs,phase,pspPoisoned;
};
struct TestState {uint32_t attempted;};
}
// VCN45-END
