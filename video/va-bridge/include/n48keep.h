/* SPDX-License-Identifier: MIT
 * Navi48 VA bridge: graphics keep-awake while an HEVC encode session works (see n48keep.c for the measurement). */
#pragma once
#include <stdint.h>

/* Call once per encoded picture: starts the pulse thread at the first call and keeps it pulsing for 200 ms. */
void n48keep_touch(void);
/* Small graphics jobs issued so far (for the log). */
uint64_t n48keep_pulses(void);
