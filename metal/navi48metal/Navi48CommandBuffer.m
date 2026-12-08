//
//  Navi48CommandBuffer.m — MTLCommandQueue and MTLCommandBuffer (encode, commit, present).
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

// CRC diagnostic, completion time (fence done, the copy ran): A1, B, A2. Returns the record the present step uses for C (nil when the check cannot run).
static n48crc_rec_t *n48s_crc_check(N48Texture *dt, int slot, uint64_t seq) {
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
- (void)dealloc { if (N48R.ok && f) vkDestroyFence(N48R.dev, f, NULL); }
@end
static struct { pthread_mutex_t mu; uint64_t gen, t0; _Atomic int state; _Atomic uint64_t flushes, cbs; } N48B = { .mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER };
static NSMutableArray *n48b_cbs;
static N48CommandQueue *n48b_q;
static _Atomic uint64_t n48b_why[5];   // why batches were sent
static BOOL n48b_on(void) {
    int v = atomic_load(&N48B.state);
    if (!v) {
        v = (n48_is_ws() || access("/private/tmp/n48m-nobatch", F_OK) == 0 || access("/Library/GPUBundles/Navi48Metal.nobatch", F_OK) == 0) ? 2 : 1; atomic_store(&N48B.state, v);
        if (v == 1) N48LOG("Metal 178: plain command buffers are submitted in batches of up to %d (at most %llu us late; /private/tmp/n48m-nobatch turns it off)", N48B_MAX, N48B_DELAY_NS / 1000ull);
    }
    return v == 1;
}
// Call with N48B.mu held (recursive: a scheduled / completed handler may commit again on this thread).
static void n48b_flush_locked(int why) {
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
    if (n48b_on() && [[qd valueForKey:@"maxCommandBufferCount"] unsignedIntegerValue] < 256) [qd setValue:@256 forKey:@"maxCommandBufferCount"];   // A batch holds up to 32 of them until it is sent; Apple's OpenGL layer then waited for free ones in -commandBuffer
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
- (void)dealloc { if (N48R.ok && _pool) vkDestroyCommandPool(N48R.dev, _pool, NULL); }   // destroying the pool frees the kept command buffers too
N48_DNR(N48CommandQueue)
- (VkCommandPool)pool { return _pool; }
- (pthread_mutex_t *)n48PoolLock { return &_plk; }
- (dispatch_queue_t)n48CQ { return _cq; }
- (VkCommandBuffer)n48TakeCB { VkCommandBuffer c = VK_NULL_HANDLE; os_unfair_lock_lock(&_rcl); if (_nrc) c = _rc[--_nrc]; os_unfair_lock_unlock(&_rcl); return c; }
- (BOOL)n48GiveCB:(VkCommandBuffer)c { BOOL ok = NO; os_unfair_lock_lock(&_rcl); if (_nrc < 256) { _rc[_nrc++] = c; ok = YES; } os_unfair_lock_unlock(&_rcl); return ok; }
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
        if (ok && n48b_on() && !n48cl221_latency() && !n48_m4_pool_lock(self) && [cb n48Batchable]) { n48b_add(self, cb); continue; }   // Metal 222: not in an OpenCL process; the pool lock choice stays n48b_on()
        n48b_flush(N48B_OTHER);   // Whatever was batched goes first (commit order = GPU order)
        if (ok) ok = [cb n48WaitEvents:&err];   // gap census: encodeWaitForEvent blocks the submission, in commit order
        if(n48_m4_pool_lock(self))N48LOG("M95 submit %p AFTER event waits ok=%d",(__bridge void *)cb,ok);
        VkFence fence = VK_NULL_HANDLE;
        if (ok) {
            VkFenceCreateInfo fc = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
            VkResult r = vkCreateFence(N48R.dev, &fc, NULL, &fence);
            if (r != VK_SUCCESS) { err = n48_err(52, [NSString stringWithFormat:@"vkCreateFence = %d", r]); ok = NO; }
        }
        if (ok) {
            [cb setFence:fence];
            VkCommandBuffer vcb = [cb vk];
            VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &vcb };
            if(n48_m4_pool_lock(self))N48LOG("M95 submit %p BEFORE queue lock",(__bridge void *)cb);
            n48_qlock();
            if(n48_m4_pool_lock(self))N48LOG("M95 submit %p AFTER queue lock BEFORE display admission",(__bridge void *)cb);
            const BOOL dpAdmitted=[cb n48DispSeq];
            if (dpAdmitted) [cb n48CBSubmit:t0];   // Stage 0b
            if(n48_m4_pool_lock(self))N48LOG("M95 submit %p BEFORE vkQueueSubmit admitted=%d",(__bridge void *)cb,dpAdmitted);
            VkResult r = dpAdmitted ? vkQueueSubmit(N48R.q, 1, &si, fence) : VK_ERROR_UNKNOWN;
            if (r == VK_SUCCESS && n48if_on()) [cb n48IFRegister];   // Its signals are on the GPU now (under the queue lock: no later buffer is submitted before this)
            pthread_mutex_unlock(&N48R.qlock);
            N48LOGR("vkQueueSubmit = %d", r);
            if (r != VK_SUCCESS) { err = n48_err(53, [NSString stringWithFormat:@"vkQueueSubmit = %d%s", r, r == VK_ERROR_DEVICE_LOST ? " (DEVICE_LOST)" : ""]); ok = NO; }
        }
        uint64_t t1 = n48_now();
        if (!ok) [cb n48DpRetainUnknown:VK_ERROR_UNKNOWN]; // error schedule handlers may release references
        if (ok && n48bk_on()) [cb n48BkIn];   // On the GPU from now on
        const BOOL lateSched = ok && [cb n48LateSchedule];   // Reported after the fence instead (below)
        if (!lateSched) [cb didScheduleWithStartTime:t0 endTime:t1 error:ok ? nil : err];
        N48LOGR("didSchedule %s (ok=%d)", lateSched ? "deferred to the completion" : "sent", ok);
        if (!ok) { if (![cb n48DpUncertain:VK_ERROR_UNKNOWN]) [cb n48PoolDone]; [cb n48CBDrop]; [cb n48DispDone:VK_ERROR_UNKNOWN]; [cb n48PdFire]; [cb n48SignalEvents]; [self commandBufferDidComplete:cb startTime:t0 completionTime:t1 error:err]; continue; }   // signal anyway: a waiting queue must not hang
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
            if (r == VK_SUCCESS || (r == VK_ERROR_DEVICE_LOST && ![keep n48DpUncertain:r])) [keep n48PoolDone];   // P1: the GPU is finished with (or has lost) everything this command buffer touched; a 60 s TIMEOUT leaves the fence open so nothing newer is ever reused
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
static void n48_ios_writeback(VkCommandBuffer cmd, N48Texture *t) {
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
static void n48sh_writeback_rows(VkCommandBuffer cmd, N48Texture *t, int32_t y0, int32_t y1) {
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
static void n48sh_writeback(VkCommandBuffer cmd, N48Texture *t) {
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
        else if (!d.reupload && (e->knownValid || e->ups > 0)) { changed = 1; if (e->disp) { static _Atomic uint64_t pc272; const uint64_t k = atomic_fetch_add(&pc272, 1) + 1; if (k <= 8 || k % 1000 == 0) N48LOG("Metal 272: the pages of display surface %u changed under its VRAM shadow (#%llu%s): refreshed from the pages", e->sid, (unsigned long long)k, e->dirty ? ", the shadow had frames not yet written back" : ""); } }   // the pages changed under the shadow (CPU); Metal 136: also any refresh after this process's first one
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
static void n48s_record_copy_img(VkCommandBuffer cmd, N48Texture *t, const n48df_plan_t *pl) {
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
static VkImage n48s_scale_image2(VkFormat srcFmt, VkFormat fmt, BOOL srcLinear, uint32_t pw, uint32_t ph) {      // The intermediate has the PLANNED instance's plane size (pw x ph)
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
static VkImage n48s_scale_image(VkFormat fmt, BOOL srcLinear, uint32_t pw, uint32_t ph) { return n48s_scale_image2(fmt, fmt, srcLinear, pw, ph); }
// Is the 10-bit -> ARGB8888 conversion of display surfaces allowed at all (kill file, read once per process)
static int n48s_conv10_on(void) { static _Atomic int v = -1; int x = atomic_load(&v); if (x < 0) { x = access("/private/tmp/n48m-noconv10", F_OK) != 0; atomic_store(&v, x); } return x; }
static void n48s_record_scaled(VkCommandBuffer cmd, N48Texture *t, VkImage si, const n48df_plan_t *pl) {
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
    if (write && atomic_load_explicit(&N48WW.state, memory_order_relaxed) != 2 && [cb n48IOTex:(uintptr_t)(__bridge void *)t] == nil) n48ww_wait((IOSurfaceRef)[t n48UCSurface]);   // The first write of this command buffer to the surface
    if (!write && need && n48_is_ws() && [cb n48IOTex:(uintptr_t)(__bridge void *)t] == nil) [cb n48RwCharge:n48rw_wait((IOSurfaceRef)[t n48UCSurface], [cb n48RwLeft])];   // WindowServer reads a surface only when no write to it is pending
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
static void n48cu_b_kick(int inst, uint64_t delayNs) {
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
static void n48cu_b_note_f(int inst, N48Texture *t, uint32_t mask, N48CommandQueue *q, BOOL force) {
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
static void n48cu_b_note(int inst, N48Texture *t, uint32_t mask, N48CommandQueue *q) { n48cu_b_note_f(inst, t, mask, q, NO); }
// A frame of `inst` that is not a catch-up took a slot.
static void n48cu_b_taken(int inst) {
    if (!n48cu_inst_ok(inst)) return;
    N48Texture *t = nil; N48CommandQueue *q = nil;
    pthread_mutex_lock(&N48CU.mu);
    if (N48CU.c.pend[inst].valid) { n48cu_taken(&N48CU.c, inst); t = n48cu_tex[inst]; q = n48cu_q[inst]; n48cu_tex[inst] = nil; n48cu_q[inst] = nil; }
    pthread_mutex_unlock(&N48CU.mu);
    (void)t; (void)q;   // released outside the lock
}
// A catch-up attempt took no slot (again == YES: because none was free, so it is remembered again; NO: it was refused for another reason).
static void n48cu_b_unplanned(N48CommandBuffer *cb, BOOL again) {
    const int inst = [cb n48CuInst]; if (!n48cu_inst_ok(inst)) return;
    BOOL kick = NO;
    pthread_mutex_lock(&N48CU.mu);
    n48cu_planned(&N48CU.c, inst, 0);
    if (again && n48cu_renote(&N48CU.c, inst, [cb n48CuSeq], [cb n48CuT0], [cb n48CuMask], [cb n48CuTries], [[cb n48CuTex] n48DispSid])) { n48cu_tex[inst] = [cb n48CuTex]; n48cu_q[inst] = [cb n48CuQueue]; kick = YES; }
    pthread_mutex_unlock(&N48CU.mu);
    if (kick) n48cu_b_kick(inst, N48CU_RETRY_NS);
}
// A catch-up's slot copy ended: YES = it was cancelled and must complete as a stale frame.
static BOOL n48cu_b_done(int inst) {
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
static BOOL n48so_on(void) {
    static _Atomic int st; int s = atomic_load(&st);
    if (!s) { s = access("/private/tmp/n48m-nosigovertake", F_OK) == 0 ? 2 : 1; atomic_store(&st, s); }
    return s == 1;
}
static void n48so_add(void *q, void *cb, id ev, uint64_t v) {
    pthread_mutex_lock(&n48so_mu);
    if (n48so_n == N48SO_MAX) { CFRelease((__bridge CFTypeRef)N48SO[0].ev); memmove(&N48SO[0], &N48SO[1], sizeof N48SO[0] * (N48SO_MAX - 1)); memset(&N48SO[N48SO_MAX - 1], 0, sizeof N48SO[0]); n48so_n--; }
    N48SO[n48so_n].q = q; N48SO[n48so_n].cb = cb; N48SO[n48so_n].ev = ev; CFRetain((__bridge CFTypeRef)ev); N48SO[n48so_n].v = v; N48SO[n48so_n].used = NO; n48so_n++;
    pthread_mutex_unlock(&n48so_mu);
}
// the highest promised value >= v for (q, ev); 0 = none. Marks the promise used.
static uint64_t n48so_take(void *q, id ev, uint64_t v) {
    uint64_t best = 0;
    pthread_mutex_lock(&n48so_mu);
    for (int i = 0; i < n48so_n; i++) if (N48SO[i].q == q && N48SO[i].ev == ev && N48SO[i].v >= v && N48SO[i].v > best) best = N48SO[i].v;
    if (best) for (int i = 0; i < n48so_n; i++) if (N48SO[i].q == q && N48SO[i].ev == ev && N48SO[i].v <= best) N48SO[i].used = YES;
    pthread_mutex_unlock(&n48so_mu);
    return best;
}
// called when the signal buffer signals: YES = this signal was already done early (skip it if it would move the event back); entries dropped
static BOOL n48so_done(void *cb, id ev, uint64_t v) {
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
static void n48so_dump(id ev) {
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
static void n48if_add(void *cb, id ev, uint64_t v) {
    pthread_mutex_lock(&n48if_mu);
    if (n48if_n < N48IF_MAX) { N48IF[n48if_n].cb = cb; N48IF[n48if_n].ev = ev; CFRetain((__bridge CFTypeRef)ev); N48IF[n48if_n].v = v; n48if_n++; }
    pthread_mutex_unlock(&n48if_mu);
}
static BOOL n48if_has(id ev, uint64_t v) {
    BOOL r = NO;
    pthread_mutex_lock(&n48if_mu);
    for (int i = 0; i < n48if_n && !r; i++) if (N48IF[i].ev == ev && N48IF[i].v >= v) r = YES;
    pthread_mutex_unlock(&n48if_mu);
    return r;
}
static void n48if_drop(void *cb) {
    pthread_mutex_lock(&n48if_mu);
    for (int i = 0; i < n48if_n; ) {
        if (N48IF[i].cb == cb) { CFRelease((__bridge CFTypeRef)N48IF[i].ev); N48IF[i] = N48IF[n48if_n - 1]; memset(&N48IF[n48if_n - 1], 0, sizeof N48IF[0]); n48if_n--; }
        else i++;
    }
    pthread_mutex_unlock(&n48if_mu);
}
static int n48ser243_on(void) {   // Decided once per process
    static _Atomic int st; int v = atomic_load(&st);
    if (!v) { v = access("/private/tmp/n48m-noser243", F_OK) == 0 ? 1 : 2; atomic_store(&st, v); }
    return v == 2;
}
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
        for (id o in _refs) {
            if ([o isKindOfClass:[N48Buffer class]]) [(N48Buffer *)o n48MarkBusy230:_pser];
            else if ([o isKindOfClass:[N48Texture class]]) { [(N48Texture *)o n48MarkBusy230:_pser]; id pt = [(N48Texture *)o parentTexture]; if ([pt isKindOfClass:[N48Texture class]]) [(N48Texture *)pt n48MarkBusy230:_pser]; }
        }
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
        const uint64_t d = (n48_now() - t0) / 1000ull, k = atomic_fetch_add(&n, 1) + 1; atomic_fetch_add(&us, d); if (to) atomic_fetch_add(&lateN, 1);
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
        BOOL chr = NO;
        if (!n48_is_ws()) for (NSString *a in [[NSProcessInfo processInfo] arguments]) if ([a isEqualToString:@"--type=gpu-process"]) { chr = YES; break; }
        v = (!n48_is_ws() && (access("/private/tmp/n48m-lateschedule", F_OK) == 0 || (chr && access("/private/tmp/n48m-nolate244", F_OK) != 0))) ? 1 : 2; atomic_store(&st, v);
        if (v == 1) N48LOG("Metal 157/244: a command buffer that wrote an IOSurface is reported scheduled when the GPU has finished it (%s)", chr ? "Chromium GPU process" : "switch file present");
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
    if (n48_is_ws() && n48s_head239()) { n48_full_barrier(_vk); atomic_fetch_add(&n48s_head239_n, 1); }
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
        if (_pser && !_fence) n48_fence_close(_pser);   // P1: never submitted (a submitted one is closed by its completion block; a hung one stays open)
        for (NSValue *v in _pools) { VkDescriptorPool dp_ = (VkDescriptorPool)v.pointerValue; if (!(N48P.on && n48_dp_give(dp_))) vkDestroyDescriptorPool(N48R.dev, dp_, NULL); }   // P1: ON -> the pool goes to the fence-gated free list (cap 32)
        if (_qpools.count) {   // build 18 (P2); Metal 130: kept for the next command buffer when the GPU is certainly finished with them (fence signalled, or never submitted)
            BOOL idle_ = !_fence || vkGetFenceStatus(N48R.dev, _fence) == VK_SUCCESS;
            for (NSValue *v in _qpools) { VkQueryPool q_ = (VkQueryPool)v.pointerValue; if (!(idle_ && n48qp_give(q_))) vkDestroyQueryPool(N48R.dev, q_, NULL); }
        }
        for (NSValue *v in _fbs) vkDestroyFramebuffer(N48R.dev, (VkFramebuffer)v.pointerValue, NULL);
        for (NSValue *v in _rps) vkDestroyRenderPass(N48R.dev, (VkRenderPass)v.pointerValue, NULL);
        if (_dslot >= 0) { int s = _dslot; _dslot = -1; n48s_complete(_dinst, s, VK_ERROR_UNKNOWN, 0, 0, NULL, 0, 0, _dpTicket, _dpAttempted ? N48DP_DONE_UNKNOWN : N48DP_DONE_NEVER_SUBMITTED); }   // never presented
        if (_fence && !_fbox) vkDestroyFence(N48R.dev, _fence, NULL);   // A batch's fence belongs to its N48FenceBox (destroyed with the last command buffer of the batch)
        if (_vk && _nq && !(n48b_on() && (_gpuDone || !_fence) && [_nq n48GiveCB:_vk])) { pthread_mutex_t *plk_ = n48b_on() ? [_nq n48PoolLock] : &N48R.qlock; pthread_mutex_lock(plk_); VkCommandBuffer c = _vk; vkFreeCommandBuffers(N48R.dev, [_nq pool], 1, &c); pthread_mutex_unlock(plk_); }   // Kept when the GPU is done with it (or it never went there)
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
        if ([e respondsToSelector:@selector(setSignaledValue:)]) { [(id<MTLSharedEvent>)e setSignaledValue:sv]; N48LOG("event signaled to %llu", (unsigned long long)sv); }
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
    if (_rn * 2 >= _rcap) {
        uint32_t nc = _rcap ? _rcap * 2 : 256; uintptr_t *nt = calloc(nc, sizeof *nt); if (!nt) return YES;
        for (uint32_t i = 0; i < _rcap; i++) if (_rset[i]) { uint32_t h = (uint32_t)((_rset[i] >> 4) * 2654435761u) & (nc - 1); while (nt[h]) h = (h + 1) & (nc - 1); nt[h] = _rset[i]; }
        free(_rset); _rset = nt; _rcap = nc;
    }
    uint32_t h = (uint32_t)((k >> 4) * 2654435761u) & (_rcap - 1);
    while (_rset[h]) { if (_rset[h] == k) return NO; h = (h + 1) & (_rcap - 1); }
    _rset[h] = k; _rn++; return YES;
}
- (void)n48Retain:(id)o { if (o) { [self n48Ser243]; if (n48_rdedupe_on() && ![self n48RSetAdd:(uintptr_t)(__bridge void *)o]) return; [_refs addObject:o]; n48_heap_note_reference(self, o); } }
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
- (BOOL)n48DispSeq {
    if (_dslot>=0 && _dinst==0 && _dpTicket) {
        pthread_mutex_lock(&N48S.mu);
        if (!n48dp_writer_attempt(&N48S.dpPause,(unsigned)_dslot,_dpTicket)) {
            n48s_dp_fault_locked(N48DP_F_PROTOCOL); pthread_mutex_unlock(&N48S.mu); return NO;
        }
        _dpAttempted=YES;
        pthread_mutex_unlock(&N48S.mu);
    } // attempted BEFORE vkQueueSubmit: any failed submit is unknown, never "not submitted"

    if (_dslot >= 0 || (_dcrc && _dtex)) _dseq = atomic_fetch_add(&N48S.seq, 1) + 1;
    // Metal 54 BEGIN catchup_seq: a catch-up keeps the place its dropped frame had in the frame order (stale / superseded rules then order it against later frames)
    if (_cuIs && _dslot >= 0) _dseq = _cuSeq;
    // Metal 54 END catchup_seq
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
    return YES;
}   // call with the submit lock held, right before vkQueueSubmit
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
                if (!([t usage] & MTLTextureUsageShaderRead) || [t n48IsIOS]) continue;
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
                    if (now_ - e->wbNs < N48D272_WB_NS) { e->dirty = 1; atomic_fetch_add(&n48d272_wbSkips, 1); continue; }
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
            // outside HDR when the switch file is there or the kernel does not answer. The other monitors: always ARGB8888 (no 10-bit plane there).
            if (pinst == N48X_PLAN_DP) n48s_vivid278();
            BOOL conv = NO;
            if (l10_ && n48s_conv10_on()) {
                if (pinst != N48X_PLAN_DP) conv = YES;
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
- (void)n48PoolDone {
    _gpuDone = YES; n48ctr_complete(self); [self n48UCRelease]; [self n48OccResolve]; if (_pser) n48_fence_close(_pser);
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
    NSUInteger need = ((n ? n : 1) + 255) & ~(NSUInteger)255;
    if (!_ring || _ringUsed + need > [_ring length]) {
        NSError *e = nil; NSUInteger sz = need > 262144 ? need : 262144;
        N48Buffer *nb = [[N48Buffer alloc] initWithDevice:[_nq device] length:sz options:MTLResourceStorageModeShared | (N48P.on ? N48_OPT_NOZERO : 0) error:&e];   // P1: slab range / recycled, not a kernel BO per command buffer; every byte is written before use
        if (!nb) { [self n48Fail:[NSString stringWithFormat:@"upload ring: %@", e.localizedDescription]]; return NO; }
        _ring = nb; _ringUsed = 0; [_refs addObject:nb];
    }
    memcpy((uint8_t *)[_ring contents] + _ringUsed, p, n);
    *ob = _ring; *oo = _ringUsed; _ringUsed += need;
    return YES;
}
- (VkDescriptorSet)n48AllocSet:(VkDescriptorSetLayout)l {
    for (int attempt = 0; attempt < 2; attempt++) {
        if (!_pool) {
            VkDescriptorPoolSize sz[8] = { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1024 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 256 }, { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1024 },
                                           { VK_DESCRIPTOR_TYPE_SAMPLER, 512 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 256 }, { VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 256 }, { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 256 } };
            VkDescriptorPoolCreateInfo pc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 256, .poolSizeCount = n48rt_enabled ? 7 : 6, .pPoolSizes = sz };
            if (!n48_is_ws()) sz[pc.poolSizeCount++] = (VkDescriptorPoolSize){VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER,256};   // Texture buffers for every application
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
                    bi[nbi++] = (VkDescriptorBufferInfo){ [cb_ vkBuffer], co_, VK_WHOLE_SIZE };
                    continue;
                }
                [self n48Retain:b];
                bi[nbi++] = (VkDescriptorBufferInfo){ [b vkBuffer], off, VK_WHOLE_SIZE };
            }
            break; }
        case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
            if (p->binding < 32 || p->binding >= 160) { [self n48Fail:[NSString stringWithFormat:@"%s binding %u: sampled image outside the texture band 32..159", nm, p->binding]]; return NO; }
            w[i].pImageInfo = &ii[nii];
            for (uint32_t k = 0; k < p->count; k++) {
                uint32_t ix = p->binding - 32 + k; N48Texture *t = pb[i].embedded.kind ? n48eb_object(st, &pb[i], k) : (ix < 128 ? st->tex[ix] : nil);
                if (!t) { N48LOG("WARN %s texture(%u) is used by the shader but was never bound: 1x1 dummy", nm, ix); t = n48_dummy_texture(dev); }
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
                ii[nii++] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, [t n48AttViewLevel:0], VK_IMAGE_LAYOUT_GENERAL };   // storage images: single-level, identity-swizzle view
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

// ---------------------------------------------------------------------------------------------------------------
// N48RenderEncoder / N48ComputeEncoder / N48BlitEncoder (10c, 10d, 11e)
// ---------------------------------------------------------------------------------------------------------------
void n48_full_barrier(VkCommandBuffer cb) {
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
}
// M59: Metal and Vulkan argument ABI, including signed baseVertex.
_Static_assert(sizeof(MTLDrawPrimitivesIndirectArguments)==sizeof(VkDrawIndirectCommand), "draw indirect ABI");
_Static_assert(sizeof(MTLDrawIndexedPrimitivesIndirectArguments)==sizeof(VkDrawIndexedIndirectCommand), "indexed indirect ABI");
_Static_assert(sizeof(MTLDispatchThreadgroupsIndirectArguments)==sizeof(VkDispatchIndirectCommand), "dispatch indirect ABI");
#define N48I_FIELD(M,V,a,b) _Static_assert(offsetof(M,a)==offsetof(V,b), "indirect field ABI")
N48I_FIELD(MTLDrawPrimitivesIndirectArguments,VkDrawIndirectCommand,vertexCount,vertexCount);
N48I_FIELD(MTLDrawPrimitivesIndirectArguments,VkDrawIndirectCommand,instanceCount,instanceCount);
N48I_FIELD(MTLDrawPrimitivesIndirectArguments,VkDrawIndirectCommand,vertexStart,firstVertex);
N48I_FIELD(MTLDrawPrimitivesIndirectArguments,VkDrawIndirectCommand,baseInstance,firstInstance);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,indexCount,indexCount);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,instanceCount,instanceCount);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,indexStart,firstIndex);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,baseVertex,vertexOffset);
N48I_FIELD(MTLDrawIndexedPrimitivesIndirectArguments,VkDrawIndexedIndirectCommand,baseInstance,firstInstance);
N48I_FIELD(MTLDispatchThreadgroupsIndirectArguments,VkDispatchIndirectCommand,threadgroupsPerGrid, x);
#undef N48I_FIELD
BOOL n48_m59_census_responds(Class cls, SEL sel) {
    if (n48v_hidden(cls,sel)) return class_respondsToSelector(class_getSuperclass(cls),sel);
    if (n48_rt_hidden_selector(cls,sel)) return class_respondsToSelector(class_getSuperclass(cls),sel);
    if (n48_tess_hidden_selector(cls,sel)) return class_respondsToSelector(class_getSuperclass(cls),sel);
    if (n48_is_ws()) {
        const char *name=sel_getName(sel), *type=class_getName(cls);
        // M68: preserve the installed WindowServer census, including its counts.
        if ((!strcmp(type,"N48CommandBuffer") && !strcmp(name,"parallelRenderCommandEncoderWithDescriptor:")) ||
            (!strcmp(type,"Navi48Device") && (!strcmp(name,"newBinaryArchiveWithDescriptor:error:") ||
             !strcmp(name,"newIOCommandQueueWithDescriptor:error:") || !strcmp(name,"newIOFileHandleWithURL:error:") ||
             !strcmp(name,"newIOHandleWithURL:error:") || !strcmp(name,"newIOFileHandleWithURL:compressionMethod:error:") ||
             !strcmp(name,"newIOHandleWithURL:compressionMethod:error:"))))
            return class_respondsToSelector(class_getSuperclass(cls),sel);
        if ((!strcmp(type,"N48RenderEncoder") &&
            (!strcmp(name,"drawPrimitives:indirectBuffer:indirectBufferOffset:") ||
             !strcmp(name,"drawIndexedPrimitives:indexType:indexBuffer:indexBufferOffset:indirectBuffer:indirectBufferOffset:"))) ||
            (!strcmp(type,"N48ComputeEncoder") && !strcmp(name,"dispatchThreadgroupsWithIndirectBuffer:indirectBufferOffset:threadsPerThreadgroup:")))
            return class_respondsToSelector(class_getSuperclass(cls),sel); // installed M58 had no local implementation
    }
    return class_respondsToSelector(cls,sel);
}
void n48_indirect_entries(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        n48_DrawIndirect=(PFN_vkCmdDrawIndirect)vkGetDeviceProcAddr(N48R.dev,"vkCmdDrawIndirect");
        n48_DrawIndexedIndirect=(PFN_vkCmdDrawIndexedIndirect)vkGetDeviceProcAddr(N48R.dev,"vkCmdDrawIndexedIndirect");
        n48_DispatchIndirect=(PFN_vkCmdDispatchIndirect)vkGetDeviceProcAddr(N48R.dev,"vkCmdDispatchIndirect");
    });
}
BOOL n48_indirect_buffer(N48CommandBuffer *cb, id buffer, NSUInteger offset, unsigned kind) {
    if (![buffer isKindOfClass:[N48Buffer class]] || [buffer device]!=[cb device] ||
        !n48i_bounds([buffer length],offset,kind)) {
        [cb n48Fail:@"indirect arguments require this device's buffer, a 4-byte aligned offset, and a complete bounded structure"]; return NO;
    }
    if (n48_is_ws()) { [cb n48Fail:@"indirect commands unavailable in WindowServer: its buffers retain the installed usage flags"]; return NO; }
    [cb n48Retain:buffer];
    n48_indirect_entries();
    return YES;
}
VkPrimitiveTopology n48_topo(MTLPrimitiveType t) {
    switch (t) { case MTLPrimitiveTypePoint: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST; case MTLPrimitiveTypeLine: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
        case MTLPrimitiveTypeLineStrip: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; case MTLPrimitiveTypeTriangleStrip: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; }
}
// fetch = YES (11e-2): framebuffer-fetch shape. Every colour attachment i is also input attachment i (layout GENERAL for both, as Vulkan requires when
// one attachment is read and written in the same subpass), and a framebuffer-local self-dependency lets the encoder put a barrier between draws so a
// draw reads what earlier draws wrote (Metal ordering between draws). Within one draw, overlapping primitives are NOT ordered (no
// rasterization_order_attachment_access on this RADV).
VkRenderPass n48_mk_rp(const VkAttachmentDescription *ads, uint32_t na, uint32_t nd, BOOL fetch) {
    VkAttachmentReference refs[8], ins[8], dref = { na, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };   // bundle 10: nd = 1: ads[na] is the depth/stencil attachment
    for (uint32_t i = 0; i < na; i++) { refs[i] = (VkAttachmentReference){ i, fetch ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL }; ins[i] = (VkAttachmentReference){ i, VK_IMAGE_LAYOUT_GENERAL }; }
    VkSubpassDescription sp = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = na, .pColorAttachments = refs,
        .inputAttachmentCount = fetch ? na : 0, .pInputAttachments = fetch ? ins : NULL, .pDepthStencilAttachment = nd ? &dref : NULL };
    VkSubpassDependency deps[3] = {
        { .srcSubpass = VK_SUBPASS_EXTERNAL, .dstSubpass = 0, .srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, .dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
          .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT },
        { .srcSubpass = 0, .dstSubpass = VK_SUBPASS_EXTERNAL, .srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, .dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
          .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT },
        { .srcSubpass = 0, .dstSubpass = 0, .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          .dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT } };
    // deps[0] = external in, deps[1] = external out, deps[2] = the fetch self-dependency (only declared for a fetch pass)
    VkRenderPassCreateInfo rpc = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = na + nd, .pAttachments = ads, .subpassCount = 1,
        .pSubpasses = &sp, .dependencyCount = fetch ? 3 : 2, .pDependencies = deps };
    VkRenderPass rp = VK_NULL_HANDLE; VkResult r = vkCreateRenderPass(N48R.dev, &rpc, NULL, &rp);
    if (r != VK_SUCCESS) { N48LOG("render pass: vkCreateRenderPass = %d", r); return VK_NULL_HANDLE; }
    return rp;
}
// P5b: n48_mk_rp through the device-wide render-pass cache. *cached = YES: the pass belongs to the cache for the life of the device (the caller must NOT destroy it and hands VK_NULL_HANDLE
// to keepRenderPass:). OFF, or the cache is full: exactly n48_mk_rp (the caller owns the pass as before).
VkRenderPass n48_mk_rp_c(const VkAttachmentDescription *ads, uint32_t na, uint32_t nd, BOOL fetch, BOOL *cached) {
    *cached = NO;
    if (!N48DO.on || na + nd > 8) return n48_mk_rp(ads, na, nd, fetch);   // bundle 10: the key counts every attachment; 8 colour + depth is not cached
    n48dc_rpkey k; memset(&k, 0, sizeof k); k.na = na + nd; k.fetch = (fetch ? 1u : 0u) | (nd << 1);   // nd == 0: exactly the old key
    for (uint32_t i = 0; i < na + nd; i++)
        k.a[i] = (n48dc_att){ (uint32_t)ads[i].format, (uint32_t)ads[i].samples, (uint32_t)ads[i].loadOp, (uint32_t)ads[i].storeOp, (uint32_t)ads[i].stencilLoadOp,
                              (uint32_t)ads[i].stencilStoreOp, (uint32_t)ads[i].initialLayout, (uint32_t)ads[i].finalLayout };
    uint64_t h;
    pthread_mutex_lock(&N48DO.mu); h = n48dc_rp_find(N48DO.rp, &k); pthread_mutex_unlock(&N48DO.mu);
    if (h) { atomic_fetch_add(&N48DO.rpHits, 1); *cached = YES; return (VkRenderPass)(uintptr_t)h; }
    VkRenderPass rp = n48_mk_rp(ads, na, nd, fetch); if (!rp) return VK_NULL_HANDLE;
    pthread_mutex_lock(&N48DO.mu);
    h = n48dc_rp_find(N48DO.rp, &k);   // another thread may have entered the same key meanwhile
    if (!h && n48dc_rp_add(N48DO.rp, &k, (uint64_t)(uintptr_t)rp)) { pthread_mutex_unlock(&N48DO.mu); atomic_fetch_add(&N48DO.rpCreated, 1); *cached = YES; return rp; }
    pthread_mutex_unlock(&N48DO.mu);
    if (h) { vkDestroyRenderPass(N48R.dev, rp, NULL); atomic_fetch_add(&N48DO.rpHits, 1); *cached = YES; return (VkRenderPass)(uintptr_t)h; }
    atomic_fetch_add(&N48DO.rpUncached, 1);
    return rp;
}

// ---- Metal 146: frame dump (a debugging aid for "the game is black": see what every render pass produced without seeing the screen) ----
// While /private/tmp/n48m-framedump exists (applications only; looked at twice a second), the colour attachments of the next 400 render
// passes of the process are each scaled to at most 320 pixels wide into an RGBA16Float image, copied to a buffer and written, when the
// command buffer completes, to /private/var/tmp/n48m-frames/<pid>/pNNNNN-aK-<w>x<h>-pf<format>-<dw>x<dh>.raw (half floats, RGBA, top row
// first), with one line per dump in index.txt (command buffer, encoder label, texture, min / max / mean of every channel). Touch the file
// again for another 400. Integer, multisample, 3D and depth attachments are skipped. Nothing here runs without the file.
// Frames folder <root>/<pid> for the frame dump, pixel probe and pass timing (n48_rootflag.h): a sticky root owned by root or the caller,
// a per-process folder 0700 owned by the caller; ours with the wrong mode is repaired without following links. 0 = not usable: nothing is armed.
static int n48_frames_dir(const char *root, char *dir, size_t n) {
    const uint32_t me = (uint32_t)geteuid();
    (void)mkdir(root, N48RF_FRAMES_ROOT_MODE);
    struct stat rs; memset(&rs, 0, sizeof rs); int rrc = lstat(root, &rs);
    if (rrc == 0 && S_ISDIR(rs.st_mode) && (uint32_t)rs.st_uid == me && (rs.st_mode & 07777u) != N48RF_FRAMES_ROOT_MODE) {
        (void)fchmodat(AT_FDCWD, root, N48RF_FRAMES_ROOT_MODE, AT_SYMLINK_NOFOLLOW); rrc = lstat(root, &rs);
    }
    if (!n48rf_frames_root_ok(rrc, S_ISDIR(rs.st_mode), S_ISLNK(rs.st_mode), (uint32_t)rs.st_uid, (uint32_t)rs.st_mode, me)) {
        N48_ONCE("frames: %s is not usable (lstat rc %d, owner %u, mode %o, caller %u): nothing dumped", root, rrc, (unsigned)rs.st_uid, (unsigned)(rs.st_mode & 07777), (unsigned)me);
        return 0;
    }
    const int w = snprintf(dir, n, "%s/%d", root, (int)getpid());
    if (w <= 0 || (size_t)w >= n) return 0;
    (void)mkdir(dir, 0700);
    struct stat st; memset(&st, 0, sizeof st); int rc = lstat(dir, &st);
    if (rc == 0 && S_ISDIR(st.st_mode) && (uint32_t)st.st_uid == me && (st.st_mode & 0077u)) { (void)fchmodat(AT_FDCWD, dir, 0700, AT_SYMLINK_NOFOLLOW); rc = lstat(dir, &st); }
    if (!n48rf_frames_sub_ok(rc, S_ISDIR(st.st_mode), S_ISLNK(st.st_mode), (uint32_t)st.st_uid, (uint32_t)st.st_mode, me)) {
        N48_ONCE("frames: %s is not usable (lstat rc %d, owner %u, mode %o, caller %u): nothing dumped", dir, rc, (unsigned)st.st_uid, (unsigned)(st.st_mode & 07777), (unsigned)me);
        return 0;
    }
    return 1;
}
static _Atomic int n48fd_left;
static _Atomic uint64_t n48fd_next, n48fd_stamp;
static _Atomic uint32_t n48fd_seq;
BOOL n48fd_on(void) {
    if (n48_is_ws()) return NO;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&n48fd_next);
    if (now >= nx && atomic_compare_exchange_strong(&n48fd_next, &nx, now + 500000000ull)) {
        struct stat st;
        if (n48rf_stat(N48_FD_FLAG, &st) == 0) {   // root-made file only (n48_rootflag.h)
            const uint64_t stamp = (uint64_t)st.st_mtimespec.tv_sec * 1000000000ull + (uint64_t)st.st_mtimespec.tv_nsec + 1ull;
            if (atomic_exchange(&n48fd_stamp, stamp) != stamp) {
                char dir[96];
                if (n48_frames_dir("/private/var/tmp/n48m-frames", dir, sizeof dir)) { atomic_store(&n48fd_left, 2400); N48LOG("frame dump: armed for 2400 textures -> %s", dir); }
            }
        } else { atomic_store(&n48fd_stamp, 0); atomic_store(&n48fd_left, 0); }
    }
    return atomic_load(&n48fd_left) > 0;
}
float n48fd_half(uint16_t h) {   // IEEE half -> float
    const uint32_t s = (uint32_t)(h >> 15) << 31, e = (h >> 10) & 31u, m = h & 1023u; uint32_t u;
    if (e == 0) { if (!m) u = s; else { int k = 0; uint32_t mm = m; while (!(mm & 1024u)) { mm <<= 1; k++; } u = s | ((uint32_t)(113 - k) << 23) | ((mm & 1023u) << 13); } }
    else if (e == 31) u = s | 0x7f800000u | (m << 13); else u = s | ((e + 112u) << 23) | (m << 13);
    float f; memcpy(&f, &u, 4); return f;
}
// The pixel probe (n48pb_on below) uses the same dump with a crop rectangle (fractions of the texture: x, y, w, h) at up to 512
// pixels wide, its own budget, and block-compressed sources (blitted, so decoded) when the format can be a blit source.
static _Atomic int n48pb_left;
static _Atomic uint32_t n48pb_maxw;
void n48fd_dump(N48CommandBuffer *cb, N48Texture *src, uint32_t level, uint32_t slice, char kind, int att, NSString *label) { n48fd_dump_x(cb, src, level, slice, kind, att, label, NULL, NO); }
void n48fd_dump_x(N48CommandBuffer *cb, N48Texture *src, uint32_t level, uint32_t slice, char kind, int att, NSString *label, const float *crop, BOOL probe) {   // kind: a = colour attachment, f = fragment texture (input), c = texture bound to a compute encoder
    // A 3D texture is dumped one depth slice at a time (`slice` is then the z of the slice; the fog volume of Rise of the Tomb Raider held NaNs nobody could see)
    const BOOL is3 = src && [src textureType] == MTLTextureType3D;
    if (!src || [src n48Aspects] != VK_IMAGE_ASPECT_COLOR_BIT || [src n48Samples] > 1 || ([src n48FmtFlags] & (N48F_INT | (probe ? 0u : N48F_BC))) || level >= [src n48Levels]) return;
    if ([src n48FmtFlags] & N48F_BC) { VkFormatProperties fp = {0}; if (vkGetPhysicalDeviceFormatProperties) vkGetPhysicalDeviceFormatProperties(N48R.pd, [src vkFormat], &fp); if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT)) return; }
    if (is3 && slice >= MAX((NSUInteger)1, src.depth >> level)) return;
    if (probe) { if (atomic_fetch_sub(&n48pb_left, 1) <= 0) { atomic_store(&n48pb_left, 0); return; } }
    else if (atomic_fetch_sub(&n48fd_left, 1) <= 0) { atomic_store(&n48fd_left, 0); return; }
    const uint32_t sw = (uint32_t)MAX((NSUInteger)1, src.width >> level), sh = (uint32_t)MAX((NSUInteger)1, src.height >> level);
    uint32_t cx = 0, cy = 0, cw = sw, chh = sh;   // the source rectangle
    if (crop) { cx = (uint32_t)(crop[0] * (float)sw); cy = (uint32_t)(crop[1] * (float)sh); if (cx >= sw) cx = sw - 1u; if (cy >= sh) cy = sh - 1u;
                cw = (uint32_t)(crop[2] * (float)sw); chh = (uint32_t)(crop[3] * (float)sh); if (cw < 1u) cw = 1u; if (chh < 1u) chh = 1u; if (cx + cw > sw) cw = sw - cx; if (cy + chh > sh) chh = sh - cy; }
    const uint32_t lim = probe ? atomic_load(&n48pb_maxw) : 320u;
    const uint32_t dw = cw < lim ? cw : lim, dh = (uint32_t)MAX(1ull, (unsigned long long)chh * dw / cw);
    id dev = [cb device];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:dw height:dh mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; d.storageMode = MTLStorageModePrivate;
    N48Texture *tmp = (N48Texture *)[dev newTextureWithDescriptor:d]; N48Buffer *buf = (N48Buffer *)[dev newBufferWithLength:(NSUInteger)dw * dh * 8u options:MTLResourceStorageModeShared];
    if (![tmp isKindOfClass:[N48Texture class]] || ![buf isKindOfClass:[N48Buffer class]]) return;
    [cb n48Retain:src]; [cb n48Retain:tmp]; [cb n48Retain:buf];
    VkCommandBuffer cmd = [cb vk]; const VkImageLayout was = [src layout];
    n48_tex_to(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); n48_tex_to(cmd, tmp, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit bl = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, level + [src n48ViewLevel], is3 ? 0u : slice + [src n48ViewSlice], 1 }, .srcOffsets = { { (int32_t)cx, (int32_t)cy, is3 ? (int32_t)slice : 0 }, { (int32_t)(cx + cw), (int32_t)(cy + chh), is3 ? (int32_t)slice + 1 : 1 } },
                       .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstOffsets = { { 0, 0, 0 }, { (int32_t)dw, (int32_t)dh, 1 } } };
    vkCmdBlitImage(cmd, [src vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [tmp vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_NEAREST);
    n48_tex_to(cmd, tmp, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { dw, dh, 1 } };
    vkCmdCopyImageToBuffer(cmd, [tmp vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [buf vkBuffer], 1, &bic);
    if ((is3 || probe) && was != VK_IMAGE_LAYOUT_UNDEFINED) n48_tex_to(cmd, src, was);   // dumped between two dispatches / draws: it goes back to the layout its bindings expect
    n48_full_barrier(cmd);
    const uint32_t seq = atomic_fetch_add(&n48fd_seq, 1); const unsigned long pf = (unsigned long)[src pixelFormat]; const int pid = (int)getpid();
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        (void)done; char path[192];
        snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/p%05u-%c%d-%ux%u-pf%lu-%ux%u.raw", pid, seq, kind, att, sw, sh, pf, dw, dh);
        const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { (void)write(fd, [buf contents], (size_t)dw * dh * 8u); close(fd); }
        // one line per dump in index.txt: where it came from and what is in it (min / max / mean of every channel, NaN / Inf counts)
        const uint16_t *h = (const uint16_t *)[buf contents]; float mn[4] = { 1e30f, 1e30f, 1e30f, 1e30f }, mx[4] = { -1e30f, -1e30f, -1e30f, -1e30f }; double sm[4] = { 0, 0, 0, 0 }; unsigned bad = 0;
        const size_t np = (size_t)dw * dh;
        for (size_t k = 0; k < np; k++) for (int c = 0; c < 4; c++) { const float v = n48fd_half(h[k * 4 + c]); if (!(v == v) || v > 6.5e4f || v < -6.5e4f) { bad++; continue; } if (v < mn[c]) mn[c] = v; if (v > mx[c]) mx[c] = v; sm[c] += v; }
        char line[512];
        const int ln = snprintf(line, sizeof line, "p%05u cb=%p label=%s att=%c%d tex=%p %ux%u pf=%lu level=%u slice=%u | min %.4g %.4g %.4g %.4g | max %.4g %.4g %.4g %.4g | mean %.4g %.4g %.4g %.4g | nan/inf %u\n",
            seq, (__bridge void *)done, label.UTF8String ?: "-", kind, att, (__bridge void *)src, sw, sh, pf, level, slice, mn[0], mn[1], mn[2], mn[3], mx[0], mx[1], mx[2], mx[3],
            sm[0] / (double)np, sm[1] / (double)np, sm[2] / (double)np, sm[3] / (double)np, bad);
        snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/index.txt", pid);
        const int fi = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fi >= 0) { if (ln > 0) (void)write(fi, line, (size_t)(ln < (int)sizeof line ? ln : (int)sizeof line - 1)); close(fi); }
    }];
}
static _Atomic uint64_t n48pb_next, n48pb_stamp;
float n48pb_rc[4];
char n48pb_fs[64];
BOOL n48pb_on(void) {
    if (n48_is_ws()) return NO;
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&n48pb_next);
    if (now >= nx && atomic_compare_exchange_strong(&n48pb_next, &nx, now + 500000000ull)) {
        struct stat st;
        if (n48rf_stat(N48_PB_FLAG, &st) == 0) {   // root-made file only (n48_rootflag.h)
            const uint64_t stamp = (uint64_t)st.st_mtimespec.tv_sec * 1000000000ull + (uint64_t)st.st_mtimespec.tv_nsec + 1ull;
            if (atomic_exchange(&n48pb_stamp, stamp) != stamp) {
                char b[160] = ""; const int fd = open(N48_PB_FLAG, O_RDONLY | O_NOFOLLOW | O_CLOEXEC); if (fd >= 0) { const ssize_t n = read(fd, b, sizeof b - 1); if (n > 0) b[n] = 0; close(fd); }
                float r[4] = { 0, 0, 1, 1 }; char fs[64] = ""; unsigned mw = 256;
                const int got = sscanf(b, "%f %f %f %f %63s %u", &r[0], &r[1], &r[2], &r[3], fs, &mw);
                if (fs[0] == '-') fs[0] = 0;
                atomic_store(&n48pb_maxw, mw < 16u ? 16u : mw > 2048u ? 2048u : mw);
                if (got >= 4 && r[0] >= 0 && r[1] >= 0 && r[2] > 0 && r[3] > 0 && r[0] < 1 && r[1] < 1) {
                    memcpy(n48pb_rc, r, sizeof r); memcpy(n48pb_fs, fs, sizeof fs);
                    char dir[96];
                    if (n48_frames_dir("/private/var/tmp/n48m-frames", dir, sizeof dir)) { atomic_store(&n48pb_left, 1600); N48LOG("pixel probe: armed for 1600 dumps of %.3f,%.3f %.3fx%.3f%s%s -> %s", (double)r[0], (double)r[1], (double)r[2], (double)r[3], fs[0] ? ", fragment prefix " : "", fs, dir); }
                } else N48LOG("pixel probe: %s needs \"x y w h [fragment-prefix]\" (fractions)", N48_PB_FLAG);
            }
        } else { atomic_store(&n48pb_stamp, 0); atomic_store(&n48pb_left, 0); }
    }
    return atomic_load(&n48pb_left) > 0;
}
// The pixel probe also saves DEPTH textures bound to a selected draw (a shadow map cannot be blitted into a colour image): level 0,
// slice 0, copied as it is (at most 4096 x 4096) into p<seq>-t<slot>-<w>x<h>-pf<format>-<w>x<h>.d16 (16-bit unsigned) or .d32 (floats).
void n48pb_depthdump(N48CommandBuffer *cb, N48Texture *src, int idx, NSString *label) {
    if (!src || !([src n48Aspects] & VK_IMAGE_ASPECT_DEPTH_BIT) || [src n48Samples] > 1) return;
    const VkFormat vf = [src vkFormat]; const BOOL d16 = vf == VK_FORMAT_D16_UNORM; const BOOL d32 = vf == VK_FORMAT_D32_SFLOAT || vf == VK_FORMAT_D32_SFLOAT_S8_UINT;
    if (!d16 && !d32) return;
    const uint32_t w = (uint32_t)MIN(src.width, (NSUInteger)4096), h = (uint32_t)MIN(src.height, (NSUInteger)4096); const NSUInteger n = (NSUInteger)w * h * (d16 ? 2u : 4u);
    if (atomic_fetch_sub(&n48pb_left, 1) <= 0) { atomic_store(&n48pb_left, 0); return; }
    N48Buffer *tmp = (N48Buffer *)[[cb device] newBufferWithLength:n options:MTLResourceStorageModeShared];
    if (![tmp isKindOfClass:[N48Buffer class]]) return;
    [cb n48Retain:src]; [cb n48Retain:tmp];
    VkCommandBuffer cmd = [cb vk]; const VkImageLayout was = [src layout];
    n48_tex_to(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    const VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, [src n48ViewLevel], [src n48ViewSlice], 1 }, .imageExtent = { w, h, 1 } };
    vkCmdCopyImageToBuffer(cmd, [src vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [tmp vkBuffer], 1, &bic);
    if (was != VK_IMAGE_LAYOUT_UNDEFINED) n48_tex_to(cmd, src, was);
    const uint32_t seq = atomic_fetch_add(&n48fd_seq, 1); const int pid = (int)getpid(); const unsigned long pf = (unsigned long)[src pixelFormat];
    const unsigned long sw = (unsigned long)src.width, sh = (unsigned long)src.height;
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        char path[192]; snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/p%05u-t%d-%lux%lu-pf%lu-%ux%u.%s", pid, seq, idx, sw, sh, pf, w, h, d16 ? "d16" : "d32");
        const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { (void)write(fd, [tmp contents], (size_t)n); close(fd); }
        char line[512];
        const int ln = snprintf(line, sizeof line, "p%05u cb=%p label=%s depth=t%d tex=%p %lux%lu pf=%lu dumped=%ux%u\n", seq, (__bridge void *)done, label.UTF8String ?: "-", idx, (__bridge void *)src, sw, sh, pf, w, h);
        snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/index.txt", pid);
        const int fi = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fi >= 0) { if (ln > 0) (void)write(fi, line, (size_t)(ln < (int)sizeof line ? ln : (int)sizeof line - 1)); close(fi); }
    }];
}
// The pixel probe also saves the buffers bound to a selected draw (what the GPU sees at that point of the command buffer: a
// GPU copy of up to 64 KiB from the bound offset), as p<seq>-<v|f>b<slot>.bin, with one "buf=" line in index.txt (length, bound offset,
// storage mode). Found necessary for Rise of the Tomb Raider's layer weights, which live in a per-bone row of a vertex buffer.
void n48pb_bufdump(N48CommandBuffer *cb, N48Buffer *src, NSUInteger off, char stage, int idx, NSString *label) {
    if (!src || ![src isKindOfClass:[N48Buffer class]]) return;
    const NSUInteger len = [src length]; if (off >= len) return;
    if (atomic_fetch_sub(&n48pb_left, 1) <= 0) { atomic_store(&n48pb_left, 0); return; }
    const NSUInteger n = MIN(len - off, (NSUInteger)65536);
    N48Buffer *tmp = (N48Buffer *)[[cb device] newBufferWithLength:n options:MTLResourceStorageModeShared];
    if (![tmp isKindOfClass:[N48Buffer class]]) return;
    [cb n48Retain:src]; [cb n48Retain:tmp];
    const VkBufferCopy r = { .srcOffset = off, .dstOffset = 0, .size = n };
    vkCmdCopyBuffer([cb vk], [src vkBuffer], [tmp vkBuffer], 1, &r);
    const uint32_t seq = atomic_fetch_add(&n48fd_seq, 1); const int pid = (int)getpid(); const unsigned long sm = (unsigned long)[src storageMode];
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        char path[192]; snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/p%05u-%cb%d.bin", pid, seq, stage, idx);
        const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { (void)write(fd, [tmp contents], (size_t)n); close(fd); }
        char line[512];
        const int ln = snprintf(line, sizeof line, "p%05u cb=%p label=%s buf=%cb%d ptr=%p length=%lu offset=%lu storage=%lu dumped=%lu\n", seq, (__bridge void *)done, label.UTF8String ?: "-", stage, idx,
            (__bridge void *)src, (unsigned long)len, (unsigned long)off, sm, (unsigned long)n);
        snprintf(path, sizeof path, "/private/var/tmp/n48m-frames/%d/index.txt", pid);
        const int fi = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fi >= 0) { if (ln > 0) (void)write(fi, line, (size_t)(ln < (int)sizeof line ? ln : (int)sizeof line - 1)); close(fi); }
    }];
}
static _Atomic int n48pt_left;
static _Atomic uint64_t n48pt_next, n48pt_stamp;
static _Atomic uint32_t n48pt_q;
static VkQueryPool n48pt_pool;
static PFN_vkCmdWriteTimestamp n48pt_wts;
static _Atomic int n48pt_state;   // 0 not tried, 1 ready, -1 unavailable
// WindowServer too, with its OWN switch file /private/tmp/n48m-passtime-ws (arming applications does not arm it).
// A sandboxed process (a Chromium GPU process: Edge, Chrome, Electron) may not see /private/tmp or write /private/var/tmp: it also looks
// for <its temporary folder>/n48m-passtime and writes to <its temporary folder>/n48m-frames/<pid>/passtime.txt when the first folder fails.
static char n48pt_out[512];
static void n48pt_pick_dir(void) {
    char dir[400]; n48pt_out[0] = 0;
    if (n48_frames_dir("/private/var/tmp/n48m-frames", dir, sizeof dir)) {
        snprintf(n48pt_out, sizeof n48pt_out, "%s/passtime.txt", dir);
        int fd = open(n48pt_out, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0) { close(fd); return; }
        n48pt_out[0] = 0;
    }
    char td[300]; td[0] = 0;
    if (confstr(_CS_DARWIN_USER_TEMP_DIR, td, sizeof td) == 0 || !td[0]) return;
    char root[340]; snprintf(root, sizeof root, "%sn48m-frames", td);
    if (n48_frames_dir(root, dir, sizeof dir)) snprintf(n48pt_out, sizeof n48pt_out, "%s/passtime.txt", dir);
}
static int n48pt_flag_stat(struct stat *st) {
    if (n48_is_ws()) return n48rf_stat("/private/tmp/n48m-passtime-ws", st);   // root-made file only
    if (n48rf_stat(N48_PT_FLAG, st) == 0) return 0;   // root-made file only; the per-user temporary folder below is the user's own
    char td[300], p[400]; td[0] = 0;
    if (confstr(_CS_DARWIN_USER_TEMP_DIR, td, sizeof td) == 0 || !td[0]) return -1;
    snprintf(p, sizeof p, "%sn48m-passtime", td); return stat(p, st);
}
static BOOL n48pt_on(void) {
    const uint64_t now = n48_now(); uint64_t nx = atomic_load(&n48pt_next);
    if (now >= nx && atomic_compare_exchange_strong(&n48pt_next, &nx, now + 500000000ull)) {
        struct stat st;
        if (n48pt_flag_stat(&st) == 0) {
            const uint64_t stamp = (uint64_t)st.st_mtimespec.tv_sec * 1000000000ull + (uint64_t)st.st_mtimespec.tv_nsec + 1ull;
            if (atomic_exchange(&n48pt_stamp, stamp) != stamp) {
                if (atomic_load(&n48pt_state) == 0) {
                    n48pt_wts = vkGetDeviceProcAddr ? (PFN_vkCmdWriteTimestamp)vkGetDeviceProcAddr(N48R.dev, "vkCmdWriteTimestamp") : NULL;
                    VkQueryPoolCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = N48PT_Q };
                    VkResult r = (n48pt_wts && N48R.occOK) ? vkCreateQueryPool(N48R.dev, &qi, NULL, &n48pt_pool) : VK_ERROR_FEATURE_NOT_PRESENT;
                    atomic_store(&n48pt_state, r == VK_SUCCESS ? 1 : -1);
                    N48LOG("pass timing: %s (timestamp period %.3f ns, vkCmdWriteTimestamp %s, pool result %d)", r == VK_SUCCESS ? "ready" : "UNAVAILABLE", (double)N48R.lim.timestampPeriod, n48pt_wts ? "present" : "missing", r);
                }
                if (atomic_load(&n48pt_state) == 1) {
                    n48pt_pick_dir();
                    atomic_store(&n48pt_q, 0); atomic_store(&n48pt_left, N48PT_PASSES); N48LOG("pass timing: armed for %d passes -> %s", N48PT_PASSES, n48pt_out);
                }
            }
        } else { atomic_store(&n48pt_stamp, 0); atomic_store(&n48pt_left, 0); }
    }
    return atomic_load(&n48pt_left) > 0;
}
// The begin mark of a pass: two fresh queries, the first one written here. Returns the first query's index, or N48PT_OFF.
uint32_t n48pt_begin(N48CommandBuffer *cb) {
    if (!n48pt_on() || [cb n48Error]) return N48PT_OFF;
    if (atomic_fetch_sub(&n48pt_left, 1) <= 0) { atomic_store(&n48pt_left, 0); return N48PT_OFF; }
    const uint32_t q = atomic_fetch_add(&n48pt_q, 2) % N48PT_Q; VkCommandBuffer cmd = [cb vk];
    vkCmdResetQueryPool(cmd, n48pt_pool, q, 2);
    n48pt_wts(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, n48pt_pool, q);
    return q;
}
// The end mark, and the line that is written when the command buffer has completed.
void n48pt_end(N48CommandBuffer *cb, uint32_t q, NSString *label) {
    if (q == N48PT_OFF || [cb n48Error]) return;
    n48pt_wts([cb vk], VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, n48pt_pool, q + 1);
    const int pid = (int)getpid(); double period = (double)N48R.lim.timestampPeriod;
    if (!(period > 0.0) || period > 1.0e6) period = 10.0;   // the winsys names no reference clock (period comes out infinite): AMD's GPU counter runs at 100 MHz; "ticks" is the raw value
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        uint64_t raw[4] = { 0, 0, 0, 0 };
        const VkResult r = vkGetQueryPoolResults(N48R.dev, n48pt_pool, q, 2, sizeof raw, raw, 2 * sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
        char line[400]; int ln;
        if (r != VK_SUCCESS || !raw[1] || !raw[3]) ln = snprintf(line, sizeof line, "cb=%p UNAVAILABLE result=%d avail=%llu/%llu %s\n", (__bridge void *)done, r, raw[1], raw[3], label.UTF8String ?: "-");
        else ln = snprintf(line, sizeof line, "cb=%p ns=%.0f ticks=%llu start=%llu %s\n", (__bridge void *)done, (double)(raw[2] - raw[0]) * period, raw[2] - raw[0], raw[0], label.UTF8String ?: "-");
        (void)pid; const int fi = open(n48pt_out, O_WRONLY | O_CREAT | O_APPEND, 0644);   // The folder picked when it was armed
        if (fi >= 0) { if (ln > 0) (void)write(fi, line, (size_t)(ln < (int)sizeof line ? ln : (int)sizeof line - 1)); close(fi); }
    }];
}
