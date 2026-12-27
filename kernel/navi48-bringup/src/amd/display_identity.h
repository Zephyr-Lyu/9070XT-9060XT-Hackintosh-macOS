#pragma once
#include <stdint.h>
namespace n48identity {
inline bool valid(const uint8_t *p) {
    if (!p || p[0] || p[7]) return false;
    for (unsigned i=1;i<=6;++i) if (p[i]!=255) return false;
    uint8_t sum=0;
    for(unsigned i=0;i<128;++i) sum+=p[i];
    return !sum;
}
// #29: change only the OS-facing copy. Extension counts may be normalized
// independently by RDNA4FB and the DP transport.
inline bool distinct(const uint8_t *primary,uint8_t *secondary,unsigned slot) {
    if ((slot!=1 && slot!=2) || !valid(primary) || !valid(secondary)) return false;
    for(unsigned i=0;i<126;++i) if(primary[i]!=secondary[i]) return false;
    secondary[15]^=slot==1?0x80:0x40;
    uint8_t sum=0;
    for(unsigned i=0;i<127;++i) sum+=secondary[i];
    secondary[127]=(uint8_t)(0u-sum);
    return true;
}
}
