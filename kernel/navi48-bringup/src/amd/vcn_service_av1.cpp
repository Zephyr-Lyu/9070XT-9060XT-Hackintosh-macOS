// VCN48-BEGIN
// 0.1.91 AV1: the default frame contexts of a new AV1 hardware context and the per-frame AV1 decode message (Mesa tier 2).
#include "vcn_service_pure.h"
#include <string.h>
// Mesa 26.2.5 (969dd91c): the AV1 default CDF tables, src/amd/common/ac_vcn_av1_default.h (vcn_av1_default.h, unchanged, its own
// licence), and the three VCN4-layout init functions of src/amd/common/ac_vcn_dec.c, verbatim:
/*
 * Copyright 2017 Advanced Micro Devices, Inc.
 *
 * SPDX-License-Identifier: MIT
 */
namespace n48av1 {
#include "vcn_av1_default.h"

static void
ac_vcn_vcn4_av1_init_mode_probs(void *prob)
{
   rvcn_av1_vcn4_frame_context_t *fc = (rvcn_av1_vcn4_frame_context_t *)prob;
   int i;

   memcpy(fc->palette_y_size_cdf, default_palette_y_size_cdf, sizeof(default_palette_y_size_cdf));
   memcpy(fc->palette_uv_size_cdf, default_palette_uv_size_cdf, sizeof(default_palette_uv_size_cdf));
   memcpy(fc->palette_y_color_index_cdf, default_palette_y_color_index_cdf, sizeof(default_palette_y_color_index_cdf));
   memcpy(fc->palette_uv_color_index_cdf, default_palette_uv_color_index_cdf,
          sizeof(default_palette_uv_color_index_cdf));
   memcpy(fc->kf_y_cdf, default_kf_y_mode_cdf, sizeof(default_kf_y_mode_cdf));
   memcpy(fc->angle_delta_cdf, default_angle_delta_cdf, sizeof(default_angle_delta_cdf));
   memcpy(fc->comp_inter_cdf, default_comp_inter_cdf, sizeof(default_comp_inter_cdf));
   memcpy(fc->comp_ref_type_cdf, default_comp_ref_type_cdf, sizeof(default_comp_ref_type_cdf));
   memcpy(fc->uni_comp_ref_cdf, default_uni_comp_ref_cdf, sizeof(default_uni_comp_ref_cdf));
   memcpy(fc->palette_y_mode_cdf, default_palette_y_mode_cdf, sizeof(default_palette_y_mode_cdf));
   memcpy(fc->palette_uv_mode_cdf, default_palette_uv_mode_cdf, sizeof(default_palette_uv_mode_cdf));
   memcpy(fc->comp_ref_cdf, default_comp_ref_cdf, sizeof(default_comp_ref_cdf));
   memcpy(fc->comp_bwdref_cdf, default_comp_bwdref_cdf, sizeof(default_comp_bwdref_cdf));
   memcpy(fc->single_ref_cdf, default_single_ref_cdf, sizeof(default_single_ref_cdf));
   memcpy(fc->txfm_partition_cdf, default_txfm_partition_cdf, sizeof(default_txfm_partition_cdf));
   memcpy(fc->compound_index_cdf, default_compound_idx_cdfs, sizeof(default_compound_idx_cdfs));
   memcpy(fc->comp_group_idx_cdf, default_comp_group_idx_cdfs, sizeof(default_comp_group_idx_cdfs));
   memcpy(fc->newmv_cdf, default_newmv_cdf, sizeof(default_newmv_cdf));
   memcpy(fc->zeromv_cdf, default_zeromv_cdf, sizeof(default_zeromv_cdf));
   memcpy(fc->refmv_cdf, default_refmv_cdf, sizeof(default_refmv_cdf));
   memcpy(fc->drl_cdf, default_drl_cdf, sizeof(default_drl_cdf));
   memcpy(fc->motion_mode_cdf, default_motion_mode_cdf, sizeof(default_motion_mode_cdf));
   memcpy(fc->obmc_cdf, default_obmc_cdf, sizeof(default_obmc_cdf));
   memcpy(fc->inter_compound_mode_cdf, default_inter_compound_mode_cdf, sizeof(default_inter_compound_mode_cdf));
   memcpy(fc->compound_type_cdf, default_compound_type_cdf, sizeof(default_compound_type_cdf));
   memcpy(fc->wedge_idx_cdf, default_wedge_idx_cdf, sizeof(default_wedge_idx_cdf));
   memcpy(fc->interintra_cdf, default_interintra_cdf, sizeof(default_interintra_cdf));
   memcpy(fc->wedge_interintra_cdf, default_wedge_interintra_cdf, sizeof(default_wedge_interintra_cdf));
   memcpy(fc->interintra_mode_cdf, default_interintra_mode_cdf, sizeof(default_interintra_mode_cdf));
   memcpy(fc->pred_cdf, default_segment_pred_cdf, sizeof(default_segment_pred_cdf));
   memcpy(fc->switchable_restore_cdf, default_switchable_restore_cdf, sizeof(default_switchable_restore_cdf));
   memcpy(fc->wiener_restore_cdf, default_wiener_restore_cdf, sizeof(default_wiener_restore_cdf));
   memcpy(fc->sgrproj_restore_cdf, default_sgrproj_restore_cdf, sizeof(default_sgrproj_restore_cdf));
   memcpy(fc->y_mode_cdf, default_if_y_mode_cdf, sizeof(default_if_y_mode_cdf));
   memcpy(fc->uv_mode_cdf, default_uv_mode_cdf, sizeof(default_uv_mode_cdf));
   memcpy(fc->switchable_interp_cdf, default_switchable_interp_cdf, sizeof(default_switchable_interp_cdf));
   memcpy(fc->partition_cdf, default_partition_cdf, sizeof(default_partition_cdf));
   memcpy(fc->intra_ext_tx_cdf, &default_intra_ext_tx_cdf[1], sizeof(default_intra_ext_tx_cdf[1]) * 2);
   memcpy(fc->inter_ext_tx_cdf, &default_inter_ext_tx_cdf[1], sizeof(default_inter_ext_tx_cdf[1]) * 3);
   memcpy(fc->skip_cdfs, default_skip_cdfs, sizeof(default_skip_cdfs));
   memcpy(fc->intra_inter_cdf, default_intra_inter_cdf, sizeof(default_intra_inter_cdf));
   memcpy(fc->tree_cdf, default_seg_tree_cdf, sizeof(default_seg_tree_cdf));
   for (i = 0; i < SPATIAL_PREDICTION_PROBS; ++i)
      memcpy(fc->spatial_pred_seg_cdf[i], default_spatial_pred_seg_tree_cdf[i],
             sizeof(default_spatial_pred_seg_tree_cdf[i]));
   memcpy(fc->tx_size_cdf, default_tx_size_cdf, sizeof(default_tx_size_cdf));
   memcpy(fc->delta_q_cdf, default_delta_q_cdf, sizeof(default_delta_q_cdf));
   memcpy(fc->skip_mode_cdfs, default_skip_mode_cdfs, sizeof(default_skip_mode_cdfs));
   memcpy(fc->delta_lf_cdf, default_delta_lf_cdf, sizeof(default_delta_lf_cdf));
   memcpy(fc->delta_lf_multi_cdf, default_delta_lf_multi_cdf, sizeof(default_delta_lf_multi_cdf));
   memcpy(fc->cfl_sign_cdf, default_cfl_sign_cdf, sizeof(default_cfl_sign_cdf));
   memcpy(fc->cfl_alpha_cdf, default_cfl_alpha_cdf, sizeof(default_cfl_alpha_cdf));
   memcpy(fc->filter_intra_cdfs, default_filter_intra_cdfs, sizeof(default_filter_intra_cdfs));
   memcpy(fc->filter_intra_mode_cdf, default_filter_intra_mode_cdf, sizeof(default_filter_intra_mode_cdf));
   memcpy(fc->intrabc_cdf, default_intrabc_cdf, sizeof(default_intrabc_cdf));
}

static void
ac_vcn_vcn4_av1_init_mv_probs(void *prob)
{
   rvcn_av1_vcn4_frame_context_t *fc = (rvcn_av1_vcn4_frame_context_t *)prob;

   memcpy(fc->nmvc_joints_cdf, default_nmv_context.joints_cdf, sizeof(default_nmv_context.joints_cdf));
   memcpy(fc->nmvc_0_bits_cdf, default_nmv_context.comps[0].bits_cdf, sizeof(default_nmv_context.comps[0].bits_cdf));
   memcpy(fc->nmvc_0_class0_cdf, default_nmv_context.comps[0].class0_cdf,
          sizeof(default_nmv_context.comps[0].class0_cdf));
   memcpy(fc->nmvc_0_class0_fp_cdf, default_nmv_context.comps[0].class0_fp_cdf,
          sizeof(default_nmv_context.comps[0].class0_fp_cdf));
   memcpy(fc->nmvc_0_class0_hp_cdf, default_nmv_context.comps[0].class0_hp_cdf,
          sizeof(default_nmv_context.comps[0].class0_hp_cdf));
   memcpy(fc->nmvc_0_classes_cdf, default_nmv_context.comps[0].classes_cdf,
          sizeof(default_nmv_context.comps[0].classes_cdf));
   memcpy(fc->nmvc_0_fp_cdf, default_nmv_context.comps[0].fp_cdf, sizeof(default_nmv_context.comps[0].fp_cdf));
   memcpy(fc->nmvc_0_hp_cdf, default_nmv_context.comps[0].hp_cdf, sizeof(default_nmv_context.comps[0].hp_cdf));
   memcpy(fc->nmvc_0_sign_cdf, default_nmv_context.comps[0].sign_cdf, sizeof(default_nmv_context.comps[0].sign_cdf));
   memcpy(fc->nmvc_1_bits_cdf, default_nmv_context.comps[1].bits_cdf, sizeof(default_nmv_context.comps[1].bits_cdf));
   memcpy(fc->nmvc_1_class0_cdf, default_nmv_context.comps[1].class0_cdf,
          sizeof(default_nmv_context.comps[1].class0_cdf));
   memcpy(fc->nmvc_1_class0_fp_cdf, default_nmv_context.comps[1].class0_fp_cdf,
          sizeof(default_nmv_context.comps[1].class0_fp_cdf));
   memcpy(fc->nmvc_1_class0_hp_cdf, default_nmv_context.comps[1].class0_hp_cdf,
          sizeof(default_nmv_context.comps[1].class0_hp_cdf));
   memcpy(fc->nmvc_1_classes_cdf, default_nmv_context.comps[1].classes_cdf,
          sizeof(default_nmv_context.comps[1].classes_cdf));
   memcpy(fc->nmvc_1_fp_cdf, default_nmv_context.comps[1].fp_cdf, sizeof(default_nmv_context.comps[1].fp_cdf));
   memcpy(fc->nmvc_1_hp_cdf, default_nmv_context.comps[1].hp_cdf, sizeof(default_nmv_context.comps[1].hp_cdf));
   memcpy(fc->nmvc_1_sign_cdf, default_nmv_context.comps[1].sign_cdf, sizeof(default_nmv_context.comps[1].sign_cdf));
   memcpy(fc->ndvc_joints_cdf, default_nmv_context.joints_cdf, sizeof(default_nmv_context.joints_cdf));
   memcpy(fc->ndvc_0_bits_cdf, default_nmv_context.comps[0].bits_cdf, sizeof(default_nmv_context.comps[0].bits_cdf));
   memcpy(fc->ndvc_0_class0_cdf, default_nmv_context.comps[0].class0_cdf,
          sizeof(default_nmv_context.comps[0].class0_cdf));
   memcpy(fc->ndvc_0_class0_fp_cdf, default_nmv_context.comps[0].class0_fp_cdf,
          sizeof(default_nmv_context.comps[0].class0_fp_cdf));
   memcpy(fc->ndvc_0_class0_hp_cdf, default_nmv_context.comps[0].class0_hp_cdf,
          sizeof(default_nmv_context.comps[0].class0_hp_cdf));
   memcpy(fc->ndvc_0_classes_cdf, default_nmv_context.comps[0].classes_cdf,
          sizeof(default_nmv_context.comps[0].classes_cdf));
   memcpy(fc->ndvc_0_fp_cdf, default_nmv_context.comps[0].fp_cdf, sizeof(default_nmv_context.comps[0].fp_cdf));
   memcpy(fc->ndvc_0_hp_cdf, default_nmv_context.comps[0].hp_cdf, sizeof(default_nmv_context.comps[0].hp_cdf));
   memcpy(fc->ndvc_0_sign_cdf, default_nmv_context.comps[0].sign_cdf, sizeof(default_nmv_context.comps[0].sign_cdf));
   memcpy(fc->ndvc_1_bits_cdf, default_nmv_context.comps[1].bits_cdf, sizeof(default_nmv_context.comps[1].bits_cdf));
   memcpy(fc->ndvc_1_class0_cdf, default_nmv_context.comps[1].class0_cdf,
          sizeof(default_nmv_context.comps[1].class0_cdf));
   memcpy(fc->ndvc_1_class0_fp_cdf, default_nmv_context.comps[1].class0_fp_cdf,
          sizeof(default_nmv_context.comps[1].class0_fp_cdf));
   memcpy(fc->ndvc_1_class0_hp_cdf, default_nmv_context.comps[1].class0_hp_cdf,
          sizeof(default_nmv_context.comps[1].class0_hp_cdf));
   memcpy(fc->ndvc_1_classes_cdf, default_nmv_context.comps[1].classes_cdf,
          sizeof(default_nmv_context.comps[1].classes_cdf));
   memcpy(fc->ndvc_1_fp_cdf, default_nmv_context.comps[1].fp_cdf, sizeof(default_nmv_context.comps[1].fp_cdf));
   memcpy(fc->ndvc_1_hp_cdf, default_nmv_context.comps[1].hp_cdf, sizeof(default_nmv_context.comps[1].hp_cdf));
   memcpy(fc->ndvc_1_sign_cdf, default_nmv_context.comps[1].sign_cdf, sizeof(default_nmv_context.comps[1].sign_cdf));
}

static void
ac_vcn_vcn4_av1_default_coef_probs(void *prob, int index)
{
   rvcn_av1_vcn4_frame_context_t *fc = (rvcn_av1_vcn4_frame_context_t *)prob;
   char *p;
   int i, j;
   unsigned size;

   memcpy(fc->txb_skip_cdf, av1_default_txb_skip_cdfs[index], sizeof(av1_default_txb_skip_cdfs[index]));

   p = (char *)fc->eob_extra_cdf;
   size = sizeof(av1_default_eob_extra_cdfs[0][0][0][0]) * EOB_COEF_CONTEXTS_VCN4;
   for (i = 0; i < AV1_TX_SIZES; i++) {
      for (j = 0; j < AV1_PLANE_TYPES; j++) {
         memcpy(p, &av1_default_eob_extra_cdfs[index][i][j][3], size);
         p += size;
      }
   }

   memcpy(fc->dc_sign_cdf, av1_default_dc_sign_cdfs[index], sizeof(av1_default_dc_sign_cdfs[index]));
   memcpy(fc->coeff_br_cdf, av1_default_coeff_lps_multi_cdfs[index], sizeof(av1_default_coeff_lps_multi_cdfs[index]));
   memcpy(fc->coeff_base_cdf, av1_default_coeff_base_multi_cdfs[index],
          sizeof(av1_default_coeff_base_multi_cdfs[index]));
   memcpy(fc->coeff_base_eob_cdf, av1_default_coeff_base_eob_multi_cdfs[index],
          sizeof(av1_default_coeff_base_eob_multi_cdfs[index]));
   memcpy(fc->eob_flag_cdf16, av1_default_eob_multi16_cdfs[index], sizeof(av1_default_eob_multi16_cdfs[index]));
   memcpy(fc->eob_flag_cdf32, av1_default_eob_multi32_cdfs[index], sizeof(av1_default_eob_multi32_cdfs[index]));
   memcpy(fc->eob_flag_cdf64, av1_default_eob_multi64_cdfs[index], sizeof(av1_default_eob_multi64_cdfs[index]));
   memcpy(fc->eob_flag_cdf128, av1_default_eob_multi128_cdfs[index], sizeof(av1_default_eob_multi128_cdfs[index]));
   memcpy(fc->eob_flag_cdf256, av1_default_eob_multi256_cdfs[index], sizeof(av1_default_eob_multi256_cdfs[index]));
   memcpy(fc->eob_flag_cdf512, av1_default_eob_multi512_cdfs[index], sizeof(av1_default_eob_multi512_cdfs[index]));
   memcpy(fc->eob_flag_cdf1024, av1_default_eob_multi1024_cdfs[index], sizeof(av1_default_eob_multi1024_cdfs[index]));
}

}
namespace n48vcn48 {
static_assert(sizeof(n48av1::rvcn_av1_vcn4_frame_context_t)==sizeof(n48vcn46::rvcn_av1_vcn4_frame_context_t)&&
 sizeof(n48av1::rvcn_av1_vcn4_frame_context_t)<=Av1Frame,"AV1 frame context: Mesa's table header and the wire struct agree");
// Mesa ac_vcn_av1_init_probs (av1 VER_1 / VER_2 branch), one frame context: `index` is the coefficient q-context (0..3).
void av1Defaults(unsigned index,uint8_t out[Av1Frame]){
 for(unsigned i=0;i<Av1Frame;++i)out[i]=0;
 if(index>3)return;
 n48av1::ac_vcn_vcn4_av1_init_mode_probs(out);
 n48av1::ac_vcn_vcn4_av1_init_mv_probs(out);
 n48av1::ac_vcn_vcn4_av1_default_coef_probs(out,int(index));
}
// Mesa vcn_build_decode_cmd (tier 2) + build_av1_msg. The codec message is the kernel's checked copy of the caller's (built as
// Mesa's build_av1_msg builds it for VCN 5.0) with every field that names a picture, a size or a bit depth written here from the
// session (vcn_service_abi.h). Picture ids are the session's slots: ref_frame_map[j] = the slot that reference name j holds,
// dpbAddr[j] its storage (Mesa: the address of the picture whose id is ref_frame_id_list[j]), dpbCurr = the current slot's storage
// (the reference picture, without film grain; the grain goes to the decode target only).
unsigned messageAv1(const Session&s,const n48v_decode&in,uint32_t out[1024],uint64_t dpb,const n48vcn46::rvcn_dec_message_av1_t&side){
 using namespace n48vcn46;
 for(unsigned i=0;i<1024;++i)out[i]=0;
 if(!av1(s.config))return 0;
 const auto l=layout(s.config);const auto&p=*reinterpret_cast<const n48v_av1*>(&in.pic);
 const bool ten=av1_10(s.config);
 auto*bytes=reinterpret_cast<uint8_t*>(out);
 auto*h=reinterpret_cast<rvcn_dec_message_header_t*>(out);
 auto*ic=reinterpret_cast<rvcn_dec_message_index_t*>(bytes+40);
 auto*id=reinterpret_cast<rvcn_dec_message_index_t*>(bytes+56);
 auto*d=reinterpret_cast<rvcn_dec_message_decode_t*>(bytes+72);
 auto*t=reinterpret_cast<rvcn_dec_message_dynamic_dpb_t2_t*>(bytes+72+sizeof(*d));
 auto*v=reinterpret_cast<rvcn_dec_message_av1_t*>(bytes+72+sizeof(*d)+sizeof(*t));
 const uint32_t at=72+sizeof(*d)+sizeof(*t),area=l.dpb/s.config.max_dpb;
 h->header_size=40;h->total_size=at+sizeof(*v);h->num_buffers=3;h->msg_type=1;h->stream_handle=s.handle;
 h->index[0]={2,72,sizeof(*d),0};*ic={0x11/* RDECODE_MESSAGE_AV1 */,at,sizeof(*v),0};*id={0x10,uint32_t(72+sizeof(*d)),sizeof(*t),0};
 d->stream_type=0x13/* RDECODE_CODEC_AV1 */;d->decode_flags=1;d->width_in_samples=s.config.width;d->height_in_samples=s.config.height;
 d->bsd_size=n48vcn48::align(in.bitstream_bytes,128);d->dt_size=l.output;
 d->hw_ctxt_size=l.hw;d->sw_ctxt_size=SwContext;d->decode_buffer_flags=0x180d;
 d->db_pitch=l.dpbPitch;d->db_pitch_uv=l.dpbUV;d->db_aligned_height=l.dpbH;d->db_swizzle_mode=1;d->db_array_mode=3;
 d->dt_pitch=l.pitch;d->dt_uv_pitch=l.pitch/2;d->dt_array_mode=3;d->dt_chroma_top_offset=l.chroma;d->mif_wrc_en=1;
 t->dpbLumaPitch=l.dpbPitch;t->dpbLumaAlignedHeight=l.dpbH;t->dpbLumaAlignedSize=l.dpbPitch*l.dpbH;
 t->dpbChromaPitch=l.dpbUV;t->dpbChromaAlignedHeight=l.dpbH/2;t->dpbChromaAlignedSize=l.dpbPitch*l.dpbH/2;
 t->dpbArraySize=8;   // AV1_NUM_REF_FRAMES (Mesa ref_id_size)
 const uint64_t cur=dpb+uint64_t(p.slot)*area;t->dpbCurrLo=uint32_t(cur);t->dpbCurrHi=uint32_t(cur>>32);
 memcpy(v,&side,sizeof *v);
 v->curr_pic_idx=uint8_t(p.slot);
 for(unsigned j=0;j<8;++j){
  v->ref_frame_map[j]=uint8_t(p.ref_slot[j]==N48V_AV1_NONE?N48V_AV1_NONE:p.ref_slot[j]);
  if(p.ref_slot[j]==N48V_AV1_NONE)continue;
  const uint64_t a=dpb+uint64_t(p.ref_slot[j])*area;t->dpbAddrLo[j]=uint32_t(a);t->dpbAddrHi[j]=uint32_t(a>>32);
 }
 for(unsigned i=0;i<7;++i)v->frame_refs[i]=uint8_t(p.frame_refs[i]==N48V_AV1_NONE?N48V_AV1_NONE:p.ref_slot[p.frame_refs[i]]);
 v->max_width=v->width=v->superres_upscaled_width=s.config.width;v->max_height=v->height=s.config.height;
 v->superres_scale_denominator=8;
 v->bit_depth_luma_minus8=v->bit_depth_chroma_minus8=ten?2:0;
 v->p010_mode=v->msb_mode=ten?1:0;v->luma_10to8=v->chroma_10to8=0;
 v->tile_size_bytes=0xff;v->is_annexb=0;v->current_frame_id=0;v->uncompressed_header_size=0;v->av1_intrabc_workaround=0;
 if(ten){   // P010 target (Mesa build_av1_msg: p010_mode 1, msb_mode 1), sizes as VP9 profile 2 here
  d->dt_pitch=l.pitch/2;d->dt_uv_pitch=l.pitch/4;
  t->dpbLumaAlignedSize=l.dpbPitch*l.dpbH*2;t->dpbChromaAlignedSize=l.dpbPitch*l.dpbH;
 }
 return h->total_size;
}
}
// VCN48-END
