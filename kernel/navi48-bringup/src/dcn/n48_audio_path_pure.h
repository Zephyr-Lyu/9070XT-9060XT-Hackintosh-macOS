// n48_audio_path_pure.h: the display engine's side of DisplayPort audio (DCN 4.0.1): an audio endpoint of the card's HD Audio codec is routed
// into one running DisplayPort stream, and taken out again with every register back at its earlier value. No link, clock-tree or timing register.
// Order and values: Linux amdgpu display code (MIT, Advanced Micro Devices, Inc.): dce_audio.c (dce_aud_az_configure, dce_aud_az_enable,
// dce_aud_wall_dto_setup), dcn30_dio_stream_encoder.c (enc3_se_dp_audio_enable), dcn30_afmt.c; registers: dcn_4_1_0_offset.h.
// Hw: uint32_t rd(uint32_t), void wr(uint32_t, uint32_t), void us(uint32_t); absolute registers, connectors as wired. Host-tested.
#pragma once
#include <stdint.h>
namespace n48audpath {
constexpr uint32_t kSeg1 = 0xc0u, kSeg2 = 0x34c0u, kStride = 0x124u, kDigs = 4u, kDead = 0xffffffffu;
constexpr uint32_t kDtoSource = kSeg1 + 0xabu, kDto1Phase = kSeg1 + 0xaeu, kDto1Module = kSeg1 + 0xafu;
constexpr uint32_t kEpIndex = kSeg2 + 0x386u, kEpData = kSeg2 + 0x387u, kEpStride = 6u;
enum Reg : uint32_t { Pkt2 = 0x2075, Status = 0x2081, Pkt = 0x2082, Info = 0x2083, Src = 0x2085, Mem = 0x2087, FeEnable = 0x2095, Clock = 0x20ba, Vid = 0x2122,
                      Sec = 0x2141, AudN = 0x2147, Stamp = 0x214b, Gsp11 = 0x2177 };
enum Ix : uint32_t { Speaker = 0x25, Desc0 = 0x28, HotPlug = 0x54 };
constexpr uint32_t kSecAudio = 0x11110u, kSecStream = 1u;      // ASP, ATP, AIP, ACM; the master enable is shared with HDR and the DSC PPS
constexpr uint32_t kGsp11On = 0x10u;                            // the DSC PPS packet (its own register): it needs the master too
constexpr uint32_t at(uint32_t dig, uint32_t reg) { return kSeg2 + reg + dig * kStride; }
// Every register this file may write, and nothing else.
constexpr bool writable(uint32_t a, uint32_t dig) {
	if (dig >= kDigs) return false;
	if (a == kDtoSource || a == kDto1Phase || a == kDto1Module || a == kEpIndex + dig * kEpStride || a == kEpData + dig * kEpStride) return true;
	const uint32_t r = a - at(dig, 0u);
	return r == Pkt2 || r == Pkt || r == Info || r == Src || r == Mem || r == Clock || r == Sec || r == AudN || r == Stamp;
}
enum class Rc : uint32_t { Ok, NotLit, Unreadable, Refused, Memory };
template <class Hw> bool lit(Hw &h, uint32_t dig) {
	const uint32_t fe = h.rd(at(dig, FeEnable)), v = h.rd(at(dig, Vid));
	return fe != kDead && v != kDead && (fe & 1u) && (v & 1u);
}
template <class Hw> class Path {
	struct Old { uint32_t source, phase, module, clock, src, pkt2, mem, pkt, info, audN, stamp, sec, speaker, desc, plug; } o {};
	Hw *hw_; uint32_t dig; bool saved { false }, refused { false };
	uint32_t rd(uint32_t a) { return hw_->rd(a); }
	void wr(uint32_t a, uint32_t v) { if (writable(a, dig)) hw_->wr(a, v); else refused = true; }
	uint32_t ep(uint32_t ix) { wr(kEpIndex + dig * kEpStride, ix); return rd(kEpData + dig * kEpStride); }
	void ep(uint32_t ix, uint32_t v) { wr(kEpIndex + dig * kEpStride, ix); wr(kEpData + dig * kEpStride, v); }
public:
	Path(Hw &hw, uint32_t d) : hw_(&hw), dig(d) {}
	// 48 kHz stereo 16-bit is what the endpoint may carry; refclkHz = DPREFCLK.
	Rc begin(uint32_t refclkHz) {
		if (dig >= kDigs || saved || !refclkHz) return Rc::Refused;
		if (!lit(*hw_, dig)) return Rc::NotLit;
		o = { rd(kDtoSource), rd(kDto1Phase), rd(kDto1Module), rd(at(dig, Clock)), rd(at(dig, Src)), rd(at(dig, Pkt2)), rd(at(dig, Mem)), rd(at(dig, Pkt)), rd(at(dig, Info)),
		      rd(at(dig, AudN)), rd(at(dig, Stamp)), rd(at(dig, Sec)), 0, 0, 0 };
		const uint32_t all[] = { o.source, o.phase, o.module, o.clock, o.src, o.pkt2, o.mem, o.pkt, o.info, o.audN, o.stamp, o.sec };
		for (const uint32_t v : all) if (v == kDead) return Rc::Unreadable;
		if (o.sec & kSecAudio) return Rc::Refused;                         // somebody else's audio is on
		o.speaker = ep(Speaker); o.desc = ep(Desc0); o.plug = ep(HotPlug);
		if (o.speaker == kDead || o.desc == kDead || o.plug == kDead) return Rc::Unreadable;
		saved = true;
		// the 24 MHz audio wall clock from DPREFCLK (DTO1, DisplayPort)
		wr(kDtoSource, (o.source & ~0x30u) | 0x10u | 0x00100000u);
		wr(kDto1Module, refclkHz / 100u); wr(kDto1Phase, 240000u);
		// the endpoint: front left + right over DisplayPort, PCM 2 channels, 32 / 44.1 / 48 kHz, 16 bit
		ep(HotPlug, o.plug | 1u);
		ep(Speaker, (o.speaker & ~(0x7fu | 0x70000u | 0x3000000u)) | 1u | 0x20000u);
		ep(Desc0, 1u | 7u << 8 | 1u << 16 | 7u << 24);
		ep(HotPlug, o.plug | 1u | 0x80000000u); ep(HotPlug, (o.plug & ~1u) | 0x80000000u);
		// the stream encoder's audio formatter
		wr(at(dig, Clock), o.clock | 1u);
		wr(at(dig, Mem), (o.mem & ~0x30u) | 1u);
		bool awake = false;
		for (unsigned i = 0; i < 100u && !awake; ++i) { const uint32_t m = rd(at(dig, Mem)); awake = m != kDead && !(m & 0x300u); if (!awake) hw_->us(10u); }
		if (!awake) { end(); return Rc::Memory; }
		wr(at(dig, Src), dig);
		wr(at(dig, AudN), 0x8000u); wr(at(dig, Stamp), 1u);
		wr(at(dig, Pkt), o.pkt | 1u << 26);
		wr(at(dig, Pkt2), (o.pkt2 & ~(0xff00u | 1u | 1u << 28)) | 0x300u);
		wr(at(dig, Info), o.info | 1u << 7);
		// the packets, the shared master last
		wr(at(dig, Sec), rd(at(dig, Sec)) | 0x10u); wr(at(dig, Sec), rd(at(dig, Sec)) | 0x1100u); wr(at(dig, Sec), rd(at(dig, Sec)) | kSecStream);
		wr(at(dig, Pkt), rd(at(dig, Pkt)) | 1u);
		const uint32_t s = rd(at(dig, Sec));
		if (refused || s == kDead || (s & (kSecAudio | kSecStream)) != 0x1111u) { end(); return refused ? Rc::Refused : Rc::Unreadable; }
		return Rc::Ok;
	}
	// Packets first, then everything else back. Harmless when nothing was begun or when the card no longer answers.
	void end() {
		if (!saved) return;
		saved = false;
		const uint32_t s = rd(at(dig, Sec));
		if (s == kDead) return;
		wr(at(dig, Pkt), rd(at(dig, Pkt)) & ~1u);
		// The master stays for a packet that is on now, or when it was on alone before; HDR that went off meanwhile must not leave it on (the rate switch refuses it).
		const uint32_t rest = s & ~(kSecAudio | kSecStream), pps = rd(at(dig, Gsp11)); const bool alone = (o.sec & kSecStream) && !(o.sec & ~kSecStream);
		wr(at(dig, Sec), rest | (rest || alone || (pps != kDead && (pps & kGsp11On)) ? kSecStream : 0u));
		ep(HotPlug, ep(HotPlug) | 1u); ep(HotPlug, (o.plug & ~0x80000000u) | 1u);
		ep(Speaker, o.speaker); ep(Desc0, o.desc); ep(HotPlug, o.plug);
		wr(at(dig, Info), o.info); wr(at(dig, Pkt2), o.pkt2); wr(at(dig, Src), o.src); wr(at(dig, Stamp), o.stamp); wr(at(dig, AudN), o.audN);
		wr(at(dig, Pkt), o.pkt); wr(at(dig, Mem), o.mem); wr(at(dig, Clock), o.clock);
		wr(kDto1Module, o.module); wr(kDto1Phase, o.phase); wr(kDtoSource, o.source);
	}
	bool active() const { return saved; }
	uint32_t encoder() const { return dig; }
};

// ---- HDMI (TMDS) ---------------------------------------------------------------------------------------------------------------------------------
// Linux enc3_se_setup_hdmi_audio + the audio part of enc401_stream_encoder_hdmi_set_stream_attribute + dce_aud_wall_dto_setup (DTO0 from the display's
// own clock). The encoder must already run in HDMI mode: in DVI mode the link carries no packets at all, and this file never changes a mode.
enum HdmiReg : uint32_t { Cs0 = 0x2078, Cs1 = 0x2079, Cs2 = 0x207f, FeSource = 0x2093, FeClock = 0x2094, Control = 0x209e, AudioPkt = 0x20a0, Acr = 0x20a1, Vbi = 0x20a2,
                          Info0 = 0x20a3, Info1 = 0x20a4, Acr32 = 0x20b2, BeClock = 0x20bb };      // Acr32 + 0..5 = CTS, N for 32 / 44.1 / 48 kHz
constexpr uint32_t kDto0Phase = kSeg1 + 0xacu, kDto0Module = kSeg1 + 0xadu;
constexpr bool hdmi_writable(uint32_t a, uint32_t dig) {
	if (dig >= kDigs) return false;
	if (a == kDtoSource || a == kDto0Phase || a == kDto0Module || a == kEpIndex + dig * kEpStride || a == kEpData + dig * kEpStride) return true;
	const uint32_t r = a - at(dig, 0u);
	return r == Pkt2 || r == Pkt || r == Info || r == Src || r == Mem || r == Clock || r == Cs0 || r == Cs1 || r == Cs2 || (r >= Control && r <= Info1 && r != 0x209fu) || (r >= Acr32 && r < Acr32 + 6u);
}
enum class Link : uint32_t { Off, Dp, Dvi, Hdmi };
template <class Hw> Link link_of(Hw &h, uint32_t dig) {
	if (lit(h, dig)) return Link::Dp;
	const uint32_t en = h.rd(at(dig, FeEnable)), fe = h.rd(at(dig, FeClock)), be = h.rd(at(dig, BeClock));
	if (en == kDead || fe == kDead || be == kDead || !(en & 1u)) return Link::Off;
	return (fe & 7u) == 3u && (be & 7u) == 3u ? Link::Hdmi : (fe & 7u) == 2u ? Link::Dvi : Link::Off;
}
struct AcrRow { uint32_t n, cts; };
// N and CTS (128 x rate = character clock x N / CTS); the hardware measures CTS itself, these are its starting values.
constexpr AcrRow acr(uint32_t tmdsKhz, uint32_t rate) {
	const uint32_t n = rate == 32000u ? 4096u : rate == 44100u ? 6272u : 6144u;
	return { n, uint32_t(uint64_t(tmdsKhz) * 1000u * n / (128u * uint64_t(rate))) };
}
template <class Hw> class HdmiPath {
	struct Kept { uint32_t a, v; };
	static constexpr uint32_t kMax = 24u;
	Hw *h; uint32_t dig, n { 0u }; Kept kept[kMax] {}; bool open { false }, bad { false }; uint32_t speaker { 0u }, desc { 0u }, plug { 0u };
	uint32_t rd(uint32_t a) { return h->rd(a); }
	void raw(uint32_t a, uint32_t v) { if (hdmi_writable(a, dig)) h->wr(a, v); else bad = true; }
	uint32_t ep(uint32_t ix) { raw(kEpIndex + dig * kEpStride, ix); return rd(kEpData + dig * kEpStride); }
	void ep(uint32_t ix, uint32_t v) { raw(kEpIndex + dig * kEpStride, ix); raw(kEpData + dig * kEpStride, v); }
	// Every register is kept at its first change; nothing more is written after an unreadable one.
	void set(uint32_t a, uint32_t mask, uint32_t v) {
		if (bad) return;
		const uint32_t old = rd(a); bool have = false;
		for (uint32_t i = 0; i < n; ++i) if (kept[i].a == a) have = true;
		if (old == kDead && (a != kDto0Module && a != kDto0Phase)) { bad = true; return; }
		if (!have) { if (n == kMax) { bad = true; return; } kept[n++] = { a, old }; }
		raw(a, (old & ~mask) | v);
	}
public:
	HdmiPath(Hw &hw, uint32_t d) : h(&hw), dig(d) {}
	Rc begin(uint32_t tmdsKhz) {
		if (dig >= kDigs || open || tmdsKhz < 25000u || tmdsKhz > 600000u) return Rc::Refused;
		if (link_of(*h, dig) != Link::Hdmi) return Rc::NotLit;
		const uint32_t pkt = rd(at(dig, Pkt)), source = rd(at(dig, FeSource));
		if (pkt == kDead || source == kDead) return Rc::Unreadable;
		if (pkt & 1u) return Rc::Refused;                                  // somebody else's audio is on
		speaker = ep(Speaker); desc = ep(Desc0); plug = ep(HotPlug);
		if (speaker == kDead || desc == kDead || plug == kDead) return Rc::Unreadable;
		open = true; n = 0u; bad = false;
		set(kDtoSource, 0x37u, source & 7u);                               // DTO0 from the timing generator this encoder shows
		set(kDto0Module, kDead, tmdsKhz * 10u); set(kDto0Phase, kDead, 240000u);
		ep(HotPlug, plug | 1u);
		ep(Speaker, (speaker & ~(0x7fu | 0x70000u | 0x3000000u)) | 1u | 0x10000u);
		ep(Desc0, 1u | 7u << 8 | 1u << 16 | 7u << 24);
		ep(HotPlug, plug | 1u | 0x80000000u); ep(HotPlug, (plug & ~1u) | 0x80000000u);
		set(at(dig, Control), 0x19u, 0x19u);                               // packet generator, keep-out, no extra null packets
		set(at(dig, Vbi), 0x1031u, 0x31u);                                 // general control + null packets, no content protection packet
		set(at(dig, Clock), 1u, 1u);
		set(at(dig, Mem), 0x31u, 1u);
		bool awake = false;
		for (unsigned i = 0; i < 100u && !awake && !bad; ++i) { const uint32_t m = rd(at(dig, Mem)); awake = m != kDead && !(m & 0x300u); if (!awake) h->us(10u); }
		if (!awake) { end(); return Rc::Memory; }
		set(at(dig, Pkt), 1u << 26, 1u << 26);
		set(at(dig, Pkt2), 0xff00u | 1u | 1u << 28, 0x300u);
		set(at(dig, Cs0), 0xf00000u | 0x30000000u, 0x100000u); set(at(dig, Cs1), 0xf00000u, 0x200000u); set(at(dig, Cs2), 0xffffffu, 0x876543u);
		set(at(dig, AudioPkt), 0x30u, 0x10u);
		set(at(dig, Acr), 0x80001100u, 0x1000u);                           // sent automatically, CTS measured by the hardware
		const uint32_t rates[3] = { 32000u, 44100u, 48000u };
		for (uint32_t i = 0; i < 3u; ++i) { const AcrRow r = acr(tmdsKhz, rates[i]); set(at(dig, Acr32 + 2u * i), 0xfffff000u, r.cts << 12); set(at(dig, Acr32 + 2u * i + 1u), 0xfffffu, r.n); }
		set(at(dig, Src), 7u, dig);
		set(at(dig, Info1), 0x3f00u, 2u << 8); set(at(dig, Info0), 0x10u, 0x10u); set(at(dig, Info), 1u << 7, 1u << 7);
		set(at(dig, Pkt), 1u, 1u);
		if (bad || !(rd(at(dig, Pkt)) & 1u) || rd(at(dig, Pkt)) == kDead) { end(); return Rc::Unreadable; }
		return Rc::Ok;
	}
	void end() {
		if (!open) return;
		open = false; bad = false;
		const uint32_t p = rd(at(dig, Pkt));
		if (p == kDead) { n = 0u; return; }
		raw(at(dig, Pkt), p & ~1u);
		ep(HotPlug, plug | 1u); ep(Speaker, speaker); ep(Desc0, desc); ep(HotPlug, plug);
		while (n) { --n; raw(kept[n].a, kept[n].v); }
	}
	bool active() const { return open; }
	uint32_t encoder() const { return dig; }
};

enum class Role : uint32_t { None = 0, Main = 1, Second = 2, Third = 3 };
struct Candidate {
	bool litDp { false }, litHdmi { false }, litDvi { false }, edidAudio { false }, canAttach { false };
	Role role { Role::None };
};
struct PickResult {
	uint32_t dig { 0xffu };
	bool isDp { false };
};
// Unified target selector shared by OpList and host tests.
// forced: 0 = auto, 1..4 = encoder 0..3. allowAll = false preserves 0.2.0 behavior.
constexpr PickResult pick_target(const Candidate c[kDigs], uint32_t forced, bool allowAll) {
	if (forced >= 1u && forced <= kDigs) {
		const uint32_t d = forced - 1u;
		if (!c[d].canAttach) return {};
		if (c[d].litDp) return { d, true };
		if (allowAll && c[d].litHdmi) return { d, false };
		return {};
	}
	if (forced != 0u) return {};
	for (uint32_t d = 0; d < kDigs; ++d)
		if (c[d].role == Role::Third && c[d].litHdmi && c[d].canAttach && c[d].edidAudio) return { d, false };
	if (allowAll)
		for (uint32_t d = 0; d < kDigs; ++d)
			if (c[d].role == Role::Second && c[d].litHdmi && c[d].canAttach && c[d].edidAudio) return { d, false };
	for (uint32_t d = 0; d < kDigs; ++d)
		if (c[d].role == Role::Second && c[d].litDp && c[d].canAttach && c[d].edidAudio) return { d, true };
	if (allowAll)
		for (uint32_t d = 0; d < kDigs; ++d)
			if (c[d].role == Role::Main && (c[d].litDp || c[d].litHdmi) && c[d].canAttach && c[d].edidAudio)
				return { d, c[d].litDp };
	return {};
}
// The sink is HDMI (not DVI) and takes basic audio: CTA-861 extension with the audio bit and HDMI's own vendor block (OUI 00-0C-03).
constexpr bool edid_hdmi_audio(const uint8_t *e, uint32_t len) {
	if (!e || len < 256u || e[126] == 0u) return false;
	const uint8_t *x = e + 128; uint32_t sum = 0;
	for (uint32_t i = 0; i < 128u; ++i) sum += x[i];
	if (x[0] != 2u || (sum & 255u) || !(x[3] & 0x40u) || x[2] > 127u) return false;
	for (uint32_t i = 4; i < x[2]; i += (x[i] & 31u) + 1u)
		if ((x[i] >> 5) == 3u && (x[i] & 31u) >= 5u && i + 3u < x[2] && x[i + 1u] == 0x03u && x[i + 2u] == 0x0cu && x[i + 3u] == 0x00u) return true;
	return false;
}
// A DisplayPort sink takes sound: the CTA-861 extension's basic audio bit (stereo, 32 / 44.1 / 48 kHz, 16 bit). No HDMI vendor block there.
constexpr bool edid_audio(const uint8_t *e, uint32_t len) {
	if (!e || len < 256u || e[126] == 0u) return false;
	const uint8_t *x = e + 128; uint32_t sum = 0;
	for (uint32_t i = 0; i < 128u; ++i) sum += x[i];
	return x[0] == 2u && !(sum & 255u) && x[1] >= 2u && (x[3] & 0x40u);
}
// The monitor's name (display descriptor 0xFC), printable ASCII only; fallback ("HDMI") when it has none.
inline void edid_name(const uint8_t *e, char out[16], const char *fallback = "HDMI") {
	for (uint32_t i = 0; i < 16u; ++i) out[i] = 0;
	if (e) {
		for (uint32_t o = 54; o <= 108u; o += 18u) if (!e[o] && !e[o + 1u] && e[o + 3u] == 0xfcu) {
			uint32_t n = 0;
			for (; n < 13u && e[o + 5u + n] != 0x0au; ++n) out[n] = e[o + 5u + n] >= 32u && e[o + 5u + n] < 127u ? char(e[o + 5u + n]) : ' ';
			while (n && out[n - 1u] == ' ') out[--n] = 0;
			if (n) return;
		}
	}
	if (!fallback) return;
	for (uint32_t i = 0; i < 15u && fallback[i]; ++i) out[i] = fallback[i];
}
}  // namespace n48audpath
