// host test: the read-only modeset pre-check accepts SURFACE_PIXEL_FORMAT 10 on the format rows and nothing else (0.0.996).
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "dcn41_dp_modeset.h"
#include "dcn41_dp_modeset_profile.h"
static uint32_t override_off=0, override_val=0;
static bool rd(void*c,unsigned seg,uint32_t off,uint32_t*v){(void)c; uint32_t x=0;   /* every row of this register applied */
 for(unsigned i=0;i<DCN41_DP_MS_CHECKS_COUNT;i++){const struct dcn41_dp_ms_check*p=&dcn41_dp_ms_checks[i];
  if(p->segment==seg&&p->offset==off)x=(x&~p->mask)|(p->value&p->mask);}
 if(seg==2&&off==override_off)x=(x&~0x7fu)|override_val; *v=x; return true;}
int main(void){int fails=0;struct dcn41_dp_ms_precheck pc;
 override_off=0; int r=dcn41_dp_modeset_precheck(NULL,rd,&pc); if(r>=0){printf("baseline fails row %d off 0x%x\n",r,pc.offset);fails++;}
 override_off=0x5e5;override_val=10; r=dcn41_dp_modeset_precheck(NULL,rd,&pc); if(r>=0){printf("HUBP0 fmt 10 refused\n");fails++;}
 override_off=0xccf;override_val=10; r=dcn41_dp_modeset_precheck(NULL,rd,&pc); if(r>=0){printf("CNVC0 fmt 10 refused\n");fails++;}
 override_off=0x5e5;override_val=9;  r=dcn41_dp_modeset_precheck(NULL,rd,&pc); if(r<0){printf("HUBP0 fmt 9 accepted\n");fails++;}
 override_off=0x5e5;override_val=26; r=dcn41_dp_modeset_precheck(NULL,rd,&pc); if(r<0){printf("HUBP0 fmt 26 accepted\n");fails++;}
 printf(fails?"precheck: %d FAILED\n":"precheck: all passed\n",fails);return fails!=0;}
