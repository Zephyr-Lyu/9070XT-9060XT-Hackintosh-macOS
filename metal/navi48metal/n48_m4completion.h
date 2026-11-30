/* M95: one-shot feedback tickets. Callers serialize mutations; timeout does
 * not mean GPU retirement and must never release GPU-owned resources. */
#ifndef N48_M4COMPLETION_H
#define N48_M4COMPLETION_H
typedef struct { unsigned ready,delivered,timed_out; } n48m4completion;
static inline int n48m4completion_finish(n48m4completion *s,int timeout) {
    if(s->ready)return 0;
    s->ready=1;s->timed_out=timeout!=0;return 1;
}
static inline int n48m4completion_take(n48m4completion *s) {
    if(!s->ready || s->delivered)return 0;
    s->delivered=1;return 1;
}
#endif
