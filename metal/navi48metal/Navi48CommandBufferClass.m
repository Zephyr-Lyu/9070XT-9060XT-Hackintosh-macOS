//
//  Navi48CommandBufferClass.m — MTLCommandBuffer: encoders, commit, events, completion, present.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

@implementation N48CommandBuffer
// ---- Metal 152 (20 Nov 2026): an application's drawable is presented when its frame has been RENDERED, not when it was submitted ----
// -presentDrawable: of the framework's base class presents from a scheduled handler, and this bundle reports "scheduled" right after
// vkQueueSubmit. On Apple's drivers the kernel then holds the surface until the GPU has written it; here nothing does: WindowServer got the
// surface at once and composited whatever was in it. A frame that takes 10 - 15 ms of GPU time (Rise of the Tomb Raider at 3840x2160) was
// regularly shown half drawn: white or stale blocks, a torn picture, and the game's frame limiter saw presents that did not match frames.
// The three -presentDrawable: forms are recorded and fired on the completion queue, after the fence, before the completion handlers.
// WindowServer keeps the base class's behaviour. Off: /private/tmp/n48m-earlypresent (read once per process).
static BOOL n48pd_late(void) {
    static _Atomic int st; int v = atomic_load(&st);
    if (!v) { v = (n48_is_ws() || access("/private/tmp/n48m-earlypresent", F_OK) == 0) ? 2 : 1; atomic_store(&st, v); if (v == 1) N48LOG("Metal 152: drawables are presented when their command buffer has completed (/private/tmp/n48m-earlypresent turns it off)"); }
    return v == 1;
}
- (void)n48PdAdd:(id)d kind:(int)k time:(CFTimeInterval)t { [self n48Ser243]; @synchronized (self) { if (!_pdr) _pdr = [NSMutableArray array]; [_pdr addObject:@[ d, @(k), @(t) ]]; } }
- (void)presentDrawable:(id)d { if (!d || !n48pd_late()) { [super presentDrawable:d]; return; } [self n48PdAdd:d kind:0 time:0]; }
- (void)presentDrawable:(id)d atTime:(CFTimeInterval)t { if (!d || !n48pd_late()) { [super presentDrawable:d atTime:t]; return; } [self n48PdAdd:d kind:1 time:t]; }
- (void)presentDrawable:(id)d afterMinimumDuration:(CFTimeInterval)t { if (!d || !n48pd_late()) { [super presentDrawable:d afterMinimumDuration:t]; return; } [self n48PdAdd:d kind:2 time:t]; }
// Presents what was recorded. Called once per command buffer on every path that ends it (completed, failed to submit, timed out): a drawable
// that is never presented would never come back to its layer.
- (uint32_t)n48RwLeft { return _rwUsedUs >= 10000u ? 0u : 10000u - _rwUsedUs; }
- (void)n48RwCharge:(uint32_t)us { _rwUsedUs += us; }
- (void)n48PwClear { int n; IOSurfaceRef l[6]; @synchronized (self) { n = _nPw; memcpy(l, _pwS, sizeof l); _nPw = 0; } for (int i = 0; i < n; i++) { n48pw_add(l[i], -1); CFRelease(l[i]); } }
- (void)n48CanonNote:(id)t { if (!t) return; if (!_canon) _canon = [NSMutableArray array]; if ([_canon indexOfObjectIdenticalTo:t] == NSNotFound) [_canon addObject:t]; }
- (void)n48BkIn { BOOL add = NO; @synchronized (self) { if (!_bkIn) { _bkIn = YES; add = YES; } } if (add) n48bk_push(); }
- (void)n48PdFire {
    { BOOL was; @synchronized (self) { was = _bkIn; _bkIn = NO; } if (was) n48bk_pop(); }   // Off the GPU
    { dispatch_semaphore_t sw; @synchronized (self) { sw = _swSem; _swSem = nil; } if (sw) dispatch_semaphore_signal(sw); }
    [self n48PwClear];   // The GPU is finished with (or never got) this buffer's writes
    NSArray *a; @synchronized (self) { a = _pdr; _pdr = nil; }
    for (NSArray *e in a) {
        id d = e[0]; const int k = [e[1] intValue]; const CFTimeInterval t = [e[2] doubleValue];
        @try {
            if (k == 1 && [d respondsToSelector:@selector(presentAtTime:)]) [d presentAtTime:t];
            else if (k == 2 && [d respondsToSelector:@selector(presentAfterMinimumDuration:)]) [d presentAfterMinimumDuration:t];
            else [d present];
        } @catch (NSException *ex) { N48LOG("Metal 152: presenting a drawable raised %s", ex.name.UTF8String); }
    }
}
- (void)n48M77BeginEncoder { if (_m77Encoders<UINT64_MAX) _m77Encoders++; }
- (void)n48M77DidDispatch { _m77Dispatched=YES; }
- (BOOL)n48M77CPUIndirect { return n48m77_cpu_indirect(_m77Encoders,_m77Dispatched,0); }
- (BOOL)n48HeadBarrierDone { return _headBarrier; }
- (void)n48MarkHeadBarrier { _headBarrier = YES; }
- (BOOL)n48IOFirstTouch:(N48Texture *)t {
    if (!_iot) { _iot = [NSMutableArray array]; _iow = [NSMutableArray array]; }
    if ([_iot indexOfObjectIdenticalTo:t] != NSNotFound) return NO;
    [_iot addObject:t]; [self n48Retain:t];
    n48_led_latch();
    if ([t n48UCSurface]) {   // F3: from the first touch until the command buffer is finished with the GPU the surface is use-counted (n48UCRelease); a buffer-backed texture has no surface and no ledger entry
        // Never in a process of the OpenGL-on-Metal renderer. Its flushContext waits (IOSurfaceIsInUse -> a semaphore
        // signalled by its use-count-zero callback) for the target surface to be free BEFORE it commits the command buffer that draws into
        // it; our count, taken at the first touch of that still uncommitted buffer, made it wait for itself (card: OBS's graphics thread
        // parked for ever in GLDContextRec::flushContext; gone with the n48m-nousecount switch). The renderer does its own use-counting.
        (void)n48uc_take(&_uc, (atomic_load_explicit(&n48gl_live, memory_order_relaxed) || n48uc245_off()) ? N48UC_NONE : N48LED.ucMode, (void *)[t n48UCSurface], n48_uc_inc, NULL);
        n48_led_touch(t, 1); _ucLive = YES;
    }
    return YES;
}
- (n48ia_act)n48IOAlias:(N48Texture *)t need:(BOOL)need write:(BOOL)w {
    uint32_t sid = 0; uint64_t off = 0; [t n48AliasKey:&sid off:&off];
    return n48ia_touch(&_ia, sid, off, (uintptr_t)(__bridge void *)t, [t n48IOSLinear] ? 0 : 1, need ? 1 : 0, w ? 1 : 0);
}
- (N48Texture *)n48IOTex:(uintptr_t)key { for (N48Texture *x in _iot) if ((uintptr_t)(__bridge void *)x == key) return x; return nil; }
// -------------------------------------------------------------------------------------------------------
- (n48ia_act)n48IOAliasShadow:(N48Texture *)t need:(BOOL)need write:(BOOL)w {
    uint32_t sid = 0; uint64_t off = 0; [t n48AliasKey:&sid off:&off];
    return n48ia_touch(&_ia, sid, off, (uintptr_t)[t n48Shadow], 1, need ? 1 : 0, w ? 1 : 0);
}
- (BOOL)n48SHFlush:(uintptr_t)key endPass:(void (^)(void))endPass {
    N48Texture *x = nil;
    for (N48Texture *y in _iot) if ((uintptr_t)[y n48Shadow] == key) { x = y; break; }
    if (!x) return NO;
    if (endPass) endPass();
    n48sh_writeback(_vk, x);
    n48_full_barrier(_vk);
    NSMutableArray *drop = [NSMutableArray array];
    for (N48Texture *y in _iow) if ((uintptr_t)[y n48Shadow] == key) [drop addObject:y];
    for (N48Texture *y in drop) [_iow removeObjectIdenticalTo:y];
    [self n48SHSeed:(struct n48sh_e *)key seed:IOSurfaceGetSeed(((struct n48sh_e *)key)->owner)];
    return YES;
}
- (void)n48SHSeed:(struct n48sh_e *)e seed:(uint32_t)seed {
    for (int i = 0; i < _nShSeed; i++) if (_shSeedE[i] == e) { _shSeedV[i] = seed; return; }
    if (_nShSeed < 16) { _shSeedE[_nShSeed] = e; _shSeedV[_nShSeed] = seed; _nShSeed++; }   // more than 16 shadows in one buffer: the rest stay "not known equal" (the next reader uploads)
}
- (void)n48SHBump:(IOSurfaceRef)s {
    for (int i = 0; i < _nShBump; i++) if (_shBump[i] == s) return;
    if (_nShBump < 64) { _shBump[_nShBump++] = (IOSurfaceRef)CFRetain(s); return; }
    // More surfaces than the list holds (a browser frame writes many tiles): bump now as well, so no write goes unseen
    n48sh_bump(s); { static _Atomic int n; if (atomic_fetch_add(&n, 1) < 4) N48LOG("Metal 275: more than 64 surfaces to bump in one command buffer: surface %u bumped at commit", (unsigned)IOSurfaceGetID(s)); }
}
// ok = the GPU finished this buffer (VK_SUCCESS): the shadows it synchronised equal the pages at the noted seeds; GPU writes that bypassed a shadow bump the seed.
// Not ok (lost / never submitted): nothing is recorded. Called once (the counts go to zero).
- (void)n48SHComplete:(BOOL)ok {
    for (int i = 0; i < _nShSeed; i++) if (ok) n48sh_set_seed(_shSeedE[i], _shSeedV[i]);
    _nShSeed = 0;
    for (int i = 0; i < _nShBump; i++) { if (ok) n48sh_bump(_shBump[i]); CFRelease(_shBump[i]); }
    _nShBump = 0;
}
// Rows written: a render attachment that loads its contents starts EMPTY and its draws add their rows (n48SHRows); a Clear, or any write outside a render pass
// (blit, compute, an unknown path) makes it FULL. No entry at all = FULL. The end-of-buffer write-back copies only rows [y0, y1).
- (void)n48SHInRP:(BOOL)v { _shInRP = v; }
- (int)n48SHIdx:(struct n48sh_e *)e make:(BOOL)make {
    for (int i = 0; i < _nShR; i++) if (_shR[i].e == e) return i;
    if (!make || _nShR >= 16) return -1;
    _shR[_nShR].e = e; _shR[_nShR].y0 = (int32_t)e->h; _shR[_nShR].y1 = 0; _shR[_nShR].why = 0; return _nShR++;
}
- (void)n48SHWrite:(struct n48sh_e *)e need:(BOOL)need {
    const int i = [self n48SHIdx:e make:YES];
    if (i < 0) return;   // more than 16 shadows: no entry = the whole surface
    if (!_shInRP || !need) { _shR[i].y0 = 0; _shR[i].y1 = (int32_t)e->h; _shR[i].why |= !_shInRP ? 1u : 2u; }   // 1 = untracked write (compute / resolve / other), 2 = clear or whole overwrite
}
- (uint32_t)n48SHWhy:(struct n48sh_e *)e { const int i = [self n48SHIdx:e make:NO]; return i < 0 ? 4u : _shR[i].why; }
- (void)n48SHRows:(struct n48sh_e *)e y0:(int32_t)y0 y1:(int32_t)y1 {
    const int i = [self n48SHIdx:e make:YES];
    if (i < 0 || y1 <= y0) return;
    if (y0 < _shR[i].y0) _shR[i].y0 = y0 < 0 ? 0 : y0;
    if (y1 > _shR[i].y1) _shR[i].y1 = y1 > (int32_t)e->h ? (int32_t)e->h : y1;
}
- (BOOL)n48SHRange:(struct n48sh_e *)e y0:(int32_t *)y0 y1:(int32_t *)y1 {
    const int i = [self n48SHIdx:e make:NO];
    if (i < 0) { *y0 = 0; *y1 = (int32_t)e->h; return YES; }
    *y0 = _shR[i].y0; *y1 = _shR[i].y1; return *y1 > *y0;
}
- (void)n48IOUnwrite:(N48Texture *)t { [_iow removeObjectIdenticalTo:t]; }
// Before a twin buffer is synchronized to the CPU, the linear textures over it that this command buffer wrote are copied back to
// the buffer's video-memory copy NOW (their end-of-command-buffer write-back would come after the synchronize).
- (void)n48TwinFlush:(N48Buffer *)b {
    for (N48Texture *x in [_iow copy]) if ([x n48HostBuf] == b && [x n48IsIOS] && ![x n48Shadow]) { n48_ios_writeback(_vk, x); n48_full_barrier(_vk); [self n48IOUnwrite:x]; }
}
// A BUFFER AND THE LINEAR TEXTURE OVER IT, USED IN TURN INSIDE ONE COMMAND BUFFER. A linear texture over a buffer
// has its own image (path b): it was copied from the buffer at its first use in a command buffer and copied back at the END of the command
// buffer. Geekbench 7's RAW workload does, in one command buffer: correct_brightness writes buffer B; MPS (F13V / F13H, a separable
// 13-tap filter) reads B and writes A, both as TEXTURES; quantize reads A as a BUFFER. quantize read A's old bytes (the unfiltered,
// uncorrected picture): the result equalled quantize(raw) bit for bit and validation failed (lol-test/gbvis: RAW-Metal.png vs
// RAW-reference.png; lol-test/lintex cases 1, 3, 4). Now, before a buffer is bound to a kernel or used by a buffer blit:
//   - the linear textures over it that this command buffer wrote are copied back first (as -synchronizeResource already did);
//   - when the use may WRITE the buffer, the linear textures over it that this command buffer already uses are marked: their next use
//     copies the buffer into the image again (n48_ios_touch).
// Nothing happens for a buffer without a linear texture used in this command buffer. Kill file /private/tmp/n48m-nolin213 (read once).
static BOOL n48lin213_off(void) { static int v = -1; if (v < 0) v = access("/private/tmp/n48m-nolin213", F_OK) == 0 ? 1 : 0; return v == 1; }
- (BOOL)n48LinAny { return _iot.count != 0 && !n48lin213_off(); }
- (void)n48LinBufUse:(N48Buffer *)b written:(BOOL)wr {
    if (!b || !_iot.count || n48lin213_off()) return;
    BOOL any = NO;
    for (N48Texture *x in _iot) if ([x n48HostBuf] == b && [x n48IsIOS] && ![x n48Shadow]) { any = YES; break; }
    if (!any) return;
    const NSUInteger before = _iow.count;
    [self n48TwinFlush:b];
    if (_iow.count != before) { static _Atomic int told; if (atomic_fetch_add(&told, 1) < 4) N48LOG("Metal 213: a buffer bound after its linear texture was written in the same command buffer: the texture is copied back first (%lu texture(s))", (unsigned long)(before - _iow.count)); }
    if (wr) for (N48Texture *x in _iot) if ([x n48HostBuf] == b && [x n48IsIOS] && ![x n48Shadow] && ![x n48IOSLinear]) {
        if (!_lb213) _lb213 = [NSMutableArray array];
        if ([_lb213 indexOfObjectIdenticalTo:x] == NSNotFound) [_lb213 addObject:x];
    }
}
- (BOOL)n48LinStaleTake:(N48Texture *)t {
    if (!_lb213.count) return NO;
    const NSUInteger i = [_lb213 indexOfObjectIdenticalTo:t]; if (i == NSNotFound) return NO;
    [_lb213 removeObjectAtIndex:i];
    static _Atomic int told; if (atomic_fetch_add(&told, 1) < 4) N48LOG("Metal 213: a linear texture used after its buffer was written in the same command buffer: the buffer is copied into the texture again");
    return YES;
}   // P1: flushed (copied back) mid-command-buffer: the end-of-command-buffer write-back must not copy it again over a later writer
// F3: this command buffer is finished with the GPU (or never will be): give back every use count it took, once. Called from n48PoolDone (completed / lost / failed to submit) and -dealloc (never submitted; a 60 s hang).
- (void)n48UCRelease {
    if (!_ucLive) return;
    _ucLive = NO;
    n48uc_release(&_uc, n48_uc_dec, NULL);
    for (N48Texture *t in _iot) if ([t n48UCSurface]) n48_led_touch(t, -1);
}
- (uint64_t)n48TBegin { return _tBeg; }
- (BOOL)n48IsFrame { return _frame; }
- (void)n48IOWritten:(N48Texture *)t {
    t = [t n48Base];   // The write-back list holds roots only
    if ([_iow indexOfObjectIdenticalTo:t] == NSNotFound) [_iow addObject:t];
    if ([t n48IsIOS] && [t n48IOSRef]) _ncbw = n48cb_addsid(_cbw, _ncbw, N48CB_MAXW, IOSurfaceGetID([t n48IOSRef]));
    else if ([t n48DispImgOnly]) _ncbw = n48cb_addsid(_cbw, _ncbw, N48CB_MAXW, [t n48DispSid]);   // P6: the transaction correlation also sees protected display surfaces
}
- (void)n48CBRead:(N48Texture *)t { t = [t n48Base]; if (t && [t n48IsIOS] && [t n48IOSRef]) _ncbr = n48cb_addsid(_cbr, _ncbr, N48CB_MAXR, IOSurfaceGetID([t n48IOSRef])); }
// Apple's OpenGL layer runs in this process (its renderer is loaded). It paces itself (it waits for its own buffers and the swap);
// the backlog cap of Metal 161 / 176 made Euro Truck Simulator 2's thousands of tiny command buffers a frame wait in -commit (10 % of the main thread).
BOOL n48_is_gl_client(void) {
    static _Atomic int st; int s = atomic_load(&st);
    if (!s) { s = dlopen("/System/Library/Extensions/AppleMetalOpenGLRenderer.bundle/Contents/MacOS/AppleMetalOpenGLRenderer", RTLD_LAZY | RTLD_NOLOAD) ? 1 : 2; atomic_store(&st, s); if (s == 1) N48LOG("Metal 179: OpenGL client: no backlog cap in -commit"); }
    return s == 1;
}
// Stage 0b. -commit is stamped, logged, then handed to Metal's own implementation unchanged.
- (void)n48Ser243 { if (!_pser && N48P.on) { @synchronized (self) { if (!_pser) _pser = n48_fence_open(); } } }   // First use
- (void)commit {
    [self n48Ser243];
    _tcommit = n48_now();
    if (n48cbl_on()) {
        uint64_t tid = 0; pthread_threadid_np(NULL, &tid);
        char w[160], r[256]; n48cbl_sids(w, sizeof w, _cbw, _ncbw); n48cbl_sids(r, sizeof r, _cbr, _ncbr);
        pthread_mutex_lock(&N48CB.mu);
        n48cb_commit(&N48CB.trk, _cbid, (uint64_t)(uintptr_t)(__bridge void *)_nq, _tcommit, _cbw, _ncbw, _cbr, _ncbr);
        n48cbl_line_locked("C t=%llu cb=%llu q=%#llx tid=%llu w=%s r=%s", (unsigned long long)_tcommit, (unsigned long long)_cbid, (unsigned long long)(uintptr_t)(__bridge void *)_nq, (unsigned long long)tid, w, r);
        pthread_mutex_unlock(&N48CB.mu);
    }
    if (_iow.count && ![self n48Error] && n48pw_writer_on()) {   // From here until the end of this buffer its IOSurfaces carry "write pending"
        for (N48Texture *t in _iow) {
            IOSurfaceRef s = [t n48UCSurface]; if (!s) continue;
            BOOL have = NO, add = NO;
            @synchronized (self) { for (int i = 0; i < _nPw; i++) if (_pwS[i] == s) have = YES; if (!have && _nPw < 6) { _pwS[_nPw++] = (IOSurfaceRef)CFRetain(s); add = YES; } }
            if (add) n48pw_add(s, 1);
        }
    }
    if (_evSig.count && !_evWait.count && !_m77Encoders && !_iot.count && !_iow.count && !_encErr && !_pdr.count && n48so_on()) {   // A signal-only buffer
        static _Atomic uint64_t nso; const uint64_t k = atomic_fetch_add(&nso, 1) + 1;
        for (NSArray *w in _evSig) {
            n48so_add((__bridge void *)_nq, (__bridge void *)self, w[0], [w[1] unsignedLongLongValue]);
            if (k <= 5 || k % 5000 == 0) N48LOG("Metal 182: signal-only command buffer #%llu %p: event %p value %llu (queue %p)", (unsigned long long)k, (__bridge void *)self, (__bridge void *)w[0], [w[1] unsignedLongLongValue], (__bridge void *)_nq);
        }
    }
    if (_pser && n48res230_on()) {   // Every resource this buffer uses is busy until its fence serial completes
        // GLD preprocessing references thousands of ordinary buffers per commit.
        // Use exact class identity for these; keep subclass and texture handling.
        Class exact = _glRefs && N48DO.glPreprocess ? [N48Buffer class] : Nil;
        uint64_t fast = 0;
        for (id o in _refs) {
            if (exact && object_getClass(o) == exact) { [(N48Buffer *)o n48MarkBusy230:_pser]; fast++; }
            else if ([o isKindOfClass:[N48Buffer class]]) [(N48Buffer *)o n48MarkBusy230:_pser];
            else if ([o isKindOfClass:[N48Texture class]]) { [(N48Texture *)o n48MarkBusy230:_pser]; id pt = [(N48Texture *)o parentTexture]; if ([pt isKindOfClass:[N48Texture class]]) [(N48Texture *)pt n48MarkBusy230:_pser]; }
        }
        if (fast) atomic_fetch_add_explicit(&N48DO.busyBuffers, fast, memory_order_relaxed);
    }
    [super commit];
    if (n48bk_on() && !n48_is_gl_client()) n48bk_wait();   // Do not let this process run further ahead of the GPU than the cap (Metal 179: not for OpenGL)
}
// -commitAndWaitUntilSubmitted of an application's command buffer that wrote an IOSurface returns when the GPU has
// FINISHED it. This is the call Apple's OpenGL layer flushes with (sample of Unigine Heaven: CGLFlushDrawable -> glSwap_Exec /
// gldPresentFramebufferData -> GLDContextRec::flushContext -> -[_MTLCommandBuffer commitAndWaitUntilSubmitted]); right after it the layer
// swaps its window surface. On Apple's drivers "submitted" means the kernel knows the pending write and makes WindowServer's read wait
// for it; here WindowServer read the surface before the frame was in it and showed the picture that surface held two frames ago
// (a recording of Heaven, frames A B A A C: lol-test/../video/vana.py finds them). Metal 156 waited inside -commit, which this method
// calls BEFORE it submits: every wait ran out. Waiting after the base implementation has returned waits for a buffer that is on the GPU.
// At most 100 ms. Not for a buffer with a deferred -presentDrawable:. Off: /private/tmp/n48m-nosubmitwait.
// Metal 178b: the wait is only needed for the flush that ENDS a frame (Apple's OpenGL layer: gldPresentFramebufferData -> flushContext ->
// -commitAndWaitUntilSubmitted, then the swap). Euro Truck Simulator 2 also flushed ~800 times a second from glBufferSubData into its window
// surface (GLDContextRec::flushResource), and waiting ~0.8 ms for each of those cost most of the frame (10 FPS). The caller is found on the
// stack by the exported symbol's address; when the symbol cannot be found the wait stays as before. /private/tmp/n48m-submitwaitall = every flush.
#include <execinfo.h>
static BOOL n48_gl_present_caller(void) {
    static void *sym; static _Atomic int st;
    int s = atomic_load(&st);
    if (!s) {
        void *h = dlopen("/System/Library/Extensions/AppleMetalOpenGLRenderer.bundle/Contents/MacOS/AppleMetalOpenGLRenderer", RTLD_LAZY | RTLD_NOLOAD);
        sym = h ? dlsym(h, "gldPresentFramebufferData") : NULL;
        s = (sym && access("/private/tmp/n48m-submitwaitall", F_OK) != 0) ? 1 : 2; atomic_store(&st, s);
        N48LOG("Metal 178b: the Metal 160 wait %s", s == 1 ? "is only for the OpenGL present flush (gldPresentFramebufferData on the stack)" : "stays on every flush that wrote an IOSurface (present symbol not found or switch file)");
    }
    if (s == 2) return YES;
    void *fr[12]; const int n = backtrace(fr, 12);
    for (int i = 1; i < n && i < 6; i++) { const uintptr_t a = (uintptr_t)fr[i], b = (uintptr_t)sym; if (a > b && a - b < 0x6F4u) return YES; }   // Inside gldPresentFramebufferData itself (0x6F3 bytes on macOS 26.7; dladdr's nearest export also matched the internal functions after it)
    return NO;
}
- (void)commitAndWaitUntilSubmitted {
    static _Atomic int st; int v = atomic_load(&st);
    if (!v) { v = (n48_is_ws() || access("/private/tmp/n48m-nosubmitwait", F_OK) == 0) ? 2 : 1; atomic_store(&st, v); if (v == 1) N48LOG("Metal 160: -commitAndWaitUntilSubmitted of a command buffer that wrote an IOSurface waits for the GPU (/private/tmp/n48m-nosubmitwait turns it off)"); }
    dispatch_semaphore_t sw = nil;
    if (v == 1 && _iow.count && ![self n48Error]) {
        if (n48_gl_present_caller()) { @synchronized (self) { if (!_pdr.count) { sw = dispatch_semaphore_create(0); _swSem = sw; } } }
        else { static _Atomic uint64_t skip; const uint64_t k = atomic_fetch_add(&skip, 1) + 1; if (k <= 3 || k % 20000 == 0) N48LOG("Metal 178b: no wait for flush #%llu (not the present flush)", (unsigned long long)k); }
    }
    [super commitAndWaitUntilSubmitted];
    if (sw) {
        static _Atomic uint64_t n, lateN, us;
        const uint64_t t0 = n48_now();
        const long to = dispatch_semaphore_wait(sw, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC));
        const uint64_t elapsed = n48_now() - t0;
        atomic_fetch_add(&N48DO.glSubmitWaits, 1);
        atomic_fetch_add(&N48DO.glSubmitWaitNS, elapsed);
        const uint64_t d = elapsed / 1000ull, k = atomic_fetch_add(&n, 1) + 1; atomic_fetch_add(&us, d); if (to) atomic_fetch_add(&lateN, 1);
        if (k <= 6 || k % 2000 == 0) N48LOG("Metal 160: submit wait #%llu: %llu us%s (total %llu ms, %llu ran out)", (unsigned long long)k, (unsigned long long)d, to ? " RAN OUT" : "", (unsigned long long)(atomic_load(&us) / 1000ull), (unsigned long long)atomic_load(&lateN));
    }
}
// For an application's command buffer that WROTE an IOSurface and presents no drawable through -presentDrawable:,
// "scheduled" is reported when the GPU has FINISHED it, not right after the submission. Whoever shows that surface next (Apple's OpenGL
// layer swapping its window surface after waiting for "scheduled", a scheduled handler that presents, another process) acts on that
// notification, and on Apple's drivers the kernel then makes the reader wait for the pending write. Here nothing does: with the GPU busy
// WindowServer composited the surface BEFORE the frame was drawn into it and showed what it held three frames ago (Unigine Heaven: the
// picture jumped back and went on). Metal 156 waited inside -commit instead; the OpenGL layer does not submit that buffer until -commit
// has returned, so every wait ran into its 60 ms limit (smooth, but a few frames a second). Off: /private/tmp/n48m-earlyschedule.
- (BOOL)n48LateSchedule {
    static _Atomic int st; int v = atomic_load(&st);
    // OFF unless /private/tmp/n48m-lateschedule exists. Card: Heaven was fast again with it but still jumped back (the OpenGL layer does not wait for "scheduled"); the reader-side wait of Metal 158 replaces it.
    // ON by default in a Chromium GPU process (argument --type=gpu-process: Chrome, Edge, every Electron app).
    // Chromium hands its window surface to the browser process (and so to WindowServer) as soon as -waitUntilScheduled returns (ANGLE's
    // eglWaitUntilWorkScheduledANGLE, Dawn's WaitForCommandsToBeScheduled); on Apple's drivers the kernel then orders WindowServer's read
    // behind the pending write. Here nothing did: typed text and opened menus in Electron apps (Claude, 3 Dec 2026) vanished for a moment and
    // came back = WindowServer showed what the surface held a few frames earlier. The user: "Düzeldi" with the switch file. Off for Chromium:
    // /private/tmp/n48m-nolate244 (per process, at its first command buffer).
    if (!v) {
        BOOL chr = NO, wk = NO;
        if (!n48_is_ws()) {
            for (NSString *a in [[NSProcessInfo processInfo] arguments]) if ([a isEqualToString:@"--type=gpu-process"]) { chr = YES; break; }
            const char *pn = getprogname();
            if (pn && (strcmp(pn, "com.apple.WebKit.GPU") == 0 || strncmp(pn, "com.apple.WebKit.GPU.", 21) == 0)) wk = YES;
        }
        const BOOL autoLate = chr || wk;
        v = (!n48_is_ws() && (access("/private/tmp/n48m-lateschedule", F_OK) == 0 || (autoLate && access("/private/tmp/n48m-nolate244", F_OK) != 0))) ? 1 : 2; atomic_store(&st, v);
        if (v == 1) N48LOG("Metal 157/244: a command buffer that wrote an IOSurface is reported scheduled when the GPU has finished it (%s)", chr ? "Chromium GPU process" : wk ? "WebKit GPU process" : "switch file present");
    }
    if (v != 1 || !_iow.count) return NO;
    BOOL r; @synchronized (self) { r = _pdr.count == 0; }
    return r;
}
- (void)n48CBSubmit:(uint64_t)tq {
    if (!n48cbl_on()) return;
    n48cb_inv_t inv[N48CB_MAXINV]; uint64_t sq = 0, tid = 0; pthread_threadid_np(NULL, &tid);
    char w[160], r[256]; n48cbl_sids(w, sizeof w, _cbw, _ncbw); n48cbl_sids(r, sizeof r, _cbr, _ncbr);
    uint64_t t = n48_now(), q = (uint64_t)(uintptr_t)(__bridge void *)_nq;
    pthread_mutex_lock(&N48CB.mu);
    uint32_t n = n48cb_submit(&N48CB.trk, _cbid, q, t, _cbw, _ncbw, _cbr, _ncbr, inv, N48CB_MAXINV, &sq);
    n48cbl_line_locked("S t=%llu tq=%llu cb=%llu q=%#llx tid=%llu sub=%llu dseq=%llu cmt=%llu cls=%s disp=%u slot=%d w=%s r=%s inv=%u", (unsigned long long)t, (unsigned long long)tq, (unsigned long long)_cbid, (unsigned long long)q,
        (unsigned long long)tid, (unsigned long long)sq, (unsigned long long)_dseq, (unsigned long long)_tcommit, _cbcls ? n48df_cls_name[_cbcls - 1] : "-", _cbdsid, _dslot, w, r, n);
    for (uint32_t i = 0; i < n && i < N48CB_MAXINV && N48CB.inv_logged < N48_CBLOG_INV_LOGGED; i++) {
        N48CB.inv_logged++;
        n48cbl_line_locked("I t=%llu rd_cb=%llu rd_q=%#llx rd_sub=%llu sid=%u wr_cb=%llu wr_q=%#llx wr_commit=%llu", (unsigned long long)t, (unsigned long long)inv[i].reader_id, (unsigned long long)inv[i].reader_queue,
            (unsigned long long)inv[i].reader_sub, inv[i].sid, (unsigned long long)inv[i].writer_id, (unsigned long long)inv[i].writer_queue, (unsigned long long)inv[i].writer_commit);
        N48LOG("cblog: INVERSION #%llu: cb %llu (queue %#llx, submit #%llu) reads IOSurface %u whose writer cb %llu (queue %#llx, committed earlier) is not yet submitted", (unsigned long long)N48CB.inv_logged,
            (unsigned long long)inv[i].reader_id, (unsigned long long)inv[i].reader_queue, (unsigned long long)inv[i].reader_sub, inv[i].sid, (unsigned long long)inv[i].writer_id, (unsigned long long)inv[i].writer_queue);
    }
    pthread_mutex_unlock(&N48CB.mu);
}
- (void)n48CBDrop {
    if (!n48cbl_on()) return;
    pthread_mutex_lock(&N48CB.mu); n48cb_drop(&N48CB.trk, _cbid); n48cbl_line_locked("D t=%llu cb=%llu", (unsigned long long)n48_now(), (unsigned long long)_cbid); pthread_mutex_unlock(&N48CB.mu);
}
- (void)n48CBFence:(int)vkr {
    if (!n48cbl_on()) return;
    pthread_mutex_lock(&N48CB.mu); n48cbl_line_locked("F t=%llu cb=%llu q=%#llx vk=%d", (unsigned long long)n48_now(), (unsigned long long)_cbid, (unsigned long long)(uintptr_t)(__bridge void *)_nq, vkr); pthread_mutex_unlock(&N48CB.mu);
}
// native #12 P1: records HOW a display surface is written by this command buffer (OR-ed bits per surface; the pipeline names of every draw, deduplicated).
- (void)n48DispNote:(N48Texture *)t bits:(uint32_t)bits pso:(N48RenderPipelineState *)p {
    if (![t n48IsDisp]) return;
    int k = -1; for (int i = 0; i < _ndw; i++) if (_dw[i].t == t) { k = i; break; }
    if (k < 0) { if (_ndw >= 4) return; k = _ndw++; _dw[k].t = t; _dw[k].mask = 0; _dw[k].lastpso = NULL; _dw[k].fns[0] = 0; memset(&_dw[k].wr, 0, sizeof _dw[k].wr); }
    _dw[k].mask |= bits;
    if (bits & N48DF_W_CLEAR) n48df_dmg_set_full(&_dw[k].wr.all);   // a clear load wrote the whole surface (for D2 it counts only when a presentable draw follows in the same pass: see n48DispDraw)
    if (bits & (N48DF_W_BLIT | N48DF_W_COMPUTE)) { n48df_dmg_set_full(&_dw[k].wr.all); n48df_dmg_set_full(&_dw[k].wr.pres); }   // unknown extent: the whole surface
    if (p && _dw[k].lastpso != (__bridge const void *)p) {
        _dw[k].lastpso = (__bridge const void *)p;
        if (N48DO.on && atomic_load(&n48_dw_logged) >= 20) return;   // P5b: fns is only ever printed by the first 20 "scanout: display write" lines; nothing else reads it
        char one[140]; snprintf(one, sizeof one, "%s/%s ", [p n48VName], [p n48FName]);
        if (!strstr(_dw[k].fns, one) && strlen(_dw[k].fns) + strlen(one) < sizeof _dw[k].fns) strlcat(_dw[k].fns, one, sizeof _dw[k].fns);
    }
}
// native #12 D1: one draw on display surface t. `all` collects every draw (statistics); `pres` only the presentable ones (GPUPass, SkyLight composite; never ColorFill) plus, for the first such draw
// of a pass whose load action was Clear, the whole surface. The first presentable draw's first sampled IOSurface texture is the "source" (what GPUPass reads).
- (void)n48DispDraw:(N48Texture *)t bits:(uint32_t)bits rect:(n48df_rect_t)r w:(uint32_t)w h:(uint32_t)h clear:(BOOL)clr src:(N48Texture *)src vp:(MTLViewport)vp sc:(MTLScissorRect)sc {
    int k = -1; for (int i = 0; i < _ndw; i++) if (_dw[i].t == t) { k = i; break; }
    if (k < 0) return;
    n48df_wr_t *wr = &_dw[k].wr;
    n48df_dmg_add_draw(&wr->all, r, w, h);
    if (!wr->vp_set) { wr->vp_set = 1; wr->vp[0] = vp.originX; wr->vp[1] = vp.originY; wr->vp[2] = vp.width; wr->vp[3] = vp.height; wr->sc[0] = (int64_t)sc.x; wr->sc[1] = (int64_t)sc.y; wr->sc[2] = (int64_t)sc.width; wr->sc[3] = (int64_t)sc.height; }
    if (bits & (N48DF_W_DRAW_FINAL | N48DF_W_DRAW_COMP)) {
        n48df_dmg_add_draw(&wr->pres, r, w, h);
        if (clr) n48df_dmg_set_full(&wr->pres);
        if (!wr->src_kind && src && [src n48IOSRef]) {
            uint32_t a = IOSurfaceGetID([src n48IOSRef]), b = [t n48IOSRef] ? IOSurfaceGetID([t n48IOSRef]) : 0;
            wr->src_sid = a; wr->src_w = (uint32_t)src.width; wr->src_h = (uint32_t)src.height;
            wr->src_kind = a == b ? 3 : [src n48IsDisp] ? 2 : 1;
        }
    }
}
- (instancetype)initWithQueue:(id)q retainedReferences:(BOOL)r {
    self = [super initWithQueue:q retainedReferences:r];
    if (!self) return nil;
    _cbid = atomic_fetch_add(&n48cb_ids, 1) + 1; n48cbl_start();
    _glRefs = N48DO.glRefs && atomic_load_explicit(&n48gl_live, memory_order_relaxed);
    _dslot = -1; _nq = q; _rps = [NSMutableArray array]; _fbs = [NSMutableArray array]; _refs = [NSMutableArray array]; _pools = [NSMutableArray array];
    VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = [_nq pool],
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    pthread_mutex_t *plk_ = n48b_on() ? [_nq n48PoolLock] : &N48R.qlock;   // The pool has its own lock (the completion thread's -dealloc no longer queues behind submissions)
    VkResult vr = VK_SUCCESS;
    if (!(n48b_on() && (_vk = [_nq n48TakeCB]))) {   // A kept one first (vkBeginCommandBuffer below resets it: the pool has RESET_COMMAND_BUFFER_BIT)
        pthread_mutex_lock(plk_);
        vr = vkAllocateCommandBuffers(N48R.dev, &ai, &_vk);
        pthread_mutex_unlock(plk_);
    }
    if (vr != VK_SUCCESS) { N48LOG("vkAllocateCommandBuffers = %d", vr); return nil; }
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vr = vkBeginCommandBuffer(_vk, &bi);
    if (vr != VK_SUCCESS) { N48LOG("vkBeginCommandBuffer = %d", vr); return nil; }
    _tBeg = n48_now();
    // In WindowServer every command buffer starts with a full barrier (all earlier commands on the queue, all memory). A texture
    // already in the layout a pass wants gets no barrier from n48_tex_to, so a command buffer that SAMPLES a surface the previous one
    // RENDERED could start reading while the GPU still wrote it. RX 9060 XT tester (3 Dec 2026, rc6e): every on-screen frame is CoreDisplay's
    // final pass reading the working surface the composite command buffer drew ~0.25 ms before it was committed (GPU clock capped, each
    // command buffer ~3.8 ms): the glass strips drawn last at the top (menu bar, browser tab strip) went missing for one refresh.
    // Off (looked at once a second): /private/tmp/n48m-nohead239.
    if (n48_is_ws() && n48s_head239()) { n48_full_barrier(_vk); _headBarrier = YES; atomic_fetch_add(&n48s_head239_n, 1); }
    // The fence serial is taken at the command buffer's FIRST USE (an encoder, an event, a present, commit), not at
    // its creation. The pool reuses freed memory, descriptor pools and host imports only when every serial opened before the free has
    // closed, and a command buffer that is created and then left alone kept its serial open for as long as it lived. Dawn (WebGPU, and
    // Chromium's own Graphite compositor) keeps ONE not-yet-committed command buffer per device at all times; a WebGPU device that goes idle
    // therefore stopped all reuse in the browser's GPU process: every new command buffer made a new descriptor pool (88 KiB of CPU-visible
    // video memory, spilled to system memory), freed buffers and video-frame imports queued up, the session reached the kernel's 2 GiB
    // system-memory limit and its 4 GiB import limit within a minute, Dawn got "Buffer allocation failed" (BufferMTL.mm:127), the device
    // was lost and the browser fell back to software (public issue #2, reproduced in Edge 158 on the RX 9070 XT: fence
    // submitted/completed 253/17 with an idle WebGPU device). A command buffer that has encoded nothing references nothing, and a resource
    // freed before its first use cannot be encoded into it later, so the rule stays safe. Old rule: /private/tmp/n48m-noser243.
    if (N48P.on && !n48ser243_on()) _pser = n48_fence_open();   // P1: from here on nothing freed may be reused until this command buffer has completed (or is gone unsubmitted)
    N48LOGR("N48CommandBuffer %p: vk %p begun", (__bridge void *)self, (void *)_vk);
    return self;
}
- (void)dealloc {
    free(_rset); _rset = NULL;
    // Metal 51 BEGIN dealloc_lock: private M4 pool free cannot race deferred replay/finalization.
    NSRecursiveLock *m4PoolLock = n48_m4_pool_lock(_nq); [m4PoolLock lock];
    // Metal 51 END dealloc_lock
    [self n48DpRetainUnknown:VK_ERROR_UNKNOWN]; // native retention precedes releasing any command-buffer source/reference
    if (_nShBump || _nShSeed) [self n48SHComplete:NO];   // Never completed (or never submitted): record nothing, release the retained surfaces
    if (_nPw) { for (int i = 0; i < _nPw; i++) { n48pw_add(_pwS[i], -1); CFRelease(_pwS[i]); } _nPw = 0; }   // A committed buffer that never reached its end
    if (_bkIn) { _bkIn = NO; n48bk_pop(); }
    [self n48UCRelease]; n48uc_free(&_uc); n48ia_destroy(&_ia);   // build 16
    for (uint32_t j = 0; j < _noj; j++) free(_oj[j].o); free(_oj);   // build 18 (P2): bookkeeping of passes that never resolved
    if (N48R.ok) {
        if (_pser) {
            uint64_t ps = _pser; _pser = 0;
            if (!_fence || vkGetFenceStatus(N48R.dev, _fence) == VK_SUCCESS) n48_fence_close(ps);
            else n48_fence_timeout(ps);
        }
        const BOOL liveFence = _timedOut && _fence != VK_NULL_HANDLE && vkGetFenceStatus(N48R.dev, _fence) == VK_NOT_READY;
        if (!liveFence) {
            for (NSValue *v in _pools) { VkDescriptorPool dp_ = (VkDescriptorPool)v.pointerValue; if (!(!_timedOut && N48P.on && n48_dp_give(dp_))) vkDestroyDescriptorPool(N48R.dev, dp_, NULL); }   // P1: ON -> the pool goes to the fence-gated free list
            if (_qpools.count) {   // build 18 (P2); Metal 130: kept for the next command buffer when the GPU is certainly finished with them (fence signalled, or never submitted)
                BOOL idle_ = !_timedOut && (!_fence || vkGetFenceStatus(N48R.dev, _fence) == VK_SUCCESS);
                for (NSValue *v in _qpools) { VkQueryPool q_ = (VkQueryPool)v.pointerValue; if (!(idle_ && n48qp_give(q_))) vkDestroyQueryPool(N48R.dev, q_, NULL); }
            }
            for (NSValue *v in _fbs) vkDestroyFramebuffer(N48R.dev, (VkFramebuffer)v.pointerValue, NULL);
            for (NSValue *v in _rps) vkDestroyRenderPass(N48R.dev, (VkRenderPass)v.pointerValue, NULL);
        }
        if (_dslot >= 0) { int s = _dslot; _dslot = -1; n48s_complete(_dinst, s, VK_ERROR_UNKNOWN, 0, 0, NULL, 0, 0, _dpTicket, _dpAttempted ? N48DP_DONE_UNKNOWN : N48DP_DONE_NEVER_SUBMITTED); }   // never presented
        if (_fence && !_fbox && !liveFence) vkDestroyFence(N48R.dev, _fence, NULL);   // A batch's fence belongs to its N48FenceBox (destroyed with the last command buffer of the batch)
        if (_vk && _nq && !liveFence && !(n48b_on() && !_timedOut && (_gpuDone || !_fence) && [_nq n48GiveCB:_vk])) { pthread_mutex_t *plk_ = n48b_on() ? [_nq n48PoolLock] : &N48R.qlock; pthread_mutex_lock(plk_); VkCommandBuffer c = _vk; vkFreeCommandBuffers(N48R.dev, [_nq pool], 1, &c); pthread_mutex_unlock(plk_); }   // Kept when the GPU is done with it (or it never went there)
    }
    // Metal 51 BEGIN dealloc_unlock: nil for every legacy queue; no old GPU behavior changes.
    [m4PoolLock unlock];
    // Metal 51 END dealloc_unlock
}
N48_DNR(N48CommandBuffer)
// ---- gap census: events and MTLCommandBufferSPI protection options ----
// MTLEvent / MTLSharedEvent: -newEvent / -newSharedEvent return Metal's generic _MTLSharedEvent (CPU-side value + waiters), which works unchanged on this device.
// The GPU never touches the event: -encodeWaitForEvent:value: blocks this command buffer's SUBMISSION (queue thread, before vkQueueSubmit, in commit order) until the
// event reaches the value; -encodeSignalEvent:value: sets the value when the command buffer's GPU work has completed (completion thread, before the completed handlers).
// Granularity is the command buffer, not the position of the call inside it.
- (void)encodeSignalEvent:(id)e value:(uint64_t)v {
    [self n48Ser243];
    if (!_evSig) _evSig = [NSMutableArray array];
    [_evSig addObject:@[ e, @(v) ]]; [self n48Retain:e];
}
- (void)encodeWaitForEvent:(id)e value:(uint64_t)v { [self encodeWaitForEvent:e value:v timeout:60000]; }
- (void)encodeWaitForEvent:(id)e value:(uint64_t)v timeout:(uint32_t)ms {
    [self n48Ser243];
    // A wait that THIS buffer's own earlier -encodeSignalEvent: satisfies is GPU order inside the buffer, not a
    // wait before the submission. MoltenVK encodes vkCmdSetEvent / vkCmdWaitEvents of one Vulkan command buffer this way (Euro Truck
    // Simulator 2 entering the world: four new VkEvents a frame, set then waited in the same buffer). Waiting for them before vkQueueSubmit
    // waited for a signal that only this buffer's completion gives: the queue hung, then the buffer failed after 60 s (DEVICE_LOST in the
    // game). The latest earlier signal of the same event decides (a reset to a lower value does not satisfy); the wait becomes a full
    // barrier at this point of the recording. Same idea as NullMoth's driver (wait folded when the buffer itself promised the value).
    // Off: /private/tmp/n48m-noselfwait (latched per process).
    static _Atomic int selfOn; int so = atomic_load(&selfOn);
    if (!so) { so = access("/private/tmp/n48m-noselfwait", F_OK) == 0 ? 2 : 1; atomic_store(&selfOn, so); }
    if (so == 1 && e && _evSig.count) {
        NSArray *last = nil;
        for (NSArray *w in _evSig) if (w[0] == e) last = w;
        if (last && [last[1] unsignedLongLongValue] >= v) {
            n48_full_barrier(_vk);
            static _Atomic uint64_t nself; const uint64_t k = atomic_fetch_add(&nself, 1) + 1;
            if (k <= 5 || k % 5000 == 0) N48LOG("Metal 183: wait #%llu for value %llu on event %p is satisfied by this buffer's own earlier signal (%llu): barrier, no CPU wait", (unsigned long long)k, (unsigned long long)v, (__bridge void *)e, [last[1] unsignedLongLongValue]);
            return;
        }
    }
    if (n48if_on()) n48_full_barrier(_vk);   // The place where a GPU-ordered wait takes effect
    if (!_evWait) _evWait = [NSMutableArray array];
    [_evWait addObject:@[ e, @(v), @(ms) ]]; [self n48Retain:e];
}
- (void)n48IFRegister { for (NSArray *w in _evSig) n48if_add((__bridge void *)self, w[0], [w[1] unsignedLongLongValue]); }
- (BOOL)n48WaitEvents:(NSError **)err {
    for (NSArray *w in _evWait) {
        id e = w[0]; uint64_t v = [w[1] unsignedLongLongValue]; uint32_t ms = [w[2] unsignedIntValue];
        if (![e respondsToSelector:@selector(waitUntilSignaledValue:timeoutMS:)]) { if (err) *err = n48_err(56, @"encodeWaitForEvent: the event cannot be waited on from the CPU"); return NO; }
        if (n48if_on() && [(id<MTLSharedEvent>)e signaledValue] < v && n48if_has(e, v)) {   // The signal is already on the GPU, earlier in queue order
            static _Atomic uint64_t ngpu; const uint64_t k = atomic_fetch_add(&ngpu, 1) + 1;
            if (k <= 5 || k % 10000 == 0) N48LOG("Metal 184: wait #%llu for value %llu left to the GPU (its signal is already submitted)", (unsigned long long)k, (unsigned long long)v);
            continue;
        }
        uint64_t t0 = n48_now();
        BOOL ok;
        if (!n48so_on()) ok = [(id<MTLSharedEvent>)e waitUntilSignaledValue:v timeoutMS:ms];
        else {   // In slices; between them a promise of a later signal-only buffer of this queue may release the wait
            ok = NO; BOOL said = NO; uint64_t lim = (uint64_t)ms * 1000000ull;
            for (;;) {
                const uint64_t el = n48_now() - t0;
                if (el >= lim) break;
                uint64_t sl = el < 100000000ull ? 5 : 20; if ((lim - el) / 1000000ull < sl) sl = (lim - el) / 1000000ull + 1;
                if ([(id<MTLSharedEvent>)e waitUntilSignaledValue:v timeoutMS:(uint32_t)sl]) { ok = YES; break; }
                if (n48if_on() && n48if_has(e, v)) { ok = YES; break; }   // The signal reached the GPU meanwhile (another queue's thread)
                const uint64_t pv = n48so_take((__bridge void *)_nq, e, v);
                if (pv) {
                    if ([(id<MTLSharedEvent>)e signaledValue] < pv) [(id<MTLSharedEvent>)e setSignaledValue:pv];
                    static _Atomic uint64_t nrel; const uint64_t k = atomic_fetch_add(&nrel, 1) + 1;
                    if (k <= 8 || k % 1000 == 0) N48LOG("Metal 182: wait #%llu for value %llu released by a later signal-only command buffer of this queue (value %llu) after %.3f s", (unsigned long long)k, (unsigned long long)v, (unsigned long long)pv, (double)(n48_now() - t0) / 1e9);
                    ok = YES; break;
                }
                if (!said && n48_now() - t0 > 1000000000ull) {
                    said = YES;
                    N48LOG("Metal 182: queue %p buffer %p still waits for event %p (%s, label '%s') value %llu, now %llu", (__bridge void *)_nq, (__bridge void *)self, (__bridge void *)e, object_getClassName(e),
                           [[(id<MTLSharedEvent>)e label] UTF8String] ?: "", (unsigned long long)v, (unsigned long long)[(id<MTLSharedEvent>)e signaledValue]);
                    n48so_dump(e);
                }
            }
        }
        N48LOG("event wait for value %llu: %s after %.3f s", (unsigned long long)v, ok ? "signaled" : "TIMED OUT", (double)(n48_now() - t0) / 1e9);
        if (!ok) { if (err) *err = n48_err(57, [NSString stringWithFormat:@"encodeWaitForEvent: value %llu not signaled within %u ms", (unsigned long long)v, ms]); return NO; }
    }
    return YES;
}
- (void)n48SignalEvents {
    if (n48if_on()) n48if_drop((__bridge void *)self);
    for (NSArray *w in _evSig) {
        id e = w[0];
        const uint64_t sv = [w[1] unsignedLongLongValue];
        if (n48so_on() && n48so_done((__bridge void *)self, e, sv) && [e respondsToSelector:@selector(signaledValue)] && [(id<MTLSharedEvent>)e signaledValue] >= sv) { N48LOG("Metal 182: event already at %llu (signaled early); left as it is", (unsigned long long)sv); continue; }
        if ([e respondsToSelector:@selector(setSignaledValue:)]) { [(id<MTLSharedEvent>)e setSignaledValue:sv]; N48LOGR("event signaled to %llu", (unsigned long long)sv); }
        else N48LOG("encodeSignalEvent: the event cannot be signaled from the CPU; skipped");
    }
    _evSig = nil;
}
- (NSUInteger)protectionOptions { return _prot; }
- (void)setProtectionOptions:(NSUInteger)o { _prot = o; N48_ONCE("cb setProtectionOptions: recorded only (no protected content)"); }
- (VkCommandBuffer)vk { [self n48Ser243]; return _vk; }
- (id)device { return [_nq device]; }
- (VkFence)fence { return _fence; }
- (void)setFence:(VkFence)f { _fence = f; }
- (void)n48SetFenceBox:(id)box fence:(VkFence)f { _fbox = box; _fence = f; }
// May this command buffer wait in a batch? Only when nothing outside this process's GPU order depends on WHEN it is submitted.
- (BOOL)n48Batchable {
    if (_encErr || _schedH || _iot.count || _iow.count || _evWait.count || _evSig.count || _dslot >= 0 || _dcrc || _cuIs || _frame || _ndw || _nPw || _swSem || _dpTicket || _nShBump || _nShSeed) return NO;   // _schedH (MoltenVK presents its drawable from a scheduled handler)
    BOOL r; @synchronized (self) { r = _pdr.count == 0; }
    return r;
}
- (void)addScheduledHandler:(void (^)(id))h { _schedH = YES; [super addScheduledHandler:h]; }   // Whoever waits for "scheduled" is told at once (never batched)
- (BOOL)n48Waited214 { return _waited214; }
- (void)n48SetWaited214 { _waited214 = YES; }
static void n48b_wait_mark(N48CommandBuffer *cb) {
    if (atomic_load(&N48B.state) != 1) return;
    pthread_mutex_lock(&N48B.mu); [cb n48SetWaited214]; n48b_flush_locked(N48B_WAIT); pthread_mutex_unlock(&N48B.mu);
}
- (void)waitUntilScheduled { n48b_wait_mark(self); [super waitUntilScheduled]; }   // Metal 178 / 214: a waiter never waits for the batch timer
- (void)waitUntilCompleted { n48b_wait_mark(self); [super waitUntilCompleted]; }
- (void)keepRenderPass:(VkRenderPass)rp framebuffer:(VkFramebuffer)fb {
    [_rps addObject:[NSValue valueWithPointer:(void *)rp]]; [_fbs addObject:[NSValue valueWithPointer:(void *)fb]];
}
// An object already in _refs (which only grows until -dealloc) is not added again: the pointer set below skips the NSMutableArray
// insert and n48_heap_note_reference (class checks; it only sets a flag) for the same texture / buffer bound by draw after draw.
// Off: /private/tmp/n48m-noretaindedupe (latched per process).
static BOOL n48_rdedupe_on(void) { static _Atomic int st; int v = atomic_load(&st); if (!v) { v = access("/private/tmp/n48m-noretaindedupe", F_OK) == 0 ? 2 : 1; atomic_store(&st, v); } return v == 1; }
- (BOOL)n48RSetAdd:(uintptr_t)k {   // YES = newly added
    // A cache collision is only a miss. The owning array never loses entries
    // while encoding, including when the larger table could not be allocated.
    if (_glRefs) {
        uintptr_t *recent = &_glRecent[((k >> 5) ^ (k >> 13)) & 31];
        if (*recent == k) return NO;
        *recent = k;
    }
    if (_rn * 2 >= _rcap) {
        // GLD records thousands of distinct VBOs and index outputs in one long
        // pass. Skip intermediate rehashes, but keep small command buffers small.
        uint32_t nc = _rcap ? _rcap * 2 : 256;
        if (_glRefs && _rcap == 256) nc = 8192;
        uintptr_t *nt = calloc(nc, sizeof *nt); if (!nt) return YES;
        for (uint32_t i = 0; i < _rcap; i++) if (_rset[i]) { uint32_t h = (uint32_t)((_rset[i] >> 4) * 2654435761u) & (nc - 1); while (nt[h]) h = (h + 1) & (nc - 1); nt[h] = _rset[i]; }
        free(_rset); _rset = nt; _rcap = nc;
    }
    uint32_t h = (uint32_t)((k >> 4) * 2654435761u) & (_rcap - 1);
    while (_rset[h]) { if (_rset[h] == k) return NO; h = (h + 1) & (_rcap - 1); }
    _rset[h] = k; _rn++; return YES;
}
- (void)n48Retain:(id)o {
    if (!o) return;
    if (!_pser) [self n48Ser243];
    if (n48_rdedupe_on() && ![self n48RSetAdd:(uintptr_t)(__bridge void *)o]) return;
    [_refs addObject:o];
    n48_heap_note_reference(self, o);
}
- (void)n48Fail:(NSString *)why {
    N48LOG("ENCODE ERROR (command buffer will complete with an error): %s", why.UTF8String);
    if (!_encErr) _encErr = n48_err(66, why);
}
- (NSError *)n48Error { return _encErr; }
- (BOOL)n48DpUncertain:(VkResult)r { return _dinst==0 && _dpTicket && _dpAttempted && r!=VK_SUCCESS; }
- (void)n48DpRetainUnknown:(VkResult)r {
    if (_dslot>=0 && [self n48DpUncertain:r]) {
        pthread_mutex_lock(&N48S.mu);
        (void)n48dp_writer_uncertain(&N48S.dpPause,(unsigned)_dslot,_dpTicket);
        n48s_dp_fault_locked(N48S.dpPause.m.fault);
        pthread_mutex_unlock(&N48S.mu);
    }
} // non-consuming: an early timeout callback and a later successful fence share one exact ticket
- (void)n48DispDone:(VkResult)r {
    [self n48SHComplete:r == VK_SUCCESS];   // Shadow seeds / seed bumps of this buffer (every completion and failure passes here, before the application's completion handlers)
    [self n48DpRetainUnknown:r]; // before completion handlers can release sources; serial queue still owns the ticket
    int s = _dslot; if (s < 0) return; _dslot = -1;
    // Metal 54 BEGIN catchup_done: a cancelled catch-up (a newer frame of this display was dropped meanwhile) completes as a stale frame: slot released, nothing shown
    if (_cuIs && n48cu_b_done(_cuInst)) _dseq = 0;
    // Metal 54 END catchup_done
    n48crc_rec_t *rec = (_dcrc && r == VK_SUCCESS && _dtex && _dinst == 0) ? n48s_crc_check(_dtex, s, _dseq) : NULL;   // bundle 13: the CRC diagnostic is the DP's alone
    _dtex = nil;
    n48s_complete(_dinst, s, r, _dseq, _dsid, rec, _dcls, _tcommit, _dpTicket, _dpAttempted ? (r==VK_SUCCESS ? N48DP_DONE_FENCE_SUCCESS : N48DP_DONE_UNKNOWN) : N48DP_DONE_NEVER_SUBMITTED);
    // Metal 54 BEGIN catchup_kick: a slot of this display is being released: try the remembered frame soon
    n48cu_b_kick(_dinst, 1000000ull);
    // Metal 54 END catchup_kick
}
// Metal 54 BEGIN catchup_impl
- (void)n48CatchUp:(N48Texture *)t inst:(int)inst seq:(uint64_t)seq t0:(uint64_t)t0 mask:(uint32_t)mask tries:(uint32_t)tries {
    _cuIs = YES; _cuPlanned = NO; _cuInst = inst; _cuSeq = seq; _cuT0 = t0; _cuMask = mask; _cuTries = tries; _cuTex = t;
    (void)[self n48IOFirstTouch:t]; [self n48IOWritten:t]; [self n48DispNote:t bits:mask pso:nil];   // "this command buffer wrote the display surface", with the dropped frame's class
}
- (N48Texture *)n48CuTex { return _cuTex; } - (uint64_t)n48CuSeq { return _cuSeq; } - (uint64_t)n48CuT0 { return _cuT0; }
- (uint32_t)n48CuMask { return _cuMask; } - (uint32_t)n48CuTries { return _cuTries; } - (int)n48CuInst { return _cuInst; } - (N48CommandQueue *)n48CuQueue { return _nq; }
// Metal 54 END catchup_impl
- (BOOL)n48DispAdmit {
    if (_dslot>=0 && _dinst==0 && _dpTicket) {
        pthread_mutex_lock(&N48S.mu);
        if (!n48dp_writer_attempt(&N48S.dpPause,(unsigned)_dslot,_dpTicket)) {
            n48s_dp_fault_locked(N48DP_F_PROTOCOL); pthread_mutex_unlock(&N48S.mu); return NO;
        }
        _dpAttempted=YES;
        pthread_mutex_unlock(&N48S.mu);
    } // attempted BEFORE vkQueueSubmit: any failed submit is unknown, never "not submitted"
    return YES;
}
- (void)n48DispTakeSeq {
    if (_dslot >= 0 || (_dcrc && _dtex)) _dseq = atomic_fetch_add(&N48S.seq, 1) + 1;
    // Metal 54 BEGIN catchup_seq: a catch-up keeps the place its dropped frame had in the frame order (stale / superseded rules then order it against later frames)
    if (_cuIs && _dslot >= 0) _dseq = _cuSeq;
    // Metal 54 END catchup_seq
}
- (void)n48DispPostSubmit {
    if (_dslot >= 0 && (_dsid || _dcid)) { pthread_mutex_lock(&N48S.mu); n48df_t *const dsm = n48x_desc((uint32_t)_dinst) ? &N48XI(_dinst).sm : &N48S.sm; if (_dsid) n48df_submit(dsm, _dslot, _dsid, _dseq); n48df_chain_submit(dsm, _dslot, _dcid, _dbid); pthread_mutex_unlock(&N48S.mu); }   // #12: only frames WITH a slot supersede earlier ones
    // This frame got no slot. A frame of the SAME surface still in flight (submitted before this one) shows the surface before this
    // command buffer's passes: it is superseded like under n48df_submit, and the finished surface is shown by a forced catch-up.
    if (_dslot < 0 && _dropSid && !_cuIs) {
        int n = 0;
        if (n48s_dropsup238()) { pthread_mutex_lock(&N48S.mu); n48df_t *const dsm = n48x_desc((uint32_t)_dropInst) ? &N48XI(_dropInst).sm : &N48S.sm; n = n48df_supersede_surface(dsm, _dropSid); pthread_mutex_unlock(&N48S.mu); }
        if (n) { atomic_fetch_add(&n48s_dropsup_n, 1); atomic_fetch_add(&n48s_dropsup_frames, (uint64_t)n); n48cu_b_note_f(_dropInst, _dropTex, _dropMask, _nq, YES); }
        _dropSid = 0; _dropTex = nil;
    }
    if (_dcrc && _dtex && [_dtex n48IOSRef]) n48s_crc_note(IOSurfaceGetID([_dtex n48IOSRef]), _dseq);   // CRC diagnostic: which surface this submission wrote
}
- (BOOL)n48Finish:(NSError **)err {
    if (_ended) return _encErr == nil;
    _ended = YES;
    if (_encErr) { if (err) *err = _encErr; return NO; }   // never submit a command buffer whose encoding failed
    // A texture that can be SAMPLED is left in its sampled layout at the end of every command buffer that used it as
    // an attachment. The layout of an image is tracked once per texture, at ENCODING time, while the GPU runs the buffers in COMMIT order.
    // A renderer that encodes its passes on several threads (Rise of the Tomb Raider: two task-queue threads plus the submitting one) can
    // encode "sample the shadow / depth texture" before "render into it" although the render comes first on the GPU: the sampling pass then
    // recorded no transition (the tracker still said "sampled", from the frame before), the render left the image in the attachment layout
    // with its depth compression live, and the sample read it undecompressed. Card: in the Geothermal Valley scene one frame in four had a
    // shadow mask of zero (frame dumps: mask mean 0.0007 instead of 0.124, lighting 0.0003 instead of 0.127), i.e. a picture with fog and
    // no light, flickering with the good frames. With every buffer returning its attachments to the sampled layout, a buffer encoded at
    // any time may assume that layout for a texture it only samples; the transition (a decompress) is recorded where the writer ends.
    // Applications only; IOSurface textures keep their own rules. Off: /private/tmp/n48m-nocanon.
    if (_canon.count) {
        static _Atomic int st; int v = atomic_load(&st);
        if (!v) { v = (n48_is_ws() || access("/private/tmp/n48m-nocanon", F_OK) == 0) ? 2 : 1; atomic_store(&st, v); if (v == 1) N48LOG("Metal 162: sampled textures leave every command buffer in the sampled layout (/private/tmp/n48m-nocanon turns it off)"); }
        if (v == 1) {
            static _Atomic uint64_t nCanon;
            for (N48Texture *t in _canon) {
                N48Texture *tb = [t n48Base];
                const BOOL iosLin = [tb n48IsIOS] && [tb n48IOSLinear] && ![tb n48Shadow] && ![tb n48HostBuf] && n48_linopt_on();
                if (!([t usage] & MTLTextureUsageShaderRead) || ([tb n48IsIOS] && !iosLin)) continue;
                const VkImageLayout l = [t layout];
                if (l != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL && l != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL) continue;
                n48_tex_to(_vk, t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                const uint64_t k = atomic_fetch_add(&nCanon, 1) + 1;
                if (k <= 3 || k % 50000 == 0) N48LOG("Metal 162: transition #%llu: texture %p (%lux%lu pf %lu) back to the sampled layout at the end of its command buffer", (unsigned long long)k, (__bridge void *)t, (unsigned long)t.width, (unsigned long)t.height, (unsigned long)t.pixelFormat);
            }
        }
        _canon = nil;
    }
    {   // A shadow is written back once per buffer (several textures may share it); a GPU write that bypassed a shadow bumps the surface's seed at completion
        struct n48sh_e *done[16]; int nd_ = 0;
        for (N48Texture *t in _iow) {
            struct n48sh_e *e = [t n48Shadow];
            if (e) {
                BOOL seen = NO; for (int i = 0; i < nd_; i++) if (done[i] == e) seen = YES;
                if (seen) continue;
                if (nd_ < 16) done[nd_++] = e;
                int32_t y0_ = 0, y1_ = 0;
                if (e->disp) {   // The pages of a display surface are brought up to date at most once every N48D272_WB_NS (whole surface: skipped frames' rows are not tracked)
                    const uint64_t now_ = n48_now();
                    if (now_ - e->wbNs < n48hdr302_wb_ns(e->disp, N48D272_WB_NS)) { e->dirty = 1; atomic_fetch_add(&n48d272_wbSkips, 1); continue; }
                    e->wbNs = now_; e->dirty = 0; atomic_fetch_add(&n48d272_wbDone, 1);
                    n48sh_writeback_rows(_vk, t, 0, (int32_t)e->h); [self n48SHSeed:e seed:IOSurfaceGetSeed(e->owner)];
                    continue;
                }
                if ([self n48SHRange:e y0:&y0_ y1:&y1_]) {
                    const uint32_t why_ = [self n48SHWhy:e];   // Why a whole surface went back (diagnostic counters)
                    if (y1_ - y0_ >= (int32_t)e->h) atomic_fetch_add(why_ & 1u ? &N48SH.wbUntracked : why_ & 2u ? &N48SH.wbClear : why_ & 4u ? &N48SH.wbNoEntry : &N48SH.wbDrawFull, 1);
                    n48sh_writeback_rows(_vk, t, y0_, y1_); [self n48SHSeed:e seed:IOSurfaceGetSeed(e->owner)];
                }
                continue;
            }
            n48_ios_writeback(_vk, t);
            IOSurfaceRef ws_ = [t n48IOSRef];
            if (ws_ && n48sh_bump_size(ws_)) {   // From 4 MiB (WindowServer's smallest shadow), was this process's own minimum
                n48sh_latch();
                if (N48SH.on || n48b275_on()) {
                    [self n48SHBump:ws_];
                    static _Atomic int bl_; static const char *const why_[] = { "unknown", "linear layout does not fit", "display surface", "no shadow given (off / opted out / refused)", "descriptor size differs from the surface",
                        "plane / offset", "not 4 or 8 bytes per pixel", "smaller than 16 MiB", "path (b): no usable LINEAR image", "binding to the shadow failed" };
                    const uint8_t w_ = [t n48ShWhy];
                    if (atomic_fetch_add(&bl_, 1) < 24) N48LOG("Metal 135 shadows: GPU write to IOSurface %u %zux%zu WITHOUT a shadow (%s; texture %lux%lu pf %lu): its seed is bumped at completion",
                        IOSurfaceGetID(ws_), IOSurfaceGetWidth(ws_), IOSurfaceGetHeight(ws_), w_ < 10 ? why_[w_] : "?", (unsigned long)t.width, (unsigned long)t.height, (unsigned long)t.pixelFormat);
                }
            }
        }
    }
    {   // S5.2a: append barrier + copy (display texture's import -> a free scanout slot) + barrier; the completion block presents it
        N48Texture *dt = nil; int nd = 0; uint32_t dmask = 0; const char *dfns = ""; BOOL dfinal = NO; const n48df_wr_t *dwr = NULL;
        int dmgon = n48s_damage_on();
        for (N48Texture *t in _iow) if ([t n48IsDisp]) {   // the presented surface: the last presentable one (FINAL pass; with damage on also a SkyLight composite pass) in write order, else the last display surface written
            nd++; uint32_t m = 0; const char *f = ""; const n48df_wr_t *w = NULL;
            for (int i = 0; i < _ndw; i++) if (_dw[i].t == t) { m = _dw[i].mask; f = _dw[i].fns; w = &_dw[i].wr; break; }
            BOOL fin = (m & N48DF_W_DRAW_FINAL) != 0 || (dmgon && (m & N48DF_W_DRAW_COMP) != 0);
            if (!dt || fin || !dfinal) { dt = t; dmask = m; dfns = f; dfinal = fin; dwr = w; }
        }
        if (nd > 1) { uint64_t m = atomic_fetch_add(&N48S.multi, 1) + 1; if (m <= 8) N48LOG("scanout: command buffer wrote %d display surfaces; the LAST one in write order is presented (study: frame-order ambiguity, #%llu)", nd, (unsigned long long)m); }
        if (dt) {
            _frame = YES; _cbcls = n48df_class(dmask) + 1; _cbdsid = [dt n48DispSid];
            BOOL imgsrc = [dt n48DispImgOnly];   // P6: a protected display surface: copy from its VkImage
            uint32_t pgen = 0;   // The instance-geometry generation of the size gate
            int pinst = 0, ptent = 0;   // bundle 13/15: the instance this frame is PLANNED for (0 = the DP, 1 = the monitor A, 2 = the monitor B) and whether the plan is only tentative (unknown surface: instance 0 only)
            BOOL take = n48s_disp_account(dmask, [dt n48DispSid], dfns, atomic_fetch_add(&N48S.cbno, 1) + 1, dwr, &pinst, &ptent, &pgen);   // native #12 P1/P2/D1: only a presentable frame takes a slot
            if (!take && ptent == 2 && !_cuIs) n48ns_b_lost(dt, dmask, _nq);   // Metal 300: shown when the kernel has learnt its display
            if (take) n48p274_pace(pinst);   // At most one present per 6 ms per display
            n48df_plan_t pl; pl.slot = -1; pl.inst = 0; pl.tent = 0;
            const n48x_desc_t *const pxd = n48x_desc((uint32_t)pinst);   // bundle 15: the planned instance's geometry (the DP's plane for instance 0)
            const uint32_t gw_ = pxd ? pxd->w : N48S.pw, gh_ = pxd ? pxd->h : N48S.ph, gp_ = pxd ? pxd->pitch_bytes : N48S.pitch;
            // bundle 17 (R-B1): the width / height check applies to EVERY frame, not only the image-sourced ones; a buffer-sourced frame (the surface's pages) also needs bytes-per-row == the plan's pitch (the copy reads pitch*height bytes of the surface)
            // A DP surface larger than the plane (same aspect, at most 2x): downsized into the slot from its VkImage. The intermediate image is found BEFORE a slot is taken.
            // The same for an HDMI-class instance, against ITS plane (gw_ x gh_ is the planned instance's geometry)
            const BOOL scaled = N48S.scaleOn && n48x_dp_scaled_ok(gw_, gh_, (uint32_t)[dt width], (uint32_t)[dt height], (uint32_t)[dt width] * 4u) && (imgsrc || [dt n48IOSBytesPerRow] == [dt width] * 4u);
            VkImage simg = VK_NULL_HANDLE;
            // An 'l10r' display surface goes into its slot as ARGB8888 (one converting blit into an ARGB8888 intermediate, then the usual copy) unless it is the DP's
            // frame in HDR mode. Reasons: the kernel scans the DP plane as format 8 during every rate operation (the boot's 160 Hz round: a 10-bit login screen showed false
            // colours for its ~2.7 s), and the planes of the other instances have no 10-bit format at all. No intermediate / no blit features: exactly Metal 228's copy.
            const BOOL l10_ = [dt n48DispPF] == N48S_FOURCC_L10R;
            const VkFormat vf_ = [dt vkFormat];   // the blit converts only from a real 10-bit view (a BGRA8 view of the surface would copy the bits unchanged)
            // On the DP the 10-bit frame goes raw whenever the kernel says so (HDR or not); ARGB8888 under a format hold, as in 229
            // outside HDR when the switch file is there or the kernel does not answer. Instance 1 requires a positive answer from the kernel before a raw copy.
            if (pinst == N48X_PLAN_DP) n48s_vivid278();
            BOOL conv = NO;
            if (l10_ && n48s_conv10_on()) {
                if (pinst != N48X_PLAN_DP) conv = !(pinst == N48X_PLAN_MONA && n48aux10());
                else {
                    const BOOL hdr277 = n48s_hdr_wanted();
                    const int k277 = (hdr277 || n48s_sdr10_277()) ? n48s_k10ok_277() : -1;
                    conv = k277 == 1 ? NO : k277 == 0 ? YES : !hdr277;   // no answer / switch file: Metal 229 (raw only in HDR)
                }
            }
            if (conv && vf_ != VK_FORMAT_A2R10G10B10_UNORM_PACK32 && vf_ != VK_FORMAT_A2B10G10R10_UNORM_PACK32) { conv = NO; static _Atomic int vl; if (atomic_fetch_add(&vl, 1) < 4) N48LOG("scanout: 10-bit display surface %u has view format %d: not converted", [dt n48DispSid], (int)vf_); }
            BOOL conv1 = NO;   // a conversion at the plane's own size (no scaling)
            const BOOL blitok_ = [dt bytesPerPixel] == 4 && [dt n48Levels] == 1 && (gp_ & 3u) == 0u && gp_ / 4u >= gw_;
            if (take && conv && !scaled) {
                if (blitok_ && (imgsrc ? n48df_img_ok(gw_, gh_, gp_, 4) : (BOOL)YES) && [dt width] == gw_ && [dt height] == gh_ && (imgsrc || [dt n48IOSBytesPerRow] == gp_))
                    simg = n48s_scale_image2([dt vkFormat], VK_FORMAT_B8G8R8A8_UNORM, [dt n48IOSLinear], gw_, gh_);
                if (simg != VK_NULL_HANDLE) conv1 = YES; else conv = NO;
            }
            if (take && scaled) {
                if (blitok_ && conv) simg = n48s_scale_image2([dt vkFormat], VK_FORMAT_B8G8R8A8_UNORM, [dt n48IOSLinear], gw_, gh_);
                if (simg == VK_NULL_HANDLE) { conv = NO; if (blitok_) simg = n48s_scale_image([dt vkFormat], [dt n48IOSLinear], gw_, gh_); }
                if (simg == VK_NULL_HANDLE) take = NO;
            }
            if (!take) conv = NO;
            const BOOL blit_ = scaled || conv1;   // the frame reaches the slot through the intermediate
            if (conv) { static _Atomic int cl; if (atomic_fetch_add(&cl, 1) < 12) N48LOG("scanout: 10-bit display surface %u (%lux%lu) goes to instance %d as ARGB8888 (%s; HDR %s)", [dt n48DispSid], (unsigned long)[dt width], (unsigned long)[dt height], pinst, conv1 ? "converting blit" : "converting + scaling blit", n48s_hdr_wanted() ? "on" : "off"); }
            if (take && !blit_ && !((imgsrc ? n48df_img_ok(gw_, gh_, gp_, 4) : (BOOL)YES) && [dt bytesPerPixel] == 4 && [dt width] == gw_ && [dt height] == gh_ && [dt n48Levels] == 1 && (imgsrc || [dt n48IOSBytesPerRow] == gp_))) {   // refuse before a slot is taken
                static _Atomic int rl; if (atomic_fetch_add(&rl, 1) < 8) N48LOG("scanout: display surface %u cannot be copied to the slot (%lux%lu bpp %lu bpr %lu, %s; plan %ux%u pitch %u): frame not copied", [dt n48DispSid], (unsigned long)[dt width], (unsigned long)[dt height], (unsigned long)[dt bytesPerPixel], (unsigned long)(imgsrc ? 0 : [dt n48IOSBytesPerRow]), imgsrc ? "no CPU mapping" : "buffer source", gw_, gh_, gp_);
                take = NO; }
            int sl = take ? n48s_plan(blit_ ? NULL : dwr, pinst, ptent, blit_, pgen, &pl, &_dpTicket) : -1;
            // Metal 54 BEGIN catchup_finish: a frame that wanted a slot and got none is remembered; one that got a slot makes the remembered one unnecessary.
            if (take) {
                if (sl >= 0) { if (_cuIs) _cuPlanned = YES; else n48cu_b_taken(pinst); }
                else if (_cuIs) { _cuPlanned = YES; n48cu_b_unplanned(self, YES); }
                else { n48cu_b_note(pinst, dt, dmask, _nq); _dropSid = [dt n48DispSid]; _dropMask = dmask; _dropInst = pinst; _dropTex = dt; }
            }
            // Metal 54 END catchup_finish
            if (take && n48pe_tl_waited) n48cbl_wait(_cbid, n48pe_tl_waited, sl);
            if (sl >= 0) { n48_full_barrier(_vk); if (blit_) n48s_record_scaled(_vk, dt, simg, &pl); else if (imgsrc) n48s_record_copy_img(_vk, dt, &pl); else n48s_record_copy(_vk, [dt n48DispBuf], &pl); n48_full_barrier(_vk); if (pl.inst == 0 && n48cbl_on()) n48lum_record(_vk, sl); _dslot = sl; _dinst = pl.inst; _dcls = n48df_class(dmask); _dcid = pl.id; _dbid = pl.baseid; _dsid = [dt n48DispSid];
                if (pl.inst == N48X_PLAN_MONA && sl < (int)N48N_SCAN_MAX_SLOTS)
                    atomic_store(&n48auxfmt[sl],(l10_ && !conv) ? 10 : 8);
                if (pl.inst == 0 && sl < (int)N48N_SCAN_MAX_SLOTS) {   // What this DP slot now holds
                    const uint8_t f = (l10_ && !conv) ? 10 : 8;   // the surface's own code (the one classified), not the view format; Metal 229: 8 when the copy converted it
                    if (atomic_exchange(&n48s_slotfmt[sl], f) != f) { static _Atomic int fl; if (atomic_fetch_add(&fl, 1) < 16) N48LOG("scanout: DP slot %d now holds %s (display surface %u)", sl, f == 10 ? "ARGB2101010 (10 bpc)" : "ARGB8888", [dt n48DispSid]); }
                } }
            if (n48s_crc_on() && pinst == N48X_PLAN_DP && !blit_) { _dcrc = YES; _dtex = dt; }   // bundle 13: the CRC diagnostic reads the DP's slot: never a monitor B frame
        }
    }
    // Metal 54 BEGIN catchup_unplanned: a catch-up that never reached the slot plan (its surface is no longer presentable): the display is free for the next attempt
    if (_cuIs && !_cuPlanned) { _cuPlanned = YES; n48cu_b_unplanned(self, NO); }
    // Metal 54 END catchup_unplanned
    VkResult r = vkEndCommandBuffer(_vk);
    if (r != VK_SUCCESS) { [self n48DispDone:r]; if (err) *err = n48_err(55, [NSString stringWithFormat:@"vkEndCommandBuffer = %d", r]); return NO; }
    return YES;
}
// (OBS 4K60 through Apple's GL-on-Metal renderer, which gives EVERY render pass a visibility result buffer) a sample of OBS showed 38 % of its
// graphics thread inside vkCreateQueryPool below (a kernel buffer create + address map per pool) and its serial completion queue 61 % inside vkDestroyQueryPool (-dealloc),
// so every waitUntilCompleted (glMapBuffer of OBS's readback buffers) waited ~10 ms behind pool destruction. Occlusion query pools are now KEPT: a command buffer whose
// fence has signalled (or that was never submitted) hands its pools to this list at dealloc and n48OccNew takes one from it before it creates one. Nothing else changes:
// every chunk of query indices is still reset by vkCmdResetQueryPool before its pass uses it (n48OccInit), kept pool or new. Off: /private/tmp/n48m-noqpkeep (latched once).
#define N48QP_KEEP 64
static struct { pthread_mutex_t mu; VkQueryPool p[N48QP_KEEP]; uint32_t n; int latched, on; uint64_t made, reused, kept, destroyed; } gN48QP = { .mu = PTHREAD_MUTEX_INITIALIZER };
static int n48qp_on_locked(void) { if (!gN48QP.latched) { gN48QP.on = access("/private/tmp/n48m-noqpkeep", F_OK) != 0; gN48QP.latched = 1; } return gN48QP.on; }
static VkQueryPool n48qp_take(void) {   // VK_NULL_HANDLE: nothing kept (or off); the caller creates a pool
    VkQueryPool q = VK_NULL_HANDLE; uint64_t n = 0, made = 0, reused = 0, destroyed = 0; uint32_t held = 0;
    pthread_mutex_lock(&gN48QP.mu);
    if (n48qp_on_locked() && gN48QP.n) { q = gN48QP.p[--gN48QP.n]; gN48QP.reused++; } else gN48QP.made++;
    n = gN48QP.made + gN48QP.reused; made = gN48QP.made; reused = gN48QP.reused; destroyed = gN48QP.destroyed; held = gN48QP.n;
    pthread_mutex_unlock(&gN48QP.mu);
    if (n == 256 || n == 4096 || (n & 0xffff) == 0) N48LOG("T1 occlusion query pools: %llu handed out = %llu created + %llu taken from the kept list; %u kept now, %llu destroyed", (unsigned long long)n, (unsigned long long)made, (unsigned long long)reused, held, (unsigned long long)destroyed);
    return q;
}
static BOOL n48qp_give(VkQueryPool q) {   // NO: the list is full (or off); the caller destroys the pool
    BOOL ok = NO;
    pthread_mutex_lock(&gN48QP.mu);
    if (n48qp_on_locked() && gN48QP.n < N48QP_KEEP) { gN48QP.p[gN48QP.n++] = q; gN48QP.kept++; ok = YES; } else gN48QP.destroyed++;
    pthread_mutex_unlock(&gN48QP.mu);
    return ok;
}
// build 18 (P2): hand a render pass its occlusion bookkeeping and N48OCC_MAXQ reset-able query indices from this command buffer's pool (a pool holds 2 chunks; a new pool is made when it is used up).
// Returns the n48occ (owned by this command buffer; never nil once the buffer is usable). *qp == VK_NULL_HANDLE: no pool could be made, so the pass answers "visible" for every offset it selects.
- (n48occ *)n48OccNew:(N48Buffer *)vb accumulate:(int)acc pool:(VkQueryPool *)qp base:(uint32_t *)base {
    n48occ *o = calloc(1, sizeof *o);
    if (!o) { *qp = VK_NULL_HANDLE; return NULL; }
    n48occ_init(o, (uint64_t)[vb length], acc);
    *qp = VK_NULL_HANDLE; *base = 0;
    if (N48R.occOK) {
        if (!_qpCur || _qpUsed + N48OCC_MAXQ > 2 * N48OCC_MAXQ) {
            VkQueryPoolCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_OCCLUSION, .queryCount = 2 * N48OCC_MAXQ };
            VkQueryPool np = n48qp_take(); VkResult r = np != VK_NULL_HANDLE ? VK_SUCCESS : vkCreateQueryPool(N48R.dev, &qi, NULL, &np);   // A kept pool first
            if (r == VK_SUCCESS) { if (!_qpools) _qpools = [NSMutableArray array]; [_qpools addObject:[NSValue valueWithPointer:(void *)np]]; _qpCur = np; _qpUsed = 0; }
            else { N48LOG("occlusion: vkCreateQueryPool = %d: this pass answers visible", r); _qpCur = VK_NULL_HANDLE; }
        }
        if (_qpCur) { *qp = _qpCur; *base = _qpUsed; _qpUsed += N48OCC_MAXQ; }
    }
    if (*qp == VK_NULL_HANDLE) n48occ_dead(o);
    if (_noj == _coj) { uint32_t nc = _coj ? _coj * 2 : 4; void *nn = realloc(_oj, nc * sizeof *_oj); if (!nn) { free(o); *qp = VK_NULL_HANDLE; return NULL; } _oj = nn; _coj = nc; }
    _oj[_noj].o = o; _oj[_noj].qp = *qp; _oj[_noj].base = *base; _noj++;
    if (!_ojb) _ojb = [NSMutableArray array];
    [_ojb addObject:vb]; [self n48Retain:vb];
    return o;
}
// The GPU is finished with this command buffer (or it never ran): write every selected offset of every visibility buffer, once. Results are read WITHOUT waiting (a lost device must not hang the completion thread):
// only when the fence reads VK_SUCCESS are the queries read, with availability; anything else answers "visible" (the fail-safe in n48_occ.h).
- (void)n48OccResolve {
    if (!_noj) return;
    BOOL ran = NO;
    if (N48R.ok && N48R.occOK && _fence != VK_NULL_HANDLE) ran = vkGetFenceStatus(N48R.dev, _fence) == VK_SUCCESS;
    uint32_t nj = _noj; _noj = 0;
    for (uint32_t j = 0; j < nj; j++) {
        n48occ *o = _oj[j].o; N48Buffer *vb = _ojb[j]; uint8_t *base = (uint8_t *)[vb contents];
        uint64_t res[N48OCC_MAXQ]; BOOL ok = ran && _oj[j].qp != VK_NULL_HANDLE;
        if (ok && o->nq) {
            uint64_t raw[2 * N48OCC_MAXQ];   // (result, availability) pairs
            VkResult r = vkGetQueryPoolResults(N48R.dev, _oj[j].qp, _oj[j].base, o->nq, sizeof raw, raw, 2 * sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
            if (r != VK_SUCCESS) ok = NO;
            if (ok && !n48occ_read(o, raw, res)) ok = NO;   // an interval that is not available answers visible
        }
        if (!ok) N48LOGR("occlusion: pass with %u offset(s) answered VISIBLE (fail-safe: fence %s, %u interval(s), overflow %d)", o->nu, ran ? "done" : "not done", o->nq, o->overflow);
        for (uint32_t u = 0; u < o->nu && base; u++) {
            uint64_t *slot = (uint64_t *)(void *)(base + o->u[u].off);
            *slot = n48occ_final(o, u, ok ? res : NULL, ok, *slot);
        }
        N48LOGR("occlusion: resolved %u interval(s) into %u offset(s) (%s)", o->nq, o->nu, o->accumulate ? "Accumulate" : "Reset");
        free(o); _oj[j].o = NULL;
    }
    [_ojb removeAllObjects];
}
// The kept VkCommandBuffer is reset HERE, on the completion thread, as soon as the GPU is done with it. Before,
// vkBeginCommandBuffer reset it when the next MTLCommandBuffer was made, on the application's thread: Euro Truck Simulator 2's main
// thread (MoltenVK makes its command buffers there) spent 19 % in radv_reset_cmd_buffer -> radv_amdgpu_winsys_bo_destroy. A reset buffer
// is in the initial state, so the begin does no reset. Under the queue's pool lock, as allocation and freeing. Off: /private/tmp/n48m-nobgreset.
static BOOL n48_bgreset_on(void) {
    static _Atomic int st; int s = atomic_load(&st);
    if (!s) { s = access("/private/tmp/n48m-nobgreset", F_OK) == 0 ? 2 : 1; atomic_store(&st, s); }
    return s == 1;
}
// A COMPLETED command buffer holds no GPU resources, as in Metal, even while the application keeps it.
// Before, its descriptor pools (80 KiB of GTT each) and its upload ring / referenced resources were released only at -dealloc. Geekbench 7
// (and MPSGraph) keep every command buffer of a run for its timestamps: after ~2000 of them `radv/amdgpu: Failed to allocate a buffer`
// (81920 B, GTT), "vkCreateDescriptorPool = -2", a nil -commandBuffer, and MPSGraph crashed on the nil it got back (22 Nov 13:10).
//   * here (the GPU is finished with everything this buffer touched): its descriptor pools go back to the fence-gated free list;
//   * -n48AfterComplete:, after the completed handlers ran: the upload ring and the retained references are dropped (VK_SUCCESS only).
// Off: /private/tmp/n48m-noearlyfree (latched per process).
static BOOL n48_earlyfree_on(void) {
    static _Atomic int st; int v = atomic_load(&st);
    if (!v) { v = access("/private/tmp/n48m-noearlyfree", F_OK) == 0 ? 2 : 1; atomic_store(&st, v); if (v == 2) N48LOG("Metal 207: early free OFF (/private/tmp/n48m-noearlyfree)"); }
    return v == 1;
}
- (void)n48AfterComplete:(VkResult)r {
    if (r != VK_SUCCESS || !n48_earlyfree_on()) return;
    _ring = nil; _ringUsed = 0;
    [_refs removeAllObjects];
    if (_glRefs) memset(_glRecent, 0, sizeof _glRecent);
    free(_rset); _rset = NULL; _rcap = 0; _rn = 0;
    // The VkCommandBuffer too: RADV keeps its 80 KiB command stream (GTT) across resets, so a kept MTLCommandBuffer still held one
    // (the harness stopped at ~4200 held buffers after the pools were fixed). Same rule as -dealloc: the queue keeps <= 256, the rest is freed.
    if (N48R.ok && _vk && _nq && _gpuDone) {
        VkCommandBuffer c = _vk; _vk = VK_NULL_HANDLE;
        if (!(n48b_on() && [_nq n48GiveCB:c])) {
            pthread_mutex_t *plk_ = n48b_on() ? [_nq n48PoolLock] : &N48R.qlock;
            pthread_mutex_lock(plk_); vkFreeCommandBuffers(N48R.dev, [_nq pool], 1, &c); pthread_mutex_unlock(plk_);
        }
    }
}
// Bounded quarantine for command buffers whose fence timed out or ended in uncertain GPU state.
// Keeps their own GPU handles and retained resources alive until vkGetFenceStatus != VK_NOT_READY,
// while n48_fence_timeout closes their pool serial so N48P.p.completed is never permanently frozen.
#define N48TQ_MAX 32
static struct {
    pthread_mutex_t mu;
    N48CommandBuffer * __strong q[N48TQ_MAX];
    uint32_t n;
    uint64_t total, drained, evicted;
} gN48TQ = { .mu = PTHREAD_MUTEX_INITIALIZER };

static void n48_tq_add(N48CommandBuffer *cb) {
    if (!cb) return;
    N48CommandBuffer *evict = nil;
    uint64_t tot = 0, ev = 0; uint32_t cur = 0;
    pthread_mutex_lock(&gN48TQ.mu);
    for (uint32_t i = 0; i < gN48TQ.n; i++) {
        if (gN48TQ.q[i] == cb) { pthread_mutex_unlock(&gN48TQ.mu); return; }
    }
    if (gN48TQ.n >= N48TQ_MAX) {
        evict = gN48TQ.q[0];
        for (uint32_t i = 1; i < gN48TQ.n; i++) gN48TQ.q[i - 1] = gN48TQ.q[i];
        gN48TQ.q[--gN48TQ.n] = nil;
        gN48TQ.evicted++;
    }
    gN48TQ.q[gN48TQ.n++] = cb;
    gN48TQ.total++;
    tot = gN48TQ.total; ev = gN48TQ.evicted; cur = gN48TQ.n;
    pthread_mutex_unlock(&gN48TQ.mu);
    if (evict) N48LOG("timeout quarantine full (%u): evicting oldest cb %p (total=%llu evicted=%llu)", N48TQ_MAX, (__bridge void *)evict, (unsigned long long)tot, (unsigned long long)ev);
    else if (tot <= 16 || (tot & 63u) == 0) N48LOG("timeout quarantine: held cb %p (live=%u total=%llu)", (__bridge void *)cb, cur, (unsigned long long)tot);
    evict = nil;
}

void n48_tq_drain(void) {
    if (!N48R.ok) return;
    N48CommandBuffer *drop[N48TQ_MAX]; uint32_t nd = 0;
    pthread_mutex_lock(&gN48TQ.mu);
    uint32_t w = 0;
    for (uint32_t i = 0; i < gN48TQ.n; i++) {
        N48CommandBuffer *cb = gN48TQ.q[i];
        VkFence f = [cb fence];
        BOOL retired = (f != VK_NULL_HANDLE) && (vkGetFenceStatus(N48R.dev, f) != VK_NOT_READY);
        if (retired) { drop[nd++] = cb; gN48TQ.q[i] = nil; gN48TQ.drained++; }
        else { if (w != i) { gN48TQ.q[w] = cb; gN48TQ.q[i] = nil; } w++; }
    }
    gN48TQ.n = w;
    pthread_mutex_unlock(&gN48TQ.mu);
    for (uint32_t i = 0; i < nd; i++) drop[i] = nil;
}

- (void)n48PoolTimeout:(VkResult)r {
    _timedOut = YES;
    if (_fbox) ((N48FenceBox *)_fbox)->timedOut = YES;
    [self n48UCRelease];
    [self n48OccResolve];
    if (_pser) { uint64_t ps = _pser; _pser = 0; n48_fence_timeout(ps); }
    N48LOG("command buffer %p fence uncertain/timed out (vk=%d): closed pool serial, quarantining handles until fence retires", (__bridge void *)self, (int)r);
    n48_tq_drain();
    n48_tq_add(self);
}
- (void)n48PoolDone {
    _gpuDone = YES; n48ctr_complete(self); [self n48UCRelease]; [self n48OccResolve];
    if (_pser) { uint64_t ps = _pser; _pser = 0; n48_fence_close(ps); }
    if (N48R.ok && _pools.count && n48_earlyfree_on()) {   // Back to the free list now, not at -dealloc
        for (NSValue *v in _pools) { VkDescriptorPool dp_ = (VkDescriptorPool)v.pointerValue; if (!(N48P.on && n48_dp_give(dp_))) vkDestroyDescriptorPool(N48R.dev, dp_, NULL); }
        [_pools removeAllObjects]; _pool = VK_NULL_HANDLE;
        static _Atomic uint64_t nEarly; const uint64_t k = atomic_fetch_add(&nEarly, 1) + 1;
        if (k == 1 || k % 20000 == 0) N48LOG("Metal 207: descriptor pools of %llu completed command buffer(s) given back at completion", (unsigned long long)k);
    }
    if (_vk && _nq && _fence && n48b_on() && n48_bgreset_on()) {
        pthread_mutex_t *plk_ = [_nq n48PoolLock];
        pthread_mutex_lock(plk_); (void)vkResetCommandBuffer(_vk, 0); pthread_mutex_unlock(plk_);
    }
}
// Copies bytes into the command buffer's upload ring (Shared memory, 256-byte aligned: covers every storage/uniform offset alignment).
- (BOOL)n48Bytes:(const void *)p length:(NSUInteger)n buffer:(N48Buffer * __strong *)ob offset:(NSUInteger *)oo {
    N48BufSlot slot;
    if (![self n48RingBytes:p length:n slot:&slot]) return NO;
    *ob = slot.b; *oo = slot.off;
    return YES;
}
// The ring and each of its predecessors are held by _refs through completion.
// An encoder can borrow the slot directly without an intermediate strong local.
- (BOOL)n48RingBytes:(const void *)p length:(NSUInteger)n slot:(N48BufSlot *)slot {
    NSUInteger need = ((n ? n : 1) + 255) & ~(NSUInteger)255;
    if (!_ring || _ringUsed + need > [_ring length]) {
        NSError *e = nil; NSUInteger sz = need > 262144 ? need : 262144;
        N48Buffer *nb = [[N48Buffer alloc] initWithDevice:[_nq device] length:sz options:MTLResourceStorageModeShared | (N48P.on ? N48_OPT_NOZERO : 0) error:&e];   // P1: slab range / recycled, not a kernel BO per command buffer; every byte is written before use
        if (!nb) { [self n48Fail:[NSString stringWithFormat:@"upload ring: %@", e.localizedDescription]]; return NO; }
        _ring = nb; _ringUsed = 0; [_refs addObject:nb];
    }
    memcpy((uint8_t *)[_ring contents] + _ringUsed, p, n);
    *slot = (N48BufSlot){_ring, _ringUsed}; _ringUsed += need;
    return YES;
}
- (VkDescriptorSet)n48AllocSet:(VkDescriptorSetLayout)l {
    for (int attempt = 0; attempt < 2; attempt++) {
        if (!_pool) {
            VkDescriptorPoolSize sz[10] = { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1024 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 256 }, { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1024 },
                                           { VK_DESCRIPTOR_TYPE_SAMPLER, 512 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 256 }, { VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 256 }, { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 256 } };
            VkDescriptorPoolCreateInfo pc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 256, .poolSizeCount = n48rt_enabled ? 7 : 6, .pPoolSizes = sz };
            if (!n48_is_ws()) sz[pc.poolSizeCount++] = (VkDescriptorPoolSize){VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER,256};   // Texture buffers for every application
            if (!n48_is_ws()) sz[pc.poolSizeCount++] = (VkDescriptorPoolSize){VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER,256};
            // Pools can be recycled across command buffers, including ones created before GL initialises.
            if (N48DO.glDynamic) sz[pc.poolSizeCount++] = (VkDescriptorPoolSize){VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC,256};
            VkDescriptorPool reuse_ = n48_dp_take();   // P1: a fence-cleared, reset pool of an earlier command buffer (VK_NULL_HANDLE when OFF)
            if (reuse_) _pool = reuse_;
            else {
            VkResult r = vkCreateDescriptorPool(N48R.dev, &pc, NULL, &_pool);
            if (r != VK_SUCCESS) { _pool = VK_NULL_HANDLE; [self n48Fail:[NSString stringWithFormat:@"vkCreateDescriptorPool = %d", r]]; return VK_NULL_HANDLE; }
            n48_dp_created();
            }
            [_pools addObject:[NSValue valueWithPointer:(void *)_pool]];
        }
        VkDescriptorSetAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = _pool, .descriptorSetCount = 1, .pSetLayouts = &l };
        VkDescriptorSet s = VK_NULL_HANDLE; VkResult r = vkAllocateDescriptorSets(N48R.dev, &ai, &s);
        if (r == VK_SUCCESS) return s;
        _pool = VK_NULL_HANDLE;   // exhausted or fragmented: the next attempt makes a new pool
    }
    [self n48Fail:@"vkAllocateDescriptorSets failed twice (descriptor pool)"];
    return VK_NULL_HANDLE;
}
// M57: each stage is read once, before transitions. Retain the snapshot in the CB's
// existing completion lifetime; both image visitors and descriptor writes consume it.
- (BOOL)n48ResolveEmbedded:(const N48PB *)pb count:(uint32_t)n state:(N48StageState *)st {
    if (n48_m3_status() != N48M3_ENABLED) return YES;
    st->embedded = nil;
    if (!n || !pb[0].embedded_head) return YES;
    NSMutableDictionary *snapshot = [NSMutableDictionary dictionary];
    id dev = [self device];
    for (uint32_t next = pb[0].embedded_head; next; next = pb[next - 1].embedded_next) {
        const N48PB *p = &pb[next - 1];
        N48BufSlot slot = st->buf[p->embedded.buffer_index];
        N48Buffer *b = slot.b;
        const void *bytes = [b isKindOfClass:[N48Buffer class]] && [b device] == dev ? [b contents] : NULL;
        NSMutableArray *objects = [NSMutableArray arrayWithCapacity:p->count];
        for (uint32_t k = 0; k < p->count; k++) {
            uint64_t handle = 0;
            id object = nil;
            if (n48eb_read(&p->embedded, bytes, bytes ? [b length] : 0, slot.off, k, &handle) && handle)
                object = n48eb_lookup(handle, p->embedded.kind, dev);
            if (!object) {
                N48_ONCE("Metal 57: invalid surfaced argument-buffer resource; using dummy (writable resources refuse the command)");
                if (p->embedded.kind == N48EB_STORAGE) { [self n48Fail:@"invalid surfaced writable texture; no storage dummy"]; return NO; }
                object = p->embedded.kind == N48EB_SAMPLER ? (id)n48_dummy_sampler(dev) : (id)n48_dummy_texture(dev);
            }
            if (!object) { [self n48Fail:@"no surfaced resource dummy"]; return NO; }
            [objects addObject:object];
        }
        snapshot[@(p->binding)] = objects;
    }
    [self n48Retain:snapshot]; st->embedded = snapshot;
    return YES;
}
// Writes the descriptors of one stage's set from the encoder's bound state (see the binding-model comment).
// Kill file /private/tmp/n48m-nowb210 (read once): misaligned compute bindings are again input-only copies.
// Photoshop text appeared only in parts of the canvas and vanished where it was moved. A dispatch binds the same
// buffer at several byte offsets that are not multiples of 4 (glyph / mask bytes); each such binding is an aligned copy of [offset, end)
// written back after the dispatch. The copy of a binding the shader only READS still held the bytes from before the dispatch,
// and its write-back (the whole tail of the buffer) overwrote what the dispatch had just written through another binding of that buffer.
// Now only bindings the shader may write are written back: the translator decorates every buffer its body never writes NonWritable.
// A module without the decoration (older cache) is treated as written, as before. Kill file /private/tmp/n48m-nowr280 (read once).
static BOOL n48wr280_off(void) { static int v = -1; if (v < 0) v = access("/private/tmp/n48m-nowr280", F_OK) == 0 ? 1 : 0; return v == 1; }
static BOOL n48wb210_off(void) { static int v = -1; if (v < 0) v = access("/private/tmp/n48m-nowb210", F_OK) == 0 ? 1 : 0; return v == 1; }
- (NSUInteger)n48WB210Count { return _wb210.count; }
- (void)n48WB210Flush {
    if (!_wb210.count) return;
    for (NSArray *e in _wb210) {
        N48Buffer *cpy = e[0], *dst = e[1]; const VkBufferCopy rg = { .srcOffset = 0, .dstOffset = [e[2] unsignedLongLongValue], .size = [e[3] unsignedLongLongValue] };
        vkCmdCopyBuffer(_vk, [cpy vkBuffer], [dst vkBuffer], 1, &rg);
    }
    n48_full_barrier(_vk);
    static _Atomic int told; if (atomic_fetch_add(&told, 1) < 6) N48LOG("Metal 210: %lu misaligned compute buffer binding(s) written back after the dispatch", (unsigned long)_wb210.count);
    [_wb210 removeAllObjects];
}
- (BOOL)n48FillSet:(VkDescriptorSet)set bindings:(const N48PB *)pb count:(uint32_t)n state:(const N48StageState *)st stage:(const char *)nm {
    if (!strcmp(nm, "compute")) [_wb210 removeAllObjects];   // Only this dispatch's copies are written back
    if (!n48_rt_fill(self,set,pb,n,st)) return NO; // M72
    enum { MAXW = 96, MAXI = 640 };
    if (n > MAXW) { [self n48Fail:[NSString stringWithFormat:@"%s stage has %u descriptors (> %d)", nm, n, MAXW]]; return NO; }
    VkWriteDescriptorSet w[MAXW]; VkDescriptorBufferInfo bi[MAXI]; VkDescriptorImageInfo ii[MAXI]; VkBufferView bv[MAXI]; uint32_t nbi = 0, nii = 0; __unsafe_unretained id dev = _devU; if (!dev) { _devU = [self device]; dev = _devU; }
    for (uint32_t i = 0; i < n; i++) {
        const N48PB *p = &pb[i];
        if (p->count > MAXI - nbi || p->count > MAXI - nii) { [self n48Fail:[NSString stringWithFormat:@"%s binding %u: too many array descriptors", nm, p->binding]]; return NO; }
        if (n48_rt_special(p,st)) { w[i]=(VkWriteDescriptorSet){0}; continue; } // M72
        w[i] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = p->binding, .descriptorCount = p->count, .descriptorType = p->type };
        switch (p->type) {
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER: case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER: {
            // Metal 52 BEGIN fill_table: step E. The translator's address table (binding 640..671 of the stage's own set): the device
            // addresses of the buffers bound right now, written into the command buffer's upload ring for this one set.
            if (p->binding >= N48M3H_TABLE_FIRST && p->binding < N48M3H_TABLE_LAST && p->count == 1 && p->type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER && n48_m3_status() == N48M3_ENABLED) {
                uint64_t a_[N48M3H_BUFFERS], tw_[N48M3H_TABLE_WORDS];
                for (uint32_t k = 0; k < N48M3H_BUFFERS; k++) { if ([[st->buf[k].b heap] isKindOfClass:[N48MemoryHeap class]]) (void)[st->buf[k].b vkBuffer]; a_[k] = n48m3h_bound_address(st->buf[k].b ? [st->buf[k].b n48M3Address] : 0, (uint64_t)st->buf[k].off); } // M65
                n48m3h_table_fill(tw_, a_);
                N48Buffer *tb_ = nil; NSUInteger to_ = 0;
                if (![self n48Bytes:tw_ length:sizeof tw_ buffer:&tb_ offset:&to_]) return NO;
                w[i].pBufferInfo = &bi[nbi]; bi[nbi++] = (VkDescriptorBufferInfo){ [tb_ vkBuffer], to_, sizeof tw_ };
                break;
            }
            // Metal 52 END fill_table
            if (p->binding >= 32) { [self n48Fail:[NSString stringWithFormat:@"%s binding %u: buffer descriptor outside the [[buffer(n)]] band 0..31 (synthetic address table? not supported)", nm, p->binding]]; return NO; }
            w[i].pBufferInfo = &bi[nbi];
            NSUInteger align = p->type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ? N48R.lim.minUniformBufferOffsetAlignment : N48R.lim.minStorageBufferOffsetAlignment;
            for (uint32_t k = 0; k < p->count; k++) {
                uint32_t ix = p->binding + k; N48BufSlot s = ix < 31 ? st->buf[ix] : (N48BufSlot){ nil, 0 }; N48Buffer *b = s.b; NSUInteger off = s.off;
                if (!b) { N48LOG("WARN %s buffer(%u) is used by the shader but was never bound: zero-filled dummy", nm, ix); b = n48_dummy_buffer(dev); off = 0; }
                if (!b) { [self n48Fail:@"no dummy buffer"]; return NO; }
                if (align && off % align) {
                    // Metal accepts any byte offset for a buffer binding, Vulkan only multiples of the device's alignment (4).
                    // Apple's OpenGL layer binds client vertex / index data where the application put it: Unigine Heaven's first frames bound
                    // "compute buffer(0)" at offset 38190, the command buffer was failed and nothing was drawn. The bytes from the offset to the
                    // end of the buffer are now bound through an aligned copy: in a compute encoder a GPU copy recorded right here (exact, the
                    // contents at execution time), in a render encoder (no copy can be recorded inside a render pass) the bytes the CPU sees
                    // now, when the buffer has CPU contents and the range is at most 4 MiB. What the shader WRITES to such a binding is lost
                    // (it goes to the copy); the cases seen are inputs.
                    const NSUInteger blen = [b length]; N48Buffer *cb_ = nil; NSUInteger co_ = 0; BOOL done = NO;
                    static _Atomic int told;
                    if (off < blen) {
                        const NSUInteger n_ = blen - off;
                        if (!strcmp(nm, "compute") && n_ <= (64u << 20)) {
                            NSError *ae = nil;
                            cb_ = [[N48Buffer alloc] initWithDevice:dev length:(n_ + 3) & ~(NSUInteger)3 options:MTLResourceStorageModeShared | (N48P.on ? N48_OPT_NOZERO : 0) error:&ae];
                            if (cb_) {
                                [self n48Retain:b]; [self n48Retain:cb_];
                                const VkBufferCopy rg = { .srcOffset = off, .dstOffset = 0, .size = n_ };
                                vkCmdCopyBuffer(_vk, [b vkBuffer], [cb_ vkBuffer], 1, &rg); n48_full_barrier(_vk);
                                done = YES;
                                // What the kernel writes into the copy goes back to the application's buffer after the
                                // dispatch. MPSGraph concatenates float16 tensors by writing the second input at an odd half offset (13 channels
                                // = byte offset 26): its output was lost and the region kept old / uninitialised bytes (NaN; lol-test/mlcat).
                                if (!n48wb210_off() && (p->wr || n48wr280_off())) { if (!_wb210) _wb210 = [NSMutableArray array]; [_wb210 addObject:@[ cb_, b, @(off), @(n_) ]]; }
                                else if (!n48wb210_off()) { static _Atomic int t280; if (atomic_fetch_add(&t280, 1) < 4) N48LOG("Metal 280: %s buffer(%u) offset %lu is read only (NonWritable): its aligned copy is not written back", nm, ix, (unsigned long)off); }
                            }
                        } else if ([b contents] && n_ <= (4u << 20)) done = [self n48Bytes:(const uint8_t *)[b contents] + off length:n_ buffer:&cb_ offset:&co_];
                    }
                    if (!done) { [self n48Fail:[NSString stringWithFormat:@"%s buffer(%u) offset %lu is not a multiple of %lu", nm, ix, (unsigned long)off, (unsigned long)align]]; return NO; }
                    if (atomic_fetch_add(&told, 1) < 6) N48LOG("Metal 155: %s buffer(%u) offset %lu is not a multiple of %lu: bound through an aligned copy of %lu bytes (%s)", nm, ix, (unsigned long)off, (unsigned long)align, (unsigned long)(blen - off), !strcmp(nm, "compute") ? "GPU copy" : "CPU bytes at encode time");
                    VkDeviceSize range = p->dynamicRange ? MIN(blen - off, p->dynamicRange) : VK_WHOLE_SIZE;
                    bi[nbi++] = (VkDescriptorBufferInfo){ [cb_ vkBuffer], co_, range };
                    continue;
                }
                [self n48Retain:b];
                VkDeviceSize range = VK_WHOLE_SIZE;
                if (p->dynamicRange) {
                    // A nonzero dynamic offset requires an explicit range entirely inside the buffer.
                    NSUInteger len = [b length];
                    if (off >= len) { [self n48Fail:@"GL buffer offset outside the buffer"]; return NO; }
                    range = MIN(len - off, p->dynamicRange);
                    if (n48dc_dynamic_fits(off, len, p->dynamicRange, align)) off = 0;
                }
                bi[nbi++] = (VkDescriptorBufferInfo){ [b vkBuffer], off, range };
            }
            break; }
        case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
            if (p->binding < 32 || p->binding >= 160) { [self n48Fail:[NSString stringWithFormat:@"%s binding %u: sampled image outside the texture band 32..159", nm, p->binding]]; return NO; }
            w[i].pImageInfo = &ii[nii];
            for (uint32_t k = 0; k < p->count; k++) {
                uint32_t ix = p->binding - 32 + k; N48Texture *t = pb[i].embedded.kind ? n48eb_object(st, &pb[i], k) : (ix < 128 ? st->tex[ix] : nil);
                if (!t) { N48LOGR("WARN %s texture(%u) is used by the shader but was never bound: 1x1 dummy", nm, ix); t = n48_dummy_texture(dev); }
                if (!t) { [self n48Fail:@"no dummy texture"]; return NO; }
                // roadmap-4k160 Metal 38: a multisample texture is allowed exactly where the shader declares texture2d_ms (SPIR-V
                // OpTypeImage MS=1, read with OpImageFetch Sample); Skia Graphite (Chromium) reads its MSAA targets this way. Every
                // mismatch is still refused: an MS image in a single-sample slot, or a single-sample (or dummy) image in an MS slot.
                if (p->ms && [t n48Samples] <= 1) { [self n48Fail:[NSString stringWithFormat:@"%s texture(%u): the shader reads a multisample texture (texture2d_ms) but a single-sample texture is bound", nm, ix]]; return NO; }
                if (!p->ms && [t n48Samples] > 1) { [self n48Fail:[NSString stringWithFormat:@"%s texture(%u): a %lu-sample texture is bound to a sampled-image slot; sampling a multisample texture (texture2d_ms) is not supported - resolve it first", nm, ix, (unsigned long)[t n48Samples]]]; return NO; }   // bundle 10
                [self n48Retain:t];
                ii[nii++] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, [t vkView], n48_m3_sample_layout(t) };
            }
            break;
        case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER: {
            if (n48_is_ws() || p->binding < 480 || p->binding >= 608 || p->count > 608-p->binding) {
                [self n48Fail:@"invalid storage texel-buffer binding"]; return NO;
            }
            w[i].pTexelBufferView = &bv[nbi];
            for (uint32_t k=0; k<p->count; k++) {
                N48Texture *t = p->embedded.kind ? n48eb_object(st,p,k) : st->tex[p->binding-480+k];
                bv[nbi] = [t n48StorageBufferView];
                if (!bv[nbi++]) { [self n48Fail:@"missing or unsupported storage texel view"]; return NO; }
                [self n48Retain:t];
            }
            break; }
        case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER: {
            if (n48_is_ws() || p->binding < 32 || p->binding >= 160 || p->count > 160-p->binding) { [self n48Fail:@"invalid texel-buffer binding"]; return NO; }   // Not only OpenGL
            w[i].pTexelBufferView=&bv[nbi];
            for (uint32_t k=0;k<p->count;k++) {
                N48Texture *t=st->tex[p->binding-32+k]; bv[nbi]=[t n48GLBufferView];
                if (!bv[nbi++]) { [self n48Fail:@"GL texture-buffer missing or wrong target"]; return NO; }
                [self n48Retain:t];
            }
            break; }
        case VK_DESCRIPTOR_TYPE_SAMPLER:
            if (p->binding < 160 || p->binding >= 192) { [self n48Fail:[NSString stringWithFormat:@"%s binding %u: sampler outside the band 160..191", nm, p->binding]]; return NO; }
            w[i].pImageInfo = &ii[nii];
            for (uint32_t k = 0; k < p->count; k++) {
                VkSampler vs = p->stat;
                if (!vs) {
                    uint32_t ix = p->binding - 160 + k; N48SamplerState *s = p->embedded.kind ? n48eb_object(st, p, k) : (ix < 16 ? st->smp[ix] : nil);
                    if (!s) { N48LOG("WARN %s sampler(%u) is used by the shader but was never bound: default nearest/clamp sampler", nm, ix); s = n48_dummy_sampler(dev); }
                    if (!s) { [self n48Fail:@"no dummy sampler"]; return NO; }
                    [self n48Retain:s]; vs = [s vkSampler];
                }
                ii[nii++] = (VkDescriptorImageInfo){ vs, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
            }
            break;
        case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
            if (p->binding < 480 || p->binding >= 608) { [self n48Fail:[NSString stringWithFormat:@"%s binding %u: storage image outside the band 480..607", nm, p->binding]]; return NO; }
            w[i].pImageInfo = &ii[nii];
            for (uint32_t k = 0; k < p->count; k++) {
                uint32_t ix = p->binding - 480 + k; N48Texture *t = pb[i].embedded.kind ? n48eb_object(st, &pb[i], k) : (ix < 128 ? st->tex[ix] : nil);
                if (!t) {   // Metal lets a kernel declare writable textures it never touches (ANGLE's 3D mipmap kernel binds only the levels that exist):
                            // the slot gets another storage texture bound to the same dispatch as a stand-in (never written: the shader guards it). No stand-in: refused as before.
                    for (uint32_t j = 0; j < n && !t; j++) {
                        if (pb[j].type != VK_DESCRIPTOR_TYPE_STORAGE_IMAGE || pb[j].embedded.kind) continue;
                        for (uint32_t kk = 0; kk < pb[j].count && !t; kk++) { uint32_t jx = pb[j].binding - 480 + kk; if (jx < 128 && jx != ix) t = st->tex[jx]; }
                    }
                    if (t) { static _Atomic int told232; if (atomic_fetch_add(&told232, 1) < 8) N48LOG("Metal 232: %s writable texture(%u) was never bound: another bound storage texture stands in (not written)", nm, ix); }
                }
                if (!t) { [self n48Fail:[NSString stringWithFormat:@"%s: writable texture(%u) is used by the shader but was never bound", nm, ix]]; return NO; }
                if ([t n48IsBC]) { [self n48Fail:@"BC textures cannot be storage images"]; return NO; }
                if ([t n48Samples] > 1) { [self n48Fail:[NSString stringWithFormat:@"%s: writable texture(%u) is a %lu-sample texture: a multisample texture cannot be written by a shader here (it has no storage usage)", nm, ix, (unsigned long)[t n48Samples]]]; return NO; }
                [self n48Retain:t];
                ii[nii++] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, [t n48StorageView], VK_IMAGE_LAYOUT_GENERAL };   // storage images: single-level, identity-swizzle view of every layer
            }
            break;
        case VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT:   // 11e-2: [[color(n)]] = binding 192+n = the encoder's colour attachment n, read in place (GENERAL)
            if (p->binding < 192 || p->binding >= 200) { [self n48Fail:[NSString stringWithFormat:@"%s binding %u: input attachment outside the colour band 192..199", nm, p->binding]]; return NO; }
            w[i].pImageInfo = &ii[nii];
            for (uint32_t k = 0; k < p->count; k++) {
                uint32_t ix = p->binding - 192 + k; N48Texture *t = ix < 8 ? st->att[ix] : nil;
                if (!t) { [self n48Fail:[NSString stringWithFormat:@"%s: [[color(%u)]] is read by the shader but the pass has no colour attachment %u", nm, ix, ix]]; return NO; }
                [self n48Retain:t];
                ii[nii++] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, [t n48AttViewLevel:0], VK_IMAGE_LAYOUT_GENERAL };
            }
            break;
        default: [self n48Fail:[NSString stringWithFormat:@"%s binding %u: descriptor type %d not supported (texel buffer)", nm, p->binding, p->type]]; return NO;
        }
    }
    if (n48rt_live) { for(uint32_t i=0;i<n;i++) if(w[i].descriptorCount) vkUpdateDescriptorSets(N48R.dev,1,&w[i],0,NULL); }   // reviewer: one call per write only once ray objects exist; every other process keeps the single batched call
    else vkUpdateDescriptorSets(N48R.dev, n, w, 0, NULL); // M72
    return YES;
}
@end
