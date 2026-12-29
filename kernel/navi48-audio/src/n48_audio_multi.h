// n48_audio_multi.h: pure C++17 helpers for exposing multiple monitor audio engines
// with lazy single-stream HDA/DCN route switching (no kernel headers; safe with -nostdinc).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace n48audmulti {

constexpr uint32_t kEncoders = 4u;
constexpr uint32_t kNoEncoder = kEncoders;
constexpr uint32_t kRescanTicks = 15u;      // ~30 s at 2 s interval after first attach

struct TargetSlot {
	bool present { false };
	bool isDp { false };
	bool edidAudio { false };
	bool hasPin { false };
	char baseName[16] {};
};

inline bool should_expose(const TargetSlot &t, uint32_t enc, uint32_t forced) {
	return enc < kEncoders && t.present && t.hasPin && (t.edidAudio || forced == enc + 1u);
}

inline size_t str_len(const char *s, size_t cap) {
	size_t n = 0;
	while (n < cap && s[n] != '\0') ++n;
	return n;
}

inline bool str_eq(const char *a, const char *b, size_t cap) {
	for (size_t i = 0; i < cap; ++i) {
		if (a[i] != b[i]) return false;
		if (a[i] == '\0') return true;
	}
	return true;
}

inline void copy_str(char *dst, size_t cap, const char *src, size_t maxLen) {
	if (cap == 0) return;
	size_t n = 0;
	while (n < maxLen && n + 1u < cap && src[n] != '\0') {
		dst[n] = src[n];
		++n;
	}
	dst[n] = '\0';
}

inline const char *base_label(const TargetSlot &t) {
	return t.baseName[0] != '\0' ? t.baseName : (t.isDp ? "DisplayPort" : "HDMI");
}

inline void format_engine_names(const TargetSlot slots[kEncoders], const bool exposed[kEncoders], char out[kEncoders][32]) {
	const char *bases[kEncoders] {};
	for (uint32_t i = 0; i < kEncoders; ++i) {
		out[i][0] = '\0';
		bases[i] = exposed[i] ? base_label(slots[i]) : "";
	}
	for (uint32_t i = 0; i < kEncoders; ++i) {
		if (!exposed[i]) continue;
		uint32_t same = 0;
		for (uint32_t j = 0; j < kEncoders; ++j) {
			if (exposed[j] && str_eq(bases[i], bases[j], 16)) ++same;
		}
		if (same <= 1u) {
			copy_str(out[i], 32, bases[i], 15);
			continue;
		}
		const char *prefix = slots[i].isDp ? " (DP " : " (HDMI ";
		const size_t pLen = str_len(prefix, 16);
		const size_t sLen = pLen + 2u;      // '1'..'4' + ')'
		const size_t maxBase = sLen < 31u ? 31u - sLen : 0u;
		const size_t bLen = str_len(bases[i], maxBase < 15u ? maxBase : 15u);
		size_t pos = 0;
		for (size_t k = 0; k < bLen && pos < 31u; ++k) out[i][pos++] = bases[i][k];
		for (size_t k = 0; k < pLen && pos < 31u; ++k) out[i][pos++] = prefix[k];
		if (pos < 31u) out[i][pos++] = static_cast<char>('1' + i);
		if (pos < 31u) out[i][pos++] = ')';
		out[i][pos] = '\0';
	}
}

enum class StartAction : uint8_t { RefuseBusy, StartSame, SwitchAndStart };

struct RouteState {
	uint32_t attached { kNoEncoder };
	uint32_t playing { kNoEncoder };

	StartAction decide_start(uint32_t enc) const {
		if (enc >= kEncoders) return StartAction::RefuseBusy;
		if (playing != kNoEncoder && playing != enc) return StartAction::RefuseBusy;
		if (attached == enc) return StartAction::StartSame;
		return StartAction::SwitchAndStart;
	}
	bool owns_buffer(uint32_t enc) const {
		return enc < kEncoders && playing == enc;
	}
	void on_attached(uint32_t enc) { attached = enc < kEncoders ? enc : kNoEncoder; }
	void on_detached() { attached = kNoEncoder; }
	void on_started(uint32_t enc) {
		if (enc < kEncoders) {
			attached = enc;
			playing = enc;
		}
	}
	void on_stopped(uint32_t enc) {
		if (playing == enc) playing = kNoEncoder;
	}
	void on_quiet() {
		attached = kNoEncoder;
		playing = kNoEncoder;
	}
};

} // namespace n48audmulti
