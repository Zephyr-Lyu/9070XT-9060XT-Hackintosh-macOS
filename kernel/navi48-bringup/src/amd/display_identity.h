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
// Compare the binary vendor, product and serial only. Input and timings
// differ across DP/HDMI. Never change a transport or training EDID.
inline uint64_t key(const uint8_t *p) {
    if (!valid(p)) return 0;
    uint64_t v=0;
    for(unsigned i=8;i<16;++i) v=(v<<8)|p[i];
    return v;
}
inline bool distinct(const uint8_t *primary,uint8_t *secondary,unsigned index,uint64_t peer=0) {
    if (index!=1 && index!=2) return false;
    const uint64_t raw=key(secondary), main=key(primary);
    if (!raw || (raw!=main && raw!=peer)) return false;
    // One alternate may coincide with a real serial on the other port.
    uint8_t mask=index==1?0x80:0x40;
    if ((raw^mask)==main || (raw^mask)==peer) mask=0xc0;
    secondary[15]^=mask;
    uint8_t sum=0;
    for(unsigned i=0;i<127;++i) sum+=secondary[i];
    secondary[127]=(uint8_t)(0u-sum);
    return true;
}
}
