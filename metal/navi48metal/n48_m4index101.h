/* M101: bounded conversion is limited by storage-buffer descriptors, not an
 * unrelated acceleration-structure scratch policy. All arithmetic is uint64. */
#ifndef N48_M4INDEX101_H
#define N48_M4INDEX101_H
#include <stdint.h>
static inline int n48m101_index_span(uint64_t length,uint64_t count,uint64_t max_storage) {
    return length<=UINT32_MAX && ((length+3)&~UINT64_C(3))<=max_storage && count<=max_storage/4;
}
#endif
