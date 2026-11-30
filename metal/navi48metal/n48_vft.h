/* M71 shared table storage policy; reusable by intersection-table host objects. */
#ifndef N48_VFT_H
#define N48_VFT_H
#include <stdint.h>
#include <stddef.h>
#define N48V_MAX_COUNT 1024u
#define N48V_MAX_CANDIDATES 256u
#define N48V_ERROR 171
static inline int n48v_range(uint64_t start,uint64_t length,uint64_t count) { return start<=count && length<=count-start; }
static inline size_t n48v_bytes(uint64_t count) { return count<=N48V_MAX_COUNT?(size_t)(count+2)*4:0; }
static inline uint32_t n48v_word(uint32_t index,uint32_t count) { return index<count && count<=N48V_MAX_COUNT?index+2:1; }
static inline int n48v_handle_ok(uintptr_t owner,uintptr_t table,unsigned stage,unsigned tableStage,uint32_t id) { return owner && owner==table && stage==tableStage && id>0 && id<=N48V_MAX_CANDIDATES; }
#endif
