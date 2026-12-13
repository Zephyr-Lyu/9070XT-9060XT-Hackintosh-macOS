#pragma once
#include <stdint.h>

// Pure DCN 4.1.0 DPMS register-resolution and high-Hz writer-gate admission helpers
// for RDNA4FB::setDisplayPower() / setAttribute() / setAttributeForConnection().
namespace rdna4dpms {

// DCN 4.1.0 segment 2 dword offsets (dcn41_census.tsv, n48_portswap_pure.h):
//   DIGi_DIG_BE_CNTL:       0x20bc + i * 0x124 (bits [11:8] = one-hot DIG_FE_SOURCE_SELECT)
//   DIGi_DIG_BE_EN_CNTL:    0x20bd + i * 0x124 (bit 0 = DIG_BE_ENABLE)
//   DPi_DP_VID_STREAM_CNTL: 0x2122 + i * 0x124 (DP0=0x2122, DP1=0x2246, DP2=0x236a, DP3=0x248e)
constexpr uint32_t kDigBeCntl0       = 0x20bcu;
constexpr uint32_t kDigBeEn0         = 0x20bdu;
constexpr uint32_t kDpVidStreamCntl0 = 0x2122u;
constexpr uint32_t kEncStride        = 0x124u;
constexpr uint32_t kDpConnectors     = 3u;
constexpr uint32_t kVidStreamEnable  = 1u << 0;

static_assert(kDpVidStreamCntl0 + 0u * kEncStride == 0x2122u &&
              kDpVidStreamCntl0 + 1u * kEncStride == 0x2246u &&
              kDpVidStreamCntl0 + 2u * kEncStride == 0x236au &&
              kDpVidStreamCntl0 + 3u * kEncStride == 0x248eu,
              "DCN 4.1.0 DPi_DP_VID_STREAM_CNTL stride");

// Resolve the active DPi_DP_VID_STREAM_CNTL register offset (base_idx 2).
// Prefers sinkAuxInst when its back-end is enabled; otherwise selects a unique enabled DP
// back-end (covering irregular AUX-to-PHY wiring), then decodes DIG_BE_CNTL.DIG_FE_SOURCE_SELECT
// so GOP FE0->DIG1/DIG2 as well as native DIG1->DP1 (0x2246) and DIG2->DP2 (0x236a) all map
// to the exact hardware stream encoder.
constexpr uint32_t resolve_vid_stream_cntl(
    uint8_t sinkAuxInst,
    bool sinkAuxValid,
    const uint32_t beEn[kDpConnectors],
    const uint32_t beCntl[kDpConnectors]) {
	uint32_t be = kDpConnectors;
	if (sinkAuxValid && sinkAuxInst < kDpConnectors &&
	    beEn[sinkAuxInst] != 0xFFFFFFFFu && (beEn[sinkAuxInst] & 1u) != 0u) {
		be = sinkAuxInst;
	} else {
		uint32_t found = kDpConnectors, count = 0u;
		for (uint32_t i = 0u; i < kDpConnectors; ++i) {
			if (beEn[i] != 0xFFFFFFFFu && (beEn[i] & 1u) != 0u) { found = i; ++count; }
		}
		if (count == 1u) be = found;
	}
	if (be < kDpConnectors && beCntl[be] != 0xFFFFFFFFu) {
		const uint32_t feMask = (beCntl[be] >> 8) & 0xfu;
		if (feMask != 0u && (feMask & (feMask - 1u)) == 0u) {
			uint32_t fe = 0u;
			while (((feMask >> fe) & 1u) == 0u) ++fe;
			return kDpVidStreamCntl0 + fe * kEncStride;
		}
		return kDpVidStreamCntl0 + be * kEncStride;
	}
	if (sinkAuxValid && sinkAuxInst < kDpConnectors)
		return kDpVidStreamCntl0 + static_cast<uint32_t>(sinkAuxInst) * kEncStride;
	return kDpVidStreamCntl0;
}

// While Navi48Bringup holds dpWriters in steady-state Live160 (120-170 Hz HBR3+FEC+DSC),
// allow stream-only DPMS blank/unblank (no direct AUX writes / no DPCD D3 link drop)
// instead of returning kIOReturnBusy to Energy Saver display sleep.
constexpr bool held_power_allowed(bool writersHeld, bool writersClosing, bool phaseLiveHigh) {
	return writersHeld && !writersClosing && phaseLiveHigh;
}

// Re-checked AFTER acquiring both Navi48Bringup's DP operation gate (gDpLtBusy == 1) and
// RDNA4FB's dpProtocolLock so Live160 / writer ownership cannot change mid-sequence.
constexpr bool held_power_confirmed(bool writersHeld, bool writersClosing, bool phaseLiveHigh, bool dpOpHeld) {
	return dpOpHeld && held_power_allowed(writersHeld, writersClosing, phaseLiveHigh);
}

// Disposition under dpProtocolLock when a lockless held_power_allowed() hint routed to
// setDisplayPowerHeld(): if Return60 completed and released dpWriters in the meantime
// (!writersHeld && !writersClosing), fall through (`false` = not handled here) so the
// normal 60 Hz n48fbw::Admission path executes instead of spuriously returning Busy.
constexpr bool held_power_claims_request(bool writersHeld, bool writersClosing) {
	return writersHeld || writersClosing;
}

} // namespace rdna4dpms
