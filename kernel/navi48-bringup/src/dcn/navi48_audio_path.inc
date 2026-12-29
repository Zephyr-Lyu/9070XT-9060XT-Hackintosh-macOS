// The display side of the card's audio for Navi48Audio.kext (trial; nothing here runs unless that kext asks, and it asks only on a root command).
// Begin takes the display-operation lock and keeps it until End, so no mode switch, HDR / VRR look, connector move or video bracket meets a half-routed
// stream (the 160 Hz switch refuses a running secondary stream). While a video plays on the card or a display operation runs, Begin answers busy.
// n48_audio_path_pure.h and Navi48AudioABI.h are included by navi48_dcn.cpp outside namespace n48dcn: the message type is shared with Navi48Bringup.cpp.
namespace {
struct AudioHw {
	uint32_t rd(uint32_t a) {
		if (!gDcn.dev || __atomic_load_n(&amdgpu::gN48NoHwAccess, __ATOMIC_ACQUIRE)) return 0xffffffffu;
		return amdgpu::RREG32_raw(*gDcn.dev, a);       // as wired: the encoder's own number, no connector exchange
	}
	void wr(uint32_t a, uint32_t v) {
		if (!gDcn.dev || __atomic_load_n(&amdgpu::gN48NoHwAccess, __ATOMIC_ACQUIRE)) return;
		amdgpu::WREG32_raw(*gDcn.dev, a, v);           // the path checks the address (n48audpath::writable / hdmi_writable)
	}
	void us(uint32_t n) { IODelay(n); }
};
AudioHw gAudioHw;
n48audpath::Path<AudioHw> gAudioPath(gAudioHw, 0u);
n48audpath::HdmiPath<AudioHw> gAudioHdmi(gAudioHw, 0u);
bool gAudioIsHdmi = false;
uint32_t gAudioOpen = 0u, gAudioDig = 0u;       // gAudioOpen: 1 = Begin, this file holds the display-operation lock; 2 = Attach, the path is open without the lock
char gAudioName[16] = {};                       // the third display's monitor (boot EDID)
// Persistent main-display audio cache (populated unconditionally by native boot via audioSetMainEdid / hdmiMainMeasured via audioSetMainHdmiTmds).
uint32_t gMainAudioValid = 0u, gMainAudioDig = 0xffu, gMainHdmiTmdsKhz = 0u;
bool gMainAudioIsHdmi = false, gMainAudioDpOk = false, gMainAudioHdmiOk = false;
char gMainAudioName[16] = {};
// The sound of a DisplayPort or second HDMI monitor (gAudioOpen 2, gAudioPipe 0 / 1): attached = wanted. The packets themselves go off before every operation
// of that display (vrrSuspendPipe -> audioSuspendPipe) and come back from the VRR tick once its hold is over, so Navi48Audio's stream runs on through a rate change.
// gAudioLock: begin / end of the path (and DP_SEC_CNTL HDR packet writes). Lock order: gDpLtBusy -> gAudioLock.
uint32_t gAudioPipe = 0xffu, gAudioFails = 0u, gAudioLogs = 0u;
constexpr uint32_t kAudioMaxFails = 5u;
constexpr uint32_t kAudioRefclkHz = 720000000u;   // DPREFCLK (Linux dcn401_clk_mgr.c; the DP DTO modulo this driver uses)
uint32_t audioThirdDig() { return ::n48d2_monb_on_c ? 2u : 3u; }
bool audioSecondDpLive() { return dp2e::gUp && dp2e::gLinkLive && !dp2e::gHdmiLive && !__atomic_load_n(&dp2e::gHdmic, __ATOMIC_ACQUIRE); }
bool audioSecondHdmiLive() { return (dp2e::gHdmiLive || __atomic_load_n(&dp2e::gHdmic, __ATOMIC_ACQUIRE)) != 0u; }
// Which display pipe drives this encoder: 1 = second display (DP or HDMI), 0 = main DP display, 0xff = none managed by vrrSuspendPipe/audioLook.
uint32_t audioPipeOf(uint32_t dig) {
	if (audioSecondDpLive() && dig == dp2e::gConnReal) return 1u;
	if (audioSecondHdmiLive() && dig == dp2e::hr().dig) return 1u;
	if (!amdgpu::main_hdmi() && dig == dp2e::main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port)) return 0u;
	return 0xffu;
}
bool audioHeld(uint32_t p) { return p < kVrrPipes && ::now_ns() < __atomic_load_n(&gVrrP[p].holdUntilNs, __ATOMIC_SEQ_CST); }
// The HDMI character clock of a driver-managed HDMI link (kHz), 0 = unknown or foreign link.
uint32_t audioTmdsKhz(uint32_t dig) {
	if (::n48d2_monb_hdmi && dig == audioThirdDig()) return 148500u;      // the third display: the boot stage's fixed clock (a rate change there moves the totals only)
	if (audioSecondHdmiLive() && dig == dp2e::hr().dig && dp2e::gHdmiMode == n48dp2hr::kHdmiMode) {
		Edid::DetailedTiming t {};
		if (!dp2e::gRateMode || !n48dp2r::timing(dp2e::gModes, dp2e::gRateMode, t)) return 0u;
		// Check live HDMI_CONTROL deep-color state rather than EDID caps alone (mode 1 comes up at 8 bpc even on DC_30 sinks).
		const uint32_t ctl = gAudioHw.rd(n48audpath::at(dig, n48audpath::Control));
		if (ctl == n48audpath::kDead) return 0u;
		if ((ctl & 0x31000000u) == 0x11000000u) return n48depth::tmds(t.pixelClockKHz);
		if ((ctl & 0x01000000u) == 0u) return t.pixelClockKHz;
		return 0u;
	}
	if (amdgpu::main_hdmi() && __atomic_load_n(&gMainAudioValid, __ATOMIC_ACQUIRE) && gMainAudioIsHdmi && dig == gMainAudioDig)
		return __atomic_load_n(&gMainHdmiTmdsKhz, __ATOMIC_ACQUIRE);
	return 0u;
}
void audioCopyName(char dst[16], const char *src, const char *fallback) {
	strlcpy(dst, (src && src[0]) ? src : fallback, 16u);
}
void audioRegs(uint32_t dig, bool isHdmi, uint32_t *out) {
	out[0] = gAudioHw.rd(n48audpath::at(dig, isHdmi ? static_cast<uint32_t>(n48audpath::Acr) : static_cast<uint32_t>(n48audpath::Sec)));
	out[1] = gAudioHw.rd(n48audpath::at(dig, n48audpath::Pkt));
	out[2] = gAudioHw.rd(n48audpath::at(dig, n48audpath::Status));
	out[3] = gAudioHw.rd(n48audpath::kDtoSource);
}
uint32_t audioLitMask(n48audpath::Link links[n48audpath::kDigs]) {
	uint32_t mask = 0u;
	for (uint32_t i = 0; i < n48audpath::kDigs; ++i) {
		const auto l = n48audpath::link_of(gAudioHw, i);
		links[i] = l;
		if (l == n48audpath::Link::Dp) mask |= 1u << i;
		else if (l == n48audpath::Link::Hdmi) mask |= 0x10u << i;
		else if (l == n48audpath::Link::Dvi) mask |= 0x100u << i;
	}
	return mask;
}
void audioCandidates(const n48audpath::Link links[n48audpath::kDigs], n48audpath::Candidate out[n48audpath::kDigs], char names[n48audpath::kDigs][16]) {
	for (uint32_t i = 0; i < n48audpath::kDigs; ++i) { out[i] = n48audpath::Candidate{}; names[i][0] = 0; }
	const bool mainValid = __atomic_load_n(&gMainAudioValid, __ATOMIC_ACQUIRE) != 0u;
	const uint32_t third = audioThirdDig();
	const bool haveThird = ::n48d2_monb_hdmi != 0u && third < n48audpath::kDigs;
	const bool haveSecHdmi = audioSecondHdmiLive() && dp2e::hr().dig < n48audpath::kDigs;
	const bool haveSecDp = audioSecondDpLive() && dp2e::gConnReal < n48audpath::kDigs;
	const uint32_t mainDig = (amdgpu::main_hdmi() && mainValid && gMainAudioIsHdmi && gMainAudioDig < n48audpath::kDigs)
	                         ? gMainAudioDig
	                         : dp2e::main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
	for (uint32_t i = 0; i < n48audpath::kDigs; ++i) {
		const auto l = links[i];
		out[i].litDp = l == n48audpath::Link::Dp;
		out[i].litHdmi = l == n48audpath::Link::Hdmi;
		out[i].litDvi = l == n48audpath::Link::Dvi;
		if (haveThird && i == third) {
			out[i].role = n48audpath::Role::Third;
			out[i].edidAudio = true;   // n48d2_monb_hdmi is set only when edid_hdmi_audio() succeeded
			out[i].canAttach = out[i].litHdmi && audioTmdsKhz(i) != 0u;
			audioCopyName(names[i], gAudioName, "HDMI");
		} else if (haveSecHdmi && i == dp2e::hr().dig) {
			out[i].role = n48audpath::Role::Second;
			out[i].edidAudio = dp2e::gHdmiEdidLen >= 256u && n48audpath::edid_hdmi_audio(dp2e::gHdmiEdid, dp2e::gHdmiEdidLen);
			out[i].canAttach = out[i].litHdmi && audioTmdsKhz(i) != 0u;
			if (dp2e::gHdmiEdidLen >= 128u) n48audpath::edid_name(dp2e::gHdmiEdid, names[i], "HDMI");
			else audioCopyName(names[i], nullptr, "HDMI");
		} else if (haveSecDp && i == dp2e::gConnReal) {
			out[i].role = n48audpath::Role::Second;
			out[i].edidAudio = dp2e::gEdidLen >= 256u && n48audpath::edid_audio(dp2e::gEdid, dp2e::gEdidLen);
			out[i].canAttach = out[i].litDp && gAudioLock != nullptr;
			if (dp2e::gEdidLen >= 128u) n48audpath::edid_name(dp2e::gEdid, names[i], "DisplayPort");
			else audioCopyName(names[i], nullptr, "DisplayPort");
		} else if (i == mainDig) {
			if (amdgpu::main_hdmi()) {
				if (mainValid && gMainAudioIsHdmi) {
					out[i].role = n48audpath::Role::Main;
					out[i].edidAudio = gMainAudioHdmiOk;
					out[i].canAttach = out[i].litHdmi && audioTmdsKhz(i) != 0u;
					audioCopyName(names[i], gMainAudioName, "HDMI");
				}
			} else {
				out[i].role = n48audpath::Role::Main;
				out[i].edidAudio = mainValid && !gMainAudioIsHdmi && gMainAudioDpOk;
				out[i].canAttach = out[i].litDp && gAudioLock != nullptr;
				audioCopyName(names[i], (mainValid && !gMainAudioIsHdmi) ? gMainAudioName : nullptr, "DisplayPort");
			}
		}
	}
}
}
// Before an operation of display p (no look of the VRR tick runs; its hold is set): the packets off, the wish stays.
static void audioSuspendPipe(uint32_t p) {
	if (!gAudioLock) return;
	IOLockLock(gAudioLock);      // always: an Attach that read the hold before it was stored ends first
	if (gAudioPipe == p) {
		if (gAudioIsHdmi && gAudioHdmi.active()) {
			gAudioHdmi.end();
			if (gAudioLogs++ < 24u) N48LOG("audio: encoder %u: HDMI packets stop for a display operation", gAudioDig);
		} else if (!gAudioIsHdmi && gAudioPath.active()) {
			gAudioPath.end();
			if (gAudioLogs++ < 24u) N48LOG("audio: encoder %u: the packets stop for a display operation", gAudioDig);
		}
	}
	IOLockUnlock(gAudioLock);
}
// Inside the VRR tick's bracket: no display operation runs.
namespace {
void audioLook() {
	const uint32_t p = __atomic_load_n(&gAudioPipe, __ATOMIC_ACQUIRE);
	if (p >= kVrrPipes || !gAudioLock || __atomic_load_n(&gDpWantS3Hold, __ATOMIC_ACQUIRE)) return;
	IOLockLock(gAudioLock);
	if (gAudioPipe == p && !audioHeld(p) && gAudioFails < kAudioMaxFails) {
		if (gAudioIsHdmi && p == 1u) {
			if (gAudioHdmi.active()) {
				const uint32_t pkt = gAudioHw.rd(n48audpath::at(gAudioDig, n48audpath::Pkt));
				if (n48audpath::link_of(gAudioHw, gAudioDig) != n48audpath::Link::Hdmi || (pkt != n48audpath::kDead && !(pkt & 1u))) {
					gAudioHdmi.end();
					if (gAudioLogs++ < 24u) N48LOG("audio: encoder %u: HDMI packets were gone (%#x)", gAudioDig, pkt);
				}
			} else if (audioPipeOf(gAudioDig) == p && n48audpath::link_of(gAudioHw, gAudioDig) == n48audpath::Link::Hdmi) {
				const uint32_t tmds = audioTmdsKhz(gAudioDig);
				if (tmds) {
					const auto rc = gAudioHdmi.begin(tmds);
					gAudioFails = rc == n48audpath::Rc::Ok ? 0u : gAudioFails + 1u;
					if (gAudioLogs++ < 24u) N48LOG("audio: encoder %u: HDMI packets are back (rc %u, TMDS %u kHz)", gAudioDig, static_cast<uint32_t>(rc), tmds);
				}
			}
		} else if (!gAudioIsHdmi) {
			if (gAudioPath.active()) {      // the stream was set up again without us: our packets are gone
				const uint32_t s = gAudioHw.rd(n48audpath::at(gAudioDig, n48audpath::Sec));
				if (s != n48audpath::kDead && (s & n48audpath::kSecAudio) != 0x1110u) { gAudioPath.end(); if (gAudioLogs++ < 24u) N48LOG("audio: encoder %u: the packets were gone (%#x)", gAudioDig, s); }
			} else if (audioPipeOf(gAudioDig) == p && n48audpath::link_of(gAudioHw, gAudioDig) == n48audpath::Link::Dp) {
				const auto rc = gAudioPath.begin(kAudioRefclkHz);
				gAudioFails = rc == n48audpath::Rc::Ok ? 0u : gAudioFails + 1u;
				if (gAudioLogs++ < 24u) N48LOG("audio: encoder %u: the packets are back (rc %u)", gAudioDig, static_cast<uint32_t>(rc));
			}
		}
	}
	IOLockUnlock(gAudioLock);
}
}
// Boot: does the monitor on this DDC line take audio over HDMI? (one EDID read by the bounded reader the hot-plug row uses)
bool audioEdidHdmi(uint32_t ddcLine, uint32_t *status) {
	uint8_t *e = static_cast<uint8_t *>(IOMalloc(256)); uint32_t len = 0u;
	if (!e) { *status = 255u; return false; }
	*status = hdmiEdidReadNow(e, &len, ddcLine);
	const bool yes = *status == N48DR_OK && n48audpath::edid_hdmi_audio(e, len);
	if (yes) n48audpath::edid_name(e, gAudioName);
	IOFree(e, 256); return yes;
}
void audioSetMainEdid(const uint8_t *ed, uint32_t len, bool isHdmi, uint32_t dig) {
	if (dig >= n48audpath::kDigs) return;
	const bool dpOk = ed && len >= 256u && n48audpath::edid_audio(ed, len);
	const bool hdmiOk = ed && len >= 256u && n48audpath::edid_hdmi_audio(ed, len);
	char name[16] = {};
	n48audpath::edid_name(ed && len >= 128u ? ed : nullptr, name, isHdmi ? "HDMI" : "DisplayPort");
	if (gAudioLock) IOLockLock(gAudioLock);
	gMainAudioIsHdmi = isHdmi;
	gMainAudioDpOk = dpOk;
	gMainAudioHdmiOk = hdmiOk;
	gMainAudioDig = dig;
	memcpy(gMainAudioName, name, sizeof(gMainAudioName));
	__atomic_store_n(&gMainAudioValid, 1u, __ATOMIC_RELEASE);
	if (gAudioLock) IOLockUnlock(gAudioLock);
	N48LOG("audio: main %s on encoder %u: \"%s\" (EDID %u bytes, DP audio %u, HDMI audio %u)",
	       isHdmi ? "HDMI" : "DisplayPort", dig, name, len, dpOk ? 1u : 0u, hdmiOk ? 1u : 0u);
}
void audioSetMainHdmiTmds(uint32_t tmdsKhz) {
	__atomic_store_n(&gMainHdmiTmdsKhz, tmdsKhz, __ATOMIC_RELEASE);
}
// One caller, one thread (Navi48Audio holds its own lock around the whole trial).
int audioPathCall(n48audabi::Message &m) {
	using namespace n48audabi;
	const uint32_t ask = m.lit;      // List: kAskDp | kAskAll | (1 + encoder) << 8 (0 = 0.1.0 HDMI only; no kAskAll = 0.2.0 compat)
	m.rc = kArg; m.lit = 0u;
	if (m.magic != kMagic || m.dig >= n48audpath::kDigs) return kIOReturnBadArgument;
	if (m.op == OpEnd || m.op == OpDetach) {
		const uint32_t held = m.op == OpEnd ? 1u : 2u;
		if (__atomic_load_n(&gAudioOpen, __ATOMIC_ACQUIRE) != held || gAudioDig != m.dig) return kIOReturnNotOpen;
		const bool wasHdmi = gAudioIsHdmi;
		audioRegs(m.dig, wasHdmi, m.before);
		if (gAudioLock) IOLockLock(gAudioLock);
		__atomic_store_n(&gAudioPipe, 0xffu, __ATOMIC_RELEASE);
		if (gAudioIsHdmi) gAudioHdmi.end(); else gAudioPath.end();
		__atomic_store_n(&gAudioOpen, 0u, __ATOMIC_RELEASE);
		if (gAudioLock) IOLockUnlock(gAudioLock);
		audioRegs(m.dig, wasHdmi, m.after);
		if (held == 1u) __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE);
		m.rc = kOk; N48LOG("audio: encoder %u: ended, packets %#x -> %#x", m.dig, m.before[0], m.after[0]);
		return kIOReturnSuccess;
	}
	if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) || __atomic_load_n(&gVrrClosing, __ATOMIC_ACQUIRE) || __atomic_load_n(&gDpWantS3Hold, __ATOMIC_ACQUIRE)) {
		m.rc = kNotReady; return kIOReturnSuccess;
	}
	n48audpath::Link links[n48audpath::kDigs] = {};
	m.lit = audioLitMask(links);
	n48audpath::Candidate c[n48audpath::kDigs];
	char names[n48audpath::kDigs][16];
	audioCandidates(links, c, names);
	if (m.op == OpTargetInfo) {
		const auto &cand = c[m.dig];
		uint32_t bits = static_cast<uint32_t>(cand.role) & kRoleMask;
		if (__atomic_load_n(&gAudioOpen, __ATOMIC_ACQUIRE) != 0u && gAudioDig == m.dig) bits |= kFlagActive;
		if (cand.litDvi) bits |= kFlagDviOnly;
		if (cand.edidAudio) bits |= kFlagEdidAudio;
		m.before[0] = bits;
		if (!cand.litDvi && cand.canAttach && (cand.litDp || cand.litHdmi)) {
			m.hdmi = (1u + m.dig) | (cand.litDp ? kIsDp : 0u);
			memcpy(m.name, names[m.dig], sizeof(m.name));
		} else {
			m.hdmi = 0u;
			memset(m.name, 0, sizeof(m.name));
		}
		m.rc = kOk;
		return kIOReturnSuccess;
	}
	if (m.op == OpList) {
		const uint32_t forced = (ask >> 8) & 7u;
		const bool allowAll = (ask & kAskAll) != 0u;
		n48audpath::Candidate pick[n48audpath::kDigs];
		for (uint32_t i = 0; i < n48audpath::kDigs; ++i) {
			pick[i] = c[i];
			if (!allowAll && !(ask & kAskDp)) pick[i].litDp = false;   // 0.1.0 compat: HDMI only
		}
		m.hdmi = 0u;
		memset(m.name, 0, sizeof(m.name));
		const auto picked = n48audpath::pick_target(pick, forced, allowAll);
		if (picked.dig < n48audpath::kDigs) {
			m.hdmi = (1u + picked.dig) | (picked.isDp ? kIsDp : 0u);
			memcpy(m.name, names[picked.dig], sizeof(m.name));
		}
		audioRegs(m.dig, gAudioIsHdmi, m.before);
		m.rc = kOk;
		return kIOReturnSuccess;
	}
	if (m.op != OpBegin && m.op != OpAttach) return kIOReturnBadArgument;
	if (m.op == OpAttach && (!c[m.dig].canAttach || (!c[m.dig].litDp && !c[m.dig].litHdmi))) {
		m.rc = c[m.dig].litDvi ? kDvi : kForeign;
		if (c[m.dig].litDvi || c[m.dig].litHdmi)
			N48LOG("audio: encoder %u: %s", m.dig, m.rc == kDvi ? "the HDMI link runs in DVI mode (no audio): NVRAM navi48-hdmi3audio, or another refresh rate" : "the HDMI link was not set up with a known clock by this driver");
		return kIOReturnSuccess;
	}
	if (__atomic_load_n(&gAudioOpen, __ATOMIC_ACQUIRE) || (m.op == OpBegin && n48vcnrt::reserved()) || !dpOperationAcquire()) { m.rc = kBusy; return kIOReturnSuccess; }
	if (__atomic_load_n(&gDpWantS3Hold, __ATOMIC_ACQUIRE)) { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); m.rc = kNotReady; return kIOReturnSuccess; }
	const auto kind = n48audpath::link_of(gAudioHw, m.dig);
	const uint32_t tmds = kind == n48audpath::Link::Hdmi ? audioTmdsKhz(m.dig) : 0u;
	if (kind == n48audpath::Link::Dvi || (kind == n48audpath::Link::Hdmi && !tmds)) {      // no packets in DVI mode; no clock known for a link somebody else set up
		__atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); m.rc = kind == n48audpath::Link::Dvi ? kDvi : kForeign;
		N48LOG("audio: encoder %u: %s", m.dig, m.rc == kDvi ? "the HDMI link runs in DVI mode (no audio): NVRAM navi48-hdmi3audio, or another refresh rate" : "the HDMI link was not set up with a known clock by this driver");
		return kIOReturnSuccess;
	}
	if (m.op == OpAttach) {
		const bool isHdmi = tmds != 0u;
		if (!isHdmi && !gAudioLock) { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); m.rc = kNotReady; return kIOReturnSuccess; }
		audioRegs(m.dig, isHdmi, m.before);
		if (gAudioLock) IOLockLock(gAudioLock);
		const uint32_t p = audioPipeOf(m.dig);
		const bool held = p < kVrrPipes && audioHeld(p);
		gAudioIsHdmi = isHdmi; gAudioFails = 0u;
		auto rc = n48audpath::Rc::Ok;
		if (!isHdmi) {
			gAudioPath = n48audpath::Path<AudioHw>(gAudioHw, m.dig);
			if (p == 0xffu) rc = n48audpath::Rc::NotLit; else if (!held) rc = gAudioPath.begin(kAudioRefclkHz);      // held: the tick begins it
		} else {
			gAudioHdmi = n48audpath::HdmiPath<AudioHw>(gAudioHw, m.dig);
			if (!held) rc = gAudioHdmi.begin(tmds);
		}
		if (rc == n48audpath::Rc::Ok) { gAudioDig = m.dig; __atomic_store_n(&gAudioPipe, p, __ATOMIC_RELEASE); __atomic_store_n(&gAudioOpen, 2u, __ATOMIC_RELEASE); }
		if (gAudioLock) IOLockUnlock(gAudioLock);
		__atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE);
		audioRegs(m.dig, isHdmi, m.after);
		m.rc = rc == n48audpath::Rc::Ok ? kOk : rc == n48audpath::Rc::NotLit ? kNotLit : rc == n48audpath::Rc::Unreadable ? kUnreadable : rc == n48audpath::Rc::Memory ? kMemory : kRefused;
		N48LOG("audio: encoder %u (%s, %s): attach %s (rc %u%s), packets %#x -> %#x, AFMT %#x status %#x",
		       m.dig, isHdmi ? "HDMI" : "DisplayPort",
		       p == 1u ? "second" : c[m.dig].role == n48audpath::Role::Third ? "third" : "main",
		       m.rc == kOk ? "ok" : "refused", m.rc, held ? ", begins after the hold" : "",
		       m.before[0], m.after[0], m.after[1], m.after[2]);
		return kIOReturnSuccess;
	}
	const bool isHdmi = tmds != 0u;
	audioRegs(m.dig, isHdmi, m.before);
	if (gAudioLock) IOLockLock(gAudioLock);
	gAudioIsHdmi = isHdmi;
	gAudioPath = n48audpath::Path<AudioHw>(gAudioHw, m.dig); gAudioHdmi = n48audpath::HdmiPath<AudioHw>(gAudioHw, m.dig);
	const auto rc = isHdmi ? gAudioHdmi.begin(tmds) : gAudioPath.begin(kAudioRefclkHz);
	if (rc == n48audpath::Rc::Ok) { gAudioDig = m.dig; __atomic_store_n(&gAudioPipe, 0xffu, __ATOMIC_RELEASE); __atomic_store_n(&gAudioOpen, 1u, __ATOMIC_RELEASE); }
	if (gAudioLock) IOLockUnlock(gAudioLock);
	audioRegs(m.dig, isHdmi, m.after);
	m.rc = rc == n48audpath::Rc::Ok ? kOk : rc == n48audpath::Rc::NotLit ? kNotLit : rc == n48audpath::Rc::Unreadable ? kUnreadable : rc == n48audpath::Rc::Memory ? kMemory : kRefused;
	N48LOG("audio: encoder %u: begin %s %s (rc %u, TMDS %u kHz), packets %#x -> %#x, AFMT %#x status %#x", m.dig, isHdmi ? "HDMI" : "DisplayPort", m.rc == kOk ? "ok" : "refused", m.rc, tmds, m.before[0], m.after[0], m.after[1], m.after[2]);
	if (m.rc != kOk) __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE);
	return kIOReturnSuccess;
}
