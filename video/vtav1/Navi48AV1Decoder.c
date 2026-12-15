// SPDX-License-Identifier: MIT
// VideoToolbox decoder plug-in for 'av01' and 'vp09' on the RX 9070 XT / 9060 XT (VCN 5.0) through the Navi48 kernel VCN
// service (AV1: kernel 0.1.91+, N48V_CODEC_AV1; VP9: kernel 0.0.939+ profile 0, 0.0.998+ profile 2, N48V_CODEC_VP9), built on
// our bridge (va-bridge: av1_stream.c / vp9_stream.c parse the stream, bridge.c talks to the kernel through native_iokit.c).
// One bundle, two CMClassImplementations entries: N48AV1_VTDecoder_CreateInstance (av01) and N48VP9_VTDecoder_CreateInstance
// (vp09); both make the same decoder object, which knows its codec.
//
// The plug-in object, the private CoreMedia / VideoToolbox SPI declarations and the threading of the decode queue
// (invalidate / finalize / output-callback reentrancy, async queue with bounded depth, canAcceptFormatDescription off the
// decode lock) are ported from ref-vcn (github.com/wh0ami7/vcn-video-decoders) vtav1/AV1VCNDecoder.c (decoders 0.3.5):
//   Copyright (c) 2026 DrogaBox (https://github.com/DrogaBox) and Izzy (https://github.com/wh0ami7)
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
//   documentation files (the "Software"), to deal in the Software without restriction ... (MIT License; the full text is in
//   LICENSES/vcn-video-decoders-MIT-LICENSE.txt).
// The VP9 class follows the structure of ref-vcn vtvp9/VP9VCNDecoder.c (decoders 0.3.5, same copyright and licence as above):
// vpcC refusal rules, a sample of hidden frames only hands back the last hidden picture, VTRating against AppleGVAVPXDecoder.
// What is ours: the session (bridge + kernel), the per-slot picture store for show_existing_frame, the refusal rules,
// the in-band size change of VP9 key frames.
//
// Errors: a stream the service does not decode is refused at StartSession (VideoToolbox then takes AV1DecoderSW); a kernel /
// bridge failure, or a frame the session cannot take, in the middle of a stream is kVTVideoDecoderMalfunctionErr and the
// decoder takes no more frames (canAcceptFormatDescription says no), so the host falls back; a frame naming a reference that
// was never decoded is kVTVideoDecoderReferenceMissingErr; corrupt data is kVTVideoDecoderBadDataErr.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurface.h>
#include <VideoToolbox/VideoToolbox.h>
#include <dispatch/dispatch.h>
#include <errno.h>
#include <os/log.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "bridge.h"
#include "native_iokit.h"
#include "surface_iokit.h"

// ---- private CoreMedia / VideoToolbox plug-in SPI (ref-vcn) -------------------------------------------------------------
typedef const void *CMBaseClassID;
typedef struct OpaqueCMBaseObject *CMBaseObjectRef;
typedef struct OpaqueVTVideoDecoder *VTVideoDecoderRef;
typedef struct OpaqueVTVideoDecoderSession *VTVideoDecoderSession;
typedef struct OpaqueVTVideoDecoderFrame *VTVideoDecoderFrame;

#pragma pack(push, 4)
typedef struct {
    uint32_t version;
    size_t derivedStorageSize;
    Boolean (*equal)(CMBaseObjectRef, CMBaseObjectRef);
    OSStatus (*invalidate)(CMBaseObjectRef);
    void (*finalize)(CMBaseObjectRef);
    CFStringRef (*copyDebugDescription)(CMBaseObjectRef);
    OSStatus (*copyProperty)(CMBaseObjectRef, CFStringRef, CFAllocatorRef, void *);
    OSStatus (*setProperty)(CMBaseObjectRef, CFStringRef, CFTypeRef);
    OSStatus (*notificationBarrier)(CMBaseObjectRef);
    const void *propertyHandlers;
} CMBaseClass;

typedef struct {
    uint32_t version;
    OSStatus (*startSession)(VTVideoDecoderRef, VTVideoDecoderSession, CMVideoFormatDescriptionRef);
    OSStatus (*decodeFrame)(VTVideoDecoderRef, VTVideoDecoderFrame, CMSampleBufferRef, VTDecodeFrameFlags, VTDecodeInfoFlags *);
    OSStatus (*copySupportedPropertyDictionary)(VTVideoDecoderRef, CFDictionaryRef *);
    OSStatus (*setProperties)(VTVideoDecoderRef, CFDictionaryRef);
    OSStatus (*copySerializableProperties)(VTVideoDecoderRef, CFAllocatorRef, CFDictionaryRef *);
    Boolean (*canAcceptFormatDescription)(VTVideoDecoderRef, CMFormatDescriptionRef);
    OSStatus (*finishDelayedFrames)(VTVideoDecoderRef);
    void *reserved[6];
} VTVideoDecoderClass;
#pragma pack(pop)

typedef struct {
    void *reserved;
    const CMBaseClass *baseClass;
    const VTVideoDecoderClass *decoderClass;
} VTVideoDecoderVTable;

extern OSStatus CMDerivedObjectCreate(CFAllocatorRef, const void *vtable, CMBaseClassID, CMBaseObjectRef *);
extern void *CMBaseObjectGetDerivedStorage(CMBaseObjectRef);
extern CMBaseClassID VTVideoDecoderGetClassID(void);
extern CMBaseObjectRef VTVideoDecoderGetCMBaseObject(VTVideoDecoderRef);
extern OSStatus VTDecoderSessionSetPixelBufferAttributes(VTVideoDecoderSession, CFDictionaryRef);
extern OSStatus VTDecoderSessionEmitDecodedFrame(VTVideoDecoderSession, VTVideoDecoderFrame, OSStatus, VTDecodeInfoFlags,
                                                 CVImageBufferRef);

#define NUM_SLOTS ((int)N48V_AV1_SLOTS)
_Static_assert(N48V_VP9_SLOTS <= N48V_AV1_SLOTS, "VP9 slots fit the picture store");
#define MAX_QUEUED 4              // frames that may wait in the queue (the kernel service runs one call at a time)
#define SLOT_WAIT_STEP_NS (50LL * 1000000LL) // 50 ms wait slice so teardown wakes blocked callers promptly
#define SLOT_WAIT_MAX_STEPS 100   // 5 s bounded wait if the decode queue stalls
#define CLOSE_WAIT_MAX_SEC 5      // 5 s bounded wait for active callers during session teardown
#define MAX_SAMPLE_BYTES (N48V_AV1_SIDE_OFFSET) // a temporal unit's tile data must fit the service's bitstream range
#define VP9_MAX_SAMPLE_BYTES (2u * N48V_MAX_BITSTREAM) // a superframe; each of its frames must fit N48V_MAX_BITSTREAM
#define VP9_REFUSED_RUN 8         // this many refused VP9 samples in a row: the session gives up (the host falls back)
#define kCodecVP9 ((FourCharCode)0x76703039) /* 'vp09' (kCMVideoCodecType_VP9 needs macOS 11 SDK names) */

// ---- test hook: a host test can hand the plug-in a fake kernel instead of IOKit (test builds only) ----------------------
#ifdef N48AV1_TEST
static struct n48_io g_test_io;
static int g_test_io_set;
__attribute__((visibility("default"))) void N48AV1_TestTransport(const struct n48_io *io) {
    if (io) { g_test_io = *io; g_test_io_set = 1; } else g_test_io_set = 0;
}
#endif
static struct n48_io transport(void) {
#ifdef N48AV1_TEST
    if (g_test_io_set) return g_test_io;
#endif
    return n48_iokit_transport();
}

// ---- decoder instance (ref-vcn's State, with our session) -------------------------------------------------------------
typedef struct {
    FourCharCode codec;               // kCMVideoCodecType_AV1 or 'vp09'
    VTVideoDecoderSession session;
    struct n48_bridge *bridge;      // NULL: no session
    uint32_t width, height;           // the pictures of the pool (VP9: changes with a key frame of another size)
    bool tenBit;
    bool fullRange;                   // VP9: '420f' / 'xf20' pictures
    bool keySeen;                     // VP9: a key frame has been decoded (before it, inter frames miss their references)
    unsigned refusedRun;              // VP9: refused samples in a row
    CVPixelBufferPoolRef pool;
    CVPixelBufferRef slot[NUM_SLOTS];  // the picture decoded into each session slot (for show_existing_frame)
    uint64_t slotFence[NUM_SLOTS];
    CFDictionaryRef attachments;      // the format's extensions, propagated onto every picture (colour, range)
    bool invalidated;
    pthread_mutex_t lock;             // held across a kernel call
    pthread_mutex_t meta;             // what canAcceptFormatDescription reads; never held across a kernel call
    CMVideoFormatDescriptionRef format;
    bool broken;
    bool closing;
    int callers;
    pthread_cond_t idle;
    dispatch_queue_t queue;
    dispatch_semaphore_t slots;
    int depth;
    int refs;
    unsigned decoded, shown, existing, errors;
} State;

typedef struct { State *state; } Storage;

static os_log_t av1_logger(void) {
    static os_log_t l;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ l = os_log_create("com.navi48.va", "av1"); });
    return l;
}
static os_log_t vp9_logger(void) {
    static os_log_t l;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ l = os_log_create("com.navi48.va", "vp9"); });
    return l;
}
static os_log_t logger(void) { return av1_logger(); }
static os_log_t slog(const State *s) { return s->codec == kCodecVP9 ? vp9_logger() : av1_logger(); }
static const char *cname(const State *s) { return s->codec == kCodecVP9 ? "VP9" : "AV1"; }

static void set_format(State *s, CMVideoFormatDescriptionRef fmt) {
    pthread_mutex_lock(&s->meta);
    CMVideoFormatDescriptionRef old = s->format;
    s->format = fmt ? (CMVideoFormatDescriptionRef)CFRetain(fmt) : NULL;
    s->broken = false;
    pthread_mutex_unlock(&s->meta);
    if (old) CFRelease(old);
}
// Releases all retained reference-slot pixel buffers; caller holds s->lock or is finalizing s.
static void release_slots(State *s) {
    for (int i = 0; i < NUM_SLOTS; i++) {
        if (s->slot[i]) CVPixelBufferRelease(s->slot[i]);
        s->slot[i] = NULL;
        s->slotFence[i] = 0;
    }
}
// Caller holds s->lock. Releases retained slot buffers immediately so a broken session
// does not pin up to NUM_SLOTS 4K10 surfaces until the host destroys the decoder.
static void set_broken(State *s) {
    pthread_mutex_lock(&s->meta);
    s->broken = true;
    pthread_mutex_unlock(&s->meta);
    release_slots(s);
}

// Ends the session; the caller holds s->lock or is the only one left using s.
static void end_session(State *s, const char *why) {
    set_format(s, NULL);
    release_slots(s);
    if (s->pool) { CVPixelBufferPoolRelease(s->pool); s->pool = NULL; }
    if (s->attachments) { CFRelease(s->attachments); s->attachments = NULL; }
    if (!s->bridge) return;
    n48_bridge_free(s->bridge);
    s->bridge = NULL;
    os_log(slog(s), "%{public}s session %ux%u ended (%{public}s): %u decoded, %u shown, %u show_existing, %u errors", cname(s),
           s->width, s->height, why, s->decoded, s->shown, s->existing, s->errors);
}

static State *state_retain(State *s) { __atomic_add_fetch(&s->refs, 1, __ATOMIC_RELAXED); return s; }
static void state_release(State *s) {
    if (__atomic_sub_fetch(&s->refs, 1, __ATOMIC_ACQ_REL)) return;
    end_session(s, "finalized");
    if (s->queue) dispatch_release(s->queue);
    if (s->slots) dispatch_release(s->slots);
    pthread_mutex_destroy(&s->lock);
    pthread_mutex_destroy(&s->meta);
    pthread_cond_destroy(&s->idle);
    free(s);
}
static State *state_of(VTVideoDecoderRef dec) {
    Storage *st = CMBaseObjectGetDerivedStorage(VTVideoDecoderGetCMBaseObject(dec));
    return __atomic_load_n(&st->state, __ATOMIC_ACQUIRE);
}
static State *state_enter(VTVideoDecoderRef dec) {
    State *s = state_of(dec);
    return s ? state_retain(s) : NULL;
}

// The decode queue is marked; the output callback runs on it, and a call made from inside the callback must not wait for it.
static char kQueueKey;
static bool on_queue(State *s) { return dispatch_get_specific(&kQueueKey) == s; }
static void drain(State *s) {
    if (!s->queue || on_queue(s)) return;
    do dispatch_sync(s->queue, ^{}); while (__atomic_load_n(&s->depth, __ATOMIC_RELAXED) > 0);
}
static bool enter_call(State *s, bool counted) {
    pthread_mutex_lock(&s->meta);
    const bool open = !s->closing;
    if (open && counted) s->callers++;
    pthread_mutex_unlock(&s->meta);
    return open;
}
static void leave_call(State *s) {
    pthread_mutex_lock(&s->meta);
    if (--s->callers == 0) pthread_cond_broadcast(&s->idle);
    pthread_mutex_unlock(&s->meta);
}
static bool is_closing(State *s) {
    pthread_mutex_lock(&s->meta);
    const bool c = s->closing;
    pthread_mutex_unlock(&s->meta);
    return c;
}
static void close_calls(State *s) {
    pthread_mutex_lock(&s->meta);
    s->closing = true;
    if (!on_queue(s) && s->callers > 0) {
        struct timespec ts;
        if (clock_gettime(CLOCK_REALTIME, &ts) == 0) {
            ts.tv_sec += CLOSE_WAIT_MAX_SEC;
            while (s->callers > 0) {
                const int rc = pthread_cond_timedwait(&s->idle, &s->meta, &ts);
                if (rc == ETIMEDOUT) {
                    os_log_error(slog(s), "%{public}s teardown timed out with %d active caller(s)", cname(s), s->callers);
                    break;
                }
            }
        } else {
            while (s->callers > 0) pthread_cond_wait(&s->idle, &s->meta);
        }
    }
    pthread_mutex_unlock(&s->meta);
}

static CFDataRef copy_atom(CMFormatDescriptionRef fmt, CFStringRef name) {
    CFDictionaryRef atoms = CMFormatDescriptionGetExtension(fmt, kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms);
    if (!atoms || CFGetTypeID(atoms) != CFDictionaryGetTypeID()) return NULL;
    CFTypeRef v = CFDictionaryGetValue(atoms, name);
    if (!v) return NULL;
    if (CFGetTypeID(v) == CFDataGetTypeID()) return CFRetain(v);
    if (CFGetTypeID(v) == CFArrayGetTypeID() && CFArrayGetCount(v) > 0) {
        CFTypeRef e = CFArrayGetValueAtIndex(v, 0);
        if (CFGetTypeID(e) == CFDataGetTypeID()) return CFRetain(e);
    }
    return NULL;
}
static CFDataRef copy_av1C(CMFormatDescriptionRef fmt) { return copy_atom(fmt, CFSTR("av1C")); }
/* VP Codec Configuration Record (vpcC box payload: version 1 = version + flags (4), profile, level, bitDepth(4) |
 * chromaSubsampling(3) | videoFullRangeFlag(1), ...; the old version 0 has bitDepth(4) | colorSpace(4), then
 * chromaSubsampling(4) | transferFunction(3) | videoFullRangeFlag(1)) */
static CFDataRef copy_vpcC(CMFormatDescriptionRef fmt) { return copy_atom(fmt, CFSTR("vpcC")); }
struct vpc { int valid, profile, depth, chroma, full; };
static struct vpc read_vpcC(CFDataRef d) {
    struct vpc v = {0, 0, 8, 1, 0};
    const CFIndex n = d ? CFDataGetLength(d) : 0;
    const uint8_t *c = d ? CFDataGetBytePtr(d) : NULL;
    if (n >= 7 && c[0] == 1) {
        v.valid = 1; v.profile = c[4]; v.depth = c[6] >> 4; v.chroma = (c[6] >> 1) & 7; v.full = c[6] & 1;
    } else if (n >= 8 && c[0] == 0) {
        v.valid = 1; v.profile = c[4]; v.depth = c[6] >> 4; v.chroma = c[7] >> 4; v.full = c[7] & 1;
    }
    return v;
}
static bool format_full_range(CMFormatDescriptionRef fmt) {
    CFTypeRef v = CMFormatDescriptionGetExtension(fmt, kCMFormatDescriptionExtension_FullRangeVideo);
    return v && CFGetTypeID(v) == CFBooleanGetTypeID() && CFBooleanGetValue(v);
}

// ---- CMBaseClass -----------------------------------------------------------------------------------------------------
static OSStatus base_invalidate(CMBaseObjectRef obj) {
    Storage *st = CMBaseObjectGetDerivedStorage(obj);
    State *s = __atomic_load_n(&st->state, __ATOMIC_ACQUIRE);
    if (!s) return noErr;
    state_retain(s);
    close_calls(s);
    drain(s);
    pthread_mutex_lock(&s->lock);
    __atomic_store_n(&s->invalidated, true, __ATOMIC_RELEASE);
    end_session(s, "invalidated");
    pthread_mutex_unlock(&s->lock);
    state_release(s);
    return noErr;
}
static void base_finalize(CMBaseObjectRef obj) {
    Storage *st = CMBaseObjectGetDerivedStorage(obj);
    State *s = __atomic_exchange_n(&st->state, NULL, __ATOMIC_ACQ_REL);
    if (!s) return;
    close_calls(s);
    drain(s);
    pthread_mutex_lock(&s->lock);
    __atomic_store_n(&s->invalidated, true, __ATOMIC_RELEASE);
    end_session(s, "finalized");
    pthread_mutex_unlock(&s->lock);
    state_release(s);
}
static CFStringRef base_copy_debug_description(CMBaseObjectRef obj) {
    Storage *st = CMBaseObjectGetDerivedStorage(obj);
    State *s = __atomic_load_n(&st->state, __ATOMIC_ACQUIRE);
    return CFStringCreateWithFormat(NULL, NULL, CFSTR("<Navi48 %s Decoder %p>"), s && s->codec == kCodecVP9 ? "VP9" : "AV1", obj);
}
static OSStatus base_copy_property(CMBaseObjectRef obj, CFStringRef key, CFAllocatorRef alloc, void *out) {
    (void)obj; (void)alloc;
    if (!key || !out) return kVTParameterErr;
    if (CFEqual(key, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder)) {
        *(CFTypeRef *)out = CFRetain(kCFBooleanTrue);
        return noErr;
    }
    return kVTPropertyNotSupportedErr;
}
static OSStatus base_set_property(CMBaseObjectRef obj, CFStringRef key, CFTypeRef value) {
    (void)obj; (void)key; (void)value;
    return kVTPropertyNotSupportedErr;
}

// ---- pictures ----------------------------------------------------------------------------------------------------------
static bool put_num(CFMutableDictionaryRef a, CFStringRef k, long long v) {
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberLongLongType, &v);
    if (!n) return false;
    CFDictionarySetValue(a, k, n);
    CFRelease(n);
    return true;
}
// NV12 ('420v') for 8-bit, P010 ('x420') for 10-bit ('420f' / 'xf20' for a full-range VP9 stream). Rows aligned to 256 bytes:
// a pitch of 128 samples (256 bytes for P010) is the layout the decoder writes into directly (va-bridge surface_target);
// anything else is copied out of the view.
static CFDictionaryRef copy_pixel_buffer_attributes_range(uint32_t w, uint32_t h, bool ten, bool full) {
    CFMutableDictionaryRef a = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFMutableDictionaryRef io = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!a || !io) {
        if (a) CFRelease(a);
        if (io) CFRelease(io);
        return NULL;
    }
    const OSType pf = ten ? (full ? kCVPixelFormatType_420YpCbCr10BiPlanarFullRange : kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange)
                          : (full ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    bool ok = put_num(a, kCVPixelBufferPixelFormatTypeKey, pf);
    ok = put_num(a, kCVPixelBufferWidthKey, w) && ok;
    ok = put_num(a, kCVPixelBufferHeightKey, h) && ok;
    ok = put_num(a, kCVPixelBufferBytesPerRowAlignmentKey, 256) && ok;
    /* the second plane align(h, 16) rows after the first, as AppleGVA's surfaces have it (the decoder's surface rule) */
    if (h & 15) ok = put_num(a, kCVPixelBufferExtendedPixelsBottomKey, (long long)(((h + 15u) & ~15u) - h)) && ok;
    CFDictionarySetValue(a, kCVPixelBufferIOSurfacePropertiesKey, io);
    CFDictionarySetValue(a, kCVPixelBufferMetalCompatibilityKey, kCFBooleanTrue);
    CFRelease(io);
    if (!ok) { CFRelease(a); return NULL; }
    return a;
}
static CFDictionaryRef copy_pixel_buffer_attributes(uint32_t w, uint32_t h, bool ten) {
    return copy_pixel_buffer_attributes_range(w, h, ten, false);
}
__attribute__((visibility("default"))) CFDictionaryRef N48AV1_CopyPixelBufferAttributes(uint32_t w, uint32_t h, bool ten) {
    return copy_pixel_buffer_attributes(w, h, ten);
}

// ---- VTVideoDecoderClass -------------------------------------------------------------------------------------------
// Publishes a started bridge session: pixel-buffer pool + attributes, the format canAcceptFormatDescription compares with.
// Takes b (frees it on failure).
static OSStatus install_session(State *s, VTVideoDecoderSession session, CMVideoFormatDescriptionRef fmt, struct n48_bridge *b,
                                uint32_t w, uint32_t h, bool ten, bool full) {
    CFDictionaryRef attrs = copy_pixel_buffer_attributes_range(w, h, ten, full);
    CVPixelBufferPoolRef pool = NULL;
    if (!attrs || CVPixelBufferPoolCreate(NULL, NULL, attrs, &pool) || !pool) {
        if (attrs) CFRelease(attrs);
        n48_bridge_free(b);
        return kVTAllocationFailedErr;
    }
    VTDecoderSessionSetPixelBufferAttributes(session, attrs);
    CFRelease(attrs);
    CFDictionaryRef ext = CMFormatDescriptionGetExtensions(fmt);
    pthread_mutex_lock(&s->lock);
    if (__atomic_load_n(&s->invalidated, __ATOMIC_RELAXED)) {
        pthread_mutex_unlock(&s->lock);
        CVPixelBufferPoolRelease(pool);
        n48_bridge_free(b);
        return kVTInvalidSessionErr;
    }
    end_session(s, "replaced by a new start");
    s->bridge = b;
    s->pool = pool;
    s->attachments = ext ? CFRetain(ext) : NULL;
    s->width = w;
    s->height = h;
    s->tenBit = ten;
    s->fullRange = full;
    s->keySeen = false;
    s->refusedRun = 0;
    s->decoded = s->shown = s->existing = s->errors = 0;
    set_format(s, fmt);
    pthread_mutex_unlock(&s->lock);
    os_log(slog(s), "%{public}s session %ux%u %{public}s started", cname(s), w, h,
           ten ? (full ? "10-bit P010 full range" : "10-bit P010") : (full ? "8-bit NV12 full range" : "8-bit NV12"));
    return noErr;
}

static OSStatus start_session_av1(State *s, VTVideoDecoderSession session, CMVideoFormatDescriptionRef fmt) {
    if (!fmt) return kVTParameterErr;
    const CMVideoDimensions dim = CMVideoFormatDescriptionGetDimensions(fmt);
    if (dim.width <= 0 || dim.height <= 0) return kVTVideoDecoderUnsupportedDataFormatErr;
    drain(s);
    pthread_mutex_lock(&s->lock);
    end_session(s, "replaced by a new start");
    s->session = session;
    pthread_mutex_unlock(&s->lock);

    struct n48_io io = transport();
    struct n48_bridge *b = n48_bridge_new(&io);
    if (!b) return kVTAllocationFailedErr;
    uint32_t w = (uint32_t)dim.width, h = (uint32_t)dim.height;
    bool ten = false;
    CFDataRef av1C = copy_av1C(fmt);
    if (av1C) {
        const CFIndex n = CFDataGetLength(av1C);
        const uint8_t *cfg = CFDataGetBytePtr(av1C);
        if (n >= 3) ten = (cfg[2] >> 6) & 1;
        const int kind = n48_bridge_av1_config(b, cfg, (size_t)n);
        CFRelease(av1C);
        if (kind == N48_AV1_UNSUPPORTED) {
            os_log(logger(), "AV1 stream not for the hardware decoder (av1C): software decoder");
            n48_bridge_free(b);
            return kVTVideoDecoderUnsupportedDataFormatErr;
        }
        if (kind != N48_AV1_END) os_log_error(logger(), "av1C not understood (%d): size from the format", kind);
        struct n48_av1_seq_info si;
        n48_av1_sequence(n48_bridge_av1(b), &si);
        if (si.valid) {
            /* every frame of a session has the sequence's maximum size (frames of another size are refused) */
            w = si.max_width; h = si.max_height; ten = si.bit_depth > 8;
            if (si.enable_superres) os_log(logger(), "sequence allows superres: frames that use it go to software");
        }
    }
    if (w < 16 || h < 16 || w > 4096 || h > 2304 || ((w | h) & 1)) {
        os_log(logger(), "AV1 %ux%u outside the service (16..4096 x 16..2304, even): software decoder", w, h);
        n48_bridge_free(b);
        return kVTVideoDecoderUnsupportedDataFormatErr;
    }
    /* "/private/tmp/n48av1-signbias": the message carries the spec's RefFrameSignBias (default 0, as radeonsi) */
    if (access("/private/tmp/n48av1-signbias", F_OK) == 0) n48_av1_set_sign_bias(n48_bridge_av1(b), 1);
    const int rc = n48_bridge_start_av1(b, w, h, ten);
    if (rc != N48_OK) {
        os_log(logger(), "AV1 session %ux%u %{public}s not made (%d): software decoder", w, h, ten ? "10-bit" : "8-bit", rc);
        n48_bridge_free(b);
        return rc == N48_UNSUPPORTED ? kVTVideoDecoderUnsupportedDataFormatErr : kVTVideoDecoderNotAvailableNowErr;
    }
    return install_session(s, session, fmt, b, w, h, ten, false);
}

static bool vp9_size_ok(uint32_t w, uint32_t h) { return w >= 16 && h >= 16 && w <= 4096 && h <= 2304 && !((w | h) & 1); }

// VP9: what vpcC says is checked here (profile 0 / 2, 8 / 10-bit, 4:2:0, size); anything else is refused so VideoToolbox
// takes another decoder. The kernel session is made now, so a kernel without VP9 (profile 2: before 0.0.998) refuses here too.
static OSStatus start_session_vp9(State *s, VTVideoDecoderSession session, CMVideoFormatDescriptionRef fmt) {
    if (!fmt) return kVTParameterErr;
    const CMVideoDimensions dim = CMVideoFormatDescriptionGetDimensions(fmt);
    if (dim.width <= 0 || dim.height <= 0) return kVTVideoDecoderUnsupportedDataFormatErr;
    drain(s);
    pthread_mutex_lock(&s->lock);
    end_session(s, "replaced by a new start");
    s->session = session;
    pthread_mutex_unlock(&s->lock);

    const uint32_t w = (uint32_t)dim.width, h = (uint32_t)dim.height;
    CFDataRef vpcC = copy_vpcC(fmt);
    const struct vpc v = read_vpcC(vpcC);
    if (vpcC) CFRelease(vpcC);
    if (v.valid && ((v.profile != 0 && v.profile != 2) || (v.depth != 8 && v.depth != 10) || v.chroma > 1 ||
                    (v.profile == 0) != (v.depth == 8))) {
        os_log(vp9_logger(), "VP9 profile %d, %d-bit, chroma %d (vpcC) not for the hardware decoder: software decoder", v.profile,
               v.depth, v.chroma);
        return kVTVideoDecoderUnsupportedDataFormatErr;
    }
    const bool ten = v.valid && v.depth == 10, full = (v.valid && v.full) || format_full_range(fmt);
    if (!v.valid) os_log(vp9_logger(), "no vpcC: 8-bit until a key frame says otherwise");
    if (!vp9_size_ok(w, h)) {
        os_log(vp9_logger(), "VP9 %ux%u outside the service (16..4096 x 16..2304, even): software decoder", w, h);
        return kVTVideoDecoderUnsupportedDataFormatErr;
    }
    struct n48_io io = transport();
    struct n48_bridge *b = n48_bridge_new(&io);
    if (!b) return kVTAllocationFailedErr;
    const int rc = n48_bridge_start_vp9(b, w, h, ten);
    if (rc != N48_OK) {
        os_log(vp9_logger(), "VP9 session %ux%u %{public}s not made (%d): software decoder", w, h, ten ? "10-bit" : "8-bit", rc);
        n48_bridge_free(b);
        return rc == N48_UNSUPPORTED ? kVTVideoDecoderUnsupportedDataFormatErr : kVTVideoDecoderNotAvailableNowErr;
    }
    return install_session(s, session, fmt, b, w, h, ten, full);
}

static OSStatus dec_start_session(VTVideoDecoderRef dec, VTVideoDecoderSession session, CMVideoFormatDescriptionRef fmt) {
    State *s = state_enter(dec);
    if (!s) return kVTInvalidSessionErr;
    const OSStatus r = s->codec == kCodecVP9 ? start_session_vp9(s, session, fmt) : start_session_av1(s, session, fmt);
    state_release(s);
    return r;
}

// One frame into a new pixel buffer. Returns noErr and *out (retained) or an error.
static OSStatus decode_one(State *s, CVPixelBufferRef *out, struct n48_av1_result *res) {
    *out = NULL;
    CVPixelBufferRef pb = NULL;
    if (CVPixelBufferPoolCreatePixelBuffer(NULL, s->pool, &pb) || !pb) return kVTAllocationFailedErr;
    IOSurfaceRef surface = CVPixelBufferGetIOSurface(pb);
    struct n48_nv12_view view;
    int rc = surface ? n48_surface_lock_view(surface, &view) : N48_ARGUMENT;
    if (rc != N48_OK) {
        CVPixelBufferRelease(pb);
        os_log_error(logger(), "picture surface not usable (%d)", rc);
        return kVTVideoDecoderMalfunctionErr;
    }
    rc = n48_bridge_decode_av1(s->bridge, &view, res);
    n48_surface_unlock(surface);
    if (rc != N48_OK) {
        CVPixelBufferRelease(pb);
        os_log_error(logger(), "AV1 decode failed (%d)", rc);
        return kVTVideoDecoderMalfunctionErr;
    }
    if (s->attachments) CVBufferSetAttachments(pb, s->attachments, kCVAttachmentMode_ShouldPropagate);
    *out = pb;
    return noErr;
}

// Decodes one sample (a temporal unit: AV1 in MP4 / WebM / Matroska) and emits its shown picture.
static void decode_and_emit_av1(State *s, VTVideoDecoderFrame frame, CMSampleBufferRef sbuf) {
    CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sbuf);
    const size_t len = bb ? CMBlockBufferGetDataLength(bb) : 0;
    OSStatus status = noErr;
    uint8_t *copy = NULL;
    char *ptr = NULL;
    if (!len || len > MAX_SAMPLE_BYTES) status = kVTVideoDecoderBadDataErr;
    else if (!(CMBlockBufferIsRangeContiguous(bb, 0, len) && !CMBlockBufferGetDataPointer(bb, 0, NULL, NULL, &ptr) && ptr)) {
        copy = malloc(len);
        if (!copy) status = kVTAllocationFailedErr;
        else if (CMBlockBufferCopyDataBytes(bb, 0, len, copy)) status = kVTVideoDecoderBadDataErr;
        ptr = (char *)copy;
    }
    pthread_mutex_lock(&s->lock);
    const bool invalidated = s->invalidated;
    CVPixelBufferRef out = NULL, hidden = NULL;
    if (!status && !s->bridge) status = kVTInvalidSessionErr;
    /* a session that failed or is closing takes no more samples, not even show_existing ones */
    pthread_mutex_lock(&s->meta);
    const bool broken = s->broken;
    const bool closing = s->closing;
    pthread_mutex_unlock(&s->meta);
    if (!status && (invalidated || closing)) status = kVTInvalidSessionErr;
    else if (!status && broken) status = kVTVideoDecoderMalfunctionErr;
    size_t pos = 0;
    while (!status) {
        struct n48_av1_info info;
        const int kind = n48_bridge_av1_next(s->bridge, (const uint8_t *)ptr, len, &pos, &info);
        if (kind == N48_AV1_END) break;
        if (kind == N48_AV1_SHOW) {
            if (info.slot >= (uint32_t)NUM_SLOTS || !s->slot[info.slot] || s->slotFence[info.slot] != info.fence) {
                status = kVTVideoDecoderReferenceMissingErr;
                break;
            }
            if (out) CVPixelBufferRelease(out);
            out = CVPixelBufferRetain(s->slot[info.slot]);
            s->existing++;
            continue;
        }
        if (kind != N48_AV1_DECODE) {
            os_log_error(logger(), "AV1 frame refused (%d: %{public}s)", kind, info.why ? info.why : "?");
            if (kind == N48_AV1_MISSING) status = kVTVideoDecoderReferenceMissingErr;
            else if (kind == N48_AV1_UNSUPPORTED) { status = kVTVideoDecoderMalfunctionErr; set_broken(s); } /* host: software */
            else status = kVTVideoDecoderBadDataErr;
            break;
        }
        CVPixelBufferRef pb = NULL;
        struct n48_av1_result res;
        status = decode_one(s, &pb, &res);
        if (status) { set_broken(s); break; }
        s->decoded++;
        if (res.slot < (uint32_t)NUM_SLOTS) {
            if (s->slot[res.slot]) CVPixelBufferRelease(s->slot[res.slot]);
            s->slot[res.slot] = CVPixelBufferRetain(pb);
            s->slotFence[res.slot] = res.fence;
        }
        if (res.show) {
            if (out) CVPixelBufferRelease(out);
            out = pb;
        } else {
            if (hidden) CVPixelBufferRelease(hidden);
            hidden = pb;
        }
    }
    /* pictures no reference name holds any more can never be shown again: let go of them (up to 9 x 25 MB at 4K 10-bit) */
    if (s->bridge) {
        const uint32_t named = n48_av1_named_slots(n48_bridge_av1(s->bridge));
        for (int i = 0; i < NUM_SLOTS; i++)
            if (s->slot[i] && !(named & (1u << i))) { CVPixelBufferRelease(s->slot[i]); s->slot[i] = NULL; }
    }
    /* A sample with only a hidden frame (a caller that sends frames one by one) hands back that frame's picture (ref-vcn). */
    if (!status && !out && hidden) { out = hidden; hidden = NULL; }
    if (hidden) CVPixelBufferRelease(hidden);
    if (status) { s->errors++; if (out) { CVPixelBufferRelease(out); out = NULL; } }
    else if (out) s->shown++;
    pthread_mutex_unlock(&s->lock);
    free(copy);
    if (!invalidated) VTDecoderSessionEmitDecodedFrame(s->session, frame, status, out ? 0 : kVTDecodeInfo_FrameDropped, out);
    if (out) CVPixelBufferRelease(out);
}

// ---- VP9 ----------------------------------------------------------------------------------------------------------
// The picture's memory as a view: the IOSurface (what the decoder can write into directly), else the pixel buffer's own
// planes (the bridge then copies the picture out of the session's view). *surface = the locked IOSurface, NULL = CV lock.
static int lock_picture(CVPixelBufferRef pb, struct n48_nv12_view *view, IOSurfaceRef *surface) {
    *surface = CVPixelBufferGetIOSurface(pb);
    if (*surface && n48_surface_lock_view(*surface, view) == N48_OK) return N48_OK;
    *surface = NULL;
    if (CVPixelBufferGetPlaneCount(pb) != 2 || CVPixelBufferLockBaseAddress(pb, 0)) return N48_ARGUMENT;
    const OSType pf = CVPixelBufferGetPixelFormatType(pb);
    const size_t sample = pf == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange || pf == kCVPixelFormatType_420YpCbCr10BiPlanarFullRange ? 2 : 1;
    const uintptr_t y = (uintptr_t)CVPixelBufferGetBaseAddressOfPlane(pb, 0), uv = (uintptr_t)CVPixelBufferGetBaseAddressOfPlane(pb, 1);
    const size_t yp = CVPixelBufferGetBytesPerRowOfPlane(pb, 0), uvp = CVPixelBufferGetBytesPerRowOfPlane(pb, 1);
    const size_t w = CVPixelBufferGetWidth(pb), h = CVPixelBufferGetHeight(pb);
    if (!y || !uv) { CVPixelBufferUnlockBaseAddress(pb, 0); return N48_ARGUMENT; }
    const uintptr_t base = y < uv ? y : uv;
    const uintptr_t yend = y + yp * h, uvend = uv + uvp * (h / 2), end = yend > uvend ? yend : uvend;
    *view = (struct n48_nv12_view){(uint8_t *)base, end - base, y - base, uv - base, yp, uvp, (uint32_t)(w * sample), (uint32_t)h};
    if (!n48_nv12_valid(view)) { CVPixelBufferUnlockBaseAddress(pb, 0); return N48_ARGUMENT; }
    return N48_OK;
}
static void unlock_picture(CVPixelBufferRef pb, IOSurfaceRef surface) {
    if (surface) n48_surface_unlock(surface);
    else CVPixelBufferUnlockBaseAddress(pb, 0);
}

// Prepares a candidate pixel-buffer pool for a VP9 key-frame size or bit-depth change without
// mutating session state yet; committed only after the key frame decodes cleanly. Caller holds s->lock.
static OSStatus vp9_prepare_pool(const State *s, uint32_t w, uint32_t h, bool ten,
                                 CVPixelBufferPoolRef *poolOut, CFDictionaryRef *attrsOut) {
    *poolOut = NULL;
    *attrsOut = NULL;
    CFDictionaryRef attrs = copy_pixel_buffer_attributes_range(w, h, ten, s->fullRange);
    CVPixelBufferPoolRef pool = NULL;
    if (!attrs || CVPixelBufferPoolCreate(NULL, NULL, attrs, &pool) || !pool) {
        if (attrs) CFRelease(attrs);
        return kVTAllocationFailedErr;
    }
    *poolOut = pool;
    *attrsOut = attrs;
    return noErr;
}
static void vp9_commit_resize(State *s, uint32_t w, uint32_t h, bool ten,
                              CVPixelBufferPoolRef pool, CFDictionaryRef attrs) {
    VTDecoderSessionSetPixelBufferAttributes(s->session, attrs);
    CFRelease(attrs);
    os_log(vp9_logger(), "VP9 key frame %ux%u %{public}s in a %ux%u %{public}s session: new pictures", w, h, ten ? "10-bit" : "8-bit",
           s->width, s->height, s->tenBit ? "10-bit" : "8-bit");
    release_slots(s);
    if (s->pool) CVPixelBufferPoolRelease(s->pool);
    s->pool = pool;
    s->width = w;
    s->height = h;
    s->tenBit = ten;
}

// One VP9 frame (not show_existing) into a new pixel buffer from `pool`. *rc = the bridge's answer.
static OSStatus vp9_decode_one(State *s, CVPixelBufferPoolRef pool, const uint8_t *fr, size_t bytes, CVPixelBufferRef *out,
                               struct n48_vp9_result *res, int *rc) {
    *out = NULL;
    *rc = N48_OK;
    CVPixelBufferRef pb = NULL;
    if (CVPixelBufferPoolCreatePixelBuffer(NULL, pool, &pb) || !pb) return kVTAllocationFailedErr;
    struct n48_nv12_view view;
    IOSurfaceRef surface = NULL;
    if (lock_picture(pb, &view, &surface) != N48_OK) {
        CVPixelBufferRelease(pb);
        os_log_error(vp9_logger(), "picture buffer not usable");
        return kVTVideoDecoderMalfunctionErr;
    }
    *rc = n48_bridge_decode_vp9(s->bridge, fr, bytes, &view, res);
    unlock_picture(pb, surface);
    if (*rc != N48_OK) { CVPixelBufferRelease(pb); return kVTVideoDecoderBadDataErr; }
    if (s->attachments) CVBufferSetAttachments(pb, s->attachments, kCVAttachmentMode_ShouldPropagate);
    *out = pb;
    return noErr;
}

// Decodes one sample (a WebM block / MP4 sample: one frame or a superframe of up to 8, typically a hidden alt-ref frame and a
// shown frame) and emits its shown picture. A show_existing_frame shows the picture stored for that reference (nothing is
// decoded). A sample of hidden frames only hands back the last hidden picture (ref-vcn: FFmpeg sends frames one by one).
static void decode_and_emit_vp9(State *s, VTVideoDecoderFrame frame, CMSampleBufferRef sbuf) {
    CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sbuf);
    const size_t len = bb ? CMBlockBufferGetDataLength(bb) : 0;
    OSStatus status = noErr;
    uint8_t *copy = NULL;
    char *ptr = NULL;
    if (!len || len > VP9_MAX_SAMPLE_BYTES) status = kVTVideoDecoderBadDataErr;
    else if (!(CMBlockBufferIsRangeContiguous(bb, 0, len) && !CMBlockBufferGetDataPointer(bb, 0, NULL, NULL, &ptr) && ptr)) {
        copy = malloc(len);
        if (!copy) status = kVTAllocationFailedErr;
        else if (CMBlockBufferCopyDataBytes(bb, 0, len, copy)) status = kVTVideoDecoderBadDataErr;
        ptr = (char *)copy;
    }
    pthread_mutex_lock(&s->lock);
    const bool invalidated = s->invalidated;
    CVPixelBufferRef out = NULL, hidden = NULL;
    if (!status && !s->bridge) status = kVTInvalidSessionErr;
    pthread_mutex_lock(&s->meta);
    const bool broken = s->broken;
    const bool closing = s->closing;
    pthread_mutex_unlock(&s->meta);
    if (!status && (invalidated || closing)) status = kVTInvalidSessionErr;
    else if (!status && broken) status = kVTVideoDecoderMalfunctionErr;
    uint32_t off[8], size[8];
    const unsigned frames = status ? 0 : n48_vp9_split((const uint8_t *)ptr, len, off, size);
    if (!status && !frames) status = kVTVideoDecoderBadDataErr;
    bool refused = false;
    for (unsigned i = 0; i < frames && !status; i++) {
        const uint8_t *fr = (const uint8_t *)ptr + off[i];
        const size_t bytes = size[i];
        struct n48_vp9_peek pk;
        if (!n48_vp9_peek(fr, bytes, &pk)) { status = kVTVideoDecoderBadDataErr; refused = true; break; }
        if (pk.unsupported || bytes > N48V_MAX_BITSTREAM) {
            os_log(vp9_logger(), "VP9 frame (profile %u, %zu bytes) not for the service: the session stops", pk.profile, bytes);
            status = kVTVideoDecoderMalfunctionErr;
            set_broken(s);
            break;
        }
        struct n48_vp9_result res;
        if (pk.show_existing) {
            const int rc = n48_bridge_decode_vp9(s->bridge, fr, bytes, NULL, &res);
            if (rc != N48_OK || res.slot >= (uint32_t)NUM_SLOTS || !s->slot[res.slot] || s->slotFence[res.slot] != res.fence) {
                status = kVTVideoDecoderReferenceMissingErr;
                refused = true;
                break;
            }
            if (out) CVPixelBufferRelease(out);
            out = CVPixelBufferRetain(s->slot[res.slot]);
            s->existing++;
            continue;
        }
        if (!pk.key && !pk.intra_only && !s->keySeen) { status = kVTVideoDecoderReferenceMissingErr; refused = true; break; }
        CVPixelBufferPoolRef resizePool = NULL;
        CFDictionaryRef resizeAttrs = NULL;
        if (pk.width && (pk.width != s->width || pk.height != s->height || pk.ten != s->tenBit)) {
            if (!pk.key || !vp9_size_ok(pk.width, pk.height)) {
                /* intra-only frames keep the session's size in the service; other sizes: no session */
                os_log(vp9_logger(), "VP9 %{public}s frame %ux%u in a %ux%u session: the session stops", pk.key ? "key" : "intra-only",
                       pk.width, pk.height, s->width, s->height);
                status = kVTVideoDecoderMalfunctionErr;
                set_broken(s);
                break;
            }
            if ((status = vp9_prepare_pool(s, pk.width, pk.height, pk.ten, &resizePool, &resizeAttrs))) { set_broken(s); break; }
        }
        CVPixelBufferRef pb = NULL;
        int rc = N48_OK;
        status = vp9_decode_one(s, resizePool ? resizePool : s->pool, fr, bytes, &pb, &res, &rc);
        if (status) {
            if (resizePool) CVPixelBufferPoolRelease(resizePool);
            if (resizeAttrs) CFRelease(resizeAttrs);
            if (rc == N48_UNSUPPORTED) {
                /* the parser refused the frame (corrupt, a reference it does not hold, reference scaling): nothing changed */
                os_log_error(vp9_logger(), "VP9 frame refused by the parser (key %u, %ux%u)", pk.key, pk.width, pk.height);
                status = s->keySeen ? kVTVideoDecoderBadDataErr : kVTVideoDecoderReferenceMissingErr;
                refused = true;
            } else {
                os_log_error(vp9_logger(), "VP9 decode failed (%d)", rc);
                status = kVTVideoDecoderMalfunctionErr;
                set_broken(s);
            }
            break;
        }
        if (resizePool) vp9_commit_resize(s, pk.width, pk.height, pk.ten, resizePool, resizeAttrs);
        s->decoded++;
        if (res.key) s->keySeen = true;
        if (res.slot < (uint32_t)NUM_SLOTS) {
            if (s->slot[res.slot]) CVPixelBufferRelease(s->slot[res.slot]);
            s->slot[res.slot] = CVPixelBufferRetain(pb);
            s->slotFence[res.slot] = res.fence;
        }
        if (res.show) {
            if (out) CVPixelBufferRelease(out);
            out = pb;
        } else {
            if (hidden) CVPixelBufferRelease(hidden);
            hidden = pb;
        }
    }
    /* pictures no reference name holds any more can never be shown again */
    if (s->bridge) {
        const uint32_t named = n48_vp9_named_slots(n48_bridge_vp9(s->bridge));
        for (int i = 0; i < NUM_SLOTS; i++)
            if (s->slot[i] && !(named & (1u << i))) { CVPixelBufferRelease(s->slot[i]); s->slot[i] = NULL; }
    }
    if (refused && ++s->refusedRun >= VP9_REFUSED_RUN && s->keySeen) {
        os_log(vp9_logger(), "VP9: %u samples refused in a row: the session stops", s->refusedRun);
        set_broken(s);
    }
    if (!status) s->refusedRun = 0;
    if (!status && !out && hidden) { out = hidden; hidden = NULL; }
    if (hidden) CVPixelBufferRelease(hidden);
    if (status) { s->errors++; if (out) { CVPixelBufferRelease(out); out = NULL; } }
    else if (out) s->shown++;
    pthread_mutex_unlock(&s->lock);
    free(copy);
    if (!invalidated) VTDecoderSessionEmitDecodedFrame(s->session, frame, status, out ? 0 : kVTDecodeInfo_FrameDropped, out);
    if (out) CVPixelBufferRelease(out);
}

static void decode_and_emit(State *s, VTVideoDecoderFrame frame, CMSampleBufferRef sbuf) {
    if (s->codec == kCodecVP9) decode_and_emit_vp9(s, frame, sbuf);
    else decode_and_emit_av1(s, frame, sbuf);
}

// VideoToolbox tracks every frame handed to decodeFrame until VTDecoderSessionEmitDecodedFrame is called,
// even when decodeFrame rejects it early; omitting the emit wedges VTDecompressionSessionWaitForAsynchronousFrames.
static OSStatus reject_frame(State *s, VTVideoDecoderFrame frame, OSStatus err) {
    if (frame && s->session && !__atomic_load_n(&s->invalidated, __ATOMIC_ACQUIRE))
        VTDecoderSessionEmitDecodedFrame(s->session, frame, err, kVTDecodeInfo_FrameDropped, NULL);
    return err;
}

static OSStatus decode_frame(State *s, VTVideoDecoderFrame frame, CMSampleBufferRef sbuf, VTDecodeFrameFlags flags,
                             VTDecodeInfoFlags *infoOut) {
    if (!sbuf) return reject_frame(s, frame, kVTParameterErr);
    const bool counted = !on_queue(s);
    if (!enter_call(s, counted)) return reject_frame(s, frame, kVTInvalidSessionErr);
    if (!(flags & kVTDecodeFrame_EnableAsynchronousDecompression)) {
        if (!counted) decode_and_emit(s, frame, sbuf);
        else dispatch_sync(s->queue, ^{ decode_and_emit(s, frame, sbuf); });
        if (counted) leave_call(s);
        return noErr;
    }
    if (counted) {
        bool acquired = false;
        for (int step = 0; step < SLOT_WAIT_MAX_STEPS; step++) {
            if (is_closing(s)) {
                reject_frame(s, frame, kVTInvalidSessionErr);
                leave_call(s);
                return kVTInvalidSessionErr;
            }
            if (dispatch_semaphore_wait(s->slots, dispatch_time(DISPATCH_TIME_NOW, SLOT_WAIT_STEP_NS)) == 0) {
                acquired = true;
                break;
            }
        }
        if (!acquired) {
            const OSStatus err = is_closing(s) ? kVTInvalidSessionErr : kVTVideoDecoderNotAvailableNowErr;
            reject_frame(s, frame, err);
            leave_call(s);
            return err;
        }
        if (is_closing(s)) {
            dispatch_semaphore_signal(s->slots);
            reject_frame(s, frame, kVTInvalidSessionErr);
            leave_call(s);
            return kVTInvalidSessionErr;
        }
    }
    CFRetain(sbuf);
    __atomic_add_fetch(&s->depth, 1, __ATOMIC_RELAXED);
    state_retain(s);
    dispatch_async(s->queue, ^{
        decode_and_emit(s, frame, sbuf);
        __atomic_sub_fetch(&s->depth, 1, __ATOMIC_RELAXED);
        CFRelease(sbuf);
        if (counted) dispatch_semaphore_signal(s->slots);
        state_release(s);
    });
    if (infoOut) *infoOut = kVTDecodeInfo_Asynchronous;
    if (counted) leave_call(s);
    return noErr;
}
static OSStatus dec_decode_frame(VTVideoDecoderRef dec, VTVideoDecoderFrame frame, CMSampleBufferRef sbuf, VTDecodeFrameFlags flags,
                                 VTDecodeInfoFlags *infoOut) {
    if (infoOut) *infoOut = 0;
    State *s = state_enter(dec);
    if (!s) return kVTInvalidSessionErr;
    const OSStatus r = decode_frame(s, frame, sbuf, flags, infoOut);
    state_release(s);
    return r;
}

static OSStatus dec_copy_supported_properties(VTVideoDecoderRef dec, CFDictionaryRef *out) {
    (void)dec;
    if (!out) return kVTParameterErr;
    *out = NULL;
    const void *k[] = {kVTPropertyTypeKey, kVTPropertyReadWriteStatusKey};
    const void *v[] = {kVTPropertyType_Boolean, kVTPropertyReadWriteStatus_ReadOnly};
    CFDictionaryRef hw = CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!hw) return kVTAllocationFailedErr;
    const void *keys[] = {kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder};
    const void *vals[] = {hw};
    *out = CFDictionaryCreate(NULL, keys, vals, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(hw);
    return *out ? noErr : kVTAllocationFailedErr;
}

static Boolean dec_can_accept_format(VTVideoDecoderRef dec, CMFormatDescriptionRef fmt) {
    State *s = state_of(dec);
    if (!s || !fmt) return false;
    pthread_mutex_lock(&s->meta);
    CMFormatDescriptionRef cur = s->format && !s->broken && !s->closing ? CFRetain(s->format) : NULL;
    pthread_mutex_unlock(&s->meta);
    if (!cur) return false;
    Boolean same = false;
    const CMVideoDimensions a = CMVideoFormatDescriptionGetDimensions(cur), b = CMVideoFormatDescriptionGetDimensions(fmt);
    if (CMFormatDescriptionGetMediaSubType(fmt) == CMFormatDescriptionGetMediaSubType(cur) && a.width == b.width && a.height == b.height) {
        /* the codec configuration record must be the same too (another profile / bit depth = a new decoder) */
        CFDataRef x = s->codec == kCodecVP9 ? copy_vpcC(cur) : copy_av1C(cur), y = s->codec == kCodecVP9 ? copy_vpcC(fmt) : copy_av1C(fmt);
        same = (!x && !y) || (x && y && CFEqual(x, y));
        if (x) CFRelease(x);
        if (y) CFRelease(y);
    }
    CFRelease(cur);
    return same;
}

static OSStatus dec_finish_delayed_frames(VTVideoDecoderRef dec) {
    State *s = state_enter(dec);
    if (!s) return noErr;
    drain(s); /* nothing is held back: every queued sample has been emitted when this returns */
    state_release(s);
    return noErr;
}

static const CMBaseClass kBaseClass = {
    .version = 1,
    .derivedStorageSize = sizeof(Storage),
    .invalidate = base_invalidate,
    .finalize = base_finalize,
    .copyDebugDescription = base_copy_debug_description,
    .copyProperty = base_copy_property,
    .setProperty = base_set_property,
};
static const VTVideoDecoderClass kDecoderClass = {
    .version = 3,
    .startSession = dec_start_session,
    .decodeFrame = dec_decode_frame,
    .copySupportedPropertyDictionary = dec_copy_supported_properties,
    .canAcceptFormatDescription = dec_can_accept_format,
    .finishDelayedFrames = dec_finish_delayed_frames,
};
static const VTVideoDecoderVTable kVTable = {NULL, &kBaseClass, &kDecoderClass};

static OSStatus create_instance(FourCharCode codec, CFAllocatorRef alloc, VTVideoDecoderRef *out) {
    CMBaseObjectRef obj = NULL;
    const OSStatus r = CMDerivedObjectCreate(alloc, &kVTable, VTVideoDecoderGetClassID(), &obj);
    if (r || !obj) return r ? r : kVTAllocationFailedErr;
    Storage *st = CMBaseObjectGetDerivedStorage(obj);
    memset(st, 0, sizeof *st);
    State *s = calloc(1, sizeof *s);
    if (!s) { CFRelease(obj); return kVTAllocationFailedErr; }
    s->refs = 1;
    s->codec = codec;
    pthread_mutex_init(&s->lock, NULL);
    pthread_mutex_init(&s->meta, NULL);
    pthread_cond_init(&s->idle, NULL);
    s->queue = dispatch_queue_create(codec == kCodecVP9 ? "com.navi48.vp9.decode" : "com.navi48.av1.decode",
                                     dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
    s->slots = dispatch_semaphore_create(MAX_QUEUED);
    if (!s->queue || !s->slots) {
        state_release(s);
        CFRelease(obj);
        return kVTAllocationFailedErr;
    }
    dispatch_queue_set_specific(s->queue, &kQueueKey, s, NULL);
    __atomic_store_n(&st->state, s, __ATOMIC_RELEASE);
    *out = (VTVideoDecoderRef)obj;
    return noErr;
}

__attribute__((visibility("default"))) OSStatus N48AV1_VTDecoder_CreateInstance(FourCharCode codec, CFAllocatorRef alloc,
                                                                                VTVideoDecoderRef *out) {
    if (!out) return kVTParameterErr;
    *out = NULL;
    if (codec != kCMVideoCodecType_AV1) return kVTCouldNotFindVideoDecoderErr;
    return create_instance(codec, alloc, out);
}
__attribute__((visibility("default"))) OSStatus N48VP9_VTDecoder_CreateInstance(FourCharCode codec, CFAllocatorRef alloc,
                                                                                VTVideoDecoderRef *out) {
    if (!out) return kVTParameterErr;
    *out = NULL;
    if (codec != kCodecVP9) return kVTCouldNotFindVideoDecoderErr;
    return create_instance(codec, alloc, out);
}
