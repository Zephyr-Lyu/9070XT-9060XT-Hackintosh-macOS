#include "n48_audio_multi.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace n48audmulti;

static TargetSlot make_slot(bool present, bool isDp, bool edidAudio, bool hasPin, const char *name) {
	TargetSlot t {};
	t.present = present;
	t.isDp = isDp;
	t.edidAudio = edidAudio;
	t.hasPin = hasPin;
	if (name) copy_str(t.baseName, sizeof(t.baseName), name, 15);
	return t;
}

static void compute(const TargetSlot slots[kEncoders], uint32_t forced, bool exposed[kEncoders], char names[kEncoders][32]) {
	for (uint32_t i = 0; i < kEncoders; ++i) exposed[i] = should_expose(slots[i], i, forced);
	format_engine_names(slots, exposed, names);
}

int main() {
	// 1. Single DP monitor
	{
		TargetSlot s[kEncoders] {};
		s[2] = make_slot(true, true, true, true, "P275MV MAX");
		bool e[kEncoders] {}; char n[kEncoders][32] {};
		compute(s, 0, e, n);
		assert(!e[0] && !e[1] && e[2] && !e[3]);
		assert(std::strcmp(n[2], "P275MV MAX") == 0);
		assert(n[0][0] == '\0' && n[1][0] == '\0' && n[3][0] == '\0');
	}

	// 2. Dual DP with distinct names
	{
		TargetSlot s[kEncoders] {};
		s[0] = make_slot(true, true, true, true, "DELL U2723QE");
		s[2] = make_slot(true, true, true, true, "LG 27GN950");
		bool e[kEncoders] {}; char n[kEncoders][32] {};
		compute(s, 0, e, n);
		assert(e[0] && !e[1] && e[2] && !e[3]);
		assert(std::strcmp(n[0], "DELL U2723QE") == 0);
		assert(std::strcmp(n[2], "LG 27GN950") == 0);
	}

	// 3. Dual DP with identical names -> disambiguated with (DP <enc+1>)
	{
		TargetSlot s[kEncoders] {};
		s[0] = make_slot(true, true, true, true, "DELL U2723QE");
		s[2] = make_slot(true, true, true, true, "DELL U2723QE");
		bool e[kEncoders] {}; char n[kEncoders][32] {};
		compute(s, 0, e, n);
		assert(e[0] && e[2]);
		assert(std::strcmp(n[0], "DELL U2723QE (DP 1)") == 0);
		assert(std::strcmp(n[2], "DELL U2723QE (DP 3)") == 0);
	}

	// 4. Triple (2x DP + HDMI), including two identical names across DP & HDMI and one 15-char name
	{
		TargetSlot s[kEncoders] {};
		s[0] = make_slot(true, true, true, true, "123456789012345");
		s[1] = make_slot(true, true, true, true, "123456789012345");
		s[3] = make_slot(true, false, true, true, "123456789012345");
		bool e[kEncoders] {}; char n[kEncoders][32] {};
		compute(s, 0, e, n);
		assert(e[0] && e[1] && !e[2] && e[3]);
		assert(std::strcmp(n[0], "123456789012345 (DP 1)") == 0);
		assert(std::strcmp(n[1], "123456789012345 (DP 2)") == 0);
		assert(std::strcmp(n[3], "123456789012345 (HDMI 4)") == 0);
		assert(std::strlen(n[3]) <= 31);
	}

	// 5. Fallback labels when EDID name is empty
	{
		TargetSlot s[kEncoders] {};
		s[0] = make_slot(true, true, true, true, "");
		s[1] = make_slot(true, true, true, true, "");
		s[3] = make_slot(true, false, true, true, "");
		bool e[kEncoders] {}; char n[kEncoders][32] {};
		compute(s, 0, e, n);
		assert(std::strcmp(n[0], "DisplayPort (DP 1)") == 0);
		assert(std::strcmp(n[1], "DisplayPort (DP 2)") == 0);
		assert(std::strcmp(n[3], "HDMI") == 0);
	}

	// 6. Forced non-EDID override (requires present && hasPin)
	{
		TargetSlot s[kEncoders] {};
		s[0] = make_slot(true, false, false, true, "NoEdidHDMI");
		s[1] = make_slot(true, true, false, false, "NoPinDP");
		s[2] = make_slot(true, true, true, true, "P275MV MAX");
		bool e[kEncoders] {}; char n[kEncoders][32] {};
		compute(s, 0, e, n);
		assert(!e[0] && !e[1] && e[2]);
		compute(s, 1, e, n);      // force encoder 0
		assert(e[0] && !e[1] && e[2]);
		assert(std::strcmp(n[0], "NoEdidHDMI") == 0);
		compute(s, 2, e, n);      // force encoder 1 (no pin -> still hidden)
		assert(!e[0] && !e[1] && e[2]);
	}

	// 7. Late 2nd/3rd monitor arrival transitions single name -> disambiguated names
	{
		TargetSlot s[kEncoders] {};
		bool e[kEncoders] {}; char n[kEncoders][32] {};
		s[2] = make_slot(true, true, true, true, "Studio");
		compute(s, 0, e, n);
		assert(e[2] && !e[0] && !e[3]);
		assert(std::strcmp(n[2], "Studio") == 0);
		// Second identical DP arrives
		s[0] = make_slot(true, true, true, true, "Studio");
		compute(s, 0, e, n);
		assert(e[0] && e[2] && !e[3]);
		assert(std::strcmp(n[0], "Studio (DP 1)") == 0);
		assert(std::strcmp(n[2], "Studio (DP 3)") == 0);
		// Third HDMI arrives with distinct name
		s[3] = make_slot(true, false, true, true, "Samsung TV");
		compute(s, 0, e, n);
		assert(e[0] && e[2] && e[3]);
		assert(std::strcmp(n[3], "Samsung TV") == 0);
	}

	// 8. Lazy route switching A -> B -> C and concurrent RefuseBusy
	{
		RouteState r;
		assert(r.decide_start(kEncoders) == StartAction::RefuseBusy);
		assert(!r.owns_buffer(0));
		assert(r.decide_start(0) == StartAction::SwitchAndStart);
		r.on_attached(0);
		assert(r.decide_start(0) == StartAction::StartSame);
		assert(r.decide_start(1) == StartAction::SwitchAndStart);
		r.on_started(0);
		assert(r.owns_buffer(0) && !r.owns_buffer(1) && !r.owns_buffer(2));
		// Concurrent playback to B or C must be refused
		assert(r.decide_start(1) == StartAction::RefuseBusy);
		assert(r.decide_start(2) == StartAction::RefuseBusy);
		// Stopping wrong engine does not stop A
		r.on_stopped(1);
		assert(r.owns_buffer(0));
		// Stopping A frees buffer, keeps A attached (lazy)
		r.on_stopped(0);
		assert(!r.owns_buffer(0));
		assert(r.attached == 0u);
		assert(r.decide_start(0) == StartAction::StartSame);
		// Switch A -> B
		assert(r.decide_start(1) == StartAction::SwitchAndStart);
		r.on_detached();
		assert(r.attached == kNoEncoder);
		r.on_attached(1);
		r.on_started(1);
		assert(r.owns_buffer(1) && !r.owns_buffer(0));
		assert(r.decide_start(0) == StartAction::RefuseBusy);
		// Switch B -> C
		r.on_stopped(1);
		assert(r.decide_start(2) == StartAction::SwitchAndStart);
		r.on_detached();
		r.on_attached(2);
		r.on_started(2);
		assert(r.owns_buffer(2) && !r.owns_buffer(1));
		// Quiet clears both attached and playing
		r.on_quiet();
		assert(r.attached == kNoEncoder && r.playing == kNoEncoder);
		assert(!r.owns_buffer(2));
	}

	puts("multi_test: PASS");
	return 0;
}
