// roadmap-4k160 895: the application allow-list at the START of the boot (pure: no kernel, no IO; host test tests/appallow_test.cpp).
//
// 13 Nov 2026: after every restart the browser the system re-opens at login (Microsoft Edge) rendered on the CPU and its video froze.
// The allow-list is a table in the kernel that is empty at every boot; the service that fills it (apps2.py --run) first waits for the
// boot to be verified and for the display rounds to finish, about 2.5 minutes after the boot. A program that opens the driver before
// that is refused ("NOT on the allow-list") and stays on the CPU for its whole life.
//
// So the keys of the last applied list travel through NVRAM (navi48-applist: hexadecimal keys separated by commas). The boot guard
// writes it only after a VERIFIED boot (and only while its flag file exists) and clears it at the start of every boot, like the other
// one-boot switches: a boot that follows a bad one starts with the empty table again and gets the list from the service as before.
#pragma once
#include <stdint.h>
#include <stddef.h>
namespace n48applist {
constexpr uint32_t kMaxKeys = 128u;                      // 15 Nov: the EARLY list 32 -> 64 keys; 0.0.993 (24 Nov): 64 -> 128 = the whole kernel table (n48native::g4::kMaxEntries), 2 KB of NVRAM text: the GPU helpers of browsers sat at 65..71 and were refused for the first ~2 minutes
                                                         // 0.1.92: stays 128 although the kernel table is 1024 (n48native::g4::kMaxEntries): 2 KB is already a large NVRAM variable
                                                         // (OpenCore's NVRAM and the firmware's variable store are shared with everything else), and apps2.py now orders the list by
                                                         // priority (hand-kept names, GPU helpers / browsers / video services, then the rest), so these 128 are the ones that matter at login
constexpr uint64_t kKeyMask = (1ull << 60) - 1ull;       // N48A_KEY_MASK
constexpr size_t kMaxText = kMaxKeys * 16u;              // 15 digits + a comma each
// Parses "k,k,k" (lower- or upper-case hexadecimal, 1..15 digits each, no spaces; a trailing NUL or newline ends the text).
// All or nothing: any malformed part, a zero key, a key beyond 60 bits or more than kMaxKeys keys gives 0. Duplicates are dropped.
inline uint32_t parse(const char *text, size_t len, uint64_t *out) {
    if (text == nullptr || out == nullptr || len == 0u || len > kMaxText) return 0u;
    uint32_t n = 0; uint64_t cur = 0; uint32_t digits = 0;
    for (size_t i = 0; i <= len; i++) {
        const char c = i < len ? text[i] : ',';
        const bool end = i == len || c == '\0' || c == '\n';
        if (c == ',' || end) {
            if (digits == 0u || cur == 0ull || (cur & ~kKeyMask) != 0ull) return 0u;
            bool dup = false;
            for (uint32_t k = 0; k < n; k++) if (out[k] == cur) dup = true;
            if (!dup) { if (n >= kMaxKeys) return 0u; out[n++] = cur; }
            cur = 0; digits = 0;
            if (end) break;
            continue;
        }
        uint32_t v;
        if (c >= '0' && c <= '9') v = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v = (uint32_t)(c - 'a') + 10u;
        else if (c >= 'A' && c <= 'F') v = (uint32_t)(c - 'A') + 10u;
        else return 0u;
        if (++digits > 15u) return 0u;
        cur = (cur << 4) | v;
    }
    return n;
}
} // namespace n48applist
