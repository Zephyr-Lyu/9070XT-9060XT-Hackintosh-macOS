//
//  n48_kc_profile_pure.h - 0.1.120: the static (unslid) addresses of Apple's AppleGraphicsDeviceControl and IOAccelDisplayPipe code in
//  the System kernel collection, one profile per macOS, picked at run time from the running kernel's Darwin major version.
//  One kext binary then runs on macOS 26 (Darwin 25) and on macOS 27 (Darwin 27) instead of a separate macOS 27 build.
//
//  macOS 26 (25G241): the values 0.0.614 .. 0.1.119 always used (DisplayPipeGuard.cpp section B, native_agdc_pure.h).
//  macOS 27.2 (26B123, Darwin 27.2.0): read with nm from that system's SystemKernelExtensions.kc for the k27 test build (liberator-kit,
//  step 21, 29 Nov 2026), on which the AGDC object published and macOS 27 reached its desktop on 1 Dec. Class size, the first bytes of
//  operator new / constructor / destructor / operator delete and the vtable slot numbers are the same in both.
//  Any other build is NOT trusted by these numbers alone: the callers still check the class size, the code bytes and four vtable slots
//  before using an address, and refuse (status 5 / 6 / 7) when they differ, so an untested macOS update refuses AGDC instead of jumping.
//
#pragma once
#include <stdint.h>

namespace n48kc {

struct AgdcProfile {
    const char *name;
    uint64_t gMeta;      // AppleGraphicsDeviceControl::gMetaClass
    uint64_t vtable;     // __ZTV26AppleGraphicsDeviceControl (slot 0 at +0x10)
    uint64_t opNew;      // operator new(unsigned long)
    uint64_t ctorMeta;   // AppleGraphicsDeviceControl(OSMetaClass const*)
    uint64_t d2;         // ~AppleGraphicsDeviceControl()
    uint64_t opDelete;   // operator delete(void*, unsigned long)
    uint64_t start;      // vtable slot 184
    uint64_t newUC;      // vtable slot 238
    uint64_t vendor;     // vtable slot 267
    uint64_t getMeta;    // vtable slot 7
    uint64_t pipeMeta;   // IOAccelDisplayPipe::gMetaClass (IOAcceleratorFamily2), the second slide anchor
};

constexpr AgdcProfile kMacOS26 { "macOS 26 (25G241)",
    0x13d458e8ull, 0x13d44478ull, 0x13d3fea6ull, 0x13d3fe34ull, 0x13d3fe54ull, 0x13d3febaull,
    0x13d40392ull, 0x13d41cbeull, 0x13d41c34ull, 0x13d3fe5eull, 0x14be66d8ull };
constexpr AgdcProfile kMacOS27 { "macOS 27.2 (26B123)",
    0x002508e8ull, 0x0024f408ull, 0x0024aea6ull, 0x0024ae34ull, 0x0024ae54ull, 0x0024aebaull,
    0x0024b3a6ull, 0x0024cd22ull, 0x0024cc98ull, 0x0024ae5eull, 0x005af6d8ull };

// macOS 26 = Darwin 25, macOS 27 = Darwin 27 (its kernel reports "Darwin Kernel Version 27.2.0"). 26 has never been seen; it gets the
// macOS 27 profile too, whose checks refuse if it is not that layout.
constexpr bool is_macos27(int darwinMajor) { return darwinMajor >= 26; }
constexpr const AgdcProfile &pick(int darwinMajor) { return is_macos27(darwinMajor) ? kMacOS27 : kMacOS26; }

static_assert(pick(25).gMeta == 0x13d458e8ull && pick(27).gMeta == 0x002508e8ull, "profile choice");
static_assert(kMacOS26.gMeta - kMacOS26.vtable == 0x1470ull && kMacOS27.gMeta - kMacOS27.vtable == 0x14e0ull, "vtable below the metaclass in both");

} // namespace n48kc
