// M107: GL-only compatibility decisions. No driver or API dependency.
#ifndef N48_GL107_H
#define N48_GL107_H
// Metal's BC format-layout helper asks for Mac1, even on a Mac2 device.
// Keep the legacy family answer outside the GL renderer.
static inline int n48gl107_mac1(long family, int gl, int bc) {
    return family == 2001 && gl && bc;
}
#endif
