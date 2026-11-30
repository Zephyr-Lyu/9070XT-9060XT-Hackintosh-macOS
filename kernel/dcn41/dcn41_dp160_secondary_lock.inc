/* Included by both checked160 executors after rd/wr/poll/fail. Linux
 * optc3_lock selects OTG2, asserts MASTER_UPDATE_LOCK and waits10us for
 * UPDATE_LOCK_STATUS. A failed operation retains the lock and first fault;
 * neither executor retries or performs cleanup IO after uncertain writes.
 * HDMI sync widths/totals, link, surface and pixel clock are never changed.
 */
static bool secondary_lock(DP_SECONDARY_STATE *s,uint32_t *selector) {
 uint32_t lock,old,back;
 if(!rd(s,2,0x1c89,&lock))return false;
 if(lock&0x101u)return fail(s,DP_SECONDARY_VERIFY);
 if(!rd(s,2,0x1c90,&old))return false;
 *selector=old&0x0e000000u;
 if(!wr(s,2,0x1c90,(old&~0x0e000000u)|0x04000000u)||!rd(s,2,0x1c90,&back))return false;
 if((back&0x0e000000u)!=0x04000000u)return fail(s,DP_SECONDARY_VERIFY);
 if(!wr(s,2,0x1c89,lock|1u))return false;
 /* 782: Linux REG_WAIT(UPDATE_LOCK_STATUS, 1, 1us, 10) only WARNS on timeout; we still refuse, but allow 5 ms
  * (under one 165 Hz HDMI frame, 6.06 ms) because each guarded read is far slower than 1 us. */
 const struct dcn41_dp_ms_step p={7,1,2,0x1c89,0x101,0x101,0,5000};
 return poll(s,&p);
}
static bool secondary_unlock(DP_SECONDARY_STATE *s,uint32_t selector) {
 uint32_t lock,old,back;
 if(!rd(s,2,0x1c89,&lock))return false;
 if((lock&0x101u)!=0x101u)return fail(s,DP_SECONDARY_VERIFY);
 if(!wr(s,2,0x1c89,lock&~1u))return false;
 const struct dcn41_dp_ms_step p={7,1,2,0x1c89,0x101,0,0,5000};   /* 782: see secondary_lock */
 if(!poll(s,&p)||!rd(s,2,0x1c90,&old))return false;
 if((old&0x0e000000u)!=0x04000000u)return fail(s,DP_SECONDARY_VERIFY);
 if(!wr(s,2,0x1c90,(old&~0x0e000000u)|selector)||!rd(s,2,0x1c90,&back))return false;
 return (back&0x0e000000u)==selector||fail(s,DP_SECONDARY_VERIFY);
}
