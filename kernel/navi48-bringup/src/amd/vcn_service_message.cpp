// VCN48-BEGIN
#include "vcn_service_pure.h"
#include "vcn_ring.h"
// REVIEW 939-BEGIN: Mesa's VP9 default probabilities (src/amd/common/ac_vcn_vp9_default.h, unchanged, its own licence).
namespace n48vp9 {
#include "vcn_vp9_default.h"
}
// REVIEW 939-END
namespace n48vcn48 {
void sessionMessage(const Session&s,bool destroy,uint32_t out[14]){
 n48vcn::decoderMessage(destroy,s.handle,out);
 if(!destroy){out[12]=align(s.config.width,16);out[13]=align(s.config.height,16);}
 if(!destroy&&vp9(s.config)){out[10]=0x11;out[12]=s.config.width;out[13]=s.config.height;}   // REVIEW 939: RDECODE_CODEC_VP9, frame size as it is
 if(!destroy&&av1(s.config)){out[10]=0x13;out[12]=s.config.width;out[13]=s.config.height;}   // 0.1.91: RDECODE_CODEC_AV1, frame size as it is (Mesa: the session's max size)
 if(!destroy&&hevc(s.config)){out[10]=0x10;out[12]=align(s.config.width,64);out[13]=align(s.config.height,64);}   // REVIEW 941: RDECODE_CODEC_H265, the largest coded size of the session
}
// REVIEW 939-BEGIN
template<class T,class U> static void copyBytes(T&to,const U&from){
 static_assert(sizeof(T)==sizeof(U),"VP9 default table size");
 auto*d=reinterpret_cast<uint8_t*>(&to);auto*f=reinterpret_cast<const uint8_t*>(&from);
 for(unsigned i=0;i<sizeof(T);++i)d[i]=f[i];
}
// Mesa ac_vcn_vp9_fill_probs_table: the head of a new hardware context.
void vp9Defaults(uint32_t out[1024]){
 using namespace n48vcn46;using namespace n48vp9;
 for(unsigned i=0;i<1024;++i)out[i]=0;
 auto&p=*reinterpret_cast<rvcn_dec_vp9_probs_t*>(out);
 copyBytes(p.coef_probs[0],default_coef_probs_4x4);copyBytes(p.coef_probs[1],default_coef_probs_8x8);
 copyBytes(p.coef_probs[2],default_coef_probs_16x16);copyBytes(p.coef_probs[3],default_coef_probs_32x32);
 copyBytes(p.y_mode_prob,default_if_y_probs);copyBytes(p.uv_mode_prob,default_if_uv_probs);
 copyBytes(p.single_ref_prob,default_single_ref_p);copyBytes(p.switchable_interp_prob,default_switchable_interp_prob);
 copyBytes(p.partition_prob,default_partition_probs);copyBytes(p.inter_mode_probs,default_inter_mode_probs);
 copyBytes(p.mbskip_probs,default_skip_probs);copyBytes(p.intra_inter_prob,default_intra_inter_p);
 copyBytes(p.comp_inter_prob,default_comp_inter_p);copyBytes(p.comp_ref_prob,default_comp_ref_p);
 copyBytes(p.tx_probs_32x32,default_tx_probs_32x32);copyBytes(p.tx_probs_16x16,default_tx_probs_16x16);
 copyBytes(p.tx_probs_8x8,default_tx_probs_8x8);copyBytes(p.mv_joints,default_nmv_joints);
 copyBytes(p.mv_comps,default_nmv_components);
}
// Mesa vcn_build_decode_cmd (tier 2) + build_vp9_msg. Reference ids are the session's slot numbers; the id list names
// every slot but the current one and gives the storage address of each slot a decode of this session has written.
static unsigned messageVp9(const Session&s,const n48v_decode&in,uint32_t out[1024],uint64_t dpb){
 using namespace n48vcn46;
 const auto l=layout(s.config);const auto&p=*reinterpret_cast<const n48v_vp9*>(&in.pic);
 auto*bytes=reinterpret_cast<uint8_t*>(out);
 auto*h=reinterpret_cast<rvcn_dec_message_header_t*>(out);
 auto*ic=reinterpret_cast<rvcn_dec_message_index_t*>(bytes+40);
 auto*id=reinterpret_cast<rvcn_dec_message_index_t*>(bytes+56);
 auto*d=reinterpret_cast<rvcn_dec_message_decode_t*>(bytes+72);
 auto*t=reinterpret_cast<rvcn_dec_message_dynamic_dpb_t2_t*>(bytes+72+sizeof(*d));
 auto*v=reinterpret_cast<rvcn_dec_message_vp9_t*>(bytes+72+sizeof(*d)+sizeof(*t));
 const uint32_t at=72+sizeof(*d)+sizeof(*t),area=l.dpb/s.config.max_dpb;
 h->header_size=40;h->total_size=at+sizeof(*v);h->num_buffers=3;h->msg_type=1;h->stream_handle=s.handle;
 h->index[0]={2,72,sizeof(*d),0};*ic={0xe,at,sizeof(*v),0};*id={0x10,uint32_t(72+sizeof(*d)),sizeof(*t),0};
 d->stream_type=0x11;d->decode_flags=1;d->width_in_samples=s.config.width;d->height_in_samples=s.config.height;
 d->bsd_size=n48vcn48::align(in.bitstream_bytes,128);d->dt_size=l.output;
 d->hw_ctxt_size=l.hw;d->sw_ctxt_size=SwContext;d->decode_buffer_flags=0x180d;
 d->db_pitch=l.dpbPitch;d->db_pitch_uv=l.dpbUV;d->db_aligned_height=l.dpbH;d->db_swizzle_mode=1;d->db_array_mode=3;
 d->dt_pitch=l.pitch;d->dt_uv_pitch=l.pitch/2;d->dt_array_mode=3;d->dt_chroma_top_offset=l.chroma;d->mif_wrc_en=1;
 t->dpbLumaPitch=l.dpbPitch;t->dpbLumaAlignedHeight=l.dpbH;t->dpbLumaAlignedSize=l.dpbPitch*l.dpbH;
 t->dpbChromaPitch=l.dpbUV;t->dpbChromaAlignedHeight=l.dpbH/2;t->dpbChromaAlignedSize=l.dpbPitch*l.dpbH/2;
 t->dpbArraySize=8;
 const uint64_t cur=dpb+uint64_t(p.slot)*area;t->dpbCurrLo=uint32_t(cur);t->dpbCurrHi=uint32_t(cur>>32);
 for(unsigned slot=0,j=0;slot<N48V_VP9_SLOTS;++slot){
  if(slot==p.slot)continue;
  v->ref_frame_map[j]=uint8_t(slot);
  if(s.slots[slot].valid){const uint64_t a=dpb+uint64_t(slot)*area;t->dpbAddrLo[j]=uint32_t(a);t->dpbAddrHi[j]=uint32_t(a>>32);}
  ++j;
 }
 v->frame_header_flags=p.flags;v->frame_context_idx=p.frame_context_idx;v->reset_frame_context=p.reset_frame_context;
 v->curr_pic_idx=uint8_t(p.slot);v->interp_filter=p.interp_filter;v->filter_level=p.filter_level;v->sharpness_level=p.sharpness;
 for(unsigned a=0;a<8;++a)for(unsigned b=0;b<4;++b)for(unsigned c=0;c<2;++c)v->lf_adj_level[a][b][c]=p.lf_level[a][b][c];
 v->base_qindex=p.base_qindex;v->y_dc_delta_q=p.y_dc_delta_q;v->uv_ac_delta_q=p.uv_ac_delta_q;v->uv_dc_delta_q=p.uv_dc_delta_q;
 v->log2_tile_cols=p.log2_tile_cols;v->log2_tile_rows=p.log2_tile_rows;v->chroma_format=1;
 if(vp9_10(s.config)){   // 0.0.998: profile 2 into a P010 target (Mesa get_vp9_msg: p010_mode 1, msb_mode 1), sizes as HEVC Main10 here
  d->dt_pitch=l.pitch/2;d->dt_uv_pitch=l.pitch/4;
  t->dpbLumaAlignedSize=l.dpbPitch*l.dpbH*2;t->dpbChromaAlignedSize=l.dpbPitch*l.dpbH;
  v->bit_depth_luma_minus8=2;v->bit_depth_chroma_minus8=2;v->p010_mode=1;v->msb_mode=1;
 }
 for(unsigned i=0;i<3;++i){v->frame_refs[i]=uint8_t(p.ref_slot[i]);v->ref_frame_sign_bias[i]=p.sign_bias[i];}
 v->compressed_header_size=p.compressed_bytes;v->uncompressed_header_size=p.header_bytes;
 if(p.flags&0x80u){
  auto*g=reinterpret_cast<rvcn_dec_vp9_probs_segment_t*>(bytes+Vp9Probs);
  for(unsigned i=0;i<8;++i){g->feature_data[i]=p.seg_feature_data[i];g->feature_mask[i]=p.seg_feature_mask[i];}
  for(unsigned i=0;i<7;++i)g->tree_probs[i]=p.seg_tree_probs[i];
  for(unsigned i=0;i<3;++i)g->pred_probs[i]=p.seg_pred_probs[i];
  g->abs_delta=p.seg_abs_delta;
 }
 return h->total_size;
}
// REVIEW 939-END
// 0.0.999: N48V_OUT_SURFACE: the decode target is the caller's surface (pitch / chroma offset / size of THAT memory), after the
// codec's builder wrote the canonical layout. The decode message struct sits after the header and its index entries: 56 bytes in the
// H.264 message (two buffers), 72 in the VP9, HEVC and AV1 ones (three).
// 0.1.0: lumaOff = where the luma plane starts after the target address (N48V_SURFACE_PLANES: the in-page part of the caller's luma
// address; otherwise 0 and the target address itself carries it). The second plane is named from the target address too.
void messageSurface(const Session&s,uint32_t out[1024],uint32_t pitch,uint32_t chroma,uint32_t bytes,uint32_t lumaOff){
 using namespace n48vcn46;
 auto*d=reinterpret_cast<rvcn_dec_message_decode_t*>(reinterpret_cast<uint8_t*>(out)+((vp9(s.config)||hevc(s.config)||av1(s.config)/* 0.1.91 */)?72u:56u));
 const bool ten=hevc10(s.config)||vp9_10(s.config)||av1_10(s.config);
 d->dt_pitch=ten?pitch/2u:pitch;d->dt_uv_pitch=ten?pitch/4u:pitch/2u;d->dt_luma_top_offset=lumaOff;d->dt_chroma_top_offset=lumaOff+chroma;d->dt_size=bytes;
 if(lumaOff){d->dt_luma_bottom_offset=lumaOff;d->dt_chroma_bottom_offset=lumaOff+chroma;}   // review 0.1.0 L3: Mesa names bottom = top for frame pictures
}

// REVIEW 941-BEGIN: Mesa vcn_build_decode_cmd (tier 2) + build_hevc_msg. Reference ids are the session's slot numbers; the
// reference table gives the storage address of every picture in the caller's reference list. The scaling lists (page offset
// HevcIts) are added by the caller of this function from its snapshot of the side page.
static unsigned messageHevc(const Session&s,const n48v_decode&in,uint32_t out[1024],uint64_t dpb){
 using namespace n48vcn46;
 const auto l=layout(s.config);const auto&p=*reinterpret_cast<const n48v_hevc*>(&in.pic);
 auto*bytes=reinterpret_cast<uint8_t*>(out);
 auto*h=reinterpret_cast<rvcn_dec_message_header_t*>(out);
 auto*ic=reinterpret_cast<rvcn_dec_message_index_t*>(bytes+40);
 auto*id=reinterpret_cast<rvcn_dec_message_index_t*>(bytes+56);
 auto*d=reinterpret_cast<rvcn_dec_message_decode_t*>(bytes+72);
 auto*t=reinterpret_cast<rvcn_dec_message_dynamic_dpb_t2_t*>(bytes+72+sizeof(*d));
 auto*v=reinterpret_cast<rvcn_dec_message_hevc_t*>(bytes+72+sizeof(*d)+sizeof(*t));
 const uint32_t at=72+sizeof(*d)+sizeof(*t),area=l.dpb/s.config.max_dpb;
 h->header_size=40;h->total_size=at+sizeof(*v);h->num_buffers=3;h->msg_type=1;h->stream_handle=s.handle;
 h->index[0]={2,72,sizeof(*d),0};*ic={0xd,at,sizeof(*v),0};*id={0x10,uint32_t(72+sizeof(*d)),sizeof(*t),0};
 d->stream_type=0x10;d->decode_flags=1;d->width_in_samples=p.coded_width;d->height_in_samples=p.coded_height;
 d->bsd_size=n48vcn48::align(in.bitstream_bytes,128);d->dt_size=l.output;
 d->hw_ctxt_size=l.hw;d->sw_ctxt_size=SwContext;d->decode_buffer_flags=0xa0d;
 d->db_pitch=l.dpbPitch;d->db_pitch_uv=l.dpbUV;d->db_aligned_height=l.dpbH;d->db_swizzle_mode=1;d->db_array_mode=3;
 d->dt_pitch=l.pitch;d->dt_uv_pitch=l.pitch/2;d->dt_array_mode=3;d->dt_chroma_top_offset=l.chroma;d->mif_wrc_en=1;
 t->dpbLumaPitch=l.dpbPitch;t->dpbLumaAlignedHeight=l.dpbH;t->dpbLumaAlignedSize=l.dpbPitch*l.dpbH;
 t->dpbChromaPitch=l.dpbUV;t->dpbChromaAlignedHeight=l.dpbH/2;t->dpbChromaAlignedSize=l.dpbPitch*l.dpbH/2;
 const uint32_t most=uint32_t(p.sps_max_dec_pic_buffering_minus1)+1u;
 t->dpbArraySize=p.ref_count>most?p.ref_count:most;
 const uint64_t cur=dpb+uint64_t(p.slot)*area;t->dpbCurrLo=uint32_t(cur);t->dpbCurrHi=uint32_t(cur>>32);
 // REVIEW 942: Main10: the target is P010 (pitches in samples), references are two bytes per sample.
 if(hevc10(s.config)){
  d->dt_pitch=l.pitch/2;d->dt_uv_pitch=l.pitch/4;
  t->dpbLumaAlignedSize=l.dpbPitch*l.dpbH*2;t->dpbChromaAlignedSize=l.dpbPitch*l.dpbH;
  v->bit_depth_luma_minus8=2;v->bit_depth_chroma_minus8=2;v->p010_mode=1;v->msb_mode=1;
 }
 v->sps_info_flags=p.sps_flags|(p.st_rps_bits?0x800u:0u);v->pps_info_flags=p.pps_flags;
 v->chroma_format=p.chroma_format;v->log2_max_pic_order_cnt_lsb_minus4=p.log2_max_pic_order_cnt_lsb_minus4;
 v->sps_max_dec_pic_buffering_minus1=p.sps_max_dec_pic_buffering_minus1;
 v->log2_min_luma_coding_block_size_minus3=p.log2_min_luma_coding_block_size_minus3;
 v->log2_diff_max_min_luma_coding_block_size=p.log2_diff_max_min_luma_coding_block_size;
 v->log2_min_transform_block_size_minus2=p.log2_min_transform_block_size_minus2;
 v->log2_diff_max_min_transform_block_size=p.log2_diff_max_min_transform_block_size;
 v->max_transform_hierarchy_depth_inter=p.max_transform_hierarchy_depth_inter;
 v->max_transform_hierarchy_depth_intra=p.max_transform_hierarchy_depth_intra;
 v->pcm_sample_bit_depth_luma_minus1=p.pcm_sample_bit_depth_luma_minus1;
 v->pcm_sample_bit_depth_chroma_minus1=p.pcm_sample_bit_depth_chroma_minus1;
 v->log2_min_pcm_luma_coding_block_size_minus3=p.log2_min_pcm_luma_coding_block_size_minus3;
 v->log2_diff_max_min_pcm_luma_coding_block_size=p.log2_diff_max_min_pcm_luma_coding_block_size;
 v->num_extra_slice_header_bits=p.num_extra_slice_header_bits;v->num_short_term_ref_pic_sets=p.num_short_term_ref_pic_sets;
 v->num_long_term_ref_pic_sps=p.num_long_term_ref_pic_sps;
 v->num_ref_idx_l0_default_active_minus1=p.num_ref_idx_l0_default_active_minus1;
 v->num_ref_idx_l1_default_active_minus1=p.num_ref_idx_l1_default_active_minus1;
 v->pps_cb_qp_offset=p.pps_cb_qp_offset;v->pps_cr_qp_offset=p.pps_cr_qp_offset;
 v->pps_beta_offset_div2=p.pps_beta_offset_div2;v->pps_tc_offset_div2=p.pps_tc_offset_div2;
 v->diff_cu_qp_delta_depth=p.diff_cu_qp_delta_depth;v->num_tile_columns_minus1=p.num_tile_columns_minus1;
 v->num_tile_rows_minus1=p.num_tile_rows_minus1;v->log2_parallel_merge_level_minus2=p.log2_parallel_merge_level_minus2;
 for(unsigned i=0;i<19;++i)v->column_width_minus1[i]=p.column_width_minus1[i];
 for(unsigned i=0;i<21;++i)v->row_height_minus1[i]=p.row_height_minus1[i];
 v->init_qp_minus26=p.init_qp_minus26;v->num_delta_pocs_ref_rps_idx=p.num_delta_pocs_ref_rps_idx;
 v->curr_idx=uint8_t(p.slot);v->curr_poc=p.poc;
 for(unsigned i=0;i<16;++i){
  v->ref_pic_list[i]=0x7f;
  if(i>=p.ref_count)continue;
  v->ref_pic_list[i]=p.refs[i].slot;v->poc_list[i]=p.refs[i].poc;
  const uint64_t a=dpb+uint64_t(p.refs[i].slot)*area;t->dpbAddrLo[i]=uint32_t(a);t->dpbAddrHi[i]=uint32_t(a>>32);
 }
 for(unsigned i=0;i<8;++i){v->ref_pic_set_st_curr_before[i]=p.st_before[i];v->ref_pic_set_st_curr_after[i]=p.st_after[i];v->ref_pic_set_lt_curr[i]=p.lt_curr[i];}
 for(unsigned i=0;i<6;++i)v->ucScalingListDCCoefSizeID2[i]=p.dc16[i];
 for(unsigned i=0;i<2;++i)v->ucScalingListDCCoefSizeID3[i]=p.dc32[i];
 v->highestTid=p.highest_tid;v->isNonRef=p.non_ref;v->st_rps_bits=p.st_rps_bits;
 return h->total_size;
}
// REVIEW 941-END
unsigned message(const Session&s,const n48v_decode&in,uint32_t out[1024],uint64_t dpb,const n48vcn46::rvcn_dec_message_av1_t*av1Side){
 using namespace n48vcn46;
 for(unsigned i=0;i<1024;++i)out[i]=0;
 if(av1(s.config))return av1Side?messageAv1(s,in,out,dpb,*av1Side):0u;   // 0.1.91 (vcn_service_av1.cpp)
 if(vp9(s.config))return messageVp9(s,in,out,dpb);   // REVIEW 939
 if(hevc(s.config))return messageHevc(s,in,out,dpb);   // REVIEW 941
 const auto l=layout(s.config);const auto&p=in.pic;
 auto*h=reinterpret_cast<rvcn_dec_message_header_t*>(out);
 auto*ix=reinterpret_cast<rvcn_dec_message_index_t*>(out+10);
 auto*d=reinterpret_cast<rvcn_dec_message_decode_t*>(out+14);
 auto*a=reinterpret_cast<rvcn_dec_message_avc_t*>(reinterpret_cast<uint8_t*>(d)+sizeof(*d));
 h->header_size=40;h->total_size=56+sizeof(*d)+sizeof(*a);h->num_buffers=2;h->msg_type=1;h->stream_handle=s.handle;
 h->index[0]={2,56,sizeof(*d),0};*ix={6,56+sizeof(*d),sizeof(*a),0};
 d->stream_type=7;d->width_in_samples=l.codedW;d->height_in_samples=l.codedH;
 d->bsd_size=n48vcn48::align(in.bitstream_bytes,128);d->dpb_size=l.dpb;d->dt_size=l.output;
 d->hw_ctxt_size=l.hw;d->sw_ctxt_size=SwContext;d->decode_buffer_flags=0xa0f;
 d->db_pitch=l.dpbPitch;d->db_pitch_uv=l.dpbUV;d->db_aligned_height=l.dpbH;d->db_swizzle_mode=1;d->db_array_mode=3;
 d->dt_pitch=l.pitch;d->dt_uv_pitch=l.pitch/2;d->dt_array_mode=3;d->dt_chroma_top_offset=l.chroma;d->mif_wrc_en=1;
 a->profile=s.config.profile==66?0:s.config.profile==77?1:2;a->level=s.config.level;
 a->sps_info_flags=p.sps_flags|128;a->pps_info_flags=p.pps_flags;a->chroma_format=1;
 a->log2_max_frame_num_minus4=uint8_t(p.log2_frame_minus4);a->pic_order_cnt_type=uint8_t(p.poc_type);a->log2_max_pic_order_cnt_lsb_minus4=uint8_t(p.log2_poc_minus4);
 a->num_ref_frames=uint8_t(p.max_refs);a->pic_init_qp_minus26=int8_t(p.init_qp_minus26);a->pic_init_qs_minus26=int8_t(p.init_qs_minus26);
 a->chroma_qp_index_offset=int8_t(p.chroma_qp_offset);a->second_chroma_qp_index_offset=int8_t(p.second_chroma_qp_offset);
 a->num_ref_idx_l0_active_minus1=uint8_t(p.default_l0_minus1);a->num_ref_idx_l1_active_minus1=uint8_t(p.default_l1_minus1);
 a->frame_num=p.frame_num;a->decoded_pic_idx=p.slot;a->curr_pic_ref_frame_num=p.ref_count;
 a->curr_field_order_cnt_list[0]=p.poc[0];a->curr_field_order_cnt_list[1]=p.poc[1];
 for(unsigned i=0;i<16;++i){a->ref_frame_list[i]=255;if(i>=p.ref_count)continue;const auto&r=p.refs[i];
  a->frame_num_list[i]=r.frame_num;a->field_order_cnt_list[i][0]=r.poc[0];a->field_order_cnt_list[i][1]=r.poc[1];
  a->ref_frame_list[i]=uint8_t(r.slot|(r.long_term?128:0));a->used_for_reference_flags|=3u<<(2*i);
 }
 auto*its=reinterpret_cast<rvcn_dec_avc_its_t*>(reinterpret_cast<uint8_t*>(out)+ItsOffset);
 for(unsigned i=0;i<6;++i)for(unsigned j=0;j<16;++j)its->scaling_list_4x4[i][j]=p.scaling4[i][j];
 for(unsigned i=0;i<2;++i)for(unsigned j=0;j<64;++j)its->scaling_list_8x8[i][j]=p.scaling8[i][j];
 return h->total_size;
}
}
// VCN48-END
