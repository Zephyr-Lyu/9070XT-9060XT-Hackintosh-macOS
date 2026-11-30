//
//  n48log_ring.h — roadmap-4k160 805 (A2): the driver log keeps its HEAD and its NEWEST lines.
//
//  Until 0.0.804 the 2 MiB log stopped taking lines when it was full ("the FIRST failure matters"). At live 160 Hz it
//  filled in ~25 minutes, so every later reset (08:31, 10:31) had no driver evidence at all. Now:
//    [ head: the first ~640 KiB, line-aligned, kept for the whole boot (the boot ladder, the context of a late failure) ]
//    [ marker: one fixed-width line "... N bytes of older lines dropped here ..." (present once anything was dropped)  ]
//    [ tail: everything after, oldest first; when the buffer is full the OLDEST ~128 KiB of the tail is dropped        ]
//  Readers keep the same linear, oldest-first view (read / consume / reset are unchanged), so no tool changes.
//  Pure (no kernel headers, no allocation): the kext and the host test use the same code. The caller holds the lock.
//
#pragma once
#include <stdint.h>
#include <string.h>

namespace n48logring {

constexpr uint32_t kMarkW = 128;   // the marker line's fixed width (incl. its '\n'), rewritten in place on every trim

struct State {
    uint32_t used = 0;      // bytes held (the linear view)
    uint32_t headEnd = 0;   // 0 = never trimmed; else the end of the kept head, where the marker starts
    uint64_t trimmed = 0;   // bytes of older tail lines dropped this boot
    uint64_t trims = 0;     // how many times
};

// The marker text, exactly kMarkW bytes: "Navi48Bringup: log: <n> bytes (<t> trims) of older lines dropped here; the head and the newest lines are kept" padded.
inline void write_marker(char *dst, uint64_t trimmed, uint64_t trims) {
    char num[24], tn[24]; int nl = 0, tl = 0;
    uint64_t v = trimmed; do { num[nl++] = (char)('0' + v % 10); v /= 10; } while (v && nl < 23);
    v = trims; do { tn[tl++] = (char)('0' + v % 10); v /= 10; } while (v && tl < 23);
    static const char a[] = "Navi48Bringup: log: ", b[] = " bytes (", c[] = " trims) of older lines dropped here; head + newest kept";
    uint32_t o = 0;
    auto put = [&](const char *s, uint32_t n) { for (uint32_t i = 0; i < n && o < kMarkW - 1; ++i) dst[o++] = s[i]; };
    put(a, sizeof a - 1);
    while (nl && o < kMarkW - 1) dst[o++] = num[--nl];
    put(b, sizeof b - 1);
    while (tl && o < kMarkW - 1) dst[o++] = tn[--tl];
    put(c, sizeof c - 1);
    while (o < kMarkW - 1) dst[o++] = ' ';
    dst[kMarkW - 1] = '\n';
}

// Append one line (len bytes, a '\n' is added when missing). Trims the tail when needed. Returns false only when the line
// cannot fit at all (cap too small for head + marker + chunk), in which case nothing changes.
inline bool append(char *buf, uint32_t cap, State &st, const char *line, uint32_t len, uint32_t headBytes, uint32_t chunk) {
    const uint32_t need = len + ((len && line[len - 1] == '\n') ? 0u : 1u);
    if (need > chunk || headBytes + kMarkW + chunk + need > cap) return false;
    if (st.used + need > cap) {
        if (st.headEnd == 0) {
            // First trim: the head ends after the last complete line within headBytes.
            uint32_t h = headBytes < st.used ? headBytes : st.used;
            while (h > 0 && buf[h - 1] != '\n') --h;
            if (h == 0) h = headBytes;                 // a head without any newline (impossible for our lines): cut hard
            st.headEnd = h;
        }
        const uint32_t start = st.headEnd + kMarkW;   // the tail begins after the marker (whose bytes exist from the first trim on)
        const uint32_t from = st.trims ? start : st.headEnd;   // before the first trim there is no marker yet: drop from the head's end
        uint32_t cut = from + chunk;
        if (cut > st.used) cut = st.used;
        while (cut < st.used && buf[cut - 1] != '\n') ++cut;   // line-aligned: drop whole lines only
        // Keep [0, headEnd) + marker + [cut, used).
        const uint32_t keep = st.used - cut;
        memmove(buf + start, buf + cut, keep);
        st.trimmed += cut - from;
        st.trims += 1;
        st.used = start + keep;
        write_marker(buf + st.headEnd, st.trimmed, st.trims);
        if (st.used + need > cap) return false;        // cannot happen with need <= chunk; kept as a guard
    }
    memcpy(buf + st.used, line, len);
    st.used += len;
    if (need != len) buf[st.used++] = '\n';
    return true;
}

// The streaming reader's consume (drop the first upTo bytes of the linear view). The marker then becomes ordinary text
// or is consumed: the ring starts over with a new head (a streaming reader keeps the buffer small anyway).
inline uint32_t consume(char *buf, State &st, uint32_t upTo) {
    if (upTo > st.used) upTo = st.used;
    if (upTo) { memmove(buf, buf + upTo, st.used - upTo); st.used -= upTo; st.headEnd = 0; st.trims = 0; }
    return upTo;
}

inline void reset(State &st) { st.used = 0; st.headEnd = 0; st.trims = 0; }   // st.trimmed stays: the boot's total

} // namespace n48logring
