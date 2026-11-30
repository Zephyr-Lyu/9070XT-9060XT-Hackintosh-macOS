#include <assert.h>
#include <stdio.h>
#include "n48_mode_busy.h"
int main(void) {
    n48mb_t s={0};
    // Repeated polls cannot restart the timeout.
    assert(n48mb_defer(&s,2,1,-EBUSY,100));
    for(unsigned i=1;i<50;i++)assert(n48mb_defer(&s,2,1,-EBUSY,100+i*100000000ull));
    assert(!n48mb_defer(&s,2,1,-EBUSY,5000000100ull));
    assert(!n48mb_defer(&s,2,1,-EBUSY,6000000100ull));
    // A successful request ends the grace period; another lease starts anew.
    assert(!n48mb_defer(&s,2,1,0,6000000200ull)&&!s.waiting);
    assert(n48mb_defer(&s,2,1,-EBUSY,6000000300ull));
    assert(!n48mb_defer(&s,2,1,-EIO,6000000400ull));
    assert(!n48mb_defer(&s,0,1,-EBUSY,1));
    assert(!n48mb_defer(&s,1,1,-EBUSY,1));
    assert(!n48mb_defer(&s,2,0,-EBUSY,1));
    assert(n48mb_defer(&s,2,1,-EBUSY,100));
    assert(!n48mb_defer(&s,2,1,-EBUSY,99));
    s=(n48mb_t){0};assert(n48mb_defer(&s,2,1,-EBUSY,0));
    assert(!n48mb_defer(&s,2,1,-EBUSY,5000000000ull));
    n48df_t sm; n48df_init(&sm,0); n48df_mark_acquired(&sm); n48df_activate(&sm,3);
    s=(n48mb_t){0};
    assert(!n48mb_present_result(&s,&sm,2,-EBUSY,100));
    assert(sm.state==N48DF_ACTIVE&&sm.acquired&&!sm.released&&sm.presents==0&&sm.drops==1);
    assert(!n48mb_present_result(&s,&sm,2,0,200));
    assert(sm.state==N48DF_ACTIVE&&sm.presents==1&&!s.waiting);
    assert(!n48mb_present_result(&s,&sm,2,-EBUSY,300));
    assert(n48mb_present_result(&s,&sm,2,-EBUSY,5000000300ull));
    assert(sm.state==N48DF_OFF&&sm.released);
    puts("PASS: transient secondary BUSY, fixed deadline, successful resume, permanent errors, DP isolation, inactive state and clock regression");
}
