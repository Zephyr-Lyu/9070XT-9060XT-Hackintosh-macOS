#pragma once
#include <stdint.h>
#include <errno.h>
// Observation only. All calls hold the existing N48S.mu. No lock, allocation,
// I/O, driver request, sleep or policy decision is made here. Never wraps counts.
enum { N48BT_STATUS=0, N48BT_PRESENT=1 };
enum { N48BT_IDLE=0, N48BT_WAIT_PRESENT=1, N48BT_NEED_BASELINE=2, N48BT_WAIT_PROGRESS=3 };
enum { N48BT_CLOCK_BAD=1, N48BT_COUNTER_BAD=2, N48BT_SATURATED=4 };
typedef struct {
    uint64_t status_calls,present_calls,status_busy,present_busy,status_ok,present_ok,other_errors;
    uint64_t episodes,accepted_episodes,progress_episodes,aborted,invalid_status,counter_resets;
    uint64_t first_busy_ns,last_busy_ns,accepted_ns,progress_ns,last_event_ns,last_publish_ns;
    uint64_t baseline_presents,baseline_latched,last_presents,last_latched;
    uint64_t accepted_episode,progress_episode;
    unsigned phase,flags,have_time,have_status,have_publish;
} n48bt_t;
static inline void n48bt_inc(n48bt_t *s,uint64_t *value) {
    if(*value==UINT64_MAX)s->flags|=N48BT_SATURATED;
    else ++*value;
}
static inline void n48bt_abort(n48bt_t *s) {
    if(s->phase!=N48BT_IDLE){n48bt_inc(s,&s->aborted);s->phase=N48BT_IDLE;}
}
static inline void n48bt_time(n48bt_t *s,uint64_t now) {
    if(s->have_time&&now<s->last_event_ns){s->flags|=N48BT_CLOCK_BAD;n48bt_abort(s);}
    s->last_event_ns=now;s->have_time=1;
}
static inline void n48bt_scope(n48bt_t *s,int ordinary_active_dp) {
    if(!ordinary_active_dp)n48bt_abort(s);
}
static inline void n48bt_response(n48bt_t *s,int eligible,int operation,int rc,uint64_t now) {
    if(!eligible){n48bt_scope(s,0);return;}
    n48bt_time(s,now);
    n48bt_inc(s,operation==N48BT_STATUS?&s->status_calls:&s->present_calls);
    if(rc==-EBUSY){
        n48bt_inc(s,operation==N48BT_STATUS?&s->status_busy:&s->present_busy);
        if(s->phase==N48BT_IDLE){n48bt_inc(s,&s->episodes);s->first_busy_ns=now;}
        s->last_busy_ns=now;s->phase=N48BT_WAIT_PRESENT;
    }else if(rc==0){
        n48bt_inc(s,operation==N48BT_STATUS?&s->status_ok:&s->present_ok);
        if(operation==N48BT_PRESENT&&s->phase==N48BT_WAIT_PRESENT&&!s->flags){
            if(s->accepted_episode!=s->episodes)n48bt_inc(s,&s->accepted_episodes);
            s->accepted_episode=s->episodes;s->accepted_ns=now;s->phase=N48BT_NEED_BASELINE;
        }
    }else{n48bt_inc(s,&s->other_errors);n48bt_abort(s);}
}
static inline void n48bt_status(n48bt_t *s,int eligible,int usable,uint64_t presents,uint64_t latched,uint64_t now) {
    if(!eligible){n48bt_scope(s,0);return;}
    n48bt_time(s,now);
    if(!usable){n48bt_inc(s,&s->invalid_status);n48bt_abort(s);return;}
    if(s->have_status&&(presents<s->last_presents||latched<s->last_latched)){
        n48bt_inc(s,&s->counter_resets);s->flags|=N48BT_COUNTER_BAD;n48bt_abort(s);
    }
    s->last_presents=presents;s->last_latched=latched;s->have_status=1;
    if(s->flags)return;
    // Establish a NEW baseline after the accepted post-BUSY PRESENT. A latch
    // already in flight before BUSY, or the first successful STATUS, is not
    // evidence of continued scanout. Require later advances of BOTH counters.
    if(s->phase==N48BT_NEED_BASELINE){
        s->baseline_presents=presents;s->baseline_latched=latched;s->phase=N48BT_WAIT_PROGRESS;
    }else if(s->phase==N48BT_WAIT_PROGRESS&&presents>s->baseline_presents&&latched>s->baseline_latched){
        n48bt_inc(s,&s->progress_episodes);s->progress_episode=s->episodes;
        s->progress_ns=now;s->phase=N48BT_IDLE;
    }
}
static inline int n48bt_publish_due(n48bt_t *s,uint64_t now) {
    n48bt_time(s,now);
    if(!s->have_publish||now<s->last_publish_ns||now-s->last_publish_ns>=10000000000ull){
        s->last_publish_ns=now;s->have_publish=1;return 1;
    }
    return 0;
}
