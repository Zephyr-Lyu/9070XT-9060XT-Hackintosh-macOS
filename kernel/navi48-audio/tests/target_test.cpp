#include "n48_audio_target.h"
#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
	// Unset / empty / null bytes -> auto (0)
	assert(n48audtarget::parse_target(nullptr, 0) == 0u);
	assert(n48audtarget::parse_target(nullptr, 4) == 0u);
	assert(n48audtarget::parse_target("", 0) == 0u);
	assert(n48audtarget::parse_target("\0", 1) == 0u);
	assert(n48audtarget::parse_target("\0\0", 2) == 0u);
	assert(n48audtarget::parse_target_cstr(nullptr) == 0u);
	assert(n48audtarget::parse_target_cstr("") == 0u);

	// Explicit auto / -1 -> 0
	assert(n48audtarget::parse_target("auto", 4) == 0u);
	assert(n48audtarget::parse_target("auto\0", 5) == 0u);
	assert(n48audtarget::parse_target("-1", 2) == 0u);
	assert(n48audtarget::parse_target("-1\0", 3) == 0u);
	assert(n48audtarget::parse_target_cstr("auto") == 0u);
	assert(n48audtarget::parse_target_cstr("-1") == 0u);

	// Valid encoders 0..3 -> 1..4 (with or without trailing NULs)
	assert(n48audtarget::parse_target("0", 1) == 1u);
	assert(n48audtarget::parse_target("1", 1) == 2u);
	assert(n48audtarget::parse_target("2", 1) == 3u);
	assert(n48audtarget::parse_target("3", 1) == 4u);
	assert(n48audtarget::parse_target("0\0", 2) == 1u);
	assert(n48audtarget::parse_target("3\0\0", 3) == 4u);
	assert(n48audtarget::parse_target_cstr("2") == 3u);

	// Invalid values -> auto (0)
	const char *bad[] = {
		"-2", "4", "5", "9", "10", "00", "01", "0a", "a",
		"AUTO", "auto1", " 0", "0 ", "0\n", "+0", "--1", "foo", "2 "
	};
	for (const char *s : bad) {
		assert(n48audtarget::parse_target(s, std::strlen(s)) == 0u);
		assert(n48audtarget::parse_target_cstr(s) == 0u);
	}
	// Embedded leading NUL before digit is invalid
	assert(n48audtarget::parse_target("\0" "0", 2) == 0u);

	// Formatting & round-trip
	assert(std::strcmp(n48audtarget::format_target(0u), "auto") == 0);
	assert(std::strcmp(n48audtarget::format_target(1u), "0") == 0);
	assert(std::strcmp(n48audtarget::format_target(2u), "1") == 0);
	assert(std::strcmp(n48audtarget::format_target(3u), "2") == 0);
	assert(std::strcmp(n48audtarget::format_target(4u), "3") == 0);
	assert(std::strcmp(n48audtarget::format_target(5u), "auto") == 0);
	assert(std::strcmp(n48audtarget::format_target(99u), "auto") == 0);
	for (uint32_t f = 0; f <= 4; ++f) {
		const char *s = n48audtarget::format_target(f);
		assert(n48audtarget::parse_target(s, std::strlen(s)) == f);
	}

	puts("target_test: PASS");
	return 0;
}
