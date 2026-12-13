#include "surface_iokit.h"
#include <string.h>

int n48_surface_lock_view(IOSurfaceRef surface, struct n48_nv12_view *view) {
    if (!surface || !view) return N48_ARGUMENT;
    memset(view, 0, sizeof *view);
    /* '420v' / '420f': 8-bit NV12, video or full range. 'x420' / 'xf20': 10-bit, two bytes per sample (the value in the
     * upper bits) = P010: the same two-plane layout with rows twice as long, so the view counts BYTES per row. */
    const uint32_t format = IOSurfaceGetPixelFormat(surface);
    const size_t sample = format == 0x78343230u || format == 0x78663230u ? 2 : 1;
    if (IOSurfaceGetPlaneCount(surface) != 2 || (sample == 1 && format != 0x34323076u && format != 0x34323066u))
        return N48_UNSUPPORTED;
    size_t w = IOSurfaceGetWidth(surface), h = IOSurfaceGetHeight(surface);
    if (w < 16 || w > 8192 || h < 16 || h > 4352 || ((w | h) & 1) || /* 8K HEVC (kernel 0.1.170); the codecs keep their own bounds */
        IOSurfaceGetWidthOfPlane(surface, 0) != w ||
        IOSurfaceGetHeightOfPlane(surface, 0) != h ||
        IOSurfaceGetWidthOfPlane(surface, 1) != w / 2 ||
        IOSurfaceGetHeightOfPlane(surface, 1) != h / 2 ||
        IOSurfaceGetBytesPerElementOfPlane(surface, 0) != sample ||
        IOSurfaceGetBytesPerElementOfPlane(surface, 1) != 2 * sample) return N48_UNSUPPORTED;
    /* SDK: AvoidSync returns CannotLock if locking requires GPU readback.
     * It is not an arbitrary syscall timeout. Refuse; never retry a sync lock. */
    if (IOSurfaceLock(surface, kIOSurfaceLockAvoidSync, NULL)) return N48_ERROR;
    uintptr_t base = (uintptr_t)IOSurfaceGetBaseAddress(surface);
    uintptr_t y = (uintptr_t)IOSurfaceGetBaseAddressOfPlane(surface, 0);
    uintptr_t uv = (uintptr_t)IOSurfaceGetBaseAddressOfPlane(surface, 1);
    struct n48_nv12_view candidate = {(uint8_t *)base, IOSurfaceGetAllocSize(surface),
        y >= base ? y - base : SIZE_MAX, uv >= base ? uv - base : SIZE_MAX,
        IOSurfaceGetBytesPerRowOfPlane(surface, 0), IOSurfaceGetBytesPerRowOfPlane(surface, 1),
        (uint32_t)(w * sample), (uint32_t)h};
    if (!n48_nv12_valid(&candidate)) {
        IOSurfaceUnlock(surface, kIOSurfaceLockAvoidSync, NULL);
        return N48_ARGUMENT;
    }
    *view = candidate;
    return N48_OK;
}

int n48_surface_unlock(IOSurfaceRef surface) {
    if (!surface) return N48_ARGUMENT;
    return IOSurfaceUnlock(surface, kIOSurfaceLockAvoidSync, NULL) ? N48_ERROR : N48_OK;
}
