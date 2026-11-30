#include <stdio.h>
#include "dcn41_allow.h"
int main(void){
 const unsigned base=0x34c0, mm=0x200000/4; int bad=0;
 const unsigned regs[4]={base+0x05e5, base+0x05e5+3*0xdc, base+0x0ccf, base+0x0ccf+3*0x16b};
 for(int i=0;i<4;i++){const char*why=0;int r=dcn41_allow_classify(regs[i],mm,0,&why);printf("%#x -> %d (%s) %s\n",regs[i],r,dcn41_allow_reason_name(r),why?why:"");if(r!=DCN41_ALLOW_OK)bad=1;}
 puts(bad?"FAIL":"PASS: format registers are in the allowlist");return bad;}
