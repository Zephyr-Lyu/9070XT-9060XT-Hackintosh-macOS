//
//  native_appident.h - 0.1.165: the kernel half of the application identity check (the rules: native_appident_pure.h).
//
#ifndef NATIVE_APPIDENT_H
#define NATIVE_APPIDENT_H
#include <stdint.h>
#include <IOKit/IOReturn.h>

namespace amdgpu {

// Is `arg` (accel action 104) one of the identity operations? They are answered by n1c_ident_verb, never by n1c_app_verb.
bool n1c_ident_is_verb(uint64_t arg);
// accel 104, operations 5..7 (root only: the legacy user client). o[0..12]; nothing is logged per call except a commit / disarm.
IOReturn n1c_ident_verb(uint64_t arg, uint64_t *o);
// Is the table armed (a commit of the root service this boot, not disarmed since)?
bool n1c_ident_armed();
// Check the CALLING process (IOServiceOpen and every selector run on a thread of the application) against the table.
// `comm` is its 16-character name. Returns an n48native::ident::Verdict; `late` only picks the counter (a check at the arming).
uint32_t n1c_ident_check(const char *comm, bool late);
// May the calling process use the built-in video service names (the system's own copy only, when the kernel can tell)?
bool n1c_ident_builtin_ok(const char *comm);
// Does the calling process still have a valid signature? (true when the kernel cannot tell.)
bool n1c_ident_sig_ok();
// Count and log one session the check took away after its open (`why`: a fixed text).
void n1c_ident_note_revoked(const char *comm, const char *why);

}  // namespace amdgpu
#endif
