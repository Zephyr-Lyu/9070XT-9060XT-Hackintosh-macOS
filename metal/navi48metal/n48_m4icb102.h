#ifndef N48_M4ICB102_H
#define N48_M4ICB102_H
#include <stdint.h>
/* CPU revisions and GPU replay generations are different clocks. Replaying the
 * same CPU revision preserves all earlier reset/copy operations. */
static inline int n48m102_authored_changed(uint64_t previous,uint64_t captured) {return previous!=captured;}
static inline int n48m102_replace_snapshot(uint64_t previous,uint64_t captured,uint64_t base) {return previous==UINT64_MAX || captured<previous || previous<base;}
static inline int n48m102_copy_compatible(uint64_t st,uint64_t dt,unsigned sc,unsigned dc,int sp,int dp,int sb,int db) {
    return st==dt && sc==dc && sp==dp && sb==db;
}
#endif
