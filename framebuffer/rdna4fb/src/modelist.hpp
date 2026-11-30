// RDNA4FB 0.0.10 (roadmap-4k160 A1a): the display mode list. Pure; host-tested (tests-host/modelist_test.cpp).
//
// Until 0.0.9 the driver had exactly ONE mode (id 1) whose reported refresh rate was a number that followed the link (or the
// fixed label). With the opt-in switch (NVRAM / boot-arg rdna4-modes=1) AND the one monitor the 160 Hz engine is computed for,
// the driver publishes TWO modes with fixed meanings:
//     id 1 = 3840 x 2160 @ 60 Hz     id 2 = 3840 x 2160 @ 160 Hz
// A1a is an OBSERVATION step: setDisplayMode only records which mode macOS selected. The link is not touched by it (the
// 60 <-> 160 engines still run from the existing commands). What is being measured is how WindowServer behaves when the mode
// of this display changes. Switch off / unqualified monitor: exactly the 0.0.9 behaviour, bit for bit.
#pragma once
#include <stdint.h>
#include <stddef.h>
namespace rdna4modes {
// 0.0.12 (A3): a third mode. Mode ids never change meaning: id 1 = 60 Hz, id 2 = 160 Hz, id 3 = 120 Hz (all 3840 x 2160).
// `level` = how many of them are published: 0 = one mode (id 1, the 0.0.9 behaviour), 1 = 60 + 160 (rdna4-modes=1, as in
// 0.0.10 / 0.0.11), 2 = 60 + 120 + 160 (rdna4-modes=2).
// 0.0.13 (A4): id 4 = 144 Hz (the monitor's 143.85 Hz timing); level 3 = 60 + 120 + 144 + 160 (rdna4-modes=3).
constexpr uint32_t kId60 = 1u, kId160 = 2u, kId120 = 3u, kId144 = 4u;
struct List { uint32_t count; uint32_t ids[4]; };
// The high-rate tables are computed for exactly this monitor (ASUS XG27UCS: manufacturer 06 b3, product 54 27, little endian
// 0x2754). A valid base block of anything else never gets more than one mode.
inline bool monitor_qualified(const uint8_t *e, size_t length) {
	if (!e || length < 128) return false;
	unsigned sum = 0;
	for (unsigned i = 0; i < 128; ++i) sum += e[i];
	if ((sum & 0xffu) || e[0] != 0x00 || e[1] != 0xff || e[7] != 0x00) return false;
	return e[8] == 0x06 && e[9] == 0xb3 && e[10] == 0x54 && e[11] == 0x27;
}
// requested = the value of rdna4-modes (0 absent, 1, 2; anything else counts as 0).
inline unsigned level(unsigned requested, bool qualified, uint32_t width, uint32_t height) {
	if (!qualified || width != 3840u || height != 2160u) return 0u;
	return requested == 1u ? 1u : requested == 2u ? 2u : requested == 3u ? 3u : 0u;
}
inline List list(unsigned level) {
	return level == 3u ? List{4u, {kId60, kId120, kId144, kId160}} : level == 2u ? List{3u, {kId60, kId120, kId160, 0u}} :
	       level == 1u ? List{2u, {kId60, kId160, 0u, 0u}} : List{1u, {kId60, 0u, 0u, 0u}};
}
inline bool known(unsigned level, uint32_t id) { return id == kId60 || (level >= 1u && id == kId160) || (level >= 2u && id == kId120) || (level >= 3u && id == kId144); }
// The fixed rate of a mode (milli-Hz); 0 for an id that is not a mode.
inline uint32_t mode_milli_hz(uint32_t id) { return id == kId60 ? 60000u : id == kId160 ? 160000u : id == kId120 ? 120000u : id == kId144 ? 144000u : 0u; }
// What getInformationForDisplayMode reports as the refresh rate (milli-Hz). One mode: the 0.0.9 rule (label, else the
// published link rate). Several modes: the mode's own fixed rate; the label and the link do not change it.
inline uint32_t milli_hz(unsigned level, uint32_t id, uint32_t label, uint32_t published) {
	if (!level) return label ? label : published;
	return mode_milli_hz(id);
}
// Only the 60 Hz mode is the default (what macOS picks for a display it has no saved choice for).
inline bool is_default(unsigned level, uint32_t id) { return !level || id == kId60; }
// 0.0.11 (A1b): may macOS's selection be recorded NOW? Recording writes nothing, so the legacy-writer admission is not asked
// (0.0.10 did ask it: live at 160 the gate is held for good and every selection came back Busy after 10 s). It is refused
// only while a transition is in flight: the gate is held and the mode control is not in its one stable held state (live at
// 160), or the driver is closing. After the answer IOFramebuffer re-reads the mode and remaps the aperture; that must not
// happen under a running transition.
inline bool set_admitted(bool gateHeld, bool closing, bool live160) { return !closing && (!gateHeld || live160); }
// setDisplayMode's verdict. 0 = accepted (same mode), 1 = accepted (the selection changes), 2 = unsupported.
inline uint32_t set_verdict(unsigned level, uint32_t current, uint32_t id, int64_t depth) {
	if (depth != 0 || !known(level, id)) return 2u;
	return id == current ? 0u : 1u;
}
// ---- 0.0.14 (roadmap-4k160 B2a-0): drawing sizes -------------------------------------------------------------------------
// A mode id = rate id (low 4 bits: kId60 .. kId144, unchanged) | drawing-size index << 4. Size index 0 = the panel's
// 3840 x 2160 (ids 1 .. 4 exactly as before). Size index 1 = 5120 x 2880: macOS draws that many pixels ("looks like
// 2560 x 1440" at 2x) and the presentation path must bring them down to the panel. In 0.0.14 nothing does that yet: the
// extra modes are LISTED and a selection is RECORDED, so that WindowServer's behaviour on a size change can be measured.
// Opt-in: NVRAM / boot-arg rdna4-hidpi=1, and only with several rates published (level >= 1).
// 0.0.16 (B2b): three extra sizes, the steps a Mac offers on a 3840 x 2160 panel: index 1 = 5120 x 2880 ("looks like
// 2560 x 1440"), 2 = 6016 x 3384 ("3008 x 1692"), 3 = 6720 x 3780 ("3360 x 1890"). All keep the panel's aspect ratio and
// are at most 2x the panel, which is what the presentation path (Metal 44) accepts. rdna4-hidpi=1 publishes all three.
constexpr uint32_t kSizeShift = 4u, kRateMask = 15u, kExtraSizes = 3u;
struct Size { uint32_t width, height; };
struct ListX { uint32_t count; uint32_t ids[16]; };
inline uint32_t rate_id(uint32_t id) { return id & kRateMask; }
inline uint32_t size_index(uint32_t id) { return id >> kSizeShift; }
inline Size draw_size(uint32_t index) {
	return index == 1u ? Size{5120u, 2880u} : index == 2u ? Size{6016u, 3384u} : index == 3u ? Size{6720u, 3780u} : Size{3840u, 2160u};
}
// the largest drawing size (its byte size is the aperture's)
inline Size largest_size() { return draw_size(kExtraSizes); }
// 0.0.17: how many EXTRA drawing sizes the switch asks for. rdna4-hidpi=1 -> ONE (5120 x 2880, 59 MB per surface). The two
// larger sizes need surfaces of 81 MB / 97 MB, above the driver's 64 MiB per-buffer import limit: WindowServer then gets
// unshared images and the desktop shows stale / blank tiles (11 Nov 12:10). They stay reachable with rdna4-hidpi=2 for the
// day that limit is raised; any other value publishes none.
inline unsigned wanted_sizes(unsigned requested) { return requested == 1u ? 1u : requested == 2u ? kExtraSizes : 0u; }
// how many EXTRA drawing sizes are published
inline unsigned sizes(unsigned requested, unsigned level, bool storage) { return (level >= 1u && storage) ? wanted_sizes(requested) : 0u; }
// 0.0.33: a size index may go up to kMaxIndex on the single-rate list of an unqualified monitor (src/hidpigen.hpp: up to four steps);
// the qualified list never asks for more than kExtraSizes, so its ids are exactly the 0.0.32 ones (16 at most: 4 rates x 4 sizes).
constexpr uint32_t kMaxIndex = 4u;
inline ListX list_x(unsigned level, unsigned extra) {
	const List l = list(level); ListX x{0u, {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}};
	for (uint32_t s = 0; s <= extra && s <= (level ? kExtraSizes : kMaxIndex); ++s)
		for (uint32_t i = 0; i < l.count; ++i) x.ids[x.count++] = l.ids[i] | (s << kSizeShift);
	return x;
}
inline bool known_x(unsigned level, unsigned extra, uint32_t id) { return size_index(id) <= extra && size_index(id) <= (level ? kExtraSizes : kMaxIndex) && known(level, rate_id(id)); }
inline uint32_t set_verdict_x(unsigned level, unsigned extra, uint32_t current, uint32_t id, int64_t depth) {
	if (depth != 0 || !known_x(level, extra, id)) return 2u;
	return id == current ? 0u : 1u;
}
}
