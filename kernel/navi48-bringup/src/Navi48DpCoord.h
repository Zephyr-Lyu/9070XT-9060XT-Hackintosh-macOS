// Kernel-only synchronous coordination ABI between RDNA4FB and Navi48Bringup:
//   - OpDpmsAcquire / OpDpmsRelease: acquire/release Navi48Bringup's DP operation gate
//     (dpOperationAcquire -> gDpLtBusy=1) before RDNA4FB checks Live160 state and toggles
//     DPi_DP_VID_STREAM_CNTL on the high-Hz dpWriters.held() DPMS path.
//     Lock order is strictly gDpLtBusy (Navi48Bringup) -> dpProtocolLock (RDNA4FB).
//   - OpWantWake: event-driven wake of Navi48Bringup's dpWantTick when RDNA4FB records
//     a mode, refresh, depth, or HDR state/metadata change.
#ifndef NAVI48_DP_COORD_H
#define NAVI48_DP_COORD_H
#include <stdint.h>

#define N48_DP_COORD_FUNCTION "navi48.dp-coord.v1"

namespace n48dpcoord {

constexpr uint32_t Version = 1u;

enum Op : uint32_t {
	OpDpmsAcquire = 1u,
	OpDpmsRelease = 2u,
	OpWantWake    = 3u,
};

enum Status : uint32_t {
	StatusOk       = 0u,
	StatusBusy     = 1u,
	StatusNotReady = 2u,
	StatusArgument = 3u,
};

struct Message {
	uint32_t version = Version;
	uint32_t size    = sizeof(Message);
	uint32_t op      = 0u;
	uint32_t status  = StatusNotReady;
	uint64_t token   = 0ull;
};
static_assert(sizeof(Message) == 24u, "DP coord ABI layout");

constexpr bool valid_request(const Message &m) {
	return m.version == Version && m.size == sizeof(Message) &&
	       ((m.op == OpDpmsAcquire && m.token == 0ull) ||
	        (m.op == OpDpmsRelease && m.token != 0ull) ||
	        (m.op == OpWantWake    && m.token == 0ull));
}

constexpr bool valid_reply(const Message &m) {
	return m.version == Version && m.size == sizeof(Message) && m.status <= StatusArgument;
}

} // namespace n48dpcoord
#endif // NAVI48_DP_COORD_H
