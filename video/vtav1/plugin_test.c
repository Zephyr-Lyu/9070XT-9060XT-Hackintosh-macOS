/* Host tests of Navi48AV1Decoder.bundle (av01 + vp09 decoders), no GPU:
 *   plugin_test load <release bundle>           CFBundle load, Info.plist matching keys of both entries, factory symbols, an
 *                                               instance of each for its own codec only; nothing reaches IOKit.
 *   plugin_test vt <test bundle> file.ivf ...   the -test build (N48AV1_TEST) gets the fake kernel (va-bridge/tests/
 *                                               av1_fake_kernel.c), is registered in this process only
 *                                               (VTRegisterVideoDecoderWithInfo) and decodes each file through a real
 *                                               VTDecompressionSession (async, DecoderID = ours): every shown picture must be
 *                                               the one the stream shows (luma bytes = the fence the fake wrote), show_existing
 *                                               pictures included; then a refusal at StartSession (kernel without AV1) and a
 *                                               DECODE failing mid-stream (kVTVideoDecoderMalfunctionErr).
 *   plugin_test vp9 <test bundle> [-switch|-join|-refuse] file.ivf ...
 *                                               the vp09 decoder the same way (fake kernel; see test_vp9).
 *   plugin_test card <bundle> file.ivf          the vp09 decoder on the CARD (real kernel; run as a copy named av1card).
 *   plugin_test hw                              VTIsHardwareDecodeSupported(vp09 / av01) after the supplemental VP9 registration. */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <VideoToolbox/VideoToolbox.h>
#include <CommonCrypto/CommonDigest.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "av1_fake_kernel.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; if (fails < 30) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)
typedef OSStatus (*Factory)(FourCharCode, CFAllocatorRef, void **);

static CFBundleRef load(const char *path) {
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), true);
    CFBundleRef b = url ? CFBundleCreate(NULL, url) : NULL;
    if (url) CFRelease(url);
    if (!b || !CFBundleLoadExecutable(b)) { printf("FAIL: cannot load %s\n", path); exit(1); }
    return b;
}
static CFDictionaryRef impl_for(CFBundleRef b, CFStringRef codec) {
    CFArrayRef impls = CFBundleGetValueForInfoDictionaryKey(b, CFSTR("CMClassImplementations"));
    for (CFIndex i = 0; impls && i < CFArrayGetCount(impls); i++) {
        CFDictionaryRef impl = CFArrayGetValueAtIndex(impls, i);
        CFDictionaryRef match = CFDictionaryGetValue(impl, CFSTR("CMMatchingInfo"));
        if (match && CFEqual(CFDictionaryGetValue(match, CFSTR("VTCodecType")), codec)) return impl;
    }
    return NULL;
}
static CFDictionaryRef impl_of(CFBundleRef b) { return impl_for(b, CFSTR("av01")); }

static int test_load_vp9(CFBundleRef b) {
    CFArrayRef impls = CFBundleGetValueForInfoDictionaryKey(b, CFSTR("CMClassImplementations"));
    CHECK(impls && CFArrayGetCount(impls) == 2, "two CMClassImplementations entries (av01, vp09)");
    CFDictionaryRef impl = impl_for(b, CFSTR("vp09"));
    CFDictionaryRef match = impl ? CFDictionaryGetValue(impl, CFSTR("CMMatchingInfo")) : NULL;
    CFNumberRef rating = match ? CFDictionaryGetValue(match, CFSTR("VTRating")) : NULL;
    int r = 0;
    if (rating) CFNumberGetValue(rating, kCFNumberIntType, &r);
    /* AppleGVAVPXDecoder (vp09, hardware) declares no VTRating: any rating puts ours first (ref-vcn README, decoders 0.3.4) */
    CHECK(match && CFDictionaryGetValue(match, CFSTR("VTIsHardwareAccelerated")) == kCFBooleanTrue && r > 0, "vp09 matching info: hardware, VTRating");
    CHECK(impl && !CFEqual(CFDictionaryGetValue(impl, CFSTR("CMClassImplementationID")),
                           CFDictionaryGetValue(impl_of(b), CFSTR("CMClassImplementationID"))), "own implementation ID");
    CFStringRef fn = impl ? CFDictionaryGetValue(impl, CFSTR("CMFactoryFunction")) : NULL;
    Factory f = fn ? (Factory)CFBundleGetFunctionPointerForName(b, fn) : NULL;
    CHECK(f != NULL, "vp09 factory symbol");
    if (f) {
        void *obj = NULL;
        CHECK(f(kCMVideoCodecType_AV1, NULL, &obj) == kVTCouldNotFindVideoDecoderErr && !obj, "av01 refused by the VP9 factory");
        OSStatus st = f('vp09', NULL, &obj);
        CHECK(!st && obj, "vp09 instance (%d)", (int)st);
        if (obj) CFRelease(obj);
    }
    return r;
}

static int test_load(const char *path) {
    CFBundleRef b = load(path);
    CFDictionaryRef impl = impl_of(b);
    CHECK(impl != NULL, "an av01 CMClassImplementations entry");
    CFDictionaryRef match = impl ? CFDictionaryGetValue(impl, CFSTR("CMMatchingInfo")) : NULL;
    CFNumberRef rating = match ? CFDictionaryGetValue(match, CFSTR("VTRating")) : NULL;
    int r = 0;
    if (rating) CFNumberGetValue(rating, kCFNumberIntType, &r);
    CHECK(match && CFEqual(CFDictionaryGetValue(match, CFSTR("VTCodecType")), CFSTR("av01")) &&
          CFDictionaryGetValue(match, CFSTR("VTIsHardwareAccelerated")) == kCFBooleanTrue && r > 400,
          "matching info av01 / hardware / VTRating > 400 (AppleVideoDecoder's)");
    CFStringRef fn = impl ? CFDictionaryGetValue(impl, CFSTR("CMFactoryFunction")) : NULL;
    Factory f = fn ? (Factory)CFBundleGetFunctionPointerForName(b, fn) : NULL;
    CHECK(f != NULL, "factory symbol");
    CHECK(CFBundleGetFunctionPointerForName(b, CFSTR("N48AV1_TestTransport")) == NULL, "test hook in the release bundle");
    if (f) {
        void *obj = NULL;
        CHECK(f('vp09', NULL, &obj) == kVTCouldNotFindVideoDecoderErr && !obj, "vp09 refused");
        OSStatus st = f(kCMVideoCodecType_AV1, NULL, &obj);
        CHECK(!st && obj, "av01 instance (%d)", (int)st);
        if (obj) CFRelease(obj); /* finalize with no session */
    }
    const int r9 = test_load_vp9(b);
    printf("%s load %s: Info.plist matching (av01 VTRating %d, vp09 VTRating %d), factories, instance create / release\n",
           fails ? "FAIL" : "PASS", path, r, r9);
    return fails != 0;
}

/* ------------------------------------------------------------------ VT run */
struct ivf { uint8_t *d; size_t n, at; };
static int ivf_open(struct ivf *f, const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END); f->n = (size_t)ftell(fp); fseek(fp, 0, SEEK_SET);
    f->d = malloc(f->n);
    const int ok = f->d && fread(f->d, 1, f->n, fp) == f->n && f->n >= 32 && !memcmp(f->d, "DKIF", 4);
    fclose(fp);
    f->at = ok ? (size_t)(f->d[6] | f->d[7] << 8) : 0;
    return ok;
}
static const uint8_t *ivf_next(struct ivf *f, size_t *len) {
    if (f->at + 12 > f->n) return NULL;
    *len = (size_t)f->d[f->at] | (size_t)f->d[f->at + 1] << 8 | (size_t)f->d[f->at + 2] << 16 | (size_t)f->d[f->at + 3] << 24;
    f->at += 12;
    if (*len > f->n - f->at) return NULL;
    const uint8_t *p = f->d + f->at;
    f->at += *len;
    return p;
}
/* av1C (AV1-ISOBMFF 2.3) from the sequence header OBU of the first temporal unit */
static CFDataRef make_av1C(const uint8_t *tu, size_t n, const struct n48_av1_seq_info *si) {
    size_t o = 0;
    while (o < n) {
        const int type = (tu[o] >> 3) & 15, ext = (tu[o] >> 2) & 1, has = (tu[o] >> 1) & 1;
        size_t p = o + 1 + (size_t)ext, sz = 0;
        for (int i = 0, sh = 0; has && i < 8 && p < n; i++, sh += 7) { const uint8_t b = tu[p++]; sz |= (size_t)(b & 0x7f) << sh; if (!(b & 0x80)) break; }
        if (!has) sz = n - p;
        if (sz > n - p) return NULL;
        if (type == 1) {
            const uint8_t rec[4] = {0x81, (uint8_t)(si->profile << 5 | 8), (uint8_t)((si->bit_depth > 8) << 6 | si->subsampling_x << 3 | si->subsampling_y << 2), 0};
            CFMutableDataRef d = CFDataCreateMutable(NULL, 0);
            CFDataAppendBytes(d, rec, 4);
            CFDataAppendBytes(d, tu + o, (CFIndex)(p + sz - o));
            return d;
        }
        o = p + sz;
    }
    return NULL;
}

struct run { uint64_t expect[512]; unsigned n_expect, got, errors, malfunction, wrong; uint32_t w, h; OSType fmt; };
static void out_cb(void *refcon, void *frameRefcon, OSStatus st, VTDecodeInfoFlags flags, CVImageBufferRef img, CMTime pts, CMTime dur) {
    (void)flags; (void)dur; (void)pts;
    struct run *r = refcon;
    const long i = (long)frameRefcon;
    if (st || !img) {
        r->errors++;
        if (st == kVTVideoDecoderMalfunctionErr) r->malfunction++;
        return;
    }
    r->got++;
    CVPixelBufferLockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
    const uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(img, 0);
    const size_t ys = CVPixelBufferGetBytesPerRowOfPlane(img, 0), h = CVPixelBufferGetHeight(img);
    const uint8_t want = i >= 0 && (unsigned)i < r->n_expect ? (uint8_t)(r->expect[i] & 0xff) : 0;
    if (!y || y[0] != want || y[ys * (h - 1)] != want || CVPixelBufferGetWidth(img) != r->w || h != r->h ||
        CVPixelBufferGetPixelFormatType(img) != r->fmt) { r->wrong++; if (getenv("T_DEBUG")) printf("picture %ld: luma %u want %u (%zux%zu fmt %x)\n", i, y ? y[0] : 0, want, CVPixelBufferGetWidth(img), h, (unsigned)CVPixelBufferGetPixelFormatType(img)); }
    CVPixelBufferUnlockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
}

static void copy_kv(const void *k, const void *v, void *d) { CFDictionarySetValue(d, k, v); }
static void reg_codec(CFBundleRef b, FourCharCode codec, CFStringRef name) {
    CFDictionaryRef impl = impl_for(b, name);
    OSStatus (*vtreg)(FourCharCode, CFDictionaryRef, void *) = dlsym(RTLD_DEFAULT, "VTRegisterVideoDecoderWithInfo");
    void *factory = CFBundleGetFunctionPointerForName(b, CFDictionaryGetValue(impl, CFSTR("CMFactoryFunction")));
    CFMutableDictionaryRef info = CFDictionaryCreateMutableCopy(NULL, 0, impl);
    CFDictionaryApplyFunction(CFDictionaryGetValue(impl, CFSTR("CMMatchingInfo")), copy_kv, info);
    CFDictionarySetValue(info, CFSTR("IsHardwareAccelerated"), kCFBooleanTrue);
    CFDictionarySetValue(info, CFSTR("CodecName"), CFDictionaryGetValue(impl, CFSTR("CMClassImplementationName")));
    /* With the release plug-in installed in /System/Library/Video/Plug-Ins (same entries, VTRating 500), VideoToolbox orders by
     * VTRating and a tie goes to the system copy, which talks to the real kernel: the copy under test is then given 501 so the
     * checks run against it and the fake kernel. Nothing changes on a Mac without the plug-in installed. */
    if (access("/System/Library/Video/Plug-Ins/Navi48AV1Decoder.bundle", F_OK) == 0) {
        const int above = 501;
        CFNumberRef n = CFNumberCreate(NULL, kCFNumberIntType, &above);
        CFDictionarySetValue(info, CFSTR("VTRating"), n);
        CFRelease(n);
    }
    const OSStatus st = vtreg ? vtreg(codec, info, factory) : -1;
    CFRelease(info);
    if (st) { printf("FAIL: VTRegisterVideoDecoderWithInfo %d\n", (int)st); exit(1); }
}
static void reg(CFBundleRef b) { reg_codec(b, kCMVideoCodecType_AV1, CFSTR("av01")); }

/* plays one file; returns VTDecompressionSessionCreate's status */
static OSStatus vt_play(const char *path, struct run *r, int fail_at_tu_count) {
    struct ivf f;
    if (!ivf_open(&f, path)) { CHECK(0, "%s unreadable", path); return -1; }
    /* the expected picture of every temporal unit (the fence of the decode that wrote it), from our own parser */
    struct n48_av1 *v = n48_av1_new();
    size_t len;
    const uint8_t *tu, *first = NULL;
    size_t first_len = 0;
    r->n_expect = 0;
    while ((tu = ivf_next(&f, &len)) && r->n_expect < 512) {
        if (!first) { first = tu; first_len = len; }
        size_t pos = 0;
        struct n48_av1_info info;
        int kind;
        uint64_t shown = 0;
        while ((kind = n48_av1_next(v, tu, len, &pos, &info)) == N48_AV1_DECODE || kind == N48_AV1_SHOW) {
            n48_av1_commit(v);
            if (info.show_frame) shown = info.fence;
        }
        r->expect[r->n_expect++] = shown;
    }
    struct n48_av1_seq_info si;
    n48_av1_sequence(v, &si);
    n48_av1_free(v);
    r->w = si.max_width; r->h = si.max_height;
    r->fmt = si.bit_depth > 8 ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    CFDataRef av1C = make_av1C(first, first_len, &si);
    const void *ak[] = {CFSTR("av1C")}, *av[] = {av1C};
    CFDictionaryRef atoms = CFDictionaryCreate(NULL, ak, av, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const void *ek[] = {kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms}, *ev[] = {atoms};
    CFDictionaryRef ext = CFDictionaryCreate(NULL, ek, ev, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CMVideoFormatDescriptionRef fmt = NULL;
    CMVideoFormatDescriptionCreate(NULL, kCMVideoCodecType_AV1, (int32_t)si.max_width, (int32_t)si.max_height, ext, &fmt);
    CFRelease(ext); CFRelease(atoms); CFRelease(av1C);
    CFMutableDictionaryRef spec = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!getenv("T_NOHW")) CFDictionarySetValue(spec, kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder, kCFBooleanTrue);
    /* (a "DecoderID" key makes VideoToolbox find no decoder registered this way; ours is the only hardware av01 decoder
     * here, and the fake kernel's decode count proves it ran) */
    VTDecompressionOutputCallbackRecord cb = {out_cb, r};
    VTDecompressionSessionRef sess = NULL;
    const OSStatus st = VTDecompressionSessionCreate(NULL, fmt, spec, NULL, &cb, &sess);
    CFRelease(spec);
    if (st || !sess) { CFRelease(fmt); free(f.d); return st ? st : -1; }
    CFBooleanRef hw = NULL;
    VTSessionCopyProperty(sess, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, NULL, &hw);
    CHECK(hw == kCFBooleanTrue, "%s: UsingHardwareAcceleratedVideoDecoder", path);
    if (hw) CFRelease(hw);
    f.at = (size_t)(f.d[6] | f.d[7] << 8);
    long i = 0;
    while ((tu = ivf_next(&f, &len))) {
        CMBlockBufferRef bb = NULL;
        CMBlockBufferCreateWithMemoryBlock(NULL, (void *)tu, len, kCFAllocatorNull, NULL, 0, len, 0, &bb);
        CMSampleBufferRef sb = NULL;
        CMSampleTimingInfo ti = {CMTimeMake(1, 30), CMTimeMake(i, 30), kCMTimeInvalid};
        const size_t ss = len;
        CMSampleBufferCreateReady(NULL, bb, fmt, 1, 1, &ti, 1, &ss, &sb);
        VTDecodeInfoFlags info = 0;
        VTDecompressionSessionDecodeFrame(sess, sb, kVTDecodeFrame_EnableAsynchronousDecompression, (void *)i, &info);
        if (i % 7 == 3) VTDecompressionSessionFinishDelayedFrames(sess);
        CFRelease(sb); CFRelease(bb);
        i++;
        if (fail_at_tu_count && i >= fail_at_tu_count + 4) break;
    }
    VTDecompressionSessionWaitForAsynchronousFrames(sess);
    VTDecompressionSessionInvalidate(sess);
    CFRelease(sess);
    CFRelease(fmt);
    free(f.d);
    return 0;
}

/* ------------------------------------------------------------------ VP9 through VideoToolbox (fake kernel) */
#define VMAX 1024
static int g_full; /* -full: the vpcC record says full range (the plug-in then hands out '420f' / 'xf20' pictures) */
struct vrun {
    uint64_t expect[VMAX]; uint32_t ew[VMAX], eh[VMAX]; uint8_t eerr[VMAX], eten[VMAX];
    unsigned n, got, errors, malfunction, missing, wrong, unexpected_err;
};
static void vp9_cb(void *refcon, void *frameRefcon, OSStatus st, VTDecodeInfoFlags flags, CVImageBufferRef img, CMTime pts, CMTime dur) {
    (void)flags; (void)dur; (void)pts;
    struct vrun *r = refcon;
    const long i = (long)frameRefcon;
    if (i < 0 || (unsigned)i >= r->n) { r->wrong++; return; }
    if (st || !img) {
        r->errors++;
        if (st == kVTVideoDecoderMalfunctionErr) r->malfunction++;
        if (st == kVTVideoDecoderReferenceMissingErr) r->missing++;
        if (!r->eerr[i]) r->unexpected_err++;
        return;
    }
    r->got++;
    if (r->eerr[i]) { r->wrong++; return; }
    CVPixelBufferLockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
    const uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(img, 0);
    const size_t ys = CVPixelBufferGetBytesPerRowOfPlane(img, 0), h = CVPixelBufferGetHeight(img), w = CVPixelBufferGetWidth(img);
    const uint8_t want = (uint8_t)(r->expect[i] & 0xff);
    const OSType fmt = r->eten[i] ? (g_full ? kCVPixelFormatType_420YpCbCr10BiPlanarFullRange : kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange)
                                  : (g_full ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    if (!y || y[0] != want || y[ys * (h - 1)] != want || w != r->ew[i] || h != r->eh[i] || CVPixelBufferGetPixelFormatType(img) != fmt) {
        r->wrong++;
        if (getenv("T_DEBUG")) printf("picture %ld: luma %u want %u, %zux%zu want %ux%u, fmt %x\n", i, y ? y[0] : 0, want, w, h, r->ew[i], r->eh[i],
                                      (unsigned)CVPixelBufferGetPixelFormatType(img));
    }
    CVPixelBufferUnlockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
}

/* vpcC (VP Codec Configuration Record version 1) as WebKit / MP4 demuxers put it in the sample description extensions */
static CMVideoFormatDescriptionRef vp9_format(int32_t w, int32_t h, unsigned profile, int ten) {
    const uint8_t rec[12] = {1, 0, 0, 0, (uint8_t)profile, 31, (uint8_t)((ten ? 10 : 8) << 4 | (profile == 1 ? 3 : 1) << 1 | (g_full ? 1 : 0)), 1, 1, 1, 0, 0};
    CFDataRef vpcC = CFDataCreate(NULL, rec, sizeof rec);
    const void *ak[] = {CFSTR("vpcC")}, *av[] = {vpcC};
    CFDictionaryRef atoms = CFDictionaryCreate(NULL, ak, av, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const void *ek[] = {kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms}, *ev[] = {atoms};
    CFDictionaryRef ext = CFDictionaryCreate(NULL, ek, ev, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CMVideoFormatDescriptionRef fmt = NULL;
    CMVideoFormatDescriptionCreate(NULL, 'vp09', w, h, ext, &fmt);
    CFRelease(ext); CFRelease(atoms); CFRelease(vpcC);
    return fmt;
}

struct vopts {
    int fmt_switch;        /* a key frame of another size gets a new format description (YouTube: a new init segment) */
    unsigned start;        /* first sample fed (joining in the middle of a GOP) */
    int32_t force_w, force_h; /* format description size instead of the stream's */
    unsigned fail_at;      /* stop feeding fail_at + 4 samples in */
};
/* plays one VP9 IVF through VideoToolbox; returns VTDecompressionSessionCreate's status. *formats = format descriptions used. */
static OSStatus vp9_play(const char *path, struct vrun *r, const struct vopts *o, unsigned *formats) {
    struct ivf f;
    if (!ivf_open(&f, path)) { CHECK(0, "%s unreadable", path); return -1; }
    const uint8_t *smp[VMAX]; size_t sl[VMAX]; uint8_t newfmt[VMAX];
    unsigned ns = 0, skip = 0;
    size_t len;
    const uint8_t *p;
    while ((p = ivf_next(&f, &len)) && ns < VMAX) {
        if (skip++ < o->start) continue;
        smp[ns] = p; sl[ns] = len; ns++;
    }
    /* what VideoToolbox must hand back for every sample, from our own parser (the plug-in's bridge has the same one) */
    struct n48_vp9 *v = n48_vp9_new();
    uint32_t cw = 0, ch = 0; unsigned cprofile = 0; int cten = 0;
    struct n48_vp9_peek first = {0};
    for (unsigned j = 0; j < ns && !first.key; j++) n48_vp9_peek(smp[j], sl[j], &first); /* the format: the first key frame's */
    for (unsigned j = 0; j < ns; j++) {
        uint32_t off[8], sz[8];
        const unsigned nf = n48_vp9_split(smp[j], sl[j], off, sz);
        struct n48_vp9_peek pk;
        n48_vp9_peek(smp[j] + off[0], sz[0], &pk);
        newfmt[j] = 0;
        if (pk.key) {
            if (j && o->fmt_switch && (pk.width != cw || pk.height != ch)) { newfmt[j] = 1; n48_vp9_free(v); v = n48_vp9_new(); }
            cw = pk.width; ch = pk.height; cprofile = pk.profile; cten = pk.ten;
        }
        uint64_t shown = 0, hidden = 0; uint32_t w = 0, h = 0; int have = 0, err = !nf;
        for (unsigned k = 0; k < nf && !err; k++) {
            struct n48_vp9_info info; struct n48v_decode req;
            const int kind = n48_vp9_prepare(v, smp[j] + off[k], sz[k], &info, &req);
            if (kind == N48_VP9_BAD) { err = 1; break; }
            if (kind == N48_VP9_DECODE) n48_vp9_commit(v);
            if (info.show_frame) { shown = info.fence; have = 1; w = info.width; h = info.height; }
            else if (!have) { hidden = info.fence; w = info.width; h = info.height; }
        }
        r->expect[j] = have ? shown : hidden; r->ew[j] = w; r->eh[j] = h; r->eerr[j] = (uint8_t)err; r->eten[j] = (uint8_t)cten;
    }
    r->n = ns;
    n48_vp9_free(v);
    (void)cprofile;
    CMVideoFormatDescriptionRef fmt = vp9_format(o->force_w ? o->force_w : (int32_t)first.width, o->force_h ? o->force_h : (int32_t)first.height,
                                                 first.profile, first.ten);
    CFMutableDictionaryRef spec = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!getenv("T_NOHW")) CFDictionarySetValue(spec, kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder, kCFBooleanTrue);
    VTDecompressionOutputCallbackRecord cb = {vp9_cb, r};
    VTDecompressionSessionRef sess = NULL;
    const OSStatus st = VTDecompressionSessionCreate(NULL, fmt, spec, NULL, &cb, &sess);
    CFRelease(spec);
    *formats = 1;
    if (st || !sess) { CFRelease(fmt); free(f.d); return st ? st : -1; }
    for (unsigned j = 0; j < ns; j++) {
        if (newfmt[j]) {
            struct n48_vp9_peek pk;
            n48_vp9_peek(smp[j], sl[j], &pk);
            CFRelease(fmt);
            fmt = vp9_format((int32_t)pk.width, (int32_t)pk.height, pk.profile, pk.ten);
            (*formats)++;
            if (!VTDecompressionSessionCanAcceptFormatDescription(sess, fmt)) {
                /* what WebKit does when the decompression session cannot take the new format: a new session */
                VTDecompressionSessionWaitForAsynchronousFrames(sess);
                VTDecompressionSessionInvalidate(sess);
                CFRelease(sess);
                sess = NULL;
                CFMutableDictionaryRef sp = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
                if (!getenv("T_NOHW")) CFDictionarySetValue(sp, kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder, kCFBooleanTrue);
                const OSStatus s2 = VTDecompressionSessionCreate(NULL, fmt, sp, NULL, &cb, &sess);
                CFRelease(sp);
                if (s2 || !sess) { CHECK(0, "%s: new session for the new format (%d)", path, (int)s2); break; }
            } else CHECK(0, "%s: the session accepted a format of another size", path);
        }
        CMBlockBufferRef bb = NULL;
        CMBlockBufferCreateWithMemoryBlock(NULL, (void *)smp[j], sl[j], kCFAllocatorNull, NULL, 0, sl[j], 0, &bb);
        CMSampleBufferRef sb = NULL;
        CMSampleTimingInfo ti = {CMTimeMake(1, 30), CMTimeMake(j, 30), kCMTimeInvalid};
        const size_t ss = sl[j];
        CMSampleBufferCreateReady(NULL, bb, fmt, 1, 1, &ti, 1, &ss, &sb);
        VTDecodeInfoFlags info = 0;
        VTDecompressionSessionDecodeFrame(sess, sb, kVTDecodeFrame_EnableAsynchronousDecompression, (void *)(long)j, &info);
        if (j % 7 == 3) VTDecompressionSessionFinishDelayedFrames(sess);
        CFRelease(sb); CFRelease(bb);
        if (o->fail_at && j + 1 >= o->fail_at + 4) { r->n = j + 1; break; }
    }
    if (sess) {
        VTDecompressionSessionWaitForAsynchronousFrames(sess);
        VTDecompressionSessionInvalidate(sess);
        CFRelease(sess);
    }
    CFRelease(fmt);
    free(f.d);
    return 0;
}

static unsigned count_expected_errors(const struct vrun *r) { unsigned e = 0; for (unsigned i = 0; i < r->n; i++) e += r->eerr[i]; return e; }

/* plugin_test vp9 <test bundle> file.ivf ... [-switch file.ivf] [-refuse file.ivf] [-join file.ivf] [-full file.ivf] */
static int test_vp9(CFBundleRef b, int argc, char **argv) {
    void (*set_io)(const struct n48_io *) = CFBundleGetFunctionPointerForName(b, CFSTR("N48AV1_TestTransport"));
    if (!set_io) { printf("FAIL: no test hook (not a -test bundle)\n"); return 1; }
    /* Without this VideoToolbox refuses every vp09 decoder in the process (ref-vcn vtvp9test: it sets AllowAlternateDecoderSelection);
     * Safari and Chrome call it. */
    VTRegisterSupplementalVideoDecoderIfAvailable('vp09');
    reg_codec(b, 'vp09', CFSTR("vp09"));
    CHECK(VTIsHardwareDecodeSupported('vp09'), "VTIsHardwareDecodeSupported(vp09) = 0 with ours registered");
    printf("VTIsHardwareDecodeSupported(vp09) = %d with the plug-in's vp09 entry registered\n", (int)VTIsHardwareDecodeSupported('vp09'));
    const char *first = NULL;
    for (int a = 0; a < argc; a++) {
        const char *mode = "";
        if (argv[a][0] == '-') { mode = argv[a]; if (++a >= argc) break; }
        const char *path = argv[a];
        static struct vrun r;
        static int nth;
        if (!*mode && !first) first = path;
        if (!strcmp(mode, "-refuse")) {   /* the plug-in refuses at StartSession (VideoToolbox may then take another decoder) */
            struct fake *k = fake_new();
            struct n48_io io = fake_io(k);
            set_io(&io);
            memset(&r, 0, sizeof r);
            const struct vopts o = {0};
            unsigned fm;
            const OSStatus st = vp9_play(path, &r, &o, &fm);
            CHECK(!k->creates && !k->decodes, "%s: our decoder made a kernel session (%u creates)", path, k->creates);
            printf("%s refuse %s: no kernel session from our decoder (session status %d%s)\n", !k->creates ? "PASS" : "FAIL", path, (int)st,
                   st ? "" : ": another decoder took it");
            set_io(NULL); fake_free(k);
            continue;
        }
        const int sw = !strcmp(mode, "-switch");
        for (int pass = 0; pass < (sw ? 2 : 1); pass++) {
            struct fake *k = fake_new();
            k->surface = ++nth % 2 == 1;
            struct n48_io io = fake_io(k);
            set_io(&io);
            memset(&r, 0, sizeof r);
            struct vopts o = {0};
            o.fmt_switch = sw && pass == 1;
            if (!strcmp(mode, "-join")) o.start = 5;
            g_full = !strcmp(mode, "-full");
            unsigned fm = 0;
            const OSStatus st = vp9_play(path, &r, &o, &fm);
            const unsigned ee = count_expected_errors(&r);
            const int ok = !st && k->vp9_decodes && r.got + r.errors == r.n && r.errors == ee && !r.unexpected_err && !r.wrong &&
                           !r.malfunction && !k->bo_live && k->destroys == k->creates;
            if (k->surface) CHECK(k->surfaced == k->decodes, "%s: %u of %u decodes went into the surface", path, k->surfaced, k->decodes);
            CHECK(ok, "%s%s: session %d, %u of %u pictures, %u errors (%u expected, %u missing, %u malfunction), %u wrong, kernel %u decodes, "
                  "creates %u destroys %u, BOs %u", path, mode, (int)st, r.got, r.n, r.errors, ee, r.missing, r.malfunction, r.wrong,
                  k->vp9_decodes, k->creates, k->destroys, k->bo_live);
            printf("%s vp9 %s%s%s: %u pictures through VideoToolbox (%u refused as expected), %u kernel decodes (%u into the surface), "
                   "%u kernel sessions, %u format descriptions\n", ok ? "PASS" : "FAIL", path, *mode ? " " : "", sw ? (pass ? "format switch" : "in-band switch") : mode,
                   r.got, r.errors, k->vp9_decodes, k->surfaced, k->creates, fm);
            set_io(NULL); fake_free(k);
        }
    }
    g_full = 0;
    if (first) {
        {   /* odd size in the format description: refused at StartSession */
            struct fake *k = fake_new();
            struct n48_io io = fake_io(k);
            set_io(&io);
            static struct vrun r; memset(&r, 0, sizeof r);
            struct vopts o = {0}; o.force_w = 353; o.force_h = 289;
            unsigned fm;
            vp9_play(first, &r, &o, &fm);
            CHECK(!k->creates, "odd-size format: our decoder made a kernel session");
            set_io(NULL); fake_free(k);
        }
        {   /* the kernel refuses the CREATE (no session left): refused at StartSession, nothing decoded by ours */
            struct fake *k = fake_new();
            k->create_refuse = 1;
            struct n48_io io = fake_io(k);
            set_io(&io);
            static struct vrun r; memset(&r, 0, sizeof r);
            struct vopts o = {0};
            unsigned fm;
            vp9_play(first, &r, &o, &fm);
            CHECK(k->creates == 1 && !k->decodes, "CREATE refused: %u creates, %u decodes", k->creates, k->decodes);
            set_io(NULL); fake_free(k);
        }
        {   /* a DECODE failing mid-stream: kVTVideoDecoderMalfunctionErr, nothing more decoded */
            struct fake *k = fake_new();
            k->fail_decode_at = 4;
            struct n48_io io = fake_io(k);
            set_io(&io);
            static struct vrun r; memset(&r, 0, sizeof r);
            struct vopts o = {0}; o.fail_at = 4;
            unsigned fm;
            const OSStatus st = vp9_play(first, &r, &o, &fm);
            CHECK(!st && r.malfunction >= 1 && k->decodes == 4 && !r.wrong, "VP9 mid-stream failure: %u malfunction, %u errors, %u decodes, %u pictures, %u wrong",
                  r.malfunction, r.errors, k->decodes, r.got, r.wrong);
            set_io(NULL); fake_free(k);
        }
    }
    printf("%s: VP9 VideoToolbox runs, size switches, joins, StartSession refusals (vpcC, odd size, CREATE), mid-stream malfunction\n",
           fails ? "FAIL" : "PASS");
    return fails != 0;
}

/* ------------------------------------------------------------------ VP9 on the card (real kernel, no fake) */
/* plugin_test card <bundle> file.ivf: the bundle's vp09 decoder (the RELEASE bundle: its transport is the real Navi48 kernel service)
 * registered in this process, the file decoded through VideoToolbox (hardware required), one MD5 per picture VideoToolbox hands back,
 * of the picture as planar 4:2:0 (yuv420p / yuv420p10le), so it compares with FFmpeg's framemd5 (tools/cmp-vp9.sh with CARD=...).
 * The kernel service answers allow-listed process names only: this mode runs as a copy of plugin_test named av1card. */
struct cardrun { char md5[VMAX][33]; OSStatus st[VMAX]; uint8_t done[VMAX]; unsigned got, errors; char queue[96]; };
static void md5_pb(CVPixelBufferRef pb, char out[33]) {
    CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    const OSType pf = CVPixelBufferGetPixelFormatType(pb);
    const int ten = pf == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange || pf == kCVPixelFormatType_420YpCbCr10BiPlanarFullRange;
    const size_t w = CVPixelBufferGetWidth(pb), h = CVPixelBufferGetHeight(pb), bpp = ten ? 2 : 1;
    const uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(pb, 0), *uv = CVPixelBufferGetBaseAddressOfPlane(pb, 1);
    const size_t yp = CVPixelBufferGetBytesPerRowOfPlane(pb, 0), uvp = CVPixelBufferGetBytesPerRowOfPlane(pb, 1);
    CC_MD5_CTX c; CC_MD5_Init(&c);
    uint8_t *row = malloc(w * bpp);
    for (size_t r = 0; r < h; r++) {
        const uint8_t *s = y + r * yp;
        if (!ten) CC_MD5_Update(&c, s, (CC_LONG)w);
        else { for (size_t x = 0; x < w; x++) { const uint16_t v = (uint16_t)(s[2*x] | s[2*x+1] << 8) >> 6; row[2*x] = (uint8_t)v; row[2*x+1] = (uint8_t)(v >> 8); } CC_MD5_Update(&c, row, (CC_LONG)(w * 2)); }
    }
    const size_t cw = (w + 1) / 2, ch = (h + 1) / 2;
    for (int plane = 0; plane < 2; plane++)
        for (size_t r = 0; r < ch; r++) {
            const uint8_t *s = uv + r * uvp;
            for (size_t x = 0; x < cw; x++) {
                if (!ten) row[x] = s[2*x + plane];
                else { const uint16_t v = (uint16_t)(s[4*x + 2*plane] | s[4*x + 2*plane + 1] << 8) >> 6; row[2*x] = (uint8_t)v; row[2*x+1] = (uint8_t)(v >> 8); }
            }
            CC_MD5_Update(&c, row, (CC_LONG)(cw * bpp));
        }
    free(row);
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    unsigned char d[16]; CC_MD5_Final(d, &c);
    for (int i = 0; i < 16; i++) snprintf(out + 2*i, 3, "%02x", d[i]);
}
static void card_cb(void *refcon, void *frameRefcon, OSStatus st, VTDecodeInfoFlags flags, CVImageBufferRef img, CMTime pts, CMTime dur) {
    (void)flags; (void)dur; (void)pts;
    struct cardrun *r = refcon;
    const long i = (long)frameRefcon;
    if (i < 0 || i >= VMAX) return;
    r->done[i] = 1; r->st[i] = st;
    /* our decoder emits from its own decode queue ("com.navi48.vp9.decode"): which decoder VideoToolbox chose */
    if (!r->queue[0]) snprintf(r->queue, sizeof r->queue, "%s", dispatch_queue_get_label(DISPATCH_CURRENT_QUEUE_LABEL));
    if (st || !img) { r->errors++; if (!st) r->st[i] = -1; return; }
    r->got++;
    if (!getenv("N48_NOMD5")) md5_pb(img, r->md5[i]); /* (the MD5 runs on the decoder's queue: N48_NOMD5=1 for decode timing) */
}
static int test_card(CFBundleRef b, const char *path) {
    VTRegisterSupplementalVideoDecoderIfAvailable('vp09');
    /* N48_NOREG=1: do not register the bundle here (after the install: what VideoToolbox picks from /System/Library/Video/Plug-Ins) */
    if (!getenv("N48_NOREG")) reg_codec(b, 'vp09', CFSTR("vp09"));
    struct ivf f;
    if (!ivf_open(&f, path)) { fprintf(stderr, "%s unreadable\n", path); return 2; }
    const uint8_t *smp[VMAX]; size_t sl[VMAX]; unsigned ns = 0; size_t len; const uint8_t *p;
    while ((p = ivf_next(&f, &len)) && ns < VMAX) { smp[ns] = p; sl[ns] = len; ns++; }
    struct n48_vp9_peek first = {0};
    for (unsigned j = 0; j < ns && !first.key; j++) n48_vp9_peek(smp[j], sl[j], &first);
    CMVideoFormatDescriptionRef fmt = vp9_format((int32_t)first.width, (int32_t)first.height, first.profile, first.ten);
    CFMutableDictionaryRef spec = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(spec, kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder, kCFBooleanTrue);
    /* N48_DECODER_ID=<id>: ask for one decoder (ours registered here: com.navi48.videodecoder.vp9.vp09); default: VideoToolbox's choice */
    if (getenv("N48_DECODER_ID")) {
        CFStringRef id = CFStringCreateWithCString(NULL, getenv("N48_DECODER_ID"), kCFStringEncodingUTF8);
        CFDictionarySetValue(spec, CFSTR("DecoderID"), id);
        CFRelease(id);
    }
    static struct cardrun r;
    memset(&r, 0, sizeof r);
    VTDecompressionOutputCallbackRecord cb = {card_cb, &r};
    VTDecompressionSessionRef sess = NULL;
    const OSStatus st = VTDecompressionSessionCreate(NULL, fmt, spec, NULL, &cb, &sess);
    CFRelease(spec);
    {   /* which vp09 decoders VideoToolbox can choose from in this process */
        OSStatus (*list)(CFDictionaryRef, CFArrayRef *) = dlsym(RTLD_DEFAULT, "VTCopyVideoDecoderList");
        CFArrayRef l = NULL;
        if (list && !list(NULL, &l) && l) {
            for (CFIndex i = 0; i < CFArrayGetCount(l); i++) {
                CFDictionaryRef d = CFArrayGetValueAtIndex(l, i);
                CFNumberRef ct = CFDictionaryGetValue(d, CFSTR("CodecType"));
                int c = 0;
                if (ct) CFNumberGetValue(ct, kCFNumberIntType, &c);
                char id[200] = "";
                CFStringRef ids = CFDictionaryGetValue(d, CFSTR("DecoderID"));
                if (ids) CFStringGetCString(ids, id, sizeof id, kCFStringEncodingUTF8);
                if (c == 'vp09') fprintf(stderr, "vp09 decoder: %s\n", id);
            }
            CFRelease(l);
        }
    }
    fprintf(stderr, "VTIsHardwareDecodeSupported(vp09) = %d, session %ux%u %s: %d\n", (int)VTIsHardwareDecodeSupported('vp09'), first.width,
            first.height, first.ten ? "10-bit" : "8-bit", (int)st);
    if (st || !sess) { CFRelease(fmt); return 1; }
    CFBooleanRef hw = NULL;
    VTSessionCopyProperty(sess, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, NULL, &hw);
    const double t0 = (double)clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    for (unsigned j = 0; j < ns; j++) {
        CMBlockBufferRef bb = NULL;
        CMBlockBufferCreateWithMemoryBlock(NULL, (void *)smp[j], sl[j], kCFAllocatorNull, NULL, 0, sl[j], 0, &bb);
        CMSampleBufferRef sb = NULL;
        CMSampleTimingInfo ti = {CMTimeMake(1, 30), CMTimeMake(j, 30), kCMTimeInvalid};
        const size_t ss = sl[j];
        CMSampleBufferCreateReady(NULL, bb, fmt, 1, 1, &ti, 1, &ss, &sb);
        VTDecodeInfoFlags info = 0;
        VTDecompressionSessionDecodeFrame(sess, sb, kVTDecodeFrame_EnableAsynchronousDecompression, (void *)(long)j, &info);
        CFRelease(sb); CFRelease(bb);
    }
    VTDecompressionSessionWaitForAsynchronousFrames(sess);
    const double ms = ((double)clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0) / 1e6;
    VTDecompressionSessionInvalidate(sess);
    CFRelease(sess);
    CFRelease(fmt);
    unsigned shown = 0;
    for (unsigned j = 0; j < ns; j++) {
        if (r.done[j] && !r.st[j]) printf("%u %s\n", shown++, r.md5[j]);
        else printf("sample %u: %s %d\n", j, r.done[j] ? "error" : "no answer", (int)r.st[j]);
    }
    fprintf(stderr, "decoder queue %s\n", r.queue);
    fprintf(stderr, "samples %u, pictures %u, errors %u, hardware %d, %s, %.2f ms/sample through VideoToolbox\n", ns, r.got, r.errors,
            hw == kCFBooleanTrue, strstr(r.queue, "navi48") ? "OUR decoder" : "another decoder", ns ? ms / ns : 0);
    if (hw) CFRelease(hw);
    free(f.d);
    return r.got == ns && !r.errors ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc >= 3 && !strcmp(argv[1], "load")) return test_load(argv[2]);
    if (argc >= 4 && !strcmp(argv[1], "vp9")) return test_vp9(load(argv[2]), argc - 3, argv + 3);
    if (argc == 4 && !strcmp(argv[1], "card")) return test_card(load(argv[2]), argv[3]);
    if (argc == 2 && !strcmp(argv[1], "hw")) {   /* what a browser sees (after the install; any process name) */
        VTRegisterSupplementalVideoDecoderIfAvailable('vp09');
        printf("VTIsHardwareDecodeSupported: vp09 %d, av01 %d\n", (int)VTIsHardwareDecodeSupported('vp09'), (int)VTIsHardwareDecodeSupported('av01'));
        return 0;
    }
    if (argc < 4 || strcmp(argv[1], "vt")) { printf("usage: plugin_test load bundle | vt test-bundle file.ivf ... | vp9 test-bundle [-switch|-join|-refuse] file.ivf ...\n"); return 2; }
    CFBundleRef b = load(argv[2]);
    void (*set_io)(const struct n48_io *) = CFBundleGetFunctionPointerForName(b, CFSTR("N48AV1_TestTransport"));
    if (!set_io) { printf("FAIL: no test hook (not a -test bundle)\n"); return 1; }
    reg(b);
    for (int a = 3; a < argc; a++) {
        struct fake *k = fake_new();
        k->surface = a % 2 == 1; /* odd files: the kernel offers surface output */
        struct n48_io io = fake_io(k);
        set_io(&io);
        static struct run r;
        memset(&r, 0, sizeof r);
        const OSStatus st = vt_play(argv[a], &r, 0);
        if (k->surface) CHECK(k->surfaced == k->decodes, "%s: %u of %u decodes went into the surface", argv[a], k->surfaced, k->decodes);
        CHECK(!st && r.got == r.n_expect && !r.errors && !r.wrong && k->destroys == 1 && !k->bo_live,
              "%s: session %d, %u of %u pictures, %u errors, %u wrong, destroys %u, BOs %u", argv[a], (int)st, r.got, r.n_expect,
              r.errors, r.wrong, k->destroys, k->bo_live);
        printf("%s vt %s: %u pictures through VideoToolbox, %u kernel decodes (%u straight into the picture surface), every picture the stream shows\n",
               (!st && r.got == r.n_expect && !r.errors && !r.wrong) ? "PASS" : "FAIL", argv[a], r.got, k->decodes, k->surfaced);
        set_io(NULL);
        fake_free(k);
    }
    {   /* StartSession refused: kernel without AV1 -> no session (VideoToolbox would take the software decoder) */
        struct fake *k = fake_new();
        k->status_flags &= ~(uint32_t)N48V_FLAG_AV1;
        struct n48_io io = fake_io(k);
        set_io(&io);
        static struct run r;
        memset(&r, 0, sizeof r);
        const OSStatus st = vt_play(argv[3], &r, 0);
        /* our decoder must not make a session; VideoToolbox may then take another av01 decoder (the installed system copy of this
         * plug-in, which talks to the real kernel), so the session itself may still be made */
        CHECK(!k->creates && !k->decodes, "session made on a kernel without AV1 (%d)", (int)st);
        if (!st) printf("note: StartSession refused by ours, another av01 decoder took the session\n");
        set_io(NULL);
        fake_free(k);
    }
    {   /* a DECODE failing mid-stream: kVTVideoDecoderMalfunctionErr, nothing more decoded */
        struct fake *k = fake_new();
        k->fail_decode_at = 4;
        struct n48_io io = fake_io(k);
        set_io(&io);
        static struct run r;
        memset(&r, 0, sizeof r);
        const OSStatus st = vt_play(argv[3], &r, 4);
        CHECK(!st && r.malfunction >= 1 && k->decodes == 4 && !r.wrong, "mid-stream failure: %u malfunction, %u errors, %u decodes, %u pictures, %u wrong", r.malfunction, r.errors, k->decodes, r.got, r.wrong);
        set_io(NULL);
        fake_free(k);
    }
    printf("%s: VideoToolbox runs, StartSession refusal, mid-stream malfunction\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
