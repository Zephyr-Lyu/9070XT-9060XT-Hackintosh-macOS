//
//  Navi48Features.m — feature modules implemented in .inc files (mesh, tessellation, ray tracing, counters, OpenGL renderer hooks) and small device categories.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

// All mesh implementation lives at this one include.
#include "n48_mesh_impl.inc"
#include "n48_amp263.inc"
#include "n48_parallel_impl.inc"
#include "n48_io_impl.inc"
#include "n48_tess_impl.inc" // M67 implementation
#include "n48_rt_impl.inc" // M72 implementation
#include "n48_m4as99.inc"
#include "n48_m4as102.inc"
#include "n48_vft_impl.inc" // M71 implementation
// Barycentric coordinates are advertised only when the device enabled the extension (otherwise the system's own answer).
@implementation Navi48Device (Metal254Bary)
- (BOOL)supportsShaderBarycentricCoordinates { if (n48_radv_open(NULL) && n48bary_on) return YES; Class sc = class_getSuperclass([Navi48Device class]); if (!sc || !class_respondsToSelector(sc, _cmd)) return NO; struct objc_super s = { self, sc }; return ((BOOL(*)(struct objc_super *, SEL))objc_msgSendSuper)(&s, _cmd); }
- (BOOL)areBarycentricCoordsSupported { return [self supportsShaderBarycentricCoordinates]; }
@end
// Raster order groups only when the device enabled the pixel interlock (otherwise the system's own answer).
// Pull-model interpolation (interpolant<T, P>::interpolate_at_center / centroid / offset / sample): the translator lowers all four to
// GLSL.std.450 InterpolateAt* (core Vulkan, InterpolationFunction capability). Metal 3 applications; /private/tmp/n48m-nopull259 = the old answer.
@implementation Navi48Device (Metal259Pull)
- (BOOL)supportsPullModelInterpolation { if (n48_radv_open(NULL) && n48_m3_status() == N48M3_ENABLED && !n48_is_ws() && access("/private/tmp/n48m-nopull259", F_OK) != 0) return YES; Class sc = class_getSuperclass([Navi48Device class]); if (!sc || !class_respondsToSelector(sc, _cmd)) return NO; struct objc_super s = { self, sc }; return ((BOOL(*)(struct objc_super *, SEL))objc_msgSendSuper)(&s, _cmd); }
@end
// Programmable sample positions when the device enabled VK_EXT_sample_locations; standard (D3D / Vulkan) default positions.
@implementation Navi48Device (Metal257SamplePositions)
- (BOOL)areProgrammableSamplePositionsSupported { if (n48_radv_open(NULL) && n48sp_on) return YES; Class sc = class_getSuperclass([Navi48Device class]); if (!sc || !class_respondsToSelector(sc, _cmd)) return NO; struct objc_super s = { self, sc }; return ((BOOL(*)(struct objc_super *, SEL))objc_msgSendSuper)(&s, _cmd); }
- (BOOL)programmableSamplePositionsSupported { return [self areProgrammableSamplePositionsSupported]; }
- (void)getDefaultSamplePositions:(MTLSamplePosition *)positions count:(NSUInteger)count {
    static const float p1[] = { .5f, .5f }, p2[] = { .75f, .75f, .25f, .25f }, p4[] = { .375f, .125f, .875f, .375f, .125f, .625f, .625f, .875f },
        p8[] = { .5625f, .3125f, .4375f, .6875f, .8125f, .5625f, .3125f, .1875f, .1875f, .8125f, .0625f, .4375f, .6875f, .9375f, .9375f, .0625f };
    const float *t = count == 1 ? p1 : count == 2 ? p2 : count == 4 ? p4 : count == 8 ? p8 : NULL;
    if (!positions) return;
    for (NSUInteger i = 0; i < count; i++) positions[i] = t ? MTLSamplePositionMake(t[2 * i], t[2 * i + 1]) : MTLSamplePositionMake(.5f, .5f);
}
@end
@implementation Navi48Device (Metal256Rog)
- (BOOL)areRasterOrderGroupsSupported { if (n48_radv_open(NULL) && n48rog_on) return YES; Class sc = class_getSuperclass([Navi48Device class]); if (!sc || !class_respondsToSelector(sc, _cmd)) return NO; struct objc_super s = { self, sc }; return ((BOOL(*)(struct objc_super *, SEL))objc_msgSendSuper)(&s, _cmd); }
- (BOOL)rasterOrderGroupsSupported { return [self areRasterOrderGroupsSupported]; }
@end

#include "n48_counter_impl.inc" // M77 implementation
#include "n48_m77_impl.inc" // M77 replay extensions
#include "n48_m4icb103.inc"
#include "n48_gl108_capabilities.inc"
#include "n48_gl_impl.inc" // Private selectors of the OpenGL-on-Metal renderer
#include "n48_quirk_obs.inc" // OBS asks ScreenCaptureKit for RGhA streams, which Intel WindowServers refuse
