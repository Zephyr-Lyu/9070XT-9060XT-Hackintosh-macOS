// Exercise the real transaction engine with simulated register I/O.
#include "../dcn41_aux1.h"
#include <assert.h>
#include <stdio.h>
typedef struct {unsigned held,go,pos,tries,count,m,goodAfter,code;} Bus;
static bool read_reg(void *p,uint32_t a,uint32_t *v){
 Bus *b=p;*v=0;
 switch(a){
 case 0x16ce:*v=1;break;
 case 0x16d0:*v=b->held?4:0;break;
 case 0x16d2:*v=b->go?(1u|(b->count<<24)):0;break;
 case 0x16d4:if(b->go)*v=b->pos++?(b->tries>b->goodAfter?1u:b->m)<<8:b->code<<12;break;
 }
 return true;
}
static bool write_reg(void *p,uint32_t a,uint32_t v){
 Bus *b=p;
 if(a==0x16d0)b->held=(v>>16)&1;
 if(a==0x16d1)b->go=0;
 if(a==0x16cf && (v&1)){b->go=1;b->tries++;}
 if(a==0x16d4 && (v&1))b->pos=0;
 return true;
}
static bool guard(void *p){return p!=NULL;}
static void delay(void *p,uint32_t us){(void)p;(void)us;}
static void run(unsigned count,unsigned m,unsigned goodAfter,unsigned code,unsigned tries,enum dcn41_aux1_result result){
 Bus bus={0,0,0,0,count,m,goodAfter,code};
 struct dcn41_aux1_io io={&bus,read_reg,write_reg,guard,delay};
 struct dcn41_aux1_state s={0};uint8_t byte=1;
 assert(dcn41_aux1_transfer(&io,&s,true,true,0x600,&byte,1)==result);
 assert(!bus.held && !s.engine_held && s.last_attempts==tries);
 if(count==2&&!code)assert(s.have_m && s.first_m==m);
 assert(s.poisoned==(result!=DCN41_AUX_OK));
}
int main(void){
 run(1,0,0,0,1,DCN41_AUX_OK);
 run(2,1,1,0,1,DCN41_AUX_OK);
 run(2,0,1,0,2,DCN41_AUX_OK);
 run(2,0,31,0,32,DCN41_AUX_OK);
 run(2,0,32,0,32,DCN41_AUX_PARTIAL);
 run(2,9,40,0,32,DCN41_AUX_PARTIAL);
 run(3,0,0,0,1,DCN41_AUX_REPLY);
 run(2,0,0,1,1,DCN41_AUX_NACK);
 puts("AUX: 8 native write cases passed");
}
