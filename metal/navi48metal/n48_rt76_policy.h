/* M76: bounded private dynamic-library envelope; no executable serialization. */
#ifndef N48_RT76_POLICY_H
#define N48_RT76_POLICY_H
#include <stdint.h>
#include <stddef.h>
#define N48D76_MAX_BYTES (16u*1024u*1024u)
#define N48D76_MAX_FUNCTIONS 256u
static inline int n48d76_budget(uint64_t total,uint64_t next) {
    return total<=N48D76_MAX_BYTES && next<=N48D76_MAX_BYTES-total;
}
static inline int n48d76_symbol(const char *s,size_t n) {
    if(!s || !n || n>1024)return 0;
    for(size_t i=0;i<n;i++)if(!((s[i]>='a'&&s[i]<='z')||(s[i]>='A'&&s[i]<='Z')||s[i]=='_'||s[i]=='.'||s[i]=='$'||(i&&s[i]>='0'&&s[i]<='9')))return 0;
    return 1;
}
#endif
