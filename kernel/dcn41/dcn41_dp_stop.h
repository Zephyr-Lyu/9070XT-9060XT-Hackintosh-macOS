#ifndef DCN41_DP_STOP_H
#define DCN41_DP_STOP_H
#include "dcn41_dp_phy.h"
#include "dcn41_dp_link.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Internal, CPU-only stop evidence; never part of the user-client ABI. Values
 * are copied from existing callbacks/reads. No diagnostic read, clock sample,
 * command, delay or log is permitted in the stop path. first_substep/reason/rc
 * are sticky. Other evidence reflects the latest permitted call; callers treat
 * any failure as terminal (the 702 preflight itself still permits re-entry).
 * A failed read leaves read_valid false; a failed probe leaves probe_valid false.
 * poll_iteration is zero-based; wait_iterations counts completed wait calls. */
#define DCN41_DP_STOP_DEADLINE_US 100000u   /* 843: was 10000 (see dcn41_dp_stop.c) */
enum dcn41_dp_stop_substep {
 DCN41_STOP_STEP_NONE=0, DCN41_STOP_STEP_PREFLIGHT, DCN41_STOP_STEP_BLANK_UPDATE,
 DCN41_STOP_STEP_BLANK_POLL, DCN41_STOP_STEP_STEER_RESET, DCN41_STOP_STEP_RECEIVER_D3,
 DCN41_STOP_STEP_PACKET, DCN41_STOP_STEP_RING_CAPACITY, DCN41_STOP_STEP_DISABLE_GUARD,
 DCN41_STOP_STEP_PROBE, DCN41_STOP_STEP_IDENTITY, DCN41_STOP_STEP_DEADLINE,
 DCN41_STOP_STEP_SUBMIT, DCN41_STOP_STEP_WAIT_DEADLINE, DCN41_STOP_STEP_WAIT,
 DCN41_STOP_STEP_CONSUME_DEADLINE, DCN41_STOP_STEP_CONSUME, DCN41_STOP_STEP_BACKEND_POLL,
 DCN41_STOP_STEP_LINK_CLEANUP, DCN41_STOP_STEP_FEC_DISABLE, DCN41_STOP_STEP_FEC_POLL,
 DCN41_STOP_STEP_FEC_RECEIVER, DCN41_STOP_STEP_FEC_FINAL
};
enum dcn41_dp_stop_reason {
 DCN41_STOP_REASON_NONE=0, DCN41_STOP_REASON_PREFLIGHT, DCN41_STOP_REASON_STATE,
 DCN41_STOP_REASON_GUARD, DCN41_STOP_REASON_READ, DCN41_STOP_REASON_ALL_ONES,
 DCN41_STOP_REASON_WRITE, DCN41_STOP_REASON_VERIFY, DCN41_STOP_REASON_POLL_LIMIT,
 DCN41_STOP_REASON_WAIT_US, DCN41_STOP_REASON_AUX, DCN41_STOP_REASON_PACKET,
 DCN41_STOP_REASON_RING_CAPACITY, DCN41_STOP_REASON_PROBE, DCN41_STOP_REASON_IDENTITY,
 DCN41_STOP_REASON_DEADLINE, DCN41_STOP_REASON_SUBMIT, DCN41_STOP_REASON_WAIT_LIMIT,
 DCN41_STOP_REASON_WAIT_ERROR, DCN41_STOP_REASON_CONSUME
};
enum dcn41_dp_stop_guard_origin {
 DCN41_STOP_GUARD_NONE=0, DCN41_STOP_GUARD_STATE, DCN41_STOP_GUARD_STOP, DCN41_STOP_GUARD_PHY
};
struct dcn41_dp_stop_diag {
 unsigned substep,first_substep,reason,guard_origin;
 int rc,probe_rc,submit_rc,wait_rc;
 uint32_t reg,value,mask,expected;
 unsigned poll_iteration,poll_limit,wait_iterations;
 uint64_t start_us,now_us,probe_ring_addr,prep_us;
 uint32_t ring_old_wptr,ring_wptr,ring_rptr,ring_capacity;
 uint32_t probe_size,probe_rptr,probe_wptr;
 unsigned probe_verdict;
 bool read_valid,probe_valid,time_valid,submit_called;
};
/* Main DIG1/PHYB direct DP SST PHY-only retrain stop. The explicit profile is
 * a connected external ASUS sink, initially uncompressed with secondary/audio
 * stream off: receiver D3 is allowed, no keep-RX-powered
 * dongle/eDP/sync-LT/retimer/ACPI interlock workaround. qualified covers that
 * policy, same-boot route/AUX/SSC, producer drain, pinned buffers and exclusive
 * shared firmware ownership. It is not permission to stop another output.
 * FE route/clocks are retained; this is not Linux's full stream teardown.
 * No rollback or cleanup on failure, no HDMI, clock lowering or buffer release. */
struct dcn41_dp_stop {
 struct dcn41_dp_phy *phy;
 struct dcn41_dp_link *link;
 void *ctx;
 bool (*read)(void *,uint32_t,uint32_t *);
 bool (*write)(void *,uint32_t,uint32_t);
 bool (*wait_us)(void *,uint32_t);
 bool (*guard)(void *);
 bool qualified,started,complete,consumed,faulted;
 unsigned stage,first_error;
 struct dcn41_dp_stop_diag diag;
};
int dcn41_dp_stop_packet(uint8_t skip_ssc,struct dcn41_dmub_cmd *);
bool dcn41_dp_stop_register(uint32_t offset,bool writing);
bool dcn41_dp_stop_run(struct dcn41_dp_stop *);
#ifdef __cplusplus
}
#endif
#endif
