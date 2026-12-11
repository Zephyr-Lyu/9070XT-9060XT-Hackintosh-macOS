#include "dcn41_dp_profile60.h"
#include "dcn41_dp_stream_profile.h"
/* See dcn41_dp_profile60.h. Offsets are dp60-kayit.py STREAM (DMU segment2). */
const uint32_t dcn41_dp_profile60_regs[DCN41_DP_P60_COUNT] = {
 0x21de, 0x21bf, 0x2242, 0x2243, 0x2244, 0x2245, 0x2246, 0x2247, 0x2248, 0x2249, 0x224a, 0x224b, 0x224c, 0x224d, 0x224f, 0x2251,
 0x2252, 0x2253, 0x2257, 0x2258, 0x2265, 0x226a, 0x2286, 0x2287, 0x2288, 0x2289, 0x228d, 0x2294, 0x229b, 0x218f, 0x2190
};
#define F(w,r,f) ((p->value[DCN41_DP_P60_##w]&r##__##f##_MASK)>>r##__##f##__SHIFT)
uint8_t dcn41_dp_profile60_bw_code(uint32_t khz) { return khz==540000u?0x14:khz==810000u?0x1e:0; }
static uint32_t rate(uint32_t pixel_khz,uint32_t m,uint32_t n) {
 static const uint32_t rates[2]={540000u,810000u};
 if(!pixel_khz||!m||!n)return 0;
 const uint64_t symbol=(uint64_t)pixel_khz*n/m;
 for(unsigned i=0;i<2;i++) {
  const uint64_t r=rates[i],d=symbol>r?symbol-r:r-symbol;
  if(d*100u<=r)return rates[i];
 }
 return 0;
}
bool dcn41_dp_profile60_check(struct dcn41_dp_profile60 *p) {
 if(!p)return false;
 p->valid=false;p->link_khz=0;
 for(unsigned i=0;i<DCN41_DP_P60_COUNT;++i)if(p->value[i]==UINT32_MAX)return false;
 const uint32_t dphy=p->value[DCN41_DP_P60_DPHY_CNTL];
 if(dphy&(DP1_DP_DPHY_CNTL__DPHY_FEC_EN_MASK|DP1_DP_DPHY_CNTL__DPHY_FEC_READY_SHADOW_MASK|DP1_DP_DPHY_CNTL__DPHY_FEC_ACTIVE_STATUS_MASK))return false;
 if(F(PIXEL_FORMAT,DP1_DP_PIXEL_FORMAT,PIXEL_ENCODING_TYPE)||F(PIXEL_FORMAT,DP1_DP_PIXEL_FORMAT,COMPRESSED_PIXEL_FORMAT))return false;
 if(F(SEC_CNTL2,DP1_DP_SEC_CNTL2,DP_SEC_GSP11_PPS)||F(GSP11_CNTL,DP1_DP_GSP11_CNTL,DP_SEC_GSP11_ENABLE)||F(SEC_CNTL,DP1_DP_SEC_CNTL,DP_SEC_STREAM_ENABLE))return false;
 if((p->value[DCN41_DP_P60_CONFIG]&3u)!=3u)return false;                                       /* DP_UDI_LANES: 4 lanes */
 if(!F(LINK_CNTL,DP1_DP_LINK_CNTL,DP_LINK_TRAINING_COMPLETE))return false;
 if(!F(VID_STREAM_CNTL,DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE)||!F(VID_STREAM_CNTL,DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_STATUS))return false;
 if(!F(VID_TIMING,DP1_DP_VID_TIMING,DP_VID_M_N_GEN_EN))return false;
 if(F(LINK_FRAMING_CNTL,DP1_DP_LINK_FRAMING_CNTL,DP_IDLE_BS_INTERVAL)!=0x2000u||F(LINK_FRAMING_CNTL,DP1_DP_LINK_FRAMING_CNTL,DP_VBID_DISABLE)||
    !F(LINK_FRAMING_CNTL,DP1_DP_LINK_FRAMING_CNTL,DP_VID_ENHANCED_FRAME_MODE))return false;
 const uint32_t exp_pix=p->expected_pixel_khz?p->expected_pixel_khz:(uint32_t)DCN41_DP_P60_PIXEL_KHZ;
 const uint32_t exp_ht=p->expected_htotal?(uint32_t)p->expected_htotal:4000u;
 const uint32_t exp_vt=p->expected_vtotal?(uint32_t)p->expected_vtotal:2222u;
 if(F(MSA_TIMING_PARAM1,DP1_DP_MSA_TIMING_PARAM1,DP_MSA_HTOTAL)!=exp_ht||F(MSA_TIMING_PARAM1,DP1_DP_MSA_TIMING_PARAM1,DP_MSA_VTOTAL)!=exp_vt||
    F(MSA_TIMING_PARAM4,DP1_DP_MSA_TIMING_PARAM4,DP_MSA_HWIDTH)!=3840u||F(MSA_TIMING_PARAM4,DP1_DP_MSA_TIMING_PARAM4,DP_MSA_VHEIGHT)!=2160u)return false;
 if(!F(FIFO_CTRL0,DIG1_DIG_FIFO_CTRL0,DIG_FIFO_READ_START_LEVEL))return false;
 const uint32_t khz=rate(exp_pix,F(VID_M,DP1_DP_VID_M,DP_VID_M),F(VID_N,DP1_DP_VID_N,DP_VID_N));
 if(!khz)return false;
 p->link_khz=khz;p->valid=true;return true;
}
bool dcn41_dp_profile60_capture(struct dcn41_dp_profile60 *p,void *ctx,bool (*read)(void *,uint32_t,uint32_t *)) {
 if(!p)return false;
 p->valid=false;p->link_khz=0;
 if(!read)return false;
 for(unsigned i=0;i<DCN41_DP_P60_COUNT;++i)
  if(!read(ctx,dcn41_dp_profile60_regs[i],&p->value[i])||p->value[i]==UINT32_MAX)return false;
 return dcn41_dp_profile60_check(p);
}
