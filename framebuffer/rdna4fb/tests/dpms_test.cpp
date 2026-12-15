// Host unit tests for framebuffer/rdna4fb/src/dpms.hpp & Navi48DpCoord.h
// (active DIG DP_VID_STREAM_CNTL resolution, high-Hz DPMS admission, and kernel DP lock ABI).
#include "dpms.hpp"
#include "../../../kernel/navi48-bringup/src/Navi48DpCoord.h"
#include <cstdio>

static int gChecks = 0, gFails = 0;
#define CHECK(c) do { ++gChecks; if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++gFails; } } while (0)

int main() {
	using namespace rdna4dpms;

	// Connector 2 (DIG2, FE2 -> BE2): BE_CNTL = 0x20000400 -> DP2_DP_VID_STREAM_CNTL = 0x236a.
	{
		const uint32_t beEn[3]   = { 0u, 0u, 1u };
		const uint32_t beCntl[3] = { 0u, 0u, 0x20000400u };
		CHECK(resolve_vid_stream_cntl(2u, true, beEn, beCntl) == 0x236au);
	}
	// Connector 1 (DIG1, FE1 -> BE1): BE_CNTL = 0x10000200 -> DP1_DP_VID_STREAM_CNTL = 0x2246.
	{
		const uint32_t beEn[3]   = { 0u, 1u, 0u };
		const uint32_t beCntl[3] = { 0u, 0x10000200u, 0u };
		CHECK(resolve_vid_stream_cntl(1u, true, beEn, beCntl) == 0x2246u);
	}
	// UEFI GOP wiring FE0 -> DIG2 (BE_CNTL bit 8 = 1): resolves to DP0_DP_VID_STREAM_CNTL = 0x2122.
	{
		const uint32_t beEn[3]   = { 0u, 0u, 1u };
		const uint32_t beCntl[3] = { 0u, 0u, 0x20000100u };
		CHECK(resolve_vid_stream_cntl(2u, true, beEn, beCntl) == 0x2122u);
	}
	// Irregular AUX-to-PHY board (AUX0 on PHY2/DIG2): beEn[0]==0 -> finds unique active DIG2 -> 0x236a.
	{
		const uint32_t beEn[3]   = { 0u, 0u, 1u };
		const uint32_t beCntl[3] = { 0u, 0u, 0x20000400u };
		CHECK(resolve_vid_stream_cntl(0u, true, beEn, beCntl) == 0x236au);
	}
	// Unreadable BE_CNTL falls back cleanly to sinkAuxInst stride, or DP0 if sinkAuxValid == false.
	{
		const uint32_t bad[3] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
		CHECK(resolve_vid_stream_cntl(2u, true, bad, bad) == 0x236au);
		CHECK(resolve_vid_stream_cntl(1u, true, bad, bad) == 0x2246u);
		CHECK(resolve_vid_stream_cntl(2u, false, bad, bad) == 0x2122u);
	}
	// High-Hz held DPMS admission: only steady-state Live160 when not closing,
	// and confirmed only while Navi48Bringup's DP operation gate is held.
	CHECK(held_power_allowed(true, false, true));
	CHECK(!held_power_allowed(false, false, true));
	CHECK(!held_power_allowed(true, true, true));
	CHECK(!held_power_allowed(true, false, false));
	CHECK(held_power_confirmed(true, false, true, true));
	CHECK(!held_power_confirmed(true, false, true, false));
	CHECK(!held_power_confirmed(true, true, true, true));
	CHECK(!held_power_confirmed(true, false, false, true));
	// Concurrent Return60 releasing dpWriters falls through to 60 Hz Admission (!claims_request).
	CHECK(held_power_claims_request(true, false));
	CHECK(held_power_claims_request(false, true));
	CHECK(!held_power_claims_request(false, false));

	// Kernel DP coordination ABI envelope validation.
	{
		n48dpcoord::Message m{};
		m.op = n48dpcoord::OpDpmsAcquire;
		CHECK(n48dpcoord::valid_request(m));
		m.token = 7ull;
		CHECK(!n48dpcoord::valid_request(m));
		m.op = n48dpcoord::OpDpmsRelease;
		CHECK(n48dpcoord::valid_request(m));
		m.token = 0ull;
		CHECK(!n48dpcoord::valid_request(m));
		m.op = n48dpcoord::OpWantWake;
		CHECK(n48dpcoord::valid_request(m));
		m.status = n48dpcoord::StatusOk;
		CHECK(n48dpcoord::valid_reply(m));
		m.status = 99u;
		CHECK(!n48dpcoord::valid_reply(m));
	}

	std::printf("%d checks, %d failed\n", gChecks, gFails);
	return gFails ? 1 : 0;
}
