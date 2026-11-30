/* M101 record: groups[3], status, grid[3], threadBase[3], groupBase[3], ceilGrid[3].
 * 64 bytes, four-byte alignment. Shader pointer addresses word 4. Status 0 is
 * active, 1 inactive, 2 invalid. Input is frozen by a GPU copy before conversion. */
#ifndef N48_M4DISPATCH101_H
#define N48_M4DISPATCH101_H
#include <stdint.h>
#include <string.h>
static inline void n48m101_record(const uint32_t in[6],const uint32_t shape[3],const uint32_t limits[7],uint32_t out[16]) {
    memset(out,0,64);out[3]=2;uint64_t product=1;
    for(unsigned d=0;d<3;d++) {if(!in[d+3] || in[d+3]>limits[d] || in[d+3]>limits[6]/product)return;product*=in[d+3];}
    out[3]=1;uint32_t groups[3];
    for(unsigned d=0;d<3;d++) {
        uint32_t n=in[d+3],full=in[d]/n,tail=in[d]%n;
        if(full>limits[d+3]){out[3]=2;return;}if(!in[d])return;
        if(shape[d]==n) {if(!full)return;groups[d]=full;}
        else if(shape[d]==tail && tail) {groups[d]=1;out[7+d]=full*n;out[10+d]=full;}
        else return;
        out[4+d]=in[d];out[13+d]=full+(tail!=0);
    }
    for(unsigned d=0;d<3;d++)out[d]=groups[d];
    out[3]=0;
}
#endif
