//
//  Navi48CommandBuffer.m — the CRC check, batched submission, MTLCommandQueue, IOSurface coherency and VRAM shadow use of a command buffer.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

// CRC diagnostic, completion time (fence done, the copy ran): A1, B, A2. Returns the record the present step uses for C (nil when the check cannot run).
n48crc_rec_t *n48s_crc_check(N48Texture *dt, int slot, uint64_t seq) {
    const uint8_t *src = [dt n48IBase]; IOSurfaceRef ios = [dt n48IOSRef];
    uint8_t scratch[16384]; if (!src || !ios || N48S.pitch > sizeof scratch || slot < 0 || slot >= N48DF_MAX_SLOTS) return NULL;
    if (!N48S.map[slot]) {
        void *m = NULL; VkResult mr = vkMapMemory(N48R.dev, N48S.mem[slot], 0, VK_WHOLE_SIZE, 0, &m);
        if (mr != VK_SUCCESS || !m) { if (!N48C.mapfail++) N48LOG("scanout: CRC diagnostic: vkMapMemory(slot %d) = %d: the slot CRC is skipped", slot, mr); return NULL; }
        N48S.map[slot] = m;
    }
    n48crc_rec_t *r = calloc(1, sizeof *r); if (!r) return NULL;
    r->ios = (IOSurfaceRef)CFRetain(ios); r->base = src; r->pitch = N48S.pitch; r->rowbytes = N48S.pitch; r->h = N48S.ph; r->step = atomic_load(&N48C.step); r->sid = IOSurfaceGetID(ios); r->slot = slot; r->seq = seq;
    n48crc_samp_t a2, b; uint64_t t0 = n48_now(), ts = 0; int doslot = !atomic_load(&N48C.noslot);
    n48crc_sample(&r->a1, src, r->pitch, r->rowbytes, r->h, r->step, scratch);
    if (doslot) { uint64_t t1 = n48_now(); n48crc_sample(&b, (const uint8_t *)N48S.map[slot], r->pitch, r->rowbytes, r->h, r->step, scratch); ts = n48_now() - t1; }
    n48crc_sample(&a2, src, r->pitch, r->rowbytes, r->h, r->step, scratch);
    uint64_t dtn = n48_now() - t0;
    pthread_mutex_lock(&N48C.mu);
    int later = 0; for (int i = 0; i < 8; i++) if (N48C.surf[i].sid == r->sid) { later = N48C.surf[i].seq > seq; break; }
    int f = n48crc_account(&N48C.st, &r->a1, &a2, doslot ? &b : NULL, dtn, ts, later); r->unst = (f & N48CRC_F_UNSTABLE) != 0;
    int lg = f && N48C.st.logged < 20 ? (int)++N48C.st.logged : 0;
    pthread_mutex_unlock(&N48C.mu);
    if (lg) {
        uint32_t d1[8] = { 0 }, d2[8] = { 0 }; int n1 = doslot ? n48crc_diff(&r->a1, &b, d1, 8) : 0, n2 = n48crc_diff(&r->a1, &a2, d2, 8);
        N48LOG("scanout: CRC MISMATCH #%d: seq %llu surface %u slot %d step %u:%s%s slot!=src rows %d (y: %u %u %u %u), src-unstable rows %d (y: %u %u %u %u), %s, check cost %.0f us (slot read %.0f us)", lg, (unsigned long long)seq, r->sid, slot, r->step,
               (f & N48CRC_F_SLOT_NE) ? " SLOT_NE_SRC" : "", (f & N48CRC_F_UNSTABLE) ? " SRC_UNSTABLE" : "", n1, d1[0], n1 > 1 ? d1[1] : 0, n1 > 2 ? d1[2] : 0, n1 > 3 ? d1[3] : 0,
               n2, d2[0], n2 > 1 ? d2[1] : 0, n2 > 2 ? d2[2] : 0, n2 > 3 ? d2[3] : 0,
               later ? "a LATER command buffer for this surface was submitted" : "NO later command buffer: written outside our command buffers", dtn / 1000.0, ts / 1000.0);
    }
    return r;
}

// ---------------------------------------------------------------------------------------------------------------
// Batched submission. Apple's OpenGL layer commits a command buffer for every glBufferSubData of a buffer the
// current one uses (GLDContextRec::flushResource -> flushContext -> -commitAndWaitUntilSubmitted): Euro Truck Simulator 2 committed
// 15 000 - 39 000 command buffers a second, and each one cost a kernel submission, a fence, a fence wait on the completion thread and
// the queue lock it shares with -dealloc (sample of the game at 8 FPS: a third of the main thread in -commitAndWaitUntilSubmitted).
// A PLAIN command buffer (no IOSurface touched, no display slot, no events, no deferred drawable, no shadow bookkeeping, not a Metal 4
// queue, not WindowServer) is no longer submitted alone: up to N48B_MAX of them of the SAME queue go to the GPU in ONE vkQueueSubmit
// with ONE fence, in commit order. The batch is sent when it is full, when any other command buffer is submitted (before it, so the
// GPU order stays the commit order of the process), when someone waits on a command buffer (-waitUntilScheduled / -waitUntilCompleted),
// and at the latest N48B_DELAY_NS after its first command buffer. Off: /private/tmp/n48m-nobatch or /Library/GPUBundles/Navi48Metal.nobatch.
// ---------------------------------------------------------------------------------------------------------------
// An OpenCL process waits for nearly every kernel (Geekbench calls clWaitForEvents after each one; its
// machine-learning workloads run hundreds of small kernels per image), so the submit -> completion round trip is its speed. Measured
// (lol-test/ocl/bench, launch + clFinish): 0.115 ms batched, 0.099 ms submitted at once; raw Vulkan (lol-test/fencelat) sees an
// empty submit signalled after ~39 us when the fence is polled and ~49 us through vkWaitForFences. So in an OpenCL process command
// buffers are not batched and the completion thread polls the fence for up to 150 us before it blocks.
// Off: /private/tmp/n48m-nocl221 (read once).
static BOOL n48cl221_latency(void) {   // Asked at every use (the process becomes an OpenCL one at its first OpenCL pipeline)
    static int off = -1; if (off < 0) off = access("/private/tmp/n48m-nocl221", F_OK) == 0;
    return !off && n48cl220_process();
}
static void n48cl221_spin(VkFence f) {
    if (!n48cl221_latency() || !vkGetFenceStatus) return;
    const uint64_t end = n48_now() + 150000ull;
    while (vkGetFenceStatus(N48R.dev, f) == VK_NOT_READY && n48_now() < end) {}
}
@implementation N48FenceBox
- (void)dealloc {
    if (N48R.ok && f) {
        if (!timedOut || vkGetFenceStatus(N48R.dev, f) != VK_NOT_READY) vkDestroyFence(N48R.dev, f, NULL);
    }
}
@end
struct N48B_s N48B = { .mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER };
static NSMutableArray *n48b_cbs;
static N48CommandQueue *n48b_q;
static _Atomic uint64_t n48b_why[5];   // why batches were sent
BOOL n48b_on(void) {
    int v = atomic_load(&N48B.state);
    if (!v) {
        v = (n48_is_ws() || access("/private/tmp/n48m-nobatch", F_OK) == 0 || access("/Library/GPUBundles/Navi48Metal.nobatch", F_OK) == 0) ? 2 : 1; atomic_store(&N48B.state, v);
        if (v == 1) N48LOG("Metal 178: plain command buffers are submitted in batches of up to %d (at most %llu us late; /private/tmp/n48m-nobatch turns it off)", N48B_MAX, N48B_DELAY_NS / 1000ull);
    }
    return v == 1;
}
// Decouple per-queue command-pool lock, VkCommandBuffer/VkFence recycling, and off-thread reset from n48b_on()
// so WindowServer benefits without enabling multi-CB batching. Kill file /private/tmp/n48m-nocbrecycle (read once).
BOOL n48_cb_recycle_on(void) {
    static _Atomic int st; int v = atomic_load_explicit(&st, memory_order_relaxed);
    if (!v) {
        v = access("/private/tmp/n48m-nocbrecycle", F_OK) == 0 ? 2 : 1;
        atomic_store_explicit(&st, v, memory_order_relaxed);
        if (v == 2) N48LOG("command-buffer/fence recycling OFF (/private/tmp/n48m-nocbrecycle)");
    }
    return v == 1;
}
// Single process-wide FIFO async submit worker (N48R.sq, bounded depth 16).
// Kill file /private/tmp/n48m-noasyncsub (read once).
#define N48_SQ_MAX 16
static _Atomic int n48_sq_depth;
static __thread int n48_on_sq;
static void n48_sq_scope_end(int *active) {
    if (*active) {
        n48_on_sq = 0;
        atomic_fetch_sub_explicit(&n48_sq_depth, 1, memory_order_release);
    }
}
BOOL n48_asyncsub_on(void) {
    static _Atomic int st; int v = atomic_load_explicit(&st, memory_order_relaxed);
    if (!v) {
        v = access("/private/tmp/n48m-noasyncsub", F_OK) == 0 ? 2 : 1;
        atomic_store_explicit(&st, v, memory_order_relaxed);
        if (v == 1) N48LOG("single-FIFO async submit worker ON (depth cap %d; /private/tmp/n48m-noasyncsub turns it off)", N48_SQ_MAX);
        else N48LOG("async submit worker OFF (/private/tmp/n48m-noasyncsub)");
    }
    return v == 1;
}
void n48_submit_drain(void) {
    if (n48_on_sq || !N48R.sq) return;
    if (atomic_load_explicit(&n48_sq_depth, memory_order_acquire) == 0) return;
    dispatch_sync(N48R.sq, ^{});
}
// Call with N48B.mu held (recursive: a scheduled / completed handler may commit again on this thread).
void n48b_flush_locked(int why) {
    const NSUInteger n = n48b_cbs.count;
    if (!n) return;
    atomic_fetch_add(&n48b_why[why], 1);
    NSArray *cbs = [n48b_cbs copy]; [n48b_cbs removeAllObjects];
    N48CommandQueue *q = n48b_q; n48b_q = nil;
    const uint64_t t0 = N48B.t0; N48B.gen++;
    VkCommandBuffer v[N48B_MAX]; uint32_t k = 0;
    for (N48CommandBuffer *cb in cbs) v[k++] = [cb vk];
    NSError *err = nil; BOOL ok = YES;
    N48FenceBox *box = [[N48FenceBox alloc] init];
    VkFenceCreateInfo fc = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkResult r = vkCreateFence(N48R.dev, &fc, NULL, &box->f);
    if (r != VK_SUCCESS) { box->f = VK_NULL_HANDLE; err = n48_err(52, [NSString stringWithFormat:@"vkCreateFence = %d", r]); ok = NO; }
    if (ok) {
        for (N48CommandBuffer *cb in cbs) [cb n48SetFenceBox:box fence:box->f];
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = k, .pCommandBuffers = v };
        n48_submit_drain();   // Preserve global FIFO order relative to any prior async-queued non-batchable CB
        n48_qlock();
        for (N48CommandBuffer *cb in cbs) [cb n48CBSubmit:t0];   // Stage 0b (logs only when its switch is on)
        r = vkQueueSubmit(N48R.q, 1, &si, box->f);
        pthread_mutex_unlock(&N48R.qlock);
        if (r != VK_SUCCESS) { err = n48_err(53, [NSString stringWithFormat:@"vkQueueSubmit = %d%s (batch of %u)", r, r == VK_ERROR_DEVICE_LOST ? " (DEVICE_LOST)" : "", k]); ok = NO; }
    }
    const uint64_t t1 = n48_now();
    const uint64_t nf = atomic_fetch_add(&N48B.flushes, 1) + 1, nc = atomic_fetch_add(&N48B.cbs, n) + n;
    if (nf <= 3 || nf % 20000 == 0) N48LOG("Metal 178: batch #%llu: %u command buffers in one submission (%llu command buffers in %llu submissions so far; sent because full %llu, other buffer %llu, a wait %llu, timer %llu, other queue %llu)%s", (unsigned long long)nf, k, (unsigned long long)nc, (unsigned long long)nf,
        (unsigned long long)atomic_load(&n48b_why[0]), (unsigned long long)atomic_load(&n48b_why[1]), (unsigned long long)atomic_load(&n48b_why[2]), (unsigned long long)atomic_load(&n48b_why[3]), (unsigned long long)atomic_load(&n48b_why[4]), ok ? "" : " FAILED");
    if (!ok) {
        for (N48CommandBuffer *cb in cbs) {
            [cb n48DpRetainUnknown:VK_ERROR_UNKNOWN];
            [cb didScheduleWithStartTime:t0 endTime:t1 error:err];
            if (![cb n48DpUncertain:VK_ERROR_UNKNOWN]) [cb n48PoolDone];
            else [cb n48PoolTimeout:VK_ERROR_UNKNOWN];
            [cb n48CBDrop]; [cb n48DispDone:VK_ERROR_UNKNOWN]; [cb n48PdFire]; [cb n48SignalEvents];
            [q commandBufferDidComplete:cb startTime:t0 completionTime:t1 error:err];
        }
        return;
    }
    if (n48bk_on()) for (N48CommandBuffer *cb in cbs) [cb n48BkIn];
    for (N48CommandBuffer *cb in cbs) [cb didScheduleWithStartTime:t0 endTime:t1 error:nil];
    const VkFence fence = box->f; const uint64_t tenq = n48_now();
    dispatch_async([q n48CQ], ^{
        n48bk_tl_completion = 1;
        __attribute__((cleanup(n48bk_tl_clear))) int bkScope_ = 0; (void)bkScope_;
        n48t_add(&T1.wake, n48_now() - tenq);
        VkResult wr = VK_TIMEOUT; int slices = 0;
        n48cl221_spin(fence);
        while (wr == VK_TIMEOUT && slices < 30) {   // 2 s slices, 60 s cap (as for a single command buffer)
            wr = vkWaitForFences(N48R.dev, 1, &fence, VK_TRUE, 2000000000ULL); slices++;
            if (wr == VK_TIMEOUT) N48LOG("vkWaitForFences (batch of %u): slice %d timed out", k, slices);
        }
        NSError *werr = wr == VK_SUCCESS ? nil : n48_err(54, [NSString stringWithFormat:@"vkWaitForFences = %d%s", wr, wr == VK_ERROR_DEVICE_LOST ? " (DEVICE_LOST)" : wr == VK_TIMEOUT ? " (TIMEOUT: HUNG?)" : ""]);
        n48t_add(&T1.gpu, n48_now() - t1);
        for (N48CommandBuffer *keep in cbs) {
            n48ctr_keep_uncertain(keep, wr);
            n48_heap_keep_uncertain(keep, wr);
            [keep n48DpRetainUnknown:wr];
            if (wr == VK_SUCCESS || (wr == VK_ERROR_DEVICE_LOST && ![keep n48DpUncertain:wr])) [keep n48PoolDone];
            else [keep n48PoolTimeout:wr];
            [keep n48CBFence:(int)wr]; [keep n48DispDone:wr]; [keep n48PdFire]; [keep n48SignalEvents];
            [q commandBufferDidComplete:keep startTime:t1 completionTime:n48_now() error:werr];
            [keep n48AfterComplete:wr];
        }
        if (!werr) n48_mark_clean();
    });
}
void n48b_flush(int why) {
    if (atomic_load(&N48B.state) != 1) return;
    pthread_mutex_lock(&N48B.mu); n48b_flush_locked(why); pthread_mutex_unlock(&N48B.mu);
}
// A WAITER NO LONGER WAITS FOR THE BATCH TIMER. -commit reaches the queue (n48b_add) asynchronously, so the
// flush in -waitUntilCompleted often ran BEFORE its command buffer was in the batch: the buffer then sat in the batch until the
// dispatch_after timer fired, and GCD stretched that 150 us timer to ~1 ms (timer coalescing). Every commit + waitUntilCompleted of a
// plain command buffer took 1.08 ms instead of 0.055 ms (lol-test/rtt; /private/tmp/n48m-nobatch: 0.055 ms) - Geekbench 7 waits on
// nearly every command buffer. Now the waiter marks the buffer under N48B.mu and n48b_add sends a marked buffer at once; the timer is
// a STRICT dispatch source with no leeway, so a batch nobody waits for leaves after 150 us as intended. Kill file
// /private/tmp/n48m-nowait214 (read once).
static BOOL n48w214_off(void) { static int v = -1; if (v < 0) v = access("/private/tmp/n48m-nowait214", F_OK) == 0 ? 1 : 0; return v == 1; }
static void n48b_arm_timer(uint64_t g) {
    if (n48w214_off()) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)N48B_DELAY_NS), dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
            pthread_mutex_lock(&N48B.mu); if (N48B.gen == g) n48b_flush_locked(N48B_TIMER); pthread_mutex_unlock(&N48B.mu);
        });
        return;
    }
    dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, DISPATCH_TIMER_STRICT, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0));
    if (!t) { n48b_flush_locked(N48B_TIMER); return; }
    dispatch_source_set_timer(t, dispatch_time(DISPATCH_TIME_NOW, (int64_t)N48B_DELAY_NS), DISPATCH_TIME_FOREVER, 0);
    __block dispatch_source_t keep = t;
    dispatch_source_set_event_handler(t, ^{
        pthread_mutex_lock(&N48B.mu); if (N48B.gen == g) n48b_flush_locked(N48B_TIMER); pthread_mutex_unlock(&N48B.mu);
        dispatch_source_cancel(keep); keep = nil;
    });
    dispatch_resume(t);
}
static void n48b_add(N48CommandQueue *q, N48CommandBuffer *cb) {
    pthread_mutex_lock(&N48B.mu);
    if (n48b_q && n48b_q != q) n48b_flush_locked(N48B_QUEUE);   // one queue per batch: completions stay in order on each queue's completion thread
    if (!n48b_cbs) n48b_cbs = [NSMutableArray array];
    if (!n48b_cbs.count) {
        N48B.t0 = n48_now(); const uint64_t g = ++N48B.gen;
        n48b_arm_timer(g);   // Strict timer
    }
    [n48b_cbs addObject:cb]; n48b_q = q;
    if (n48b_cbs.count >= N48B_MAX) n48b_flush_locked(N48B_FULL);
    else if (!n48w214_off() && [cb n48Waited214]) n48b_flush_locked(N48B_WAIT);   // Its waiter is already waiting
    pthread_mutex_unlock(&N48B.mu);
}

@implementation N48CommandQueue
- (instancetype)initWithDevice:(id)dev descriptor:(id)desc error:(NSError **)err {
    // n48NewQueue opens RADV before allocating this object. Returning nil here
    // before super init lets ARC run _MTLCommandQueue dealloc on unset dispatch
    // storage (the observed dispatch_release(NULL) crash).
    id qd = desc ? [desc copy] : [[NSClassFromString(@"MTLCommandQueueDescriptor") alloc] init];
    if ([[qd valueForKey:@"maxCommandBufferCount"] unsignedIntegerValue] == 0) [qd setValue:@64 forKey:@"maxCommandBufferCount"];   // base asserts on 0
    if ((n48b_on() || n48_cb_recycle_on()) && [[qd valueForKey:@"maxCommandBufferCount"] unsignedIntegerValue] < 256) [qd setValue:@256 forKey:@"maxCommandBufferCount"];   // Keep ample in-flight slots for batching / async pipelining
    self = [super initWithDevice:dev descriptor:qd];
    if (!self) { if (err) *err = n48_err(50, @"_MTLCommandQueue initWithDevice:descriptor: returned nil"); return nil; }
    VkCommandPoolCreateInfo cpc = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = N48R.qfi,
                                    .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    VkResult r = vkCreateCommandPool(N48R.dev, &cpc, NULL, &_pool);
    if (r != VK_SUCCESS) { if (err) *err = n48_err(51, [NSString stringWithFormat:@"vkCreateCommandPool = %d", r]); return nil; }
    _ndev = dev; _cq = dispatch_queue_create("navi48.completion", DISPATCH_QUEUE_SERIAL);
    pthread_mutex_init(&_plk, NULL); _rcl = OS_UNFAIR_LOCK_INIT;
    N48LOG("N48CommandQueue %p: pool %p", (__bridge void *)self, (void *)_pool);
    return self;
}
- (void)dealloc {
    if (N48R.ok) {
        for (int i = 0; i < _nrf; i++) if (_rf[i]) vkDestroyFence(N48R.dev, _rf[i], NULL);
        if (_pool) vkDestroyCommandPool(N48R.dev, _pool, NULL);   // destroying the pool frees the kept command buffers too
    }
    pthread_mutex_destroy(&_plk);
}
N48_DNR(N48CommandQueue)
- (VkCommandPool)pool { return _pool; }
- (pthread_mutex_t *)n48PoolLock { return &_plk; }
- (dispatch_queue_t)n48CQ { return _cq; }
- (VkCommandBuffer)n48TakeCB { VkCommandBuffer c = VK_NULL_HANDLE; os_unfair_lock_lock(&_rcl); if (_nrc) c = _rc[--_nrc]; os_unfair_lock_unlock(&_rcl); return c; }
- (BOOL)n48GiveCB:(VkCommandBuffer)c { BOOL ok = NO; os_unfair_lock_lock(&_rcl); if (_nrc < 256) { _rc[_nrc++] = c; ok = YES; } os_unfair_lock_unlock(&_rcl); return ok; }
- (VkFence)n48TakeFence { VkFence f = VK_NULL_HANDLE; os_unfair_lock_lock(&_rcl); if (_nrf) f = _rf[--_nrf]; os_unfair_lock_unlock(&_rcl); return f; }
- (BOOL)n48GiveFence:(VkFence)f { BOOL ok = NO; os_unfair_lock_lock(&_rcl); if (_nrf < 64) { _rf[_nrf++] = f; ok = YES; } os_unfair_lock_unlock(&_rcl); return ok; }
- (id)device { return _ndev; }
// ---- gap census: MTLCommandQueueSPI, sent by SkyLight right after -newCommandQueue (census rdt1). Priorities are recorded; there is one hardware queue. ----
// Return values as measured on an Apple-silicon Mac (mtlprobe apigaps): setGPUPriority: YES, the background setters NO.
- (BOOL)setGPUPriority:(NSUInteger)p { _gprio = p; N48_ONCE("queue setGPUPriority: recorded only"); return YES; }
- (BOOL)setGPUPriority:(NSUInteger)p offset:(uint16_t)o { (void)o; _gprio = p; return YES; }
- (BOOL)setBackgroundGPUPriority:(NSUInteger)p { _bprio = p; return NO; }
- (BOOL)setBackgroundGPUPriority:(NSUInteger)p offset:(uint16_t)o { (void)o; _bprio = p; return NO; }
- (BOOL)_setGPUPriority:(NSUInteger)p backgroundPriority:(NSUInteger)b { _gprio = p; _bprio = b; N48_ONCE("queue _setGPUPriority:backgroundPriority: recorded only"); return NO; }
- (NSUInteger)getGPUPriority { return _gprio; }
- (NSUInteger)getBackgroundGPUPriority { return _bprio; }
- (void)setCompletionQueue:(id)q { _compQ = q; N48_ONCE("queue setCompletionQueue: recorded only (completion handlers run on the bundle's completion thread)"); }
- (id)commandBuffer {
    N48LOGR("queue commandBuffer");
    return [[N48CommandBuffer alloc] initWithQueue:self retainedReferences:YES];
}
- (id)commandBufferWithUnretainedReferences {
    N48LOGR("queue commandBufferWithUnretainedReferences");
    return [[N48CommandBuffer alloc] initWithQueue:self retainedReferences:NO];
}
- (id)commandBufferWithDescriptor:(id)d {
    (void)d; N48LOGR("queue commandBufferWithDescriptor:");
    return [[N48CommandBuffer alloc] initWithQueue:self retainedReferences:YES];
}
- (void)n48SubmitOne:(N48CommandBuffer *)cb ok:(BOOL)ok err:(NSError *)err t0:(uint64_t)t0 isFrame:(BOOL)isFrame {
    VkFence fence = VK_NULL_HANDLE;
    if (ok) {
        fence = n48_cb_recycle_on() ? [self n48TakeFence] : VK_NULL_HANDLE;
        if (fence == VK_NULL_HANDLE) {
            VkFenceCreateInfo fc = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
            VkResult r = vkCreateFence(N48R.dev, &fc, NULL, &fence);
            if (r != VK_SUCCESS) { err = n48_err(52, [NSString stringWithFormat:@"vkCreateFence = %d", r]); ok = NO; }
        }
    }
    if (ok) {
        [cb setFence:fence];
        VkCommandBuffer vcb = [cb vk];
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &vcb };
        if(n48_m4_pool_lock(self))N48LOG("M95 submit %p BEFORE display admission",(__bridge void *)cb);
        const BOOL dpAdmitted = [cb n48DispAdmit];
        VkResult r = VK_ERROR_UNKNOWN;
        if (dpAdmitted) {
            if(n48_m4_pool_lock(self))N48LOG("M95 submit %p BEFORE queue lock",(__bridge void *)cb);
            n48_qlock();
            [cb n48DispTakeSeq];   // lock-free atomic sequence number in GPU submission order
            [cb n48CBSubmit:t0];   // Stage 0b
            if(n48_m4_pool_lock(self))N48LOG("M95 submit %p BEFORE vkQueueSubmit",(__bridge void *)cb);
            r = vkQueueSubmit(N48R.q, 1, &si, fence);
            if (r == VK_SUCCESS && n48if_on()) [cb n48IFRegister];   // Its signals are on the GPU now (under the queue lock: no later buffer is submitted before this)
            pthread_mutex_unlock(&N48R.qlock);
            if (r == VK_SUCCESS) [cb n48DispPostSubmit];   // outside N48R.qlock, before completion dispatch
        }
        N48LOGR("vkQueueSubmit = %d", r);
        if (r != VK_SUCCESS) { err = n48_err(53, [NSString stringWithFormat:@"vkQueueSubmit = %d%s", r, r == VK_ERROR_DEVICE_LOST ? " (DEVICE_LOST)" : ""]); ok = NO; }
    }
    uint64_t t1 = n48_now();
    if (!ok) [cb n48DpRetainUnknown:VK_ERROR_UNKNOWN]; // error schedule handlers may release references
    if (ok && n48bk_on()) [cb n48BkIn];   // On the GPU from now on
    const BOOL lateSched = ok && [cb n48LateSchedule];   // Reported after the fence instead (below)
    if (!lateSched) [cb didScheduleWithStartTime:t0 endTime:t1 error:ok ? nil : err];
    N48LOGR("didSchedule %s (ok=%d)", lateSched ? "deferred to the completion" : "sent", ok);
    if (!ok) {
        if (![cb n48DpUncertain:VK_ERROR_UNKNOWN]) [cb n48PoolDone];
        else [cb n48PoolTimeout:VK_ERROR_UNKNOWN];
        [cb n48CBDrop]; [cb n48DispDone:VK_ERROR_UNKNOWN];
        // Never invoke user completion handlers, drawable presents, or event listeners directly on N48R.sq.
        if (n48_on_sq) dispatch_async(_cq, ^{ [cb n48PdFire]; [cb n48SignalEvents]; [self commandBufferDidComplete:cb startTime:t0 completionTime:t1 error:err]; });
        else { [cb n48PdFire]; [cb n48SignalEvents]; [self commandBufferDidComplete:cb startTime:t0 completionTime:t1 error:err]; }
        return;
    }
    id keep = cb;
    // 10e test hook: N48M_TEST_TIMEOUT_MS=<ms> shrinks the FIRST fence wait of the process to one slice of <ms>. On timeout the
    // error is delivered as usual, but this block still waits the fence to completion before releasing `keep` (the command
    // buffer, its render passes and framebuffers), so nothing is freed while the GPU uses it.
    static _Atomic int testUsed; static long testMs = -1;
    if (testMs < 0) { const char *e = getenv("N48M_TEST_TIMEOUT_MS"); testMs = e ? atol(e) : 0; }
    BOOL testWait = testMs > 0 && atomic_exchange(&testUsed, 1) == 0;
    long tms = testMs;
    uint64_t tenq = n48_now();
    dispatch_async(_cq, ^{
        n48bk_tl_completion = 1;   // cleared by the next line's scope end below: every return path of this block
        __attribute__((cleanup(n48bk_tl_clear))) int bkScope_ = 0; (void)bkScope_;
        n48t_add(&T1.wake, n48_now() - tenq);
        NSError *werr = nil; VkResult r = VK_TIMEOUT; int slices = 0; BOOL delivered = NO;
        if (testWait) {
            r = vkWaitForFences(N48R.dev, 1, &fence, VK_TRUE, (uint64_t)tms * 1000000ULL); slices = 1;
            N48LOG("TEST_TIMEOUT: first fence wait of %ld ms = %d", tms, r);
            if (r == VK_TIMEOUT) {
                werr = n48_err(54, [NSString stringWithFormat:@"vkWaitForFences = %d (TIMEOUT after %ld ms; test hook, GPU still busy)", r, tms]);
                [keep n48DpRetainUnknown:r]; // early timeout is not a completed GPU fence
                if (lateSched) [keep didScheduleWithStartTime:t0 endTime:t1 error:nil];   // Never completed without having been scheduled
                [keep n48PdFire]; [keep n48SignalEvents];
                [self commandBufferDidComplete:keep startTime:t1 completionTime:n48_now() error:werr];
                N48LOG("TEST_TIMEOUT: commandBufferDidComplete(error) sent; still waiting the fence before release");
                delivered = YES;
            }
        }
        if (!testWait) n48cl221_spin(fence);
        while (r == VK_TIMEOUT && slices < 30) {   // 2 s slices, 60 s cap
            r = vkWaitForFences(N48R.dev, 1, &fence, VK_TRUE, 2000000000ULL); slices++;
            if (r == VK_TIMEOUT) N48LOG("vkWaitForFences: slice %d timed out", slices);
        }
        n48ctr_keep_uncertain(keep,r); // M77: timestamps/resolver resources also require a completed fence
        n48_heap_keep_uncertain(keep, r); // M65: a timeout is not permission to free heap memory
        [keep n48DpRetainUnknown:r]; // before pool/events/completion handlers, without consuming the ticket
        if (r == VK_SUCCESS || (r == VK_ERROR_DEVICE_LOST && ![keep n48DpUncertain:r])) [keep n48PoolDone];
        else [keep n48PoolTimeout:r];   // close pool serial so N48P.p.completed is never permanently frozen; quarantine only this CB's own GPU handles until its fence retires
        if (delivered) { [keep n48DispDone:r]; N48LOG("TEST_TIMEOUT: fence finally = %d after %d slice(s)", r, slices); return; }
        if (r != VK_SUCCESS)
            werr = n48_err(54, [NSString stringWithFormat:@"vkWaitForFences = %d%s", r, r == VK_ERROR_DEVICE_LOST ? " (DEVICE_LOST)" : r == VK_TIMEOUT ? " (TIMEOUT: HUNG?)" : ""]);
        { uint64_t tg_ = n48_now() - t1; n48t_add(&T1.gpu, tg_); if (isFrame) n48t_add(&T1.fgpu, tg_); }
        N48LOGR("fence wait done = %d after %d slice(s)", r, slices);
        [keep n48CBFence:(int)r];   // Stage 0b
        [keep n48DispDone:r];   // S5.2a: present the appended copy's slot (VK_SUCCESS only)
        if (lateSched) {   // The GPU has finished: now it is "scheduled"
            static _Atomic uint64_t nLate; const uint64_t k = atomic_fetch_add(&nLate, 1) + 1;
            if (k <= 3 || k % 5000 == 0) N48LOG("Metal 157: late schedule #%llu, %.2f ms after the submission", (unsigned long long)k, (double)(n48_now() - t1) / 1e6);
            [keep didScheduleWithStartTime:t0 endTime:t1 error:nil];
        }
        [keep n48PdFire];   // The frame is rendered: now the drawable goes to its layer
        [keep n48SignalEvents];
        [self commandBufferDidComplete:keep startTime:t1 completionTime:n48_now() error:werr];
        [keep n48AfterComplete:r];
        N48LOGR("commandBufferDidComplete sent");
        if (!werr) n48_mark_clean();
    });
}
- (void)submitCommandBuffers:(id __unsafe_unretained const *)cbs count:(NSUInteger)n {
    N48LOGR("queue submitCommandBuffers:count:%lu", (unsigned long)n);
    for (NSUInteger i = 0; i < n; i++) {
        N48CommandBuffer *cb = (N48CommandBuffer *)cbs[i];
        NSError *err = nil; uint64_t t0 = n48_now();
        n48t_add(&T1.enc, t0 - [cb n48TBegin]);
        if(n48_m4_pool_lock(self))N48LOG("M95 submit %p BEFORE finish",(__bridge void *)cb);
        BOOL ok = [cb n48Finish:&err];
        if(n48_m4_pool_lock(self))N48LOG("M95 submit %p AFTER finish ok=%d",(__bridge void *)cb,ok);
        BOOL isFrame = [cb n48IsFrame];
        if (isFrame) { atomic_fetch_add(&n48_t1_frames, 1); uint64_t lf = atomic_exchange(&n48_t1_lastframe, t0); if (lf) n48t_add(&T1.fgap, t0 - lf); }
        if (ok && n48b_on() && !n48cl221_latency() && !n48_m4_pool_lock(self) && [cb n48Batchable]) { n48b_add(self, cb); continue; }
        n48b_flush(N48B_OTHER);   // Whatever was batched goes first (commit order = GPU order)
        if (ok && [cb n48HasWaitEvents]) {
            n48_submit_drain();   // Earlier queued signals must reach n48IFRegister before checking waits
            ok = [cb n48WaitEvents:&err];   // gap census: encodeWaitForEvent blocks on caller thread, never N48R.sq
        }
        if(n48_m4_pool_lock(self))N48LOG("M95 submit %p AFTER event waits ok=%d",(__bridge void *)cb,ok);
        const BOOL canAsync = ok && n48_asyncsub_on() && N48R.sq && !n48_on_sq && !n48cl221_latency()
            && !n48_m4_pool_lock(self) && ![cb n48HasSchedH]
            && atomic_load_explicit(&n48_sq_depth, memory_order_relaxed) < N48_SQ_MAX;
        if (canAsync) {
            atomic_fetch_add_explicit(&n48_sq_depth, 1, memory_order_release);
            N48CommandQueue *q = self;
            dispatch_async(N48R.sq, ^{
                int sqActive_ __attribute__((cleanup(n48_sq_scope_end))) = 1; (void)sqActive_;
                n48_on_sq = 1;
                [q n48SubmitOne:cb ok:YES err:nil t0:t0 isFrame:isFrame];
            });
            continue;
        }
        n48_submit_drain();
        [self n48SubmitOne:cb ok:ok err:err t0:t0 isFrame:isFrame];
    }
}
// Base version runs right after submitCommandBuffers:count: (F4) and would complete before the GPU is done.
- (void)completeCommandBuffers:(id __unsafe_unretained *)cbs count:(NSUInteger)n {
    (void)cbs; N48LOG("queue completeCommandBuffers:count:%lu (deferred to the completion thread)", (unsigned long)n);
}
@end


// 11h.6 IOSurface coherency. Upload at the FIRST use of an IOSurface texture in a command buffer (path b: host buffer -> image; path a needs nothing:
// the GPU reads the host pages directly), recorded outside any render pass. Write-back at the END of the command buffer for every texture that was
// a render target / storage or blit destination (path b: image -> host buffer, then a host-visibility barrier; path a: the host-visibility barrier).
// Both run at GPU execution time, so CPU writes made before commit are seen and the CPU sees the result after the completion handler / waitUntilCompleted.
static void n48_ios_upload(VkCommandBuffer cmd, N48Texture *t) {
    if ([t n48IOSLinear]) { n48_full_barrier(cmd); return; }
    n48_full_barrier(cmd);
    n48_tex_to(cmd, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy bic = { .bufferOffset = [t n48IOSOffset], .bufferRowLength = (uint32_t)([t n48IOSBytesPerRow] / [t bytesPerPixel]), .bufferImageHeight = 0,
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { (uint32_t)[t width], (uint32_t)[t height], 1 } };
    vkCmdCopyBufferToImage(cmd, [t n48IOSBuffer], [t vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    n48_full_barrier(cmd);
}
void n48_ios_writeback(VkCommandBuffer cmd, N48Texture *t) {
    if (![t n48IsIOS]) return;   // P6: a base-less display texture is in _iow but has no host copy
    if (![t n48IOSLinear]) {
        n48_tex_to(cmd, t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy bic = { .bufferOffset = [t n48IOSOffset], .bufferRowLength = (uint32_t)([t n48IOSBytesPerRow] / [t bytesPerPixel]), .bufferImageHeight = 0,
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { (uint32_t)[t width], (uint32_t)[t height], 1 } };
        vkCmdCopyImageToBuffer(cmd, [t vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [t n48IOSBuffer], 1, &bic);
    }
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_HOST_WRITE_BIT };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
}
// Copies between a texture's shared VRAM shadow and the surface's pages (bytesPerRow x height from offset 0: the eligible surfaces have one plane).
static void n48sh_copy(VkCommandBuffer cmd, N48Texture *t, BOOL toShadow) {
    struct n48sh_e *e = [t n48Shadow];
    VkDeviceSize n = (VkDeviceSize)e->bpr * e->h; if (n > e->alloc) n = e->alloc;
    const VkBufferCopy bc = { .srcOffset = 0, .dstOffset = 0, .size = n };
    n48_full_barrier(cmd);
    if (toShadow) vkCmdCopyBuffer(cmd, [t n48IOSBuffer], e->buf, 1, &bc); else vkCmdCopyBuffer(cmd, e->buf, [t n48IOSBuffer], 1, &bc);
}
void n48sh_writeback_rows(VkCommandBuffer cmd, N48Texture *t, int32_t y0, int32_t y1) {
    struct n48sh_e *e = [t n48Shadow];
    VkDeviceSize off = (VkDeviceSize)e->bpr * (VkDeviceSize)y0, n = (VkDeviceSize)e->bpr * (VkDeviceSize)(y1 - y0);
    if (off + n > e->alloc) n = off < e->alloc ? e->alloc - off : 0;
    if (!n) return;
    const VkBufferCopy bc = { .srcOffset = off, .dstOffset = off, .size = n };
    n48_full_barrier(cmd);
    vkCmdCopyBuffer(cmd, e->buf, [t n48IOSBuffer], 1, &bc);
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_HOST_WRITE_BIT };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    atomic_fetch_add(&N48SH.writebacks, 1);
    if (y1 - y0 < (int32_t)e->h) atomic_fetch_add(&N48SH.partwb, 1);
}
void n48sh_writeback(VkCommandBuffer cmd, N48Texture *t) {
    n48sh_copy(cmd, t, NO);
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_HOST_WRITE_BIT };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    atomic_fetch_add(&N48SH.writebacks, 1);
}
// The touch of a shadow texture (instead of n48_ios_touch's path (a) / (b) rules): one aliasing object per shadow; a dirty path (b) sibling is flushed first;
// contents needed and this buffer's view of the shadow not valid -> fresh in this buffer: refresh from the pages only when the kernel record's seed is not the
// surface's (else nothing is recorded: the render pass is not split); touched before and another wrapper wrote the pages since: refresh unconditionally.
static BOOL n48sh_touch(N48CommandBuffer *cb, N48Texture *t, struct n48sh_e *e, BOOL need, BOOL write, void (^endPass)(void)) {
    (void)[cb n48IOFirstTouch:t];
    const n48ia_act d = [cb n48IOAliasShadow:t need:need write:write];
    BOOL did = NO, ended = NO;
    if (d.flush && d.flush != (uintptr_t)e) {
        N48Texture *x = [cb n48IOTex:d.flush];
        if (x && [x n48IsIOS] && ![x n48Shadow]) {
            if (endPass) endPass(); ended = YES;
            n48_ios_writeback([cb vk], x); n48_full_barrier([cb vk]); [cb n48IOUnwrite:x];
            atomic_fetch_add(&N48LED.iaFlush, 1); did = YES;
        } else if ([cb n48SHFlush:d.flush endPass:endPass]) { ended = YES; did = YES; }
    }
    int changed = 0;
    if (d.upload) {
        BOOL copy = YES; uint32_t seed = 0;
        if (!d.reupload && n48sh_current(e, &seed)) { copy = NO; atomic_fetch_add(&N48SH.skips, 1); }
        else if (!d.reupload && (atomic_load_explicit(&e->knownValid, memory_order_acquire) || e->ups > 0)) { changed = 1; if (e->disp) { static _Atomic uint64_t pc272; const uint64_t k = atomic_fetch_add(&pc272, 1) + 1; if (k <= 8 || k % 1000 == 0) N48LOG("Metal 272: the pages of display surface %u changed under its VRAM shadow (#%llu%s): refreshed from the pages", e->sid, (unsigned long long)k, e->dirty ? ", the shadow had frames not yet written back" : ""); } }   // the pages changed under the shadow (CPU); Metal 136: also any refresh after this process's first one
        if (copy && !d.reupload) e->ups++;
        if (copy) {
            if (endPass && !ended) endPass();
            n48sh_copy([cb vk], t, YES); n48_full_barrier([cb vk]);
            if (d.reupload) atomic_fetch_add(&N48SH.reuploads, 1);
            else { atomic_fetch_add(&N48SH.uploads, 1); [cb n48SHSeed:e seed:seed]; }
            did = YES;
        }
    }
    if (write) [cb n48SHWrite:e need:need];
    if ((d.upload || write) && !e->disp) n48sh_note(e->sid, e->alloc, changed, 0);   // Display surfaces are never opted out   // only CPU-changed pages opt a surface out now: partial GPU writes are written back by rows
    return did;
}
// P6: the D-copy of a display texture that has only a VkImage (protected IOSurface, no CPU mapping): image -> scanout slot buffer. Layout: the image is moved to TRANSFER_SRC_OPTIMAL with n48_tex_to
// (a full-memory barrier from its current tracked layout, which is what the last render pass / blit left it in; [t layout] is updated, so a later pass starts from TRANSFER_SRC like after n48_ios_writeback);
// the caller brackets this with n48_full_barrier (writes before, slot writes visible after). Same plan as n48s_record_copy: full = one region of the whole image; D2 partial = the base slot first
// (buffer -> buffer), a WAW barrier, then the rect from the image at the same byte offsets (n48df_img_region). The image is the plane's size and 4 bytes per texel (checked before the slot is taken).
void n48s_record_copy_img(VkCommandBuffer cmd, N48Texture *t, const n48df_plan_t *pl) {
    int slot = pl->slot; n48df_imgreg_t g;
    const n48x_desc_t *const xd = n48x_desc((uint32_t)pl->inst);   // bundle 15: the instance's geometry for an HDMI plan
    const uint32_t gw = xd ? xd->w : N48S.pw, gh = xd ? xd->h : N48S.ph, gp = xd ? xd->pitch_bytes : N48S.pitch;
    VkDeviceSize all = (VkDeviceSize)gp * gh;
    n48df_rect_t full = { 0, 0, (int32_t)gw, (int32_t)gh };
    n48_tex_to(cmd, t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (pl->base >= 0) {
        VkBufferCopy bc = { .srcOffset = 0, .dstOffset = 0, .size = all }; vkCmdCopyBuffer(cmd, N48S.buf[pl->base], N48S.buf[slot], 1, &bc);
        VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);   // WAW: the region copy must land after the base copy
    }
    if (!n48df_img_region(pl->base >= 0 ? pl->rect : full, gw, gh, gp, 4, &g)) return;   // empty partial rectangle: only the base copy (same as the buffer path); full frames were validated by n48df_img_ok
    VkBufferImageCopy bic = { .bufferOffset = g.buf_off, .bufferRowLength = g.row_len, .bufferImageHeight = 0, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageOffset = { (int32_t)g.x, (int32_t)g.y, 0 }, .imageExtent = { g.w, g.h, 1 } };
    vkCmdCopyImageToBuffer(cmd, [t vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, xd ? N48XI(pl->inst).buf[slot] : N48S.buf[slot], 1, &bic);   // the planned instance's slot buffer
    atomic_fetch_add(&n48s_imgcopies, 1);
}
// (B2 HiDPI, route G) the D-copy of a DP display texture LARGER than the plane. Source = the texture's VkImage (path (a): the linear image over the surface's pages; path (b) / P6: the optimal image the
// frame was rendered into), blitted with a linear filter into a plane-size intermediate image of the same VkFormat (so the bytes are not converted), which is then copied into the slot buffer at the plane's pitch.
// n48s_scale_image: the intermediate for this format, created on first use; VK_NULL_HANDLE = this format cannot be scaled here (logged once; the frame is then not copied, nothing else changes).
// The intermediate is shared by every command buffer: each use is self-contained (UNDEFINED -> TRANSFER_DST, blit, -> TRANSFER_SRC, copy) and command buffers execute in submission order on the one queue.
static _Atomic uint64_t n48s_scaledcopies;
// The intermediate may have ANOTHER format than the source (srcFmt != fmt): the blit then converts (an 'l10r' display surface
// into an ARGB8888 slot). The source's blit features are checked for srcFmt; a refused conversion is remembered apart (n48s_convbad) so that it never stops the
// same-format copies.
static _Atomic int n48s_convbad;
static int n48s_conv_src_ok(VkFormat srcFmt, BOOL srcLinear) {
    VkFormatProperties fp = {0}; vkGetPhysicalDeviceFormatProperties(N48R.pd, srcFmt, &fp);
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    return ((srcLinear ? fp.linearTilingFeatures : fp.optimalTilingFeatures) & need) == need;
}
VkImage n48s_scale_image2(VkFormat srcFmt, VkFormat fmt, BOOL srcLinear, uint32_t pw, uint32_t ph) {      // The intermediate has the PLANNED instance's plane size (pw x ph)
    VkImage out = VK_NULL_HANDLE;
    pthread_mutex_lock(&N48S.smu);
    int k = -1, fr = -1;
    for (int i = 0; i < 6; i++) { if (N48S.simg[i].img != VK_NULL_HANDLE && N48S.simg[i].fmt == fmt && N48S.simg[i].w == pw && N48S.simg[i].h == ph) k = i; else if (N48S.simg[i].img == VK_NULL_HANDLE && fr < 0) fr = i; }
    if (k >= 0) { if (srcFmt == fmt || n48s_conv_src_ok(srcFmt, srcLinear)) out = N48S.simg[k].img; }
    else if (fr >= 0 && (srcFmt == fmt ? N48S.sbad != (int)fmt : !atomic_load(&n48s_convbad))) {   // The refusal is remembered per format (a 10-bit format that cannot be scaled must not stop the 8-bit copies)
        VkFormatProperties fp = {0}, fps = {0}; vkGetPhysicalDeviceFormatProperties(N48R.pd, fmt, &fp); vkGetPhysicalDeviceFormatProperties(N48R.pd, srcFmt, &fps);
        const VkFormatFeatureFlags sf = srcLinear ? fps.linearTilingFeatures : fps.optimalTilingFeatures, sneed = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT,
                                   dneed = VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
        VkImage im = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; VkResult r = VK_ERROR_FORMAT_NOT_SUPPORTED;
        if ((sf & sneed) == sneed && (fp.optimalTilingFeatures & dneed) == dneed) {
            VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = fmt, .extent = { pw, ph, 1 }, .mipLevels = 1, .arrayLayers = 1,
                .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
            r = vkCreateImage(N48R.dev, &ic, NULL, &im);
            if (r == VK_SUCCESS) {
                VkMemoryRequirements mr; vkGetImageMemoryRequirements(N48R.dev, im, &mr);
                int mt = n48_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = (uint32_t)(mt < 0 ? 0 : mt) };
                r = mt < 0 ? VK_ERROR_OUT_OF_DEVICE_MEMORY : vkAllocateMemory(N48R.dev, &ma, NULL, &mem);
                if (r == VK_SUCCESS) r = vkBindImageMemory(N48R.dev, im, mem, 0);
                if (r == VK_SUCCESS) N48LOG("scanout: scaled copy: intermediate image %ux%u vk format %d created (%llu B device-local); source tiling %s", pw, ph, fmt, (unsigned long long)mr.size, srcLinear ? "linear" : "optimal");
            }
        }
        if (r == VK_SUCCESS) { N48S.simg[fr].fmt = fmt; N48S.simg[fr].img = im; N48S.simg[fr].mem = mem; N48S.simg[fr].w = pw; N48S.simg[fr].h = ph; out = im; }
        else {
            if (mem != VK_NULL_HANDLE) vkFreeMemory(N48R.dev, mem, NULL);
            if (im != VK_NULL_HANDLE) vkDestroyImage(N48R.dev, im, NULL);
            if (srcFmt == fmt) N48S.sbad = (int)fmt; else atomic_store(&n48s_convbad, 1);
            if (srcFmt != fmt) N48LOG("scanout: conversion copy UNAVAILABLE from vk format %d to %d (result %d): 10-bit display surfaces are copied as they are", srcFmt, fmt, r);
            N48LOG("scanout: scaled copy UNAVAILABLE for vk format %d (result %d; source %s features 0x%x need 0x%x, destination features 0x%x need 0x%x): larger display surfaces are not copied", fmt, r, srcLinear ? "linear" : "optimal", sf, sneed, fp.optimalTilingFeatures, dneed);
        }
    }
    pthread_mutex_unlock(&N48S.smu);
    return out;
}
VkImage n48s_scale_image(VkFormat fmt, BOOL srcLinear, uint32_t pw, uint32_t ph) { return n48s_scale_image2(fmt, fmt, srcLinear, pw, ph); }
// Is the 10-bit -> ARGB8888 conversion of display surfaces allowed at all (kill file, read once per process)
int n48s_conv10_on(void) { static _Atomic int v = -1; int x = atomic_load(&v); if (x < 0) { x = access("/private/tmp/n48m-noconv10", F_OK) != 0; atomic_store(&v, x); } return x; }
void n48s_record_scaled(VkCommandBuffer cmd, N48Texture *t, VkImage si, const n48df_plan_t *pl) {
    const VkImageSubresourceRange rg = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    const n48x_desc_t *const xd = n48x_desc((uint32_t)pl->inst);      // The planned instance's plane and slot buffer (the DP's for instance 0)
    const uint32_t ppw = xd ? xd->w : N48S.pw, pph = xd ? xd->h : N48S.ph, ppitch = xd ? xd->pitch_bytes : N48S.pitch;
    n48_tex_to(cmd, t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkImageMemoryBarrier b1 = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = si, .subresourceRange = rg };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);   // the previous frame's contents are not needed: every use overwrites the whole image
    VkImageBlit bl = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .srcOffsets = { { 0, 0, 0 }, { (int32_t)[t width], (int32_t)[t height], 1 } },
                       .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstOffsets = { { 0, 0, 0 }, { (int32_t)ppw, (int32_t)pph, 1 } } };
    vkCmdBlitImage(cmd, [t vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, si, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR);
    VkImageMemoryBarrier b2 = b1; b2.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b2.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT; b2.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b2.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
    VkBufferImageCopy bic = { .bufferOffset = 0, .bufferRowLength = ppitch / 4u, .bufferImageHeight = 0, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageOffset = { 0, 0, 0 }, .imageExtent = { ppw, pph, 1 } };
    vkCmdCopyImageToBuffer(cmd, si, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, xd ? N48XI(pl->inst).buf[pl->slot] : N48S.buf[pl->slot], 1, &bic);
    uint64_t n = atomic_fetch_add(&n48s_scaledcopies, 1) + 1;
    if (n == 1 || n == 100 || n % 10000 == 0) N48LOG("scanout: scaled copy #%llu: display surface %u %lux%lu -> instance %d slot %d %ux%u (linear blit)", (unsigned long long)n, [t n48DispSid], (unsigned long)[t width], (unsigned long)[t height], pl->inst, pl->slot, ppw, pph);
}
// Build 16 (P1): the touch of an IOSurface texture `t` by command buffer `cb`: retains it, takes the F3 use count, and does what the aliasing rules (n48_ioalias.h) demand before the caller's own commands:
//   * a PATH (b) writer that another wrapper of the same surface range touches is copied back NOW (and leaves the end-of-command-buffer write-back list), so the pages are current;
//   * a path (b) toucher whose image is stale (another wrapper wrote since) uploads again, even if it was touched before in this command buffer.
// endPass (may be NULL) is called, once, before the first recorded command: a render encoder ends its Vulkan render pass there (a copy cannot be recorded inside one).
// WindowServer and the kill file /private/tmp/n48m-noioalias keep build 14's rule exactly (upload at the first touch that needs the contents) and only COUNT the cases the rules would have acted on.
// Returns YES when commands were recorded. The caller guarantees [t n48IsIOS].
static BOOL n48sh_touch(N48CommandBuffer *cb, N48Texture *t, struct n48sh_e *e, BOOL need, BOOL write, void (^endPass)(void));
BOOL n48_ios_touch(N48CommandBuffer *cb, N48Texture *t, BOOL need, BOOL write, void (^endPass)(void)) {
    if (write && !n48_is_ws() && atomic_load_explicit(&N48WW.state, memory_order_relaxed) != 2 && [cb n48IOTex:(uintptr_t)(__bridge void *)t] == nil) n48ww_wait((IOSurfaceRef)[t n48UCSurface]);   // The first write of this command buffer to the surface
    if (!write && need && n48_is_ws() && n48rw_active() && [cb n48IOTex:(uintptr_t)(__bridge void *)t] == nil) [cb n48RwCharge:n48rw_wait((IOSurfaceRef)[t n48UCSurface], [cb n48RwLeft])];   // WindowServer reads a surface only when no write to it is pending
    struct n48sh_e *se_ = [t n48Shadow];
    if (se_) return n48sh_touch(cb, t, se_, need, write, endPass);
    const BOOL first = [cb n48IOFirstTouch:t];
    const n48ia_act d = [cb n48IOAlias:t need:need write:write];
    BOOL did = NO;
    const BOOL stale213 = !first && [cb n48LinStaleTake:t];   // The buffer under this linear texture was written since the image was copied
    if (d.flush && [cb n48SHFlush:d.flush endPass:endPass]) did = YES;   // A dirty shadow of this surface goes back to the pages first (every process, WindowServer too)
    if (!n48_ioalias_acts()) {
        if (d.flush) atomic_fetch_add(&N48LED.iaWsFlush, 1);
        if (d.reupload) atomic_fetch_add(&N48LED.iaWsReup, 1);
        if ((first && need) || stale213) { if (endPass) endPass(); n48_ios_upload([cb vk], t); did = YES; }
        return did;
    }
    if (d.flush) {
        N48Texture *x = [cb n48IOTex:d.flush];
        if (x && [x n48IsIOS]) {
            if (endPass) endPass();
            n48_ios_writeback([cb vk], x);   // image -> pages (path (b)), then the host-visibility barrier
            n48_full_barrier([cb vk]);       // ... and the transfer write must be visible to whatever the GPU does next with those pages
            [cb n48IOUnwrite:x];             // the end-of-command-buffer write-back must not copy the (now older) image over a later writer
            atomic_fetch_add(&N48LED.iaFlush, 1); did = YES;
        }
    }
    if (d.upload || stale213) {
        if (endPass) endPass();
        n48_ios_upload([cb vk], t);
        if (d.reupload) atomic_fetch_add(&N48LED.iaReup, 1);
        did = YES;
    }
    return did;
}
// Call OUTSIDE a render pass. needContents NO = the caller clears the whole texture, so the upload is skipped.
void n48_ios_usek(N48CommandBuffer *cb, N48Texture *t, BOOL needContents, BOOL write, uint32_t kind) {
    t = [t n48Base];   // A view of an IOSurface texture is uploaded / written back / alias-tracked as its root
    if (![t n48IsIOS]) {
        if ([t n48DispImgOnly]) {   // P6: a protected display surface has no host copy to upload or write back; it only needs to be retained and recorded as written so the D-copy reads its image
            (void)[cb n48IOFirstTouch:t];
            if (write) { [cb n48IOWritten:t]; if (kind) [cb n48DispNote:t bits:kind pso:nil]; }
        }
        return;
    }
    (void)n48_ios_touch(cb, t, needContents, write, NULL);   // build 16 (P1): the upload / flush decision; was: first touch && needContents -> upload
    if (needContents) [cb n48CBRead:t];
    if (write) { [cb n48IOWritten:t]; if (kind) [cb n48DispNote:t bits:kind pso:nil]; }
}
void n48_ios_use(N48CommandBuffer *cb, N48Texture *t, BOOL needContents, BOOL write) { n48_ios_usek(cb, t, needContents, write, 0); }
static struct { pthread_mutex_t mu; n48cu c; dispatch_queue_t dq; uint64_t offAt, logAt; int off; uint64_t forceUntil[N48CU_INST]; } N48CU = { .mu = PTHREAD_MUTEX_INITIALIZER };   // forceUntil = a catch-up that must run although the switch is off
static N48Texture *n48cu_tex[N48CU_INST];          // the surface of each remembered frame (under N48CU.mu)
static N48CommandQueue *n48cu_q[N48CU_INST];       // ... and the queue its frame was committed on
static void n48cu_b_run(int inst);
static BOOL n48cu_b_on_locked(uint64_t now) {
    if (now - N48CU.offAt > 1000000000ull || !N48CU.offAt) { N48CU.offAt = now ? now : 1; N48CU.off = access("/private/tmp/n48m-catchup", F_OK) != 0; }
    return !N48CU.off;
}
void n48cu_b_kick(int inst, uint64_t delayNs) {
    if (!n48cu_inst_ok(inst)) return;
    static dispatch_once_t once; dispatch_once(&once, ^{ N48CU.dq = dispatch_queue_create("navi48.catchup", DISPATCH_QUEUE_SERIAL); });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)delayNs), N48CU.dq, ^{ n48cu_b_run(inst); });
}
static void n48cu_b_log_locked(uint64_t now) {
    if (now - N48CU.logAt < 10000000000ull) return;
    N48CU.logAt = now; const n48cu *c = &N48CU.c;
    N48LOG("scanout: catch-up: dropped frames remembered %llu (replaced by a newer one %llu, made unnecessary by a later frame %llu), attempts %llu, presented %llu, cancelled %llu, no slot again %llu, gave up %llu, too old %llu",
           (unsigned long long)c->noted, (unsigned long long)c->replaced, (unsigned long long)c->taken, (unsigned long long)c->started, (unsigned long long)c->presented, (unsigned long long)c->cancelled,
           (unsigned long long)c->noslot, (unsigned long long)c->gaveup, (unsigned long long)c->expired);
}
void n48cu_b_note_f(int inst, N48Texture *t, uint32_t mask, N48CommandQueue *q, BOOL force) {
    if (!n48cu_inst_ok(inst) || !t || !q) return;
    {   // only a display whose machine is running can free a slot later: nothing is remembered for one that is off or not bound yet
        pthread_mutex_lock(&N48S.mu); const int active = (n48x_desc((uint32_t)inst) ? N48XI(inst).sm.state : N48S.sm.state) == N48DF_ACTIVE; pthread_mutex_unlock(&N48S.mu);
        if (!active) return;
    }
    const uint64_t now = n48_now(), seq = atomic_fetch_add(&N48S.seq, 1) + 1;   // its place in the frame order: every frame submitted from now on is newer
    BOOL kick = NO;
    pthread_mutex_lock(&N48CU.mu);
    if (force) N48CU.forceUntil[inst] = now + N48CU_FORCE_NS;
    if ((n48cu_b_on_locked(now) || force) && n48cu_note(&N48CU.c, inst, seq, now, mask, [t n48DispSid])) { n48cu_tex[inst] = t; n48cu_q[inst] = q; kick = YES; }
    n48cu_b_log_locked(now);
    pthread_mutex_unlock(&N48CU.mu);
    if (kick) n48cu_b_kick(inst, force ? N48CU_RETRY_NS / 2 : N48CU_RETRY_NS);   // forced: the superseded frame frees its slot within ~1 ms
}
void n48cu_b_note(int inst, N48Texture *t, uint32_t mask, N48CommandQueue *q) { n48cu_b_note_f(inst, t, mask, q, NO); }
// A frame of `inst` that is not a catch-up took a slot.
void n48cu_b_taken(int inst) {
    if (!n48cu_inst_ok(inst)) return;
    N48Texture *t = nil; N48CommandQueue *q = nil;
    pthread_mutex_lock(&N48CU.mu);
    if (N48CU.c.pend[inst].valid) { n48cu_taken(&N48CU.c, inst); t = n48cu_tex[inst]; q = n48cu_q[inst]; n48cu_tex[inst] = nil; n48cu_q[inst] = nil; }
    pthread_mutex_unlock(&N48CU.mu);
    (void)t; (void)q;   // released outside the lock
}
// A catch-up attempt took no slot (again == YES: because none was free, so it is remembered again; NO: it was refused for another reason).
void n48cu_b_unplanned(N48CommandBuffer *cb, BOOL again) {
    const int inst = [cb n48CuInst]; if (!n48cu_inst_ok(inst)) return;
    BOOL kick = NO;
    pthread_mutex_lock(&N48CU.mu);
    n48cu_planned(&N48CU.c, inst, 0);
    if (again && n48cu_renote(&N48CU.c, inst, [cb n48CuSeq], [cb n48CuT0], [cb n48CuMask], [cb n48CuTries], [[cb n48CuTex] n48DispSid])) { n48cu_tex[inst] = [cb n48CuTex]; n48cu_q[inst] = [cb n48CuQueue]; kick = YES; }
    pthread_mutex_unlock(&N48CU.mu);
    if (kick) n48cu_b_kick(inst, N48CU_RETRY_NS);
}
// A catch-up's slot copy ended: YES = it was cancelled and must complete as a stale frame.
BOOL n48cu_b_done(int inst) {
    if (!n48cu_inst_ok(inst)) return NO;
    pthread_mutex_lock(&N48CU.mu);
    const int cancelled = n48cu_done(&N48CU.c, inst);
    pthread_mutex_unlock(&N48CU.mu);
    return cancelled != 0;
}
static void n48cu_b_run(int inst) {
    n48cu_pend p; N48Texture *t = nil; N48CommandQueue *q = nil;
    pthread_mutex_lock(&N48CU.mu);
    const uint64_t now = n48_now();
    const int on_ = n48cu_b_on_locked(now) || (n48cu_inst_ok(inst) && now < N48CU.forceUntil[inst]);   // Or a forced one is due
    const int go = on_ && n48cu_take(&N48CU.c, inst, now, &p);
    if (go) { t = n48cu_tex[inst]; q = n48cu_q[inst]; n48cu_tex[inst] = nil; n48cu_q[inst] = nil; }
    pthread_mutex_unlock(&N48CU.mu);
    if (!go) return;
    N48CommandBuffer *cb = (t && q) ? [q commandBuffer] : nil;
    if (!cb) { pthread_mutex_lock(&N48CU.mu); n48cu_planned(&N48CU.c, inst, 0); pthread_mutex_unlock(&N48CU.mu); return; }
    [cb n48CatchUp:t inst:inst seq:p.seq t0:p.t mask:p.mask tries:p.tries];
    [cb commit];
}
static struct { void *q, *cb; __unsafe_unretained id ev; uint64_t v; BOOL used; } N48SO[N48SO_MAX];   // ev retained by hand (CFRetain / CFRelease)
static int n48so_n;
static pthread_mutex_t n48so_mu = PTHREAD_MUTEX_INITIALIZER;
BOOL n48so_on(void) {
    static _Atomic int st; int s = atomic_load(&st);
    if (!s) { s = access("/private/tmp/n48m-nosigovertake", F_OK) == 0 ? 2 : 1; atomic_store(&st, s); }
    return s == 1;
}
void n48so_add(void *q, void *cb, id ev, uint64_t v) {
    pthread_mutex_lock(&n48so_mu);
    if (n48so_n == N48SO_MAX) { CFRelease((__bridge CFTypeRef)N48SO[0].ev); memmove(&N48SO[0], &N48SO[1], sizeof N48SO[0] * (N48SO_MAX - 1)); memset(&N48SO[N48SO_MAX - 1], 0, sizeof N48SO[0]); n48so_n--; }
    N48SO[n48so_n].q = q; N48SO[n48so_n].cb = cb; N48SO[n48so_n].ev = ev; CFRetain((__bridge CFTypeRef)ev); N48SO[n48so_n].v = v; N48SO[n48so_n].used = NO; n48so_n++;
    pthread_mutex_unlock(&n48so_mu);
}
// the highest promised value >= v for (q, ev); 0 = none. Marks the promise used.
uint64_t n48so_take(void *q, id ev, uint64_t v) {
    uint64_t best = 0;
    pthread_mutex_lock(&n48so_mu);
    for (int i = 0; i < n48so_n; i++) if (N48SO[i].q == q && N48SO[i].ev == ev && N48SO[i].v >= v && N48SO[i].v > best) best = N48SO[i].v;
    if (best) for (int i = 0; i < n48so_n; i++) if (N48SO[i].q == q && N48SO[i].ev == ev && N48SO[i].v <= best) N48SO[i].used = YES;
    pthread_mutex_unlock(&n48so_mu);
    return best;
}
// called when the signal buffer signals: YES = this signal was already done early (skip it if it would move the event back); entries dropped
BOOL n48so_done(void *cb, id ev, uint64_t v) {
    BOOL used = NO;
    pthread_mutex_lock(&n48so_mu);
    for (int i = 0; i < n48so_n; ) {
        if (N48SO[i].cb == cb && (ev == nil || (N48SO[i].ev == ev && N48SO[i].v == v))) {
            if (N48SO[i].used) used = YES;
            CFRelease((__bridge CFTypeRef)N48SO[i].ev); memmove(&N48SO[i], &N48SO[i + 1], sizeof N48SO[0] * (size_t)(n48so_n - i - 1)); memset(&N48SO[n48so_n - 1], 0, sizeof N48SO[0]); n48so_n--;
        } else i++;
    }
    pthread_mutex_unlock(&n48so_mu);
    return used;
}
void n48so_dump(id ev) {
    pthread_mutex_lock(&n48so_mu);
    int k = 0;
    for (int i = 0; i < n48so_n; i++) if (N48SO[i].ev == ev) { N48LOG("Metal 182:   promise of this event: queue %p buffer %p value %llu%s", N48SO[i].q, N48SO[i].cb, (unsigned long long)N48SO[i].v, N48SO[i].used ? " (used)" : ""); k++; }
    N48LOG("Metal 182:   %d promise(s) of this event among %d", k, n48so_n);
    pthread_mutex_unlock(&n48so_mu);
}
static struct { void *cb; __unsafe_unretained id ev; uint64_t v; } N48IF[N48IF_MAX];   // ev retained by hand
static int n48if_n;
static pthread_mutex_t n48if_mu = PTHREAD_MUTEX_INITIALIZER;
BOOL n48if_on(void) {
    static _Atomic int st; int s = atomic_load(&st);
    if (!s) { s = access("/private/tmp/n48m-nogpuwait", F_OK) == 0 ? 2 : 1; atomic_store(&st, s); }
    return s == 1;
}
void n48if_add(void *cb, id ev, uint64_t v) {
    pthread_mutex_lock(&n48if_mu);
    if (n48if_n < N48IF_MAX) { N48IF[n48if_n].cb = cb; N48IF[n48if_n].ev = ev; CFRetain((__bridge CFTypeRef)ev); N48IF[n48if_n].v = v; n48if_n++; }
    pthread_mutex_unlock(&n48if_mu);
}
BOOL n48if_has(id ev, uint64_t v) {
    BOOL r = NO;
    pthread_mutex_lock(&n48if_mu);
    for (int i = 0; i < n48if_n && !r; i++) if (N48IF[i].ev == ev && N48IF[i].v >= v) r = YES;
    pthread_mutex_unlock(&n48if_mu);
    return r;
}
void n48if_drop(void *cb) {
    pthread_mutex_lock(&n48if_mu);
    for (int i = 0; i < n48if_n; ) {
        if (N48IF[i].cb == cb) { CFRelease((__bridge CFTypeRef)N48IF[i].ev); N48IF[i] = N48IF[n48if_n - 1]; memset(&N48IF[n48if_n - 1], 0, sizeof N48IF[0]); n48if_n--; }
        else i++;
    }
    pthread_mutex_unlock(&n48if_mu);
}
int n48ser243_on(void) {   // Decided once per process
    static _Atomic int st; int v = atomic_load(&st);
    if (!v) { v = access("/private/tmp/n48m-noser243", F_OK) == 0 ? 1 : 2; atomic_store(&st, v); }
    return v == 2;
}
