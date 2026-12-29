// The display side of DisplayPort and HDMI audio on a register model: only its own registers are written,
// end() leaves the card as it was, and pick_target() matches the 0.3.0 priority and 0.2.0 compatibility contract.
#include "dcn/n48_audio_path_pure.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
using namespace n48audpath;
struct Card {
	std::map<uint32_t, uint32_t> r; std::map<uint32_t, uint32_t> ep[kDigs]; std::vector<uint32_t> written; uint32_t dig; bool dead = false, sleepy = false, hdmi = false;
	explicit Card(uint32_t d, uint32_t sec = 0) : dig(d) {      // the values read on an RX 9070 XT on 22 Dec 2026
		r[kDtoSource] = 0x30; r[kDto1Phase] = 0; r[kDto1Module] = 1;
		for (uint32_t i = 0; i < 2; i++) { r[at(i, FeEnable)] = 1; r[at(i, Vid)] = 0x201; r[at(i, Pkt)] = 0x04000800; r[at(i, Mem)] = 0x130; r[at(i, AudN)] = 0x8000; }
		r[at(d, Sec)] = sec; r[at(1, Clock)] = 0x101; for (auto &e : ep) { e[Speaker] = 0x40000; e[Desc0] = 0; e[HotPlug] = 0x10; }
	}
	int epOf(uint32_t a, uint32_t base) { return a >= base && a < base + kDigs * kEpStride && (a - base) % kEpStride == 0 ? int((a - base) / kEpStride) : -1; }
	uint32_t rd(uint32_t a) { if (dead) return kDead; const int e = epOf(a, kEpData); if (e >= 0) return ep[e][r[kEpIndex + e * kEpStride]]; return r[a]; }
	void wr(uint32_t a, uint32_t v) {
		assert(!dead && (hdmi ? hdmi_writable(a, dig) : writable(a, dig))); written.push_back(a); const int e = epOf(a, kEpData);
		if (e >= 0) { ep[e][r[kEpIndex + e * kEpStride]] = v; return; }
		if ((a - kSeg2 - Mem) % kStride == 0 && a >= at(0, Mem) && a <= at(3, Mem)) v = (v & ~0x300u) | (((v & 0x30u) || sleepy) ? 0x100u : 0u);
		r[a] = v;
	}
	void us(uint32_t) {}
};
static std::map<uint32_t, uint32_t> without_index(const Card &c) { auto m = c.r; for (uint32_t i = 0; i < kDigs; i++) m.erase(kEpIndex + i * kEpStride); return m; }
static Candidate dp_cand(Role role, bool edidAudio, bool canAttach = true) { return { true, false, false, edidAudio, canAttach, role }; }
static Candidate hdmi_cand(Role role, bool edidAudio, bool canAttach = true) { return { false, true, false, edidAudio, canAttach, role }; }
static Candidate dvi_cand(Role role, bool edidAudio = true) { return { false, false, true, edidAudio, false, role }; }
static void test_pick_target() {
	// Single DP
	{ Candidate c[kDigs] = {}; c[1] = dp_cand(Role::Main, true);
	  auto r = pick_target(c, 0, true); assert(r.dig == 1u && r.isDp);
	  r = pick_target(c, 0, false); assert(r.dig == 0xffu);                     // 0.2.0 never auto-picked main DP
	  r = pick_target(c, 2, false); assert(r.dig == 1u && r.isDp); }           // 0.2.0 allowed forced DP
	// Single DP without EDID audio rejected in auto, allowed when forced
	{ Candidate c[kDigs] = {}; c[1] = dp_cand(Role::Main, false);
	  assert(pick_target(c, 0, true).dig == 0xffu);
	  auto r = pick_target(c, 2, true); assert(r.dig == 1u && r.isDp); }
	// Single HDMI (main on encoder 3)
	{ Candidate c[kDigs] = {}; c[3] = hdmi_cand(Role::Main, true);
	  auto r = pick_target(c, 0, true); assert(r.dig == 3u && !r.isDp);
	  assert(pick_target(c, 0, false).dig == 0xffu);                           // 0.2.0 never auto-picked main HDMI
	  assert(pick_target(c, 4, false).dig == 0xffu);                           // 0.2.0 rejected forced HDMI
	  r = pick_target(c, 4, true); assert(r.dig == 3u && !r.isDp); }           // 0.3.0 allows forced HDMI
	// Dual DP + DP: second DP wins over main DP
	{ Candidate c[kDigs] = {}; c[0] = dp_cand(Role::Main, true); c[1] = dp_cand(Role::Second, true);
	  auto r = pick_target(c, 0, true); assert(r.dig == 1u && r.isDp);
	  r = pick_target(c, 0, false); assert(r.dig == 1u && r.isDp);
	  r = pick_target(c, 1, true); assert(r.dig == 0u && r.isDp); }            // forced override to main
	// Dual DP + DP where second lacks EDID audio -> falls back to main DP (allowAll)
	{ Candidate c[kDigs] = {}; c[0] = dp_cand(Role::Main, true); c[1] = dp_cand(Role::Second, false);
	  auto r = pick_target(c, 0, true); assert(r.dig == 0u && r.isDp);
	  assert(pick_target(c, 0, false).dig == 0xffu); }
	// Dual DP + HDMI: second HDMI wins over main DP (allowAll); skipped in 0.2.0
	{ Candidate c[kDigs] = {}; c[1] = dp_cand(Role::Main, true); c[3] = hdmi_cand(Role::Second, true);
	  auto r = pick_target(c, 0, true); assert(r.dig == 3u && !r.isDp);
	  assert(pick_target(c, 0, false).dig == 0xffu); }
	// Dual DP + HDMI in DVI mode: DVI skipped, falls back to main DP
	{ Candidate c[kDigs] = {}; c[1] = dp_cand(Role::Main, true); c[3] = dvi_cand(Role::Second);
	  auto r = pick_target(c, 0, true); assert(r.dig == 1u && r.isDp);
	  assert(pick_target(c, 4, true).dig == 0xffu); }                          // forced DVI rejected
	// Triple 2xDP + HDMI: priority 3rd HDMI -> 2nd DP -> Main DP
	{ Candidate c[kDigs] = {}; c[0] = dp_cand(Role::Main, true); c[2] = dp_cand(Role::Second, true); c[3] = hdmi_cand(Role::Third, true);
	  auto r = pick_target(c, 0, true); assert(r.dig == 3u && !r.isDp);
	  r = pick_target(c, 0, false); assert(r.dig == 3u && !r.isDp);
	  c[3] = dvi_cand(Role::Third);                                            // 3rd HDMI in DVI -> 2nd DP
	  r = pick_target(c, 0, true); assert(r.dig == 2u && r.isDp);
	  c[2].edidAudio = false;                                                  // 2nd DP no audio -> Main DP
	  r = pick_target(c, 0, true); assert(r.dig == 0u && r.isDp); }
	// Forced out-of-range or cannot attach
	{ Candidate c[kDigs] = {}; c[1] = dp_cand(Role::Main, true, false);
	  assert(pick_target(c, 2, true).dig == 0xffu);
	  assert(pick_target(c, 5, true).dig == 0xffu); }
}
int main() {
	test_pick_target();
	for (uint32_t d = 0; d < 2; d++) for (uint32_t sec : { 0u, 0x00800001u, 0x00900001u, 1u }) {      // off, HDR, HDR + VSC, master alone
		Card c(d, sec); (void)c.rd(at(d, Src)); (void)c.rd(at(d, Gsp11)); (void)c.rd(at(d, Pkt2)); (void)c.rd(at(d, Info)); (void)c.rd(at(d, Stamp)); (void)c.rd(at(d, Clock));
		const auto before = without_index(c); const auto epb = c.ep[d];
		Path<Card> p(c, d); assert(p.begin(720000000u) == Rc::Ok && p.active() && p.encoder() == d);
		assert(c.r[at(d, Sec)] == (sec | 0x1111u) && (c.r[at(d, Pkt)] & 1) && c.r[kDtoSource] == 0x100010 && c.r[kDto1Module] == 7200000 && c.r[kDto1Phase] == 240000);
		assert(c.ep[d][HotPlug] == 0x80000010u && (c.ep[d][Speaker] & 0x3007f) == 0x20001 && c.ep[d][Desc0] == 0x07010701 && c.r[at(d, Src)] == d);
		c.r[at(d, Sec)] |= 0x00400000;                                   // an info packet that came on meanwhile stays
		p.end(); assert(c.r[at(d, Sec)] == (sec | 0x00400001u));
		c.r[at(d, Sec)] = sec; assert(without_index(c) == before && c.ep[d] == epb && !p.active());
		const size_t n = c.written.size(); p.end(); assert(c.written.size() == n);
	}
	{ Card c(1, 0x00800001); Path<Card> p(c, 1); assert(p.begin(720000000u) == Rc::Ok); p.end(); assert(c.r[at(1, Sec)] == 0x00800001u); }
	{ Card c(0); Path<Card> p(c, 0); assert(p.begin(720000000u) == Rc::Ok); p.end(); assert(c.r[at(0, Sec)] == 0u); }        // the 160 Hz switch wants it off
	{ Card c(1, 0x00800001); Path<Card> p(c, 1); assert(p.begin(720000000u) == Rc::Ok); c.r[at(1, Sec)] &= ~0x00800000u; p.end(); assert(c.r[at(1, Sec)] == 0u); }   // HDR went off meanwhile: no master left
	{ Card c(1, 0x00800001); c.r[at(1, Gsp11)] = kGsp11On; Path<Card> p(c, 1); assert(p.begin(720000000u) == Rc::Ok); c.r[at(1, Sec)] &= ~0x00800000u; p.end(); assert(c.r[at(1, Sec)] == 1u); }   // ... but a DSC PPS keeps it
	{ Card c(1, 0x00900001); c.r[at(1, Gsp11)] = kGsp11On; Path<Card> p(c, 1); assert(p.begin(720000000u) == Rc::Ok); c.r[at(1, Sec)] &= ~0x00900000u; p.end(); assert(c.r[at(1, Sec)] == 1u); }   // HDR+VSC off, DSC PPS keeps master
	{ Card c(2); Path<Card> p(c, 2); assert(p.begin(720000000u) == Rc::NotLit && c.written.empty()); }
	{ Card c(0, 0x11); Path<Card> p(c, 0); assert(p.begin(720000000u) == Rc::Refused && c.written.empty()); }
	{ Card c(0); c.dead = true; Path<Card> p(c, 0); assert(p.begin(720000000u) == Rc::NotLit && c.written.empty()); }
	{ Card c(0); Path<Card> p(c, 0); assert(p.begin(720000000u) == Rc::Ok); c.dead = true; p.end(); }                         // no write to a card that is gone
	{ Card c(0); c.sleepy = true; Path<Card> p(c, 0); assert(p.begin(720000000u) == Rc::Memory && c.r[at(0, Sec)] == 0 && !p.active()); }
	{ Card c(4); Path<Card> p(c, 4); assert(p.begin(720000000u) == Rc::Refused); }
	assert(!writable(at(0, Vid), 0) && !writable(at(0, FeEnable), 0) && !writable(at(1, Sec), 0) && !writable(kSeg1 + 0xac, 0));
	for (uint32_t d : { 3u, 2u }) {      // HDMI: the RX 9070 XT's connector is encoder 3, the RX 9060 XT's 2
		Card c(0); c.dig = d; c.hdmi = true; c.r[at(d, FeEnable)] = 1; c.r[at(d, FeSource)] = 0x111; c.r[at(d, FeClock)] = c.r[at(d, BeClock)] = 0x12;
		c.r[at(d, Control)] = 0x01000000; c.r[at(d, Vbi)] = 0x1000; c.r[at(d, Pkt)] = 0x04000800; c.r[at(d, Mem)] = 0x130;
		{ HdmiPath<Card> p(c, d); assert(link_of(c, d) == Link::Dvi && p.begin(148500) == Rc::NotLit && c.written.empty() && !p.active() && p.encoder() == d); }        // DVI signalling: nothing is touched
		c.r[at(d, FeClock)] = c.r[at(d, BeClock)] = 0x13; assert(link_of(c, d) == Link::Hdmi && link_of(c, 0) == Link::Dp && link_of(c, 5 - d) == Link::Off);
		for (uint32_t r = 0x2073; r <= 0x20bd; r++) (void)c.rd(at(d, r));
		(void)c.rd(kDto0Phase); (void)c.rd(kDto0Module);
		const auto before = without_index(c); const auto epb = c.ep[d]; const uint32_t sec = c.r[at(0, Sec)];
		HdmiPath<Card> p(c, d); assert(p.begin(148500) == Rc::Ok && p.active() && p.encoder() == d);
		assert(c.r[kDtoSource] == 1 && c.r[kDto0Module] == 1485000 && c.r[kDto0Phase] == 240000 && (c.r[at(d, Pkt)] & 1) && c.r[at(d, Src)] == d);
		assert(c.r[at(d, Control)] == 0x01000019 && c.r[at(d, Vbi)] == 0x31 && c.r[at(d, Acr32 + 4)] == 148500u << 12 && c.r[at(d, Acr32 + 5)] == 6144 && c.r[at(d, Acr32 + 2)] == 165000u << 12);
		assert((c.ep[d][Speaker] & 0x3007f) == 0x10001 && c.r[at(0, Sec)] == sec);
		// Simulate suspend/resume (e.g. dual-display rate switch from 8-bit 148500 kHz to 10-bit 185625 kHz)
		p.end(); assert(!p.active()); auto after = without_index(c); assert(after == before && c.ep[d] == epb);
		assert(p.begin(185625) == Rc::Ok && p.active() && c.r[kDto0Module] == 1856250 && c.r[at(d, Acr32 + 4)] == 185625u << 12);
		p.end(); assert(!p.active() && without_index(c) == before && c.ep[d] == epb);
		// Dead/fenced hardware during end() performs no writes
		HdmiPath<Card> q(c, d); assert(q.begin(700000) == Rc::Refused && !q.active() && q.begin(148500) == Rc::Ok && q.active());
		c.dead = true; const size_t w = c.written.size(); q.end(); assert(!q.active() && c.written.size() == w);
	}
	{ Card c(0); c.dig = 3; c.hdmi = c.sleepy = true; c.r[at(3, FeEnable)] = 1; c.r[at(3, FeClock)] = c.r[at(3, BeClock)] = 3; c.r[at(3, Mem)] = 0x130;
	  HdmiPath<Card> p(c, 3); assert(p.begin(594000) == Rc::Memory && !p.active() && c.r[at(3, Pkt)] == 0 && c.r[kDtoSource] == 0x30); }
	{ Card c(0); c.dig = 3; c.hdmi = c.dead = true; HdmiPath<Card> p(c, 3); assert(p.begin(148500) == Rc::NotLit && !p.active() && c.written.empty()); }
	static_assert(acr(148500, 48000).cts == 148500 && acr(74250, 32000).cts == 74250 && acr(594000, 48000).cts == 594000, "ACR");
	assert(!hdmi_writable(at(3, FeClock), 3) && !hdmi_writable(at(3, BeClock), 3) && !hdmi_writable(at(3, 0x209f), 3) && !hdmi_writable(at(3, FeEnable), 3));
	{ uint8_t e[256] = {}; e[126] = 1; e[128] = 2; e[130] = 18; e[131] = 0x40; const uint8_t b[] = { 0x23, 9, 7, 7, 0x83, 1, 0, 0, 0x65, 3, 0x0c, 0, 0x10, 0 }; for (int i = 0; i < 14; i++) e[132 + i] = b[i];
	  auto fix = [&] { uint8_t s = 0; e[255] = 0; for (int i = 128; i < 255; i++) s = uint8_t(s + e[i]); e[255] = uint8_t(-s); };
	  fix(); assert(edid_hdmi_audio(e, 256) && !edid_hdmi_audio(e, 128)); e[255]++; assert(!edid_hdmi_audio(e, 256));
	  e[129] = 3; fix(); assert(edid_audio(e, 256) && !edid_audio(e, 128));
	  e[131] = 0; fix(); assert(!edid_hdmi_audio(e, 256) && !edid_audio(e, 256)); e[131] = 0x40; e[142] = 0x0d; fix(); assert(!edid_hdmi_audio(e, 256) && edid_audio(e, 256)); }      // no audio; DVI
	{ uint8_t e[128] = {}; char n[16]; edid_name(e, n); assert(!strcmp(n, "HDMI")); edid_name(nullptr, n, "DisplayPort"); assert(!strcmp(n, "DisplayPort"));
	  e[75] = 0xfc; memcpy(e + 77, "LG TV  \n     ", 13); edid_name(e, n, "DisplayPort"); assert(!strcmp(n, "LG TV")); }
	puts("audio_path_test: PASS");
}
