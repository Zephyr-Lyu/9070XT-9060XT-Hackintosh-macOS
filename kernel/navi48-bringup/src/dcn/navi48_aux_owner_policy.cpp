// Separate TU AND namespace: preserve Bringup's older boot EdidAux definition,
// including its inline symbols. Include C types and the ABI outside the private
// namespace first; the nested pure headers only depend on those guarded files.
#include <stdint.h>
#include <stddef.h>
#include "../Navi48AuxOwner.h"
namespace n48auxowner_private {
#include "../../../../framebuffer/rdna4fb/src/i2cowner.hpp"
}
namespace n48auxowner {
bool validatePhase(const Request&q){return n48auxowner_private::I2cOwner::valid(q);}
bool executePhase(const Environment&e,const Request&q,Reply&r){
 n48auxowner_private::I2cAux::Environment env{{e.context,e.transfer,e.delay},e.now,
  [](void*,uint64_t)->bool{return false;}};
 return n48auxowner_private::I2cOwner::execute(env,q,r);
}
}
