// host test: cc -std=c11 -I ../k994/kernel/dcn41 dp_hdr_test.c ../k994/kernel/dcn41/dcn41_dp_hdr.c
#include "dcn41_dp_hdr.h"
#include "dcn41_dp_stream_profile.h"
#include <stdio.h>
#include <string.h>
static uint32_t R[0x4000]; static uint32_t log_a[256], log_v[256]; static unsigned nlog, writes; static int fail_write_at=-1;
static bool rd(void*c,uint32_t a,uint32_t*v){(void)c;*v=R[a];return true;}
static bool wr(void*c,uint32_t a,uint32_t v){(void)c;if((int)writes==fail_write_at){writes++;return false;}writes++;if(nlog<256){log_a[nlog]=a;log_v[nlog]=v;nlog++;}
 if(a==regVPG1_VPG_GENERIC_STATUS){R[a]=v&~0x12u;return true;}  /* CONFLICT_CLR self-clears, clears CONFLICT */
 if(a==regVPG1_VPG_MEM_PWR){R[a]=v&~0x100u;return true;}       /* woken */
 R[a]=v;return true;}
static bool wt(void*c,uint32_t us){(void)c;(void)us;return true;}
static int fails=0;
#define CHECK(x) do{if(!(x)){printf("FAIL %d: %s\n",__LINE__,#x);fails++;}}while(0)
int main(void){
 struct dcn41_dp_hdr_io io={0,rd,wr,wt};
 uint8_t sdp[36]={0x00,0x87,0x1d,0x4c, 0x01,0x1a,0x02,0x00};
 for(int i=8;i<32;i++)sdp[i]=(uint8_t)i;
 /* 60 Hz firmware state: video on, no secondary stream, VPG memory forced asleep */
 memset(R,0,sizeof R); R[regDP1_DP_VID_STREAM_CNTL]=0x101; R[regVPG1_VPG_MEM_PWR]=0x110; R[regDP1_DP_SEC_CNTL]=0;
 struct dcn41_dp_hdr_state st; CHECK(dcn41_dp_hdr_read(&io,&st)==0&&!st.packet_on&&st.video_on);
 nlog=0; CHECK(dcn41_dp_hdr_on(&io,sdp,NULL)==0);
 CHECK(R[regDP1_DP_SEC_CNTL]==0x00800001u);
 CHECK(R[regVPG1_VPG_MEM_PWR]==0x001u);
 CHECK((R[regVPG1_VPG_GENERIC_PACKET_ACCESS_CTRL]&0xff)==27u);
 CHECK(R[regVPG1_VPG_GSP_IMMEDIATE_UPDATE_CTRL]==0x8u);
 /* the 9 data dwords in order: header 0x4c1d8700 first */
 unsigned d=0; uint32_t words[9];
 for(unsigned i=0;i<nlog;i++)if(log_a[i]==regVPG1_VPG_GENERIC_PACKET_DATA&&d<9)words[d++]=log_v[i];
 CHECK(d==9&&words[0]==0x4c1d8700u&&words[1]==0x00021a01u&&words[7]==0x1f1e1d1cu&&words[8]==0u);
 /* the data index is written before the first data dword, the SEC enable after the immediate update */
 int idx=-1,data0=-1,imm=-1,sec=-1; for(unsigned i=0;i<nlog;i++){if(log_a[i]==regVPG1_VPG_GENERIC_PACKET_ACCESS_CTRL&&idx<0)idx=i;if(log_a[i]==regVPG1_VPG_GENERIC_PACKET_DATA&&data0<0)data0=i;if(log_a[i]==regVPG1_VPG_GSP_IMMEDIATE_UPDATE_CTRL)imm=i;if(log_a[i]==regDP1_DP_SEC_CNTL)sec=i;}
 CHECK(idx>=0&&idx<data0&&data0<imm&&imm<sec);
 CHECK(dcn41_dp_hdr_read(&io,&st)==0&&st.packet_on);
 /* off at 60 Hz: GSP3 and the master bit go */
 CHECK(dcn41_dp_hdr_off(&io)==0&&R[regDP1_DP_SEC_CNTL]==0u);
 nlog=0; CHECK(dcn41_dp_hdr_off(&io)==0&&nlog==0);   /* idempotent, writes nothing */
 /* 160 Hz state: PPS GSP11 on, master on: off keeps the master bit */
 R[regDP1_DP_GSP11_CNTL]=0x10|0x2; R[regDP1_DP_SEC_CNTL]=0x1; R[regVPG1_VPG_MEM_PWR]=0x1;
 CHECK(dcn41_dp_hdr_on(&io,sdp,NULL)==0&&R[regDP1_DP_SEC_CNTL]==0x00800001u);
 CHECK(dcn41_dp_hdr_off(&io)==0&&R[regDP1_DP_SEC_CNTL]==0x1u);
 /* audio enable present: master stays too */
 R[regDP1_DP_GSP11_CNTL]=0; R[regDP1_DP_SEC_CNTL]=0x00800011u; CHECK(dcn41_dp_hdr_off(&io)==0&&R[regDP1_DP_SEC_CNTL]==0x11u);
 /* refusals: video off, bad header, conflict stuck, write failure */
 R[regDP1_DP_VID_STREAM_CNTL]=0; CHECK(dcn41_dp_hdr_on(&io,sdp,NULL)==8); R[regDP1_DP_VID_STREAM_CNTL]=1;
 sdp[1]=0x07; CHECK(dcn41_dp_hdr_on(&io,sdp,NULL)==7); sdp[1]=0x87;
 R[regDP1_DP_SEC_CNTL]=0; writes=0; fail_write_at=0; CHECK(dcn41_dp_hdr_on(&io,sdp,NULL)==2); fail_write_at=-1;
 CHECK(dcn41_dp_hdr_on(NULL,sdp,NULL)==7);
  /* 0.0.995: with the VSC SDP: slot 0 written with header 0x13050700, GSP0 + GSP3 + master, MSA MISC1 bit 6; off clears all three */
 {uint8_t vsc[36]={0x00,0x07,0x05,0x13}; vsc[20]=0x06; vsc[21]=0x02;
  memset(R,0,sizeof R); R[regDP1_DP_VID_STREAM_CNTL]=1; R[regVPG1_VPG_MEM_PWR]=1; R[regDP1_DP_MSA_MISC]=0x00000000u; nlog=0;
  CHECK(dcn41_dp_hdr_on(&io,sdp,vsc)==0);
  CHECK(R[regDP1_DP_SEC_CNTL]==0x00900001u&&(R[regDP1_DP_MSA_MISC]&0x40u)&&R[regVPG1_VPG_GSP_IMMEDIATE_UPDATE_CTRL]==0x9u);
  unsigned seen=0; for(unsigned i=0;i<nlog;i++)if(log_a[i]==regVPG1_VPG_GENERIC_PACKET_DATA&&log_v[i]==0x13050700u)seen++;
  CHECK(seen==1);
  CHECK(dcn41_dp_hdr_read(&io,&st)==0&&st.vsc_on&&st.packet_on);
  CHECK(dcn41_dp_hdr_off(&io)==0&&R[regDP1_DP_SEC_CNTL]==0u&&!(R[regDP1_DP_MSA_MISC]&0x40u));
  /* reload without VSC turns GSP0 and bit 6 off */
  CHECK(dcn41_dp_hdr_on(&io,sdp,vsc)==0); CHECK(dcn41_dp_hdr_on(&io,sdp,NULL)==0);
  CHECK(R[regDP1_DP_SEC_CNTL]==0x00800001u&&!(R[regDP1_DP_MSA_MISC]&0x40u));
  vsc[1]=0x87; CHECK(dcn41_dp_hdr_on(&io,sdp,vsc)==7);}
 printf(fails?"dp_hdr: %d FAILED\n":"dp_hdr: all passed\n",fails); return fails!=0;
}
