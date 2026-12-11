// n48_shadowtoken.h — the token of a shared VRAM shadow, kept ON the IOSurface (Metal 289, kernel 0.1.164).
//
// The kernel attaches a process to a shadow only when the process presents the record's 64-bit token
// (kernel/navi48-bringup/src/amd/native_shadow_pure.h has the rules). The process that created the record stores the token on the
// surface; every process that really holds the surface reads it there. macOS refuses IOSurfaceLookup of a surface a process was
// not given, so a process that only guessed the surface's number cannot read the token, and so cannot reach the pixels.
// A value on a surface does not change the surface's seed (measured), so storing the token never looks like a change of the pages.
#pragma once
#include <IOSurface/IOSurface.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdint.h>

#define N48SH_TOKEN_KEY CFSTR("N48ShadowToken")

// How the token travels to the kernel (selector 48). The shipped RADV library passes that selector only with exactly SEVEN input
// words (mesa/new-files/src/amd/common/darwin/ac_darwin_kext.c, acd_kext_call), so the token cannot be an eighth word: it rides in
// the upper halves of the two 32-bit words bytesPerRow [3] and pixel format [4], announced by flags bit 2.
// (Metal 288 with kernel 0.1.163, a trial build, sent eight words: the library answered -EINVAL and no shadow was made at all.)
#define N48SH_BIND_WORDS 7u
#define N48SH_FLAG_TOKEN 4ull
static inline void n48sh_pack_token(uint64_t token, uint64_t *bprWord, uint64_t *pfWord) {
    *bprWord = (*bprWord & 0xFFFFFFFFull) | ((token & 0xFFFFFFFFull) << 32);
    *pfWord = (*pfWord & 0xFFFFFFFFull) | ((token >> 32) << 32);
}

// The token stored on the surface, 0 = none (also: a value of another type, which is never a token).
static inline uint64_t n48sh_surface_token(IOSurfaceRef s) {
    uint64_t t = 0;
    CFTypeRef v = s ? IOSurfaceCopyValue(s, N48SH_TOKEN_KEY) : NULL;
    if (!v) return 0;
    if (CFGetTypeID(v) == CFNumberGetTypeID() && !CFNumberIsFloatType((CFNumberRef)v)) {
        int64_t x = 0;
        if (CFNumberGetValue((CFNumberRef)v, kCFNumberSInt64Type, &x)) t = (uint64_t)x;
    }
    CFRelease(v);
    return t;
}
// Store the token of the record this process just created (0 is never stored).
static inline void n48sh_publish_token(IOSurfaceRef s, uint64_t t) {
    if (!s || !t) return;
    int64_t x = (int64_t)t;
    CFNumberRef v = CFNumberCreate(NULL, kCFNumberSInt64Type, &x);
    if (v) { IOSurfaceSetValue(s, N48SH_TOKEN_KEY, v); CFRelease(v); }
}
