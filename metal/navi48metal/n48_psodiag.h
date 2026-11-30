#ifndef N48_PSODIAG_H
#define N48_PSODIAG_H
// Metal 193 (diagnostic): Premiere Pro 2026 in Metal GPU mode logs ~700 "setRenderPipelineState: not an N48RenderPipelineState" and
// "draw without a render pipeline state" (Program monitor black, Export UI white) although all of its render pipeline creations succeed and
// N48RenderPipelineState addresses are reused 3-4 times in a row (objects freed right after creation). This header names, for such a set,
// what was passed (nil / a freed heap block / a live object of class X) and who passed it, and logs who releases N48RenderPipelineState.
// Frames are printed as image+offset (static address = image base + offset; look it up with lldb "image lookup -a") plus the dladdr name.
// Nothing here changes behaviour. Applications only (WindowServer excluded by the callers).
#include <execinfo.h>
#include <dlfcn.h>
#include <malloc/malloc.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>

// Pure part (host-tested): the image basename of a path.
static inline const char *n48pd_base(const char *path) {
    if (!path) return "?";
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}
// Pure part (host-tested): rate limit - the first `first` events, then every `every`th.
static inline int n48pd_take(uint64_t k, uint64_t first, uint64_t every) {
    return k < first || (every && (k % every) == 0);
}

// Up to `max` frames after `skip`, "img+0xoff(sym+0xoff) | ..." into out.
static void n48pd_frames(char *out, size_t cap, int skip, int max) {
    void *fr[32]; int n = backtrace(fr, 32); size_t len = 0; out[0] = 0;
    for (int i = skip; i < n && i < skip + max && len + 8 < cap; i++) {
        Dl_info di; memset(&di, 0, sizeof di);
        int w;
        if (dladdr(fr[i], &di) && di.dli_fbase) {
            const uintptr_t off = (uintptr_t)fr[i] - (uintptr_t)di.dli_fbase;
            if (di.dli_sname) w = snprintf(out + len, cap - len, "%s%s+0x%lx(%.60s+0x%lx)", len ? " | " : "", n48pd_base(di.dli_fname),
                                           (unsigned long)off, di.dli_sname, (unsigned long)((uintptr_t)fr[i] - (uintptr_t)di.dli_saddr));
            else w = snprintf(out + len, cap - len, "%s%s+0x%lx", len ? " | " : "", n48pd_base(di.dli_fname), (unsigned long)off);
        } else w = snprintf(out + len, cap - len, "%s%p", len ? " | " : "", fr[i]);
        if (w < 0) break;
        len += (size_t)w; if (len >= cap) { out[cap - 1] = 0; break; }
    }
}

// What `p` is, without sending it a message: nil, not a live heap block (freed / not malloc'd), or a live block whose isa resolves to a class
// symbol in a loaded image (dladdr on the class pointer: no dereference of the class).
static void n48pd_what(const void *v, char *out, size_t cap) {   // raw pointer: ARC must not retain a freed object here
    if (!v) { snprintf(out, cap, "nil"); return; }
    const size_t ms = malloc_size(v);
    if (!ms) { snprintf(out, cap, "%p: not a live heap block (freed or foreign)", v); return; }
    const uintptr_t isa = *(const uintptr_t *)v & (uintptr_t)0x00007ffffffffff8ULL;   // x86_64 ISA_MASK (non-pointer isa)
    Dl_info di; memset(&di, 0, sizeof di);
    if (isa && dladdr((const void *)isa, &di) && di.dli_sname)
        snprintf(out, cap, "%p: live block %zu B, isa -> %s (%s)", v, ms, di.dli_sname, n48pd_base(di.dli_fname));
    else snprintf(out, cap, "%p: live block %zu B, isa -> 0x%lx (not a class symbol in an image)", v, ms, (unsigned long)isa);
}
#endif
