// n48_audio_target.h: pure C++17 parser/formatter for NVRAM `navi48-audio-target`.
// Encoding: 0 = auto (unset / "auto" / "-1" / invalid), 1..4 = forced encoder 0..3.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace n48audtarget {

inline uint32_t parse_target(const char *s, size_t len) {
	if (!s || len == 0) return 0u;
	while (len > 0 && s[len - 1] == '\0') --len;
	if (len == 1 && s[0] >= '0' && s[0] <= '3') {
		return static_cast<uint32_t>(s[0] - '0') + 1u;
	}
	return 0u;
}

inline uint32_t parse_target_cstr(const char *s) {
	if (!s) return 0u;
	size_t len = 0;
	while (s[len] != '\0') ++len;
	return parse_target(s, len);
}

inline const char *format_target(uint32_t forced) {
	switch (forced) {
	case 1u: return "0";
	case 2u: return "1";
	case 3u: return "2";
	case 4u: return "3";
	default: return "auto";
	}
}

} // namespace n48audtarget
