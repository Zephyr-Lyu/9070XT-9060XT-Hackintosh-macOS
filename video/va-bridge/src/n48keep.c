/* SPDX-License-Identifier: MIT
 * Navi48 VA bridge: keep the graphics engine out of its idle power state while an HEVC encode session is working.
 *
 * MEASURED (17 Nov 2026, Bringup 0.0.957, 3840x2160 HEVC, enc1/bin/mtl series): with the graphics engine idle the firmware
 * needs 11 - 43 ms a picture (the card drops to a low power state within a few milliseconds of graphics idleness and the
 * HEVC encoder runs slowly in it; H.264 at the same size stays at 5 ms); with one small graphics job every millisecond it
 * needs 6.9 ms and no picture is slow; with heavy graphics load 4.1 ms. A job every 4 ms is not enough (10.8 ms).
 * The real remedy belongs in the kernel's power management (a video workload hint to the SMU while a session is open);
 * until then this module issues one tiny Metal blit (fill of a 4 KiB private buffer) a millisecond, only while pictures
 * are being encoded (it stops 200 ms after the last one). Metal is looked up at run time: the bridge does not link it. */
#include "n48keep.h"
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <unistd.h>

extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *);

/* 17 Nov 2026, Bringup 0.0.961 (the kernel now holds the VCN's DCLK up, which was the H.264 half of the slowness; what is
 * left is HEVC only, and only this graphics activity cures it: no clock minimum does). 3840x2160 HEVC at 60 pictures a
 * second on a quiet card, milliseconds a picture (median / 90 % / worst): no jobs 19 / 34 / 37; rest 1000 us + wait for
 * every job (the 0.5.1 - 0.5.3 setting, ~720 jobs a second) 6.4 / 8.6 / 18.0; rest 500 us + wait for every 4th (~1600 a
 * second) 5.2 / 5.7 / 8.3; rest 250 us + every 8th (~3000 a second) 4.4 / 5.3 / 12.5. The middle one is used: the
 * steadiest, at half the jobs of the fastest. */
#ifndef KEEP_SLEEP_US
#define KEEP_SLEEP_US 500       /* rest between two jobs */
#endif
#ifndef KEEP_WAIT_EVERY
#define KEEP_WAIT_EVERY 4       /* wait for completion of every N-th job */
#endif
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static _Atomic uint64_t last_touch;          /* mach_absolute_time of the last encoded picture */
static _Atomic uint64_t pulses;
static int started, usable = 1;

static uint64_t ns_since(uint64_t then) {
    static mach_timebase_info_data_t tb;
    if (!tb.denom) mach_timebase_info(&tb);
    return (mach_absolute_time() - then) * tb.numer / tb.denom;
}

struct range { unsigned long location, length; };

static void *keep_thread(void *unused) {
    (void)unused;
    void *metal = dlopen("/System/Library/Frameworks/Metal.framework/Metal", RTLD_LAZY);
    id (*create)(void) = metal ? (id (*)(void))dlsym(metal, "MTLCreateSystemDefaultDevice") : NULL;
    void *pool0 = objc_autoreleasePoolPush();
    id device = create ? create() : NULL;
    id queue = device ? ((id (*)(id, SEL))objc_msgSend)(device, sel_registerName("newCommandQueue")) : NULL;
    /* MTLResourceStorageModePrivate = 2 << 4 */
    id buffer = device ? ((id (*)(id, SEL, unsigned long, unsigned long))objc_msgSend)(device, sel_registerName("newBufferWithLength:options:"), 4096ul, 32ul) : NULL;
    const SEL s_cb = sel_registerName("commandBuffer"), s_blit = sel_registerName("blitCommandEncoder"), s_fill = sel_registerName("fillBuffer:range:value:"),
              s_end = sel_registerName("endEncoding"), s_commit = sel_registerName("commit"), s_wait = sel_registerName("waitUntilCompleted");
    if (!queue || !buffer) {
        pthread_mutex_lock(&mu); usable = 0; pthread_mutex_unlock(&mu);
        objc_autoreleasePoolPop(pool0);
        return NULL;
    }
    for (;;) {
        pthread_mutex_lock(&mu);
        while (ns_since(atomic_load(&last_touch)) > 200000000ull) pthread_cond_wait(&cv, &mu);   /* no picture for 200 ms: rest */
        pthread_mutex_unlock(&mu);
        void *pool = objc_autoreleasePoolPush();
        id cb = ((id (*)(id, SEL))objc_msgSend)(queue, s_cb);
        id blit = cb ? ((id (*)(id, SEL))objc_msgSend)(cb, s_blit) : NULL;
        if (blit) {
            const struct range all = {0, 4096};
            ((void (*)(id, SEL, id, struct range, uint8_t))objc_msgSend)(blit, s_fill, buffer, all, (uint8_t)0);
            ((void (*)(id, SEL))objc_msgSend)(blit, s_end);
            ((void (*)(id, SEL))objc_msgSend)(cb, s_commit);
            /* Waiting for every job lets a busy graphics queue stretch the gaps (measured under a 60 Hz renderer: 430 jobs a
             * second instead of 800, no gain): wait only for every KEEP_WAIT_EVERY-th job, so that jobs cannot pile up. */
            if (atomic_fetch_add(&pulses, 1) % KEEP_WAIT_EVERY == KEEP_WAIT_EVERY - 1) ((void (*)(id, SEL))objc_msgSend)(cb, s_wait);
        }
        objc_autoreleasePoolPop(pool);
        usleep(KEEP_SLEEP_US);
    }
    return NULL;
}

void n48keep_touch(void) {
    atomic_store(&last_touch, mach_absolute_time());
    pthread_mutex_lock(&mu);
    if (!started && usable) {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        started = pthread_create(&t, &a, keep_thread, NULL) == 0;
        pthread_attr_destroy(&a);
    }
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

uint64_t n48keep_pulses(void) { return atomic_load(&pulses); }
