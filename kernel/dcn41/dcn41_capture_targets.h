/* Generated from validated Linux DRM state; offline targets only.
 * These are not mode-setting sequences. Do not expose them as selectable
 * IOFramebuffer modes until the corresponding hardware backend is verified. */
#ifndef N48_CAPTURE_TARGETS_H
#define N48_CAPTURE_TARGETS_H
#include <stdint.h>
struct n48_capture_target { uint32_t clock_khz, width, height, htotal, vtotal, hsync, vsync, hblank, vblank, hpol, vpol; };
static const struct n48_capture_target n48_dp_4k160 = { 1404370u, 3840u, 2160u, 3935u, 2229u, 2097152u, 327680u, 3149616u, 4393139u, 0u, 1u };
static const struct n48_capture_target n48_hdmi_1080p165 = { 389880u, 1920u, 1080u, 2079u, 1135u, 2883584u, 327680u, 7342064u, 3474541u, 0u, 1u };
#endif
