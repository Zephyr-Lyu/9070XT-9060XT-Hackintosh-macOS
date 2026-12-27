#pragma once
#include <stdint.h>
namespace n48hdlim {
// A parked pipe needs an idle encoder index, never a DP link. Reject any
// mapping other than a permutation, and never touch a live HPD or main AUX.
inline unsigned spare(unsigned mainPhy,unsigned mainAux,unsigned mask,unsigned auxMap) {
    if(mainPhy>=3 || mainAux>=3 || mask!=(1u<<mainPhy) || ((auxMap>>(2*mainPhy))&3)!=mainAux) return 3;
    unsigned seen=0, spare=3;
    for(unsigned i=0;i<3;i++) {
        unsigned a=(auxMap>>(2*i))&3;
        seen|=1u<<a;
        if(i!=mainPhy && i!=mainAux && a!=mainAux) spare=i;
    }
    return seen==7 ? spare : 3;
}
inline bool matches(unsigned actual,unsigned candidate,unsigned ht,unsigned vt,unsigned targetH,unsigned targetV) {
    return candidate>=30000 && candidate<=360000 && actual>=30000 && actual<=360000 &&
           ht && vt && ht==targetH && vt==targetV &&
           (actual>candidate?actual-candidate:candidate-actual)<=3500;
}
}
