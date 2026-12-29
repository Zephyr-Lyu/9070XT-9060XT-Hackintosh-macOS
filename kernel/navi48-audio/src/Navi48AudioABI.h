// Navi48AudioABI.h: Navi48Audio.kext <-> Navi48Bringup.kext (IOService::callPlatformFunction; p1 = the caller, p2 = the message).
#pragma once
#include <stdint.h>
#define N48_AUDIO_PATH_FUNCTION "navi48.audio-path.v1"
namespace n48audabi {
enum : uint32_t { kMagic = 0x3155414Eu };                    // "NAU1"
enum Op : uint32_t { OpList = 1, OpBegin = 2, OpEnd = 3,
                    OpAttach = 4, OpDetach = 5, OpTargetInfo = 6 };
// List: which links are lit, and in `hdmi` / `name` the monitor that Attach would serve (0 = none).
// Attach: the audio path of the display link stays open until Detach; the display lock is held only while it is set up.
// Detach is accepted in every state, also on the way into sleep.
// Begin takes the display-operation lock and End gives it back: a caller whose Begin answered kOk ALWAYS calls End, within seconds.
// TargetInfo: query `dig` (0..3); returns rc = kOk, bitfield in before[0] (kRole*, kFlag*), and if eligible
// (lit DP or lit HDMI with known TMDS clock), hdmi = (1u + dig) | (isDp ? kIsDp : 0u) and name[16]
// (EDID monitor name, fallback "DisplayPort"/"HDMI"). If lit HDMI in DVI-only mode, hdmi = 0 and kFlagDviOnly is set.
enum Rc : uint32_t { kOk = 0, kBusy = 1, kNotReady = 2, kNotLit = 3, kUnreadable = 4, kRefused = 5, kArg = 6, kMemory = 7,
                    kDvi = 8, kForeign = 9 };           // an HDMI link in DVI mode; an HDMI link this driver's second display did not set up
// List, sent in `lit`:
//   kAskDp  = a DisplayPort monitor may be named too (an HDMI one comes first);
//   kAskAll = enables fallback priority (3rd HDMI -> 2nd HDMI -> 2nd DP -> Main DP / Main HDMI)
//             and allows forced encoder `(ask >> 8) & 7u` (1..4 -> encoder 0..3) to select either DP or HDMI.
//             Without kAskAll, exact 0.2.0 behavior is preserved.
//   bits 8-10 = 1 + the encoder to force (0 = automatic).
// Answer: kIsDp in `hdmi`. A caller that sends 0 (0.1.0) hears of HDMI only.
// Attach on a DisplayPort encoder: the display driver takes the packets off before each operation of that display and puts them back after it.
enum : uint32_t { kAskDp = 1u, kAskAll = 2u, kIsDp = 0x100u };
// OpTargetInfo bitfield returned in Message::before[0].
enum : uint32_t {
	kRoleMask      = 7u,
	kRoleNone      = 0u,
	kRoleMain      = 1u,
	kRoleSecond    = 2u,
	kRoleThird     = 3u,
	kFlagActive    = 1u << 3,
	kFlagDviOnly   = 1u << 4,
	kFlagEdidAudio = 1u << 5,
};
struct Message {
	uint32_t magic, op, dig;         // dig = the card's stream encoder (0-3), as wired
	uint32_t rc, lit;                // lit: bit 0-3 encoders sending DisplayPort, 4-7 HDMI, 8-11 HDMI in DVI mode
	uint32_t hdmi;                   // List/TargetInfo: 1 + the encoder of the monitor that takes audio (| kIsDp if DisplayPort), 0 = none
	char name[16];                   // List/TargetInfo: its name from the EDID
	uint32_t before[4], after[4];    // TargetInfo: before[0] = kRole*/kFlag*; Attach/Detach: DP_SEC_CNTL or HDMI_ACR_PACKET_CONTROL, AFMT_AUDIO_PACKET_CONTROL, AFMT_STATUS, DCCG_AUDIO_DTO_SOURCE
};
static_assert(sizeof(Message) == 72, "Navi48AudioABI::Message size must remain 72 bytes");
}
