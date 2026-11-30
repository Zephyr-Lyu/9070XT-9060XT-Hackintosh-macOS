#include "dcn41_dp_hdr.h"
#include "dcn41_dp_stream_profile.h"
/* See dcn41_dp_hdr.h. Every write goes through io->write (the kext's allowlist gate); every state change is read back. */
#define M(r,f) r##__##f##_MASK
#define SEC_GSP3 M(DP1_DP_SEC_CNTL,DP_SEC_GSP3_ENABLE)
#define SEC_MASTER M(DP1_DP_SEC_CNTL,DP_SEC_STREAM_ENABLE)
#define SEC_GSP0 M(DP1_DP_SEC_CNTL,DP_SEC_GSP0_ENABLE)
#define MSA_VSC_COLORIMETRY 0x40u   /* DP_MSA_MISC1 bit 6: VSC SDP extension for colorimetry */
/* every DP_SEC_CNTL enable that needs the master bit: audio (ASP ATP AIP ACM), GSP0-7, MPG */
#define SEC_USERS (M(DP1_DP_SEC_CNTL,DP_SEC_ASP_ENABLE)|M(DP1_DP_SEC_CNTL,DP_SEC_ATP_ENABLE)|M(DP1_DP_SEC_CNTL,DP_SEC_AIP_ENABLE)| \
                   M(DP1_DP_SEC_CNTL,DP_SEC_ACM_ENABLE)|0x0ff00000u|M(DP1_DP_SEC_CNTL,DP_SEC_MPG_ENABLE))
static bool rd(const struct dcn41_dp_hdr_io *io, uint32_t a, uint32_t *v) { return io->read(io->ctx, a, v) && *v != 0xffffffffu; }
static bool wr(const struct dcn41_dp_hdr_io *io, uint32_t a, uint32_t v) { return io->write(io->ctx, a, v); }
static bool ok_io(const struct dcn41_dp_hdr_io *io) { return io && io->read && io->write && io->wait_us; }

int dcn41_dp_hdr_read(const struct dcn41_dp_hdr_io *io, struct dcn41_dp_hdr_state *out) {
 uint32_t video = 0;
 if (!ok_io(io) || !out) return 7;
 if (!rd(io, regDP1_DP_SEC_CNTL, &out->sec_cntl) || !rd(io, regDP1_DP_GSP11_CNTL, &out->gsp11_cntl) ||
     !rd(io, regVPG1_VPG_MEM_PWR, &out->mem_pwr) || !rd(io, regDP1_DP_VID_STREAM_CNTL, &video) ||
     !rd(io, regDP1_DP_MSA_MISC, &out->msa_misc)) return 1;
 out->vsc_on = (out->sec_cntl & SEC_GSP0) && (out->msa_misc & MSA_VSC_COLORIMETRY);
 out->gsp3_on = (out->sec_cntl & SEC_GSP3) != 0;
 out->packet_on = out->gsp3_on && (out->sec_cntl & SEC_MASTER);
 out->video_on = (video & M(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE)) != 0;
 return 0;
}

/* vpg3_update_generic_info_packet: wait for no conflict, clear, select the slot, header dword, 8 payload dwords, immediate update. */
static int write_slot(const struct dcn41_dp_hdr_io *io, unsigned slot, const uint8_t *b) {
 uint32_t v = 0; unsigned n, i;
 for (n = 0; n <= 50; n++) {
  if (!rd(io, regVPG1_VPG_GENERIC_STATUS, &v)) return 1;
  if (!(v & M(VPG1_VPG_GENERIC_STATUS,VPG_GENERIC_CONFLICT_OCCURED))) break;
  if (n == 50) return 5;
  if (!io->wait_us(io->ctx, 10)) return 3;
 }
 if (!wr(io, regVPG1_VPG_GENERIC_STATUS, v | M(VPG1_VPG_GENERIC_STATUS,VPG_GENERIC_CONFLICT_CLR))) return 2;
 if (!rd(io, regVPG1_VPG_GENERIC_PACKET_ACCESS_CTRL, &v)) return 1;
 if (!wr(io, regVPG1_VPG_GENERIC_PACKET_ACCESS_CTRL, (v & ~M(VPG1_VPG_GENERIC_PACKET_ACCESS_CTRL,VPG_GENERIC_DATA_INDEX)) | (slot * 9u))) return 2;
 for (i = 0; i < DCN41_DP_HDR_SDP_BYTES; i += 4) {
  const uint32_t word = (uint32_t)b[i] | ((uint32_t)b[i + 1] << 8) | ((uint32_t)b[i + 2] << 16) | ((uint32_t)b[i + 3] << 24);
  if (!wr(io, regVPG1_VPG_GENERIC_PACKET_DATA, word)) return 2;
 }
 if (!rd(io, regVPG1_VPG_GSP_IMMEDIATE_UPDATE_CTRL, &v)) return 1;
 if (!wr(io, regVPG1_VPG_GSP_IMMEDIATE_UPDATE_CTRL, v | (1u << slot))) return 2;
 return 0;
}
int dcn41_dp_hdr_on(const struct dcn41_dp_hdr_io *io, const uint8_t sdp[DCN41_DP_HDR_SDP_BYTES], const uint8_t *vsc) {
 uint32_t v = 0, sec = 0;
 unsigned n;
 if (!ok_io(io) || !sdp || sdp[1] != 0x87u || (vsc && vsc[1] != 0x07u)) return 7;
 if (!rd(io, regDP1_DP_VID_STREAM_CNTL, &v)) return 1;
 if (!(v & M(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE))) return 8;
 /* Linux vpg31_poweron: the generic-packet memory may be forced into light sleep by the pre-OS state; wake it (as the PPS loader). */
 if (!rd(io, regVPG1_VPG_MEM_PWR, &v)) return 1;
 if ((v & M(VPG1_VPG_MEM_PWR,VPG_GSP_LIGHT_SLEEP_FORCE)) || !(v & M(VPG1_VPG_MEM_PWR,VPG_GSP_MEM_LIGHT_SLEEP_DIS))) {
  v = (v & ~M(VPG1_VPG_MEM_PWR,VPG_GSP_LIGHT_SLEEP_FORCE)) | M(VPG1_VPG_MEM_PWR,VPG_GSP_MEM_LIGHT_SLEEP_DIS);
  if (!wr(io, regVPG1_VPG_MEM_PWR, v)) return 2;
 }
 for (n = 0; n < 500; n++) {
  if (!rd(io, regVPG1_VPG_MEM_PWR, &v)) return 1;
  if (!(v & M(VPG1_VPG_MEM_PWR,VPG_GSP_MEM_PWR_STATE))) break;
  if (!io->wait_us(io->ctx, 10)) return 3;
 }
 if (n == 500) return 4;
 {int rc = write_slot(io, DCN41_DP_HDR_SLOT, sdp); if (rc) return rc;
  if (vsc && (rc = write_slot(io, DCN41_DP_HDR_VSC_SLOT, vsc)) != 0) return rc;}
 /* 0.0.995: MSA MISC1 bit 6 says where the colorimetry is (enc1_stream_encoder_dp_set_stream_attribute with use_vsc_sdp_for_colorimetry) */
 {uint32_t misc = 0;
  if (!rd(io, regDP1_DP_MSA_MISC, &misc)) return 1;
  const uint32_t want = vsc ? (misc | MSA_VSC_COLORIMETRY) : (misc & ~MSA_VSC_COLORIMETRY);
  if (want != misc && !wr(io, regDP1_DP_MSA_MISC, want)) return 2;}
 /* enc3_update_dp_info_packets: the slot's enable, then the master bit; packet transmission begins on the next frame. */
 if (!rd(io, regDP1_DP_SEC_CNTL, &sec)) return 1;
 const uint32_t next = (vsc ? (sec | SEC_GSP0) : (sec & ~SEC_GSP0)) | SEC_GSP3 | SEC_MASTER;
 if (!wr(io, regDP1_DP_SEC_CNTL, next)) return 2;
 if (!rd(io, regDP1_DP_SEC_CNTL, &v)) return 1;
 return v == next ? 0 : 6;
}

int dcn41_dp_hdr_off(const struct dcn41_dp_hdr_io *io) {
 uint32_t sec = 0, gsp11 = 0, v = 0;
 if (!ok_io(io)) return 7;
 if (!rd(io, regDP1_DP_SEC_CNTL, &sec) || !rd(io, regDP1_DP_GSP11_CNTL, &gsp11)) return 1;
 {uint32_t misc = 0;   /* 0.0.995: the colorimetry back to MISC0 first */
  if (!rd(io, regDP1_DP_MSA_MISC, &misc)) return 1;
  if ((misc & MSA_VSC_COLORIMETRY) && (sec & SEC_GSP3) && !wr(io, regDP1_DP_MSA_MISC, misc & ~MSA_VSC_COLORIMETRY)) return 2;}
 if (!(sec & SEC_GSP3)) return 0;   /* already off: nothing is written */
 uint32_t next = sec & ~(SEC_GSP3 | SEC_GSP0);   /* GSP0 = our VSC SDP: nothing else on this stream uses it (no PSR on a DP monitor) */
 if (!(next & SEC_USERS) && !(gsp11 & M(DP1_DP_GSP11_CNTL,DP_SEC_GSP11_ENABLE))) next &= ~SEC_MASTER;
 if (!wr(io, regDP1_DP_SEC_CNTL, next)) return 2;
 if (!rd(io, regDP1_DP_SEC_CNTL, &v)) return 1;
 return v == next ? 0 : 6;
}
