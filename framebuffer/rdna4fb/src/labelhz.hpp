// 0.0.5 (roadmap-4k160): parse the NVRAM refresh-label value. Pure; host-tested (tests/labelhz_test.cpp).
// Accepts exactly the decimal digits of the rate, optionally followed by NUL bytes or one trailing newline (how
// `nvram name=value` stores strings). Anything else, an empty value or more than 3 digits gives 0.
#pragma once
static inline unsigned rdna4_label_hz(const char *text, unsigned length) {
	if (!text || !length) return 0;
	unsigned value = 0, digits = 0, i = 0;
	for (; i < length && text[i] >= '0' && text[i] <= '9'; ++i) {
		if (++digits > 3) return 0;
		value = value * 10u + static_cast<unsigned>(text[i] - '0');
	}
	if (!digits) return 0;
	if (i < length && text[i] == '\n') ++i;
	for (; i < length; ++i) if (text[i] != 0) return 0;
	return value;
}
