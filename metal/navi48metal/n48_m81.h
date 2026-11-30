/* M81: pure boundary arithmetic. No driver or framework dependencies. */
#ifndef N48_M81_H
#define N48_M81_H
#include <stdint.h>
#include <math.h>
static inline int n48m81_span(uint64_t base,uint64_t size,uint64_t address,uint64_t length,uint64_t *offset) {
    if(!base || address<base || address-base>=size || length>size-(address-base))return 0;
    if(offset)*offset=address-base;
    return 1;
}
/* Legacy GPU times are seconds. Framework feedback accepts host clock ticks.
 * Convert seconds to ticks using mach_timebase_info, including overflow checks. */
static inline uint64_t n48m81_ticks(double seconds,uint32_t numer,uint32_t denom) {
    if(!isfinite(seconds) || seconds<=0 || !numer || !denom)return 0;
    long double ticks=(long double)seconds*1000000000.0L*denom/numer;
    if(ticks>=(long double)UINT64_MAX)return UINT64_MAX;
    return (uint64_t)ticks;
}
static inline int n48m81_indirect(uint64_t offset,uint64_t size,uint64_t bytes) {
    return !(offset&3) && offset<=size && bytes<=size-offset;
}
#endif
