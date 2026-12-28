//
//  Navi48InternalCommands.h — MTLCommandQueue, MTLCommandBuffer, the render, compute and blit encoders.
//  One of the topic headers of Navi48Internal.h: included from there, in the order listed there, never on its own.
//
#pragma once

// ---------------------------------------------------------------------------------------------------------------
// N48CommandQueue / N48CommandBuffer (10b). Synchronisation per NATIVE-S4-M10: submitCommandBuffers:count:
// (queue thread) = vkEndCommandBuffer + vkQueueSubmit(fence) + didSchedule; a serial completion queue waits the
// fence in 2 s slices, then calls commandBufferDidComplete:startTime:completionTime:error:.
// 11e: the command buffer also owns the per-command-buffer descriptor pools, the bytes upload ring, the strong references to every
// bound resource (released when the command buffer is, i.e. after the fence) and a sticky NSError from encoding (delivered as the
// completion error instead of submitting).
// ---------------------------------------------------------------------------------------------------------------
@interface N48CommandQueue : _MTLCommandQueue {
    VkCommandPool _pool; dispatch_queue_t _cq; id _ndev;
    NSUInteger _gprio, _bprio; id _compQ;   // gap census: SkyLight's priority / completion-queue setters (recorded only)
    pthread_mutex_t _plk;   // Guards _pool (allocate / free of command buffers) instead of the queue-submit lock
    os_unfair_lock _rcl; VkCommandBuffer _rc[256]; int _nrc;   // Finished Vulkan command buffers kept for the next command buffer (begin resets them)
}
- (instancetype)initWithDevice:(id)dev descriptor:(id)desc error:(NSError **)err;
- (VkCommandPool)pool;
- (pthread_mutex_t *)n48PoolLock;
- (dispatch_queue_t)n48CQ;
- (VkCommandBuffer)n48TakeCB;
- (BOOL)n48GiveCB:(VkCommandBuffer)c;
@end

@interface N48CommandBuffer : _MTLCommandBuffer {
    NSMutableArray *_wb210;   // Aligned copies of misaligned compute buffer bindings, written back after the dispatch
    uint64_t _m77Encoders; BOOL _m77Dispatched; // M77 conservative CPU snapshot provenance
    VkCommandBuffer _vk; VkFence _fence; id _fbox; /* Metal 178: _fbox owns _fence when a batch shares it */ BOOL _gpuDone; /* Metal 179: the GPU finished it (n48PoolDone) */ BOOL _timedOut; /* fence timed out / uncertain: quarantined until fence retires */ BOOL _schedH; /* Metal 180: a scheduled handler was added */ BOOL _ended; NSMutableArray *_rps; NSMutableArray *_fbs; N48CommandQueue *_nq;
    __unsafe_unretained id _devU;   // See N48RenderEncoder._devU
    uintptr_t *_rset; uint32_t _rcap, _rn;   // Pointers already in _refs
    uintptr_t _glRecent[32]; BOOL _glRefs; // non-owning; exact hits are already in _refs
    NSMutableArray *_refs; BOOL _heapNoted; N48Buffer *_ring; NSUInteger _ringUsed; NSMutableArray *_pools; VkDescriptorPool _pool; NSError *_encErr;
    NSMutableArray *_iot, *_iow;   // 11h.6: IOSurface textures touched / written by this command buffer
    BOOL _headBarrier;   // An outside-of-pass full barrier has already been recorded in this CB (covers prior CBs & prior encoders)
    NSMutableArray *_lb213;   // Linear textures whose image copy is older than their buffer (the buffer was bound writable after the copy was made)
    BOOL _waited214;   // Someone waits on this command buffer (-waitUntilCompleted / -waitUntilScheduled); guarded by N48B.mu
    BOOL _dpAttempted; uint64_t _dpTicket; // exact native DP writer ticket; 0 for old protocol/HDMI
    uint64_t _dseq;   // S5.2a/#12: frame sequence, taken at submission (under the submit lock) = GPU order
    NSMutableArray *_pdr;   // Drawables to present when the GPU has finished this command buffer (applications)
    NSMutableArray *_canon;   // Textures this buffer used as render-pass attachments (returned to the sampled layout at its end)
    BOOL _bkIn;   // This buffer is counted in the process's GPU backlog (from its submission to its end)
    dispatch_semaphore_t _swSem;   // -commitAndWaitUntilSubmitted waits on this until the GPU has finished the buffer
    IOSurfaceRef _pwS[6]; int _nPw; uint32_t _rwUsedUs;   // Surfaces marked "write pending" by this command buffer; microseconds WindowServer waited for other writers while encoding it
    uint32_t _dsid;   // #12: IOSurface id of the display surface this cb writes (0 = unknown)
    int _dcls; uint64_t _dcid, _dbid;   // #12 D2: write class of the presented frame; chain id of this frame and of its base (0 = full copy)
    int _dslot;   // S5.2a: the scanout slot this command buffer's appended copy targets (-1 = none)
    int _dinst;   // bundle 13: the instance that slot belongs to (0 = the DP's, 2 = the monitor B's)
    BOOL _dcrc; N48Texture *_dtex;   // CRC diagnostic: this frame is checked; the display texture whose import memory is sampled
    struct n48dw { __unsafe_unretained N48Texture *t; uint32_t mask; const void *lastpso; char fns[128]; n48df_wr_t wr; } _dw[4]; int _ndw;   // native #12 P1: per display surface written, how it was written
    // Metal 54 BEGIN catchup_ivar: this command buffer is a display catch-up (n48_catchup.h): it only presents a surface an earlier frame wrote.
    BOOL _cuIs, _cuPlanned; int _cuInst; uint64_t _cuSeq, _cuT0; uint32_t _cuMask, _cuTries; N48Texture *_cuTex;
    uint32_t _dropSid, _dropMask; int _dropInst; N48Texture *_dropTex;   // This frame wanted a slot for that surface and got none (n48DispSeq)
    // Metal 54 END catchup_ivar
    uint64_t _tBeg; BOOL _frame;   // native #12 T1: creation time; wrote a display surface (a "frame")
    uint64_t _cbid, _tcommit; uint32_t _cbw[N48CB_MAXW], _cbr[N48CB_MAXR], _ncbw, _ncbr; int _cbcls; uint32_t _cbdsid;   // Stage 0b: log id, commit time, IOSurface ids written / read (sampled or loaded), display write class+1 and sid
    NSMutableArray *_evWait, *_evSig; NSUInteger _prot;   // gap census: encodeWaitForEvent / encodeSignalEvent (CPU emulation), protection options
    uint64_t _pser;   // P1: fence serial taken when this command buffer was created (0 = pool OFF); closed when its fence completed / it failed to submit / it was dropped unsubmitted
    struct n48ojob { n48occ *o; VkQueryPool qp; uint32_t base; } *_oj; uint32_t _noj, _coj; NSMutableArray *_ojb; NSMutableArray *_qpools; uint32_t _qpUsed; VkQueryPool _qpCur;   // build 18 (P2): per-pass occlusion jobs (+ their visibility buffers), the query pools of this command buffer, the chunk cursor of the newest one
    struct { struct n48sh_e *e; int32_t y0, y1; uint32_t why; } _shR[16]; int _nShR; BOOL _shInRP;   // Rows of each shadow written by draws in this buffer (full = 0..height)
    struct n48sh_e *_shSeedE[16]; uint32_t _shSeedV[16]; int _nShSeed; IOSurfaceRef _shBump[64]; int _nShBump;   /* Metal 275: 8 -> 64 */   // Metal 132: seeds to record / surfaces to bump when this command buffer completed
    n48uc_list _uc; BOOL _ucLive; n48ia _ia;   // build 16: F3 the surfaces this command buffer use-counts while in flight (n48UCRelease gives them back, exactly once); P1 the per-range aliasing state
}
- (BOOL)n48Batchable;
- (BOOL)n48Waited214; - (void)n48SetWaited214;   // call with N48B.mu held
- (void)n48SetFenceBox:(id)box fence:(VkFence)f;
- (void)n48M77BeginEncoder;
- (void)n48M77DidDispatch;
- (BOOL)n48M77CPUIndirect;
- (void)n48PdFire;
- (void)n48BkIn;
- (void)n48CanonNote:(id)t;
- (BOOL)n48LateSchedule;
- (uint32_t)n48RwLeft; - (void)n48RwCharge:(uint32_t)us;
- (void)n48PoolDone;
- (void)n48PoolTimeout:(VkResult)r;
- (void)n48AfterComplete:(VkResult)r;
- (BOOL)n48DpUncertain:(VkResult)r;
- (void)n48DpRetainUnknown:(VkResult)r;
- (n48occ *)n48OccNew:(N48Buffer *)vb accumulate:(int)acc pool:(VkQueryPool *)qp base:(uint32_t *)base;   // build 18 (P2)
- (void)n48OccResolve;   // build 18 (P2): called from n48PoolDone
- (BOOL)n48WaitEvents:(NSError **)err;
- (void)n48IFRegister;
- (uint64_t)n48TBegin;
- (BOOL)n48IsFrame;
- (void)n48SignalEvents;
- (BOOL)n48IOFirstTouch:(N48Texture *)t;
- (BOOL)n48HeadBarrierDone;
- (void)n48MarkHeadBarrier;
- (n48ia_act)n48IOAlias:(N48Texture *)t need:(BOOL)need write:(BOOL)w;
- (n48ia_act)n48IOAliasShadow:(N48Texture *)t need:(BOOL)need write:(BOOL)w;   // Every texture of one shadow is ONE aliasing object (they share the image memory)
- (BOOL)n48SHFlush:(uintptr_t)key endPass:(void (^)(void))endPass;   // Write a dirty shadow back now (another wrapper of the surface needs the pages)
- (void)n48SHSeed:(struct n48sh_e *)e seed:(uint32_t)seed;
- (void)n48SHBump:(IOSurfaceRef)s;
- (void)n48SHComplete:(BOOL)ok;
- (void)n48SHInRP:(BOOL)v;
- (void)n48SHWrite:(struct n48sh_e *)e need:(BOOL)need;
- (void)n48SHRows:(struct n48sh_e *)e y0:(int32_t)y0 y1:(int32_t)y1;
- (BOOL)n48SHRange:(struct n48sh_e *)e y0:(int32_t *)y0 y1:(int32_t *)y1;
- (uint32_t)n48SHWhy:(struct n48sh_e *)e;   // build 16 (P1): the aliasing decision for this touch
- (N48Texture *)n48IOTex:(uintptr_t)key;
- (void)n48IOUnwrite:(N48Texture *)t;
- (void)n48TwinFlush:(N48Buffer *)b;
- (void)n48UCRelease;
- (void)n48IOWritten:(N48Texture *)t;
- (void)n48LinBufUse:(N48Buffer *)b written:(BOOL)wr;
- (BOOL)n48LinStaleTake:(N48Texture *)t;
- (BOOL)n48LinAny;
- (void)n48CBRead:(N48Texture *)t;   // Stage 0b: t's IOSurface is sampled / loaded by this command buffer
- (void)n48CBSubmit:(uint64_t)tq;    // Stage 0b: call with the submit lock held, right before vkQueueSubmit (after n48DispSeq)
- (void)n48CBDrop;
- (void)n48CBFence:(int)vkr;
- (void)n48DispDraw:(N48Texture *)t bits:(uint32_t)bits rect:(n48df_rect_t)r w:(uint32_t)w h:(uint32_t)h clear:(BOOL)clr src:(N48Texture *)src vp:(MTLViewport)vp sc:(MTLScissorRect)sc;   // native #12 D1: the extent of one draw
- (void)n48DispNote:(N48Texture *)t bits:(uint32_t)bits pso:(N48RenderPipelineState *)p;   // native #12 P1: a write of kind `bits` to t (ignored unless t is a display surface)
- (VkCommandBuffer)vk;
- (void)n48Ser243;   // Takes the fence serial at the first use
- (void)keepRenderPass:(VkRenderPass)rp framebuffer:(VkFramebuffer)fb;
- (BOOL)n48Finish:(NSError **)err;      // vkEndCommandBuffer
- (BOOL)n48DispAdmit;                // BEFORE n48_qlock: records DP writer attempt under N48S.mu (never nests N48R.qlock -> N48S.mu)
- (void)n48DispTakeSeq;              // INSIDE n48_qlock: lock-free monotonic frame sequence assignment
- (void)n48DispPostSubmit;           // AFTER n48_qlock: supersedes earlier frames / notes CRC under N48S.mu/N48CU.mu/N48C.mu
- (void)n48DispDone:(VkResult)r;     // S5.2a: the appended copy ended (r) or never ran; presents on VK_SUCCESS only; idempotent
// Metal 54 BEGIN catchup_api
- (void)n48CatchUp:(N48Texture *)t inst:(int)inst seq:(uint64_t)seq t0:(uint64_t)t0 mask:(uint32_t)mask tries:(uint32_t)tries;
- (N48Texture *)n48CuTex; - (uint64_t)n48CuSeq; - (uint64_t)n48CuT0; - (uint32_t)n48CuMask; - (uint32_t)n48CuTries; - (int)n48CuInst; - (N48CommandQueue *)n48CuQueue;
// Metal 54 END catchup_api
- (VkFence)fence;
- (void)setFence:(VkFence)f;
- (void)n48Retain:(id)o;
- (BOOL)n48ResolveEmbedded:(const N48PB *)pb count:(uint32_t)n state:(N48StageState *)st;
- (void)n48Fail:(NSString *)why;
- (NSError *)n48Error;
- (BOOL)n48Bytes:(const void *)p length:(NSUInteger)n buffer:(N48Buffer * __strong *)ob offset:(NSUInteger *)oo;
- (BOOL)n48RingBytes:(const void *)p length:(NSUInteger)n slot:(N48BufSlot *)slot;
- (VkDescriptorSet)n48AllocSet:(VkDescriptorSetLayout)l;
- (BOOL)n48FillSet:(VkDescriptorSet)set bindings:(const N48PB *)pb count:(uint32_t)n state:(const N48StageState *)st stage:(const char *)nm;
- (BOOL)n48FillSet:(VkDescriptorSet)set bindings:(const N48PB *)pb count:(uint32_t)n state:(const N48StageState *)st stage:(const char *)nm moving:(BOOL)mv;   // mv: a moving slot is written from the start of its buffer when n48sc_moves says so
- (void)n48WB210Flush;
- (NSUInteger)n48WB210Count;   // misaligned compute bindings waiting for their write-back (0 in the usual case)
@end
#define N48B_MAX 32
#define N48B_DELAY_NS 150000ull   // 0.5 ms -> 0.15 ms (Apple's OpenGL layer waits on its own counters, not on -waitUntilCompleted)
@interface N48FenceBox : NSObject { @public VkFence f; BOOL timedOut, gpuDone; }
@end
N48_SHARED void n48_tq_drain(void);
enum { N48B_FULL, N48B_OTHER, N48B_WAIT, N48B_TIMER, N48B_QUEUE };
// ---- defined in Navi48CommandBuffer.m
@interface N48CommandQueue (N48Shared)   // methods of the class that other parts call
- (id)commandBuffer;
- (id)device;
@end
N48_SHARED BOOL n48_linopt_on(void);
N48_SHARED BOOL n48_ios_touch(N48CommandBuffer *cb, N48Texture *t, BOOL need, BOOL write, void (^endPass)(void));
N48_SHARED void n48_ios_usek(N48CommandBuffer *cb, N48Texture *t, BOOL needContents, BOOL write, uint32_t kind);
N48_SHARED void n48_ios_use(N48CommandBuffer *cb, N48Texture *t, BOOL needContents, BOOL write);

// Metal 54 BEGIN catchup: the display catch-up (n48_catchup.h). A presentable frame that found no free scanout slot was dropped and, when
// it was the last frame drawn, never shown: the screen kept an older frame (window ghosting on the 4K display, 12 Nov 2026). The newest
// dropped frame of each display is remembered and presented by one more command buffer as soon as a slot is free. Metal 55: default
// OFF (13 Nov: the user's complaint was frame RATE, not stale frames, and the attempts only added work to an overloaded present path);
// the file /private/tmp/n48m-catchup turns it on while the process runs (looked at once a second).
#include "n48_catchup.h"
#include "n48_newsurf.h"
// A presentable frame of display `inst` that wrote surface t got no slot.
#define N48CU_FORCE_NS 100000000ull   /* Metal 238: how long a forced catch-up may keep trying (the switch stays off for everything else) */
// Metal 54 END catchup
// ---- Metal 182 (22 Nov 2026): a SIGNAL-ONLY command buffer may overtake a blocked event wait of its own queue ----
// -encodeWaitForEvent: is emulated on the CPU: the queue's submission thread (Metal's com.Metal.CommandQueueDispatch, one per queue)
// blocks before vkQueueSubmit until the event reaches the value. MoltenVK (Euro Truck Simulator 2 with -rdevice vk) signals a swapchain
// image's acquire semaphore with an ephemeral command buffer that holds nothing but -encodeSignalEvent:, committed on the SAME queue when
// the image becomes available, i.e. possibly AFTER the submission that waits for it. The waiting buffer blocked that queue's thread, the
// signal buffer queued behind it never ran: the game hung on entering the world and died 60 s later (vkWaitForFences -> DEVICE_LOST).
// Rule: when a buffer with no encoder, no wait, no drawable and no surface work is committed, its signals are registered as promises of
// its queue. A blocked wait of that queue that a promise covers (same event, value >= the wanted one) sets the event on the CPU and goes
// on; the signal buffer's own later signal does not move the event back. A wait still blocked after 1 s is logged with the promises seen.
// Off: /private/tmp/n48m-nosigovertake (latched per process).
#define N48SO_MAX 64
// ---- Metal 184 (22 Nov 2026): an event wait whose signal is ALREADY ON THE GPU is left to the GPU ----
// Every command buffer of this process goes to ONE Vulkan queue (N48R.q) in submission order. When the buffer that signals an event to
// a value has been submitted (vkQueueSubmit returned) and a later buffer waits for that value, the wait needs no CPU sleep: the full
// barrier recorded at the wait's place in the waiting buffer orders everything submitted before it (the signalling buffer included)
// before the work that follows. Before this, the queue thread slept until the signalling buffer COMPLETED, so the CPU and the GPU took
// turns: Euro Truck Simulator 2 (MoltenVK semaphores = MTLEvents) spent 69 % of its queue thread in that sleep. Signals of other
// processes are never in this table (their buffers go to their own queue): those waits stay on the CPU. The table holds the signals of
// submitted buffers until the buffer completes. Off: /private/tmp/n48m-nogpuwait (latched per process).
#define N48IF_MAX 256
// ---- defined in Navi48CommandBuffer.m
@interface N48CommandBuffer (N48Shared)   // methods of the class that other parts call
- (id)device;
@end
@interface N48CommandBuffer (Encoders)
- (id)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d;
- (id)blitCommandEncoder;
- (id)computeCommandEncoder;
@end
// ---- defined in Navi48EncoderShared.m
N48_SHARED BOOL n48_m59_census_responds(Class cls, SEL sel);
N48_SHARED void n48_indirect_entries(void);
N48_SHARED BOOL n48_indirect_buffer(N48CommandBuffer *cb, id buffer, NSUInteger offset, unsigned kind);
N48_SHARED VkPrimitiveTopology n48_topo(MTLPrimitiveType t);
N48_SHARED VkRenderPass n48_mk_rp_c(const VkAttachmentDescription *ads, uint32_t na, uint32_t nd, BOOL fetch, BOOL *cached);
#define N48_FD_FLAG "/private/tmp/n48m-framedump"
// Draw list: while /private/tmp/n48m-drawlog exists (made by root; applications only), each new time stamp of the file writes every draw, dispatch
// and texture copy of the next 60 ms as one line of text to /private/var/tmp/n48m-frames/<pid>/drawlog.txt. Nothing is sent to the card.
#define N48_DL_FLAG "/private/tmp/n48m-drawlog"
N48_SHARED extern _Atomic int n48dl_live;
N48_SHARED void n48dl_poll(void);
N48_SHARED void n48dl_put(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
N48_SHARED void n48dl_tex(char *o, size_t n, char k, int i, N48Texture *t);
static inline BOOL n48dl_on(void) { return __builtin_expect(atomic_load_explicit(&n48dl_live, memory_order_relaxed) != 0, 0); }
// ---- defined in Navi48EncoderShared.m
N48_SHARED BOOL n48fd_on(void);
N48_SHARED float n48fd_half(uint16_t h);
N48_SHARED void n48fd_dump_x(N48CommandBuffer *cb, N48Texture *src, uint32_t level, uint32_t slice, char kind, int att, NSString *label, const float *crop, BOOL probe);
N48_SHARED void n48fd_dump(N48CommandBuffer *cb, N48Texture *src, uint32_t level, uint32_t slice, char kind, int att, NSString *label);
// ---- Metal 167 (21 Nov 2026): pixel probe: which draw paints a region, and from which textures ----
// /private/tmp/n48m-probe holds "x y w h [fragment-prefix|-] [max width]" (fractions of the picture, e.g. "0.42 0.6 0.12 0.3 - 256"). While it
// exists (applications; looked at twice a second; a changed file arms 1600 dumps of at most <max width> pixels, default 256), every draw of a render encoder whose first attachment is at least
// 1280 pixels wide is followed by a dump of that rectangle of attachment 0 (the Vulkan pass is split around it), labelled
// D:<fragment fn>|<vertex fn>:draw=<n>. With a prefix (hex digits of fragment_main_<prefix>...), only draws of matching fragment functions
// are dumped, each with its bound fragment textures (kind t, whole texture, compressed ones decoded). Files as for the frame dump.
#define N48_PB_FLAG "/private/tmp/n48m-probe"
// ---- defined in Navi48EncoderShared.m
N48_SHARED extern float n48pb_rc[4];
N48_SHARED extern char n48pb_fs[64];
N48_SHARED BOOL n48pb_on(void);
N48_SHARED void n48pb_depthdump(N48CommandBuffer *cb, N48Texture *src, int idx, NSString *label);
N48_SHARED void n48pb_bufdump(N48CommandBuffer *cb, N48Buffer *src, NSUInteger off, char stage, int idx, NSString *label);
// ---- Metal 150 (20 Nov 2026): GPU time of every pass, for finding what makes a frame slow ----
// `touch /private/tmp/n48m-passtime`: the next 7000 passes (render, compute and blit encoders) of every admitted application get a GPU
// timestamp where their commands begin and one where they end (vkCmdWriteTimestamp, written by the GPU when the work before it has left the
// pipeline). When the command buffer has completed, one line per pass goes to /private/var/tmp/n48m-frames/<pid>/passtime.txt:
//   cb=<ptr> ns=<GPU time of the pass> ticks=<raw> start=<raw> <label>
// label: R:<fragment fn>|<vertex fn>:draws=N:WxH, C:<kernel>, B (blit). GL adds vb/ib counts in local/host/unknown order:
// requested elements (including instances) per binding, not cache misses, unique vertices or bytes. Indirect counts omitted.
// Touching the file again arms it again. Nothing here runs without
// the file; a device without timestamps logs that once and stays off.
#define N48_PT_FLAG "/private/tmp/n48m-passtime"
enum { N48PT_Q = 16384, N48PT_PASSES = 7000, N48PT_OFF = 0xffffffffu };
// ---- defined in Navi48EncoderShared.m
N48_SHARED uint32_t n48pt_begin(N48CommandBuffer *cb);
N48_SHARED void n48pt_end(N48CommandBuffer *cb, uint32_t q, NSString *label);
// ---- defined in Navi48Features.m
N48_SHARED N48RenderPipelineState *n48amp263_pipeline(N48RenderPipelineState *base, uint32_t count, uint32_t view, uint32_t layer, NSError **error);
// Non-owning snapshots. A valid set and its resources belong to this command buffer.
typedef struct {
    const N48GLStagePlan *plan;
    uint64_t set;
    __unsafe_unretained N48Buffer *buffers[N48_GL_SLOTS];
    NSUInteger limits[N48_GL_SLOTS]; // largest legal dynamic offset, or exact static offset
    __unsafe_unretained N48Texture *texture;
    __unsafe_unretained N48SamplerState *sampler;
} N48GLStageSnapshot;
@interface N48RenderEncoder : _MTLCommandEncoder {
    NSMapTable *_m3Uses; BOOL _m3Write, _m3Dirty;
    uint8_t _fdLvl[9]; uint16_t _fdSlc[9]; uint32_t _ptq;   // Level and slice of each colour attachment, for the frame dump
    uint64_t _ptVB[3], _ptIB[3];
    N48CommandBuffer *_cb; BOOL _ended, _inPass, _begun; uint32_t _w, _h, _na; NSString *_lbl;
    BOOL _n48Made;   // The init finished; a refused pass (init returned nil) leaves it NO
    VkRenderPass _rp1; BOOL _rp1c; VkFramebuffer _fb, _fbf; VkClearValue _cvs[9]; VkAttachmentDescription _ads[9];
    VkImageView _views[9]; N48Texture *_tex[9]; VkImageLayout _curLay[9]; BOOL _fetch;   // bundle 10: slot [_na] is the depth/stencil attachment when _nd == 1; 11e-2: _fetch = the current/next pass is the framebuffer-fetch shape
    uint32_t _nd; VkFormat _dsVkFmt; unsigned _encSamples;   // bundle 10: depth/stencil attachment present; its VkFormat (UNDEFINED = none); the pass's sample count (0 until the first attachment, then >= 1)
    id _rtex[8]; uint32_t _slvl[8], _sslice[8], _rlvl[8], _rslice[8]; NSUInteger _sact[8];   // bundle 10: per colour attachment the resolve texture (+ level, slice), its source level / slice and the store action
    N48DSInfo _dsi; uint32_t _sref[2]; float _bias[3];   // bundle 10: the bound MTLDepthStencilState, the stencil reference values (front, back) and depth bias (constant, clamp, slope)
    BOOL _gl92Live, _gl92Draw; unsigned _gl92Raster; VkCullModeFlags _vkCull; float _gl92Width;
    BOOL _glBindings;
    uint64_t _glCombined;
    N48GLStageSnapshot _glStages[2];
    uint64_t _glStageHits, _glStageClean, _glPackedDraws, _glPackedSlots;
    __unsafe_unretained N48Buffer *_glLastBuffer; // already retained by this command buffer
    __unsafe_unretained N48Texture *_glSample[2]; // one hot sampled image per stage
    VkImageLayout _glSampleLayout[2];
    unsigned _m145Raster;   // N48GL_LINE / N48GL_CLAMP of a plain Metal application (see setDepthClipMode:)
    N48RenderPipelineState *_pso; N48StageState _sv, _sf; MTLViewport _vp; MTLScissorRect _sr; float _blend[4]; MTLCullMode _cull; MTLWinding _wind;
    __unsafe_unretained id _devU;   // The device, kept without a reference: -[N48CommandQueue device] + the release at the end of n48PrepareDraw went through the
    // runtime's side table (the device has far more than 255 references: x86_64 keeps only 8 bits inline), ~7 % of Euro Truck Simulator 2's render thread. The device outlives every encoder.
    BOOL _tmOn; uint64_t _tmSkipped, _tmVisited; __unsafe_unretained N48Texture *_tmDummy;   // n48_texmemo.h: 0 = vertex, 1 = fragment stage
    n48tm_ent _tm[2][N48TM_SLOTS];
    BOOL _ksOn; uint64_t _ksFound, _ksBuilt, _ksOther;   // n48_setcache.h
    BOOL _pdOn, _pbOn; uint8_t _attState;   // N48DO.plainDraw. _attState: 1 = no attachment is a shadowed or a display surface, 2 = one is
    const N48PsoInfo *_pi; __unsafe_unretained N48RenderPipelineState *_piFor;
    n48dc_enc _dc; BOOL _dcOn;   // P5b: per-draw redundancy state (_dcOn = the n48m-drawopt switch as latched at device creation)
    n48occ *_occ; VkQueryPool _qp; uint32_t _qbase;   // build 18 (P2): this pass's occlusion bookkeeping (owned by the command buffer), its query pool and the first of its N48OCC_MAXQ reserved query indices
    BOOL _fbNoCache;   // The attachment views are not the textures' own (a Metal 4 layered pass made them and frees them with the command buffer): no framebuffer cache for this encoder
    uint32_t _fbLayers;   // The framebuffer's layer count (renderTargetArrayLength when every attachment could be attached layered, else 1 as before)
    uint64_t _n48sp; uint32_t _n48spn;   // The pass's programmable sample positions (0 = the standard ones)
    NSUInteger _amp263n; BOOL _amp263in; uint32_t _amp263layer[8], _amp263vp[8]; MTLViewport _amp263vps[16]; MTLScissorRect _amp263srs[16]; NSUInteger _amp263nvp, _amp263nsr;   // Amplification count + view mappings, all viewports / scissors
    uint32_t _clrm; NSUInteger _dvc;   // #12 D2: attachments whose load action was Clear and not yet consumed by a presentable draw; vertex/index count of the draw being prepared (diagnostic)
}
- (instancetype)initWithCommandBuffer:(id)cb descriptor:(MTLRenderPassDescriptor *)d;
@end
// ---- defined in Navi48RenderEncoder.m
@interface N48RenderEncoder (N48Shared)   // methods of the class that other parts call
- (void)n48OccEndQuery;
- (void)n48EndPass;
- (void)n48BeginPass;
- (void)setRenderPipelineState:(id)pso;
- (void)setCullMode:(MTLCullMode)m;
- (void)setFrontFacingWinding:(MTLWinding)w;
- (void)setViewport:(MTLViewport)v;
- (void)setScissorRect:(MTLScissorRect)r;
- (void)setTriangleFillMode:(MTLTriangleFillMode)m;
- (void)setDepthClipMode:(NSUInteger)m;
- (void)setDepthBias:(float)a slopeScale:(float)b clamp:(float)c;
- (void)setDepthStencilState:(id)s;
- (void)n48Barrier:(const char *)what;
- (void)setColorStoreAction:(NSUInteger)a atIndex:(NSUInteger)i;
- (void)n48SetBuffer:(__unsafe_unretained id)buf offset:(NSUInteger)off index:(NSUInteger)i frag:(BOOL)f;
- (void)n48SetTexture:(id)t index:(NSUInteger)i frag:(BOOL)f;
- (void)n48SetSampler:(id)s index:(NSUInteger)i frag:(BOOL)f;
- (BOOL)n48PrepareDraw:(VkPrimitiveTopology)topo;
- (void)drawPrimitives:(MTLPrimitiveType)t indirectBuffer:(id)buffer indirectBufferOffset:(NSUInteger)offset;
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)off indirectBuffer:(id)buffer indirectBufferOffset:(NSUInteger)offset;
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi;
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)c indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)off instanceCount:(NSUInteger)ic baseVertex:(NSInteger)bv baseInstance:(NSUInteger)bi;
@end
N48_SHARED extern const void *kN48SinKey;
N48_SHARED extern const void *kN48TG209LinksKey;
N48_SHARED BOOL n48tg209_off(void);
N48_SHARED id n48sin_keep(id pso, MTLComputePipelineDescriptor *d);
N48_SHARED BOOL n48sin_decode(MTLAttributeFormat fmt, const uint8_t *p, char kind, uint32_t out[4]);
N48_SHARED uint32_t n48sin_fmt_bytes(MTLAttributeFormat fmt);
N48_SHARED extern const char n48cl219_key;
N48_SHARED BOOL n48cl219_on(void);
N48_SHARED BOOL n48cl219_mode(MTLComputePipelineDescriptor *d);
@interface N48CLPad219 : NSObject { @public NSString *_n; NSUInteger _i; }
@end
// ---- defined in Navi48ComputeBlit.m
N48_SHARED void n48cl219_mark(id dev, MTLComputePipelineDescriptor *d, id p, void *r);
@interface N48ComputeEncoder : _MTLCommandEncoder { NSMapTable *_m3Uses; BOOL _m3Write, _m3Dirty; N48CommandBuffer *_cb; BOOL _ended; NSString *_lbl; N48ComputePipelineState *_pso; N48StageState _st; uint32_t _ptq;
    MTLStageInputOutputDescriptor *_sin; MTLRegion _sinRegion; BOOL _sinRegionSet, _sinActive;
    uint32_t _tg195[31]; BOOL _tg195Any; N48ComputePipelineState *_tg195User; uint32_t _cl219;   // Dynamic threadgroup memory; Metal 219: OpenCL buffer shift
    N48ComputeHazardTracker _ch; BOOL _sinGpu;   // write-hazard tracking between dispatches (n48_computehazard.h); a stage-in GPU gather ran for this dispatch
    uint64_t _indexPushed, _indexFallback, _indexBarriers, _indexMerged;
    VkPipeline _indexBound;  // valid only between adjacent guarded index dispatches
    uint64_t _indexFast, _indexRebindsSkipped;
    const N48IndexBatchPSO *_indexPlan; // PSO is held by the command buffer
    N48BufSlot _indexParam;
    uint32_t _indexElements, _batchN, _batchUnits[8], _batchLongest;
    VkDescriptorBufferInfo _batchInfo[9]; // one common input followed by eight outputs
    uint64_t _indexBatched, _indexSaved, _prepScans;
    BOOL _glBindings;
    n48cdc_ring _cdc; }                          // the 8 descriptor sets this encoder filled last (n48_drawcache.h (D))
- (instancetype)initWithCommandBuffer:(id)cb compute:(int)dummy;
- (void)n48CHFlush;   // records n48_full_barrier when a tracked dispatch ran since the last one (call before recording anything else)
- (void)n48FlushIndices;
@end
// ---- defined in Navi48ComputeBlit.m
N48_SHARED extern const char n48_m101_descriptor_key;
N48_SHARED N48ComputePipelineState *n48_m104_tg_pipeline(N48ComputePipelineState *base, const uint32_t lengths[31], NSError **error);
N48_SHARED BOOL n48tg195_off(void);

@interface N48BlitEncoder : _MTLCommandEncoder { NSMapTable *_m3Uses; BOOL _m3Write, _m3Dirty; N48CommandBuffer *_cb; BOOL _ended; NSString *_lbl; uint32_t _ptq; }
- (instancetype)initWithCommandBuffer:(id)cb blit:(int)dummy;
@end
// ---- defined in Navi48ComputeBlit.m
N48_SHARED VkBufferImageCopy n48_bic(N48Texture *t, NSUInteger off, NSUInteger bpr, NSUInteger bpi, NSUInteger level, NSUInteger slice, MTLOrigin o, MTLSize sz);
// ---- defined in Navi48CommandBuffer.m
N48_SHARED n48crc_rec_t *n48s_crc_check(N48Texture *dt, int slot, uint64_t seq);
struct N48B_s { pthread_mutex_t mu; uint64_t gen, t0; _Atomic int state; _Atomic uint64_t flushes, cbs; };
N48_SHARED extern struct N48B_s N48B;
N48_SHARED BOOL n48b_on(void);
N48_SHARED void n48b_flush_locked(int why);
// GL Managed writes precede the next submission. Hold N48R.qlock for the
// submit; only a completed fence retires its prefix.
typedef struct n48gl_upload n48gl_upload;
N48_SHARED BOOL n48gl_upload_add(id buffer, VkBuffer dst, NSRange range, const void *bytes);
N48_SHARED VkResult n48_submit_locked(const VkCommandBuffer *cmd, uint32_t count, VkFence fence, n48gl_upload **prefix);
N48_SHARED void n48gl_upload_done(n48gl_upload *prefix, VkResult status);
N48_SHARED VkResult n48gl_upload_drain_locked(void);
N48_SHARED void n48_ios_writeback(VkCommandBuffer cmd, N48Texture *t);
N48_SHARED void n48sh_writeback_rows(VkCommandBuffer cmd, N48Texture *t, int32_t y0, int32_t y1);
N48_SHARED void n48sh_writeback(VkCommandBuffer cmd, N48Texture *t);
N48_SHARED void n48s_record_copy_img(VkCommandBuffer cmd, N48Texture *t, const n48df_plan_t *pl);
N48_SHARED VkImage n48s_scale_image2(VkFormat srcFmt, VkFormat fmt, BOOL srcLinear, uint32_t pw, uint32_t ph);
N48_SHARED VkImage n48s_scale_image(VkFormat fmt, BOOL srcLinear, uint32_t pw, uint32_t ph);
N48_SHARED int n48s_conv10_on(void);
N48_SHARED void n48s_record_scaled(VkCommandBuffer cmd, N48Texture *t, VkImage si, const n48df_plan_t *pl);
N48_SHARED void n48cu_b_kick(int inst, uint64_t delayNs);
N48_SHARED void n48cu_b_note_f(int inst, N48Texture *t, uint32_t mask, N48CommandQueue *q, BOOL force);
N48_SHARED void n48cu_b_note(int inst, N48Texture *t, uint32_t mask, N48CommandQueue *q);
N48_SHARED void n48cu_b_taken(int inst);
N48_SHARED void n48ns_b_lost(N48Texture *t, uint32_t mask, N48CommandQueue *q);   // Metal 300: a frame of a surface the kernel's table does not know yet
N48_SHARED void n48cu_b_unplanned(N48CommandBuffer *cb, BOOL again);
N48_SHARED BOOL n48cu_b_done(int inst);
N48_SHARED BOOL n48so_on(void);
N48_SHARED void n48so_add(void *q, void *cb, id ev, uint64_t v);
N48_SHARED uint64_t n48so_take(void *q, id ev, uint64_t v);
N48_SHARED BOOL n48so_done(void *cb, id ev, uint64_t v);
N48_SHARED void n48so_dump(id ev);
N48_SHARED void n48if_add(void *cb, id ev, uint64_t v);
N48_SHARED BOOL n48if_has(id ev, uint64_t v);
N48_SHARED void n48if_drop(void *cb);
N48_SHARED int n48ser243_on(void);
