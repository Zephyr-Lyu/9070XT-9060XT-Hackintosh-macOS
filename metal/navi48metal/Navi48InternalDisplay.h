//
//  Navi48InternalDisplay.h — the D-copy present path, the HDMI instances, the CRC diagnostic, the command-buffer log, MTLResource glue.
//  One of the topic headers of Navi48Internal.h: included from there, in the order listed there, never on its own.
//
#pragma once

// ---------------------------------------------------------------------------------------------------------------
// S5.2a D-copy present. CoreDisplay's GPUPass renders into 3 IOSurfaces; at the end of each command buffer
// that wrote one, n48Finish appends a GPU copy (import -> a visible-VRAM scanout slot) and the completion block presents that slot (VUPDATE-latched flip) through
// the six radv_darwin_scanout_* exports of the loaded RADV (same per-process N48N connection). The state machine is the pure n48_dispflip.h (host test:
// test-dispflip.c). Default OFF where anything is missing; kill switch /private/tmp/n48m-noflip (read once per process); one mutex around every scanout call.
// ---------------------------------------------------------------------------------------------------------------
#define N48_NOFLIP_FILE "/private/tmp/n48m-noflip"
#define N48_NOPLANES_FILE "/private/tmp/n48m-noplanes"
#define N48_PRESENTALL_FILE "/private/tmp/n48m-presentall"   // native #12 P2 kill switch: present EVERY display write (the pre-final-pass-rule behaviour); polled every 1 s
#define N48_DAMAGE_FILE "/private/tmp/n48m-damage"   // native #12 D2: partial-update emulation + SkyLight composite passes count as frames; DEFAULT OFF; polled every 1 s
#define N48_HOLD_FILE "/private/tmp/n48m-hold"   // native #12 P3 present hold: absent = OFF (today's behaviour); present = ON, content "1".."8" = H in ms, else 3; polled every 1 s
#define N48S_FOURCC_BGRA 0x42475241u   // 'BGRA'
#define N48S_FOURCC_L10R 0x6c313072u   // (HDR stage 3) 'l10r' = ARGB2101010 little-endian, CoreDisplay's 10-bit display surface
// ---- defined in Navi48CoreDisplay.m
N48_SHARED extern _Atomic uint8_t n48s_slotfmt[N48N_SCAN_MAX_SLOTS];
N48_SHARED int n48uc245_off(void);
N48_SHARED int n48s_dropsup238(void);
N48_SHARED extern _Atomic uint64_t n48s_dropsup_n, n48s_dropsup_frames, n48s_hold238_n, n48s_hold238_sup;
N48_SHARED int n48s_head239(void);
N48_SHARED extern _Atomic uint64_t n48s_head239_n;
N48_SHARED int n48s_hdr_wanted(void);

typedef int (*n48s_query_t)(VkDevice, struct n48n_scan_query *);
typedef int (*n48s_acquire_t)(VkDevice, uint64_t *, uint64_t *);
typedef int (*n48s_register_t)(VkDevice, VkDeviceMemory, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t *, uint64_t *);
typedef int (*n48s_present_t)(VkDevice, uint32_t, uint64_t[3]);
typedef int (*n48s_status_t)(VkDevice, struct n48n_scan_status *);
typedef int (*n48s_release_t)(VkDevice, uint64_t[2]);
#include "n48_mode_busy.h"
#include "n48_busy_trace.h"
// ---- defined in Navi48CoreDisplay.m
struct N48S_s {
    pthread_mutex_t mu; n48df_t sm; int bound;
    n48mb_t mode_busy; // ordinary DP STATUS/PRESENT share one bounded lease wait, under mu
    n48bt_t busy_trace; // CPU-only observation of ordinary DP replies, under the same mu
    n48dp_producer dpPause; int dpFaultSent; int dpFrameCap,dpFrameActive; // negotiated only before the first copy plan
    int dpReturnWait; // The kernel paused the private frames (160 -> 60 return, or one refused present); see n48s_dp_return_wait_locked
    uint64_t dpBackoffUntilNs; // Soft-reset backoff deadline after transient -ETIME streaks (under N48S.mu)
    n48s_query_t fq; n48s_acquire_t fa; n48s_register_t fg; n48s_present_t fp; n48s_status_t fs; n48s_release_t fr;
    uint32_t pw, ph, pitch; uint64_t slotBytes; int vtype;
    VkDeviceMemory mem[N48DF_MAX_SLOTS]; VkBuffer buf[N48DF_MAX_SLOTS]; uint32_t sid[N48DF_MAX_SLOTS];
    n48cc cc; int ndisp, ncand; dispatch_source_t timer,dpControlTimer; uint64_t tStart, tLog; int exitSet;
    struct n48n_scan_status st;
    void *map[N48DF_MAX_SLOTS];   // CRC diagnostic: persistent CPU mapping of each (host-visible) slot, made on first use
    dispatch_queue_t pq,dpq; _Atomic uint64_t seq, multi, cbno;   // ONE serial present queue; the frame sequence counter (taken under the submit lock)
    n48m6_t m6;   // bundle 11 (M6 Stage 1a): the kernel latch and its IOSurface ID -> display table; written under mu
    struct { uint32_t sid, w, h, bpr; } sg[64]; unsigned sgi;   // bundle 15: the geometry of every classified display surface (written by the classifier, read by the size gate); under mu
    // (B2 HiDPI, route G) a DP display surface LARGER than the plane is downsized into the slot (n48_m6x.h n48x_dp_scaled_ok). scaleOn: decided once at bind (kill file absent); read without the lock afterwards.
    // simg[]: the plane-size intermediate images (one per source VkFormat, at most 2: UNORM and sRGB), created on first use under smu and never destroyed (a recorded command buffer may still name one).
    int hdrWas;   // HDR mode was on at the last display write of the main monitor (N48S.mu)
    int scaleOn; pthread_mutex_t smu; struct { VkFormat fmt; VkImage img; VkDeviceMemory mem; uint32_t w, h; } simg[6]; int sbad;   // One per (format, plane size): the DP's and the HDMI-class instances'
};
N48_SHARED extern struct N48S_s N48S;
// ---- bundle 13 (M6 Stage 1b) + bundle 15 (M6 Stage 2): the HDMI instances (1 = the monitor A, 2 = the monitor B) beside the DP's N48S, as an ARRAY indexed by the kernel instance number ([0] is never used: the DP is N48S). Same locking (N48S.mu protects everything
// below), same state machine type (n48_dispflip.h, a FULL-COPY machine: damage mode is the DP's alone), each with its own 3 slots in visible VRAM, registered and presented through Mesa's radv_darwin_n48n_call (selectors 22..26). The decisions
// are n48_m6x.h (host-tested). An instance is enabled only when n48x_enabled(); acquired lazily; ANY failure leaves THAT instance OFF with the DP (and the other display) untouched. Slot size, copy rectangle and geometry come from the
// instance's DESCRIPTOR (n48x_desc), never from the DP's plane.
typedef int (*n48x_call_t)(VkDevice, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
typedef int (*n48x_bohandle_t)(VkDevice, VkDeviceMemory, uint32_t *);
typedef struct {
    n48df_t sm;
    int enabled;                                     // decided at bind (n48x_enabled)
    VkDeviceMemory mem[N48DF_MAX_SLOTS]; VkBuffer buf[N48DF_MAX_SLOTS]; uint32_t sid[N48DF_MAX_SLOTS];   // sid = the TAGGED kernel slot id (tag | k)
    struct n48n_scan_status st; uint32_t gen; int gen_known;      // the last Status and its table generation
    n48x_stats_t xs;
    uint64_t plan_count, presents_seen;
    n48mb_t mode_busy;
    // (resolution change, kext 0.0.919) the kernel took this instance back because its plane changes size. revoke_pending: nothing is planned for it
    // (state OFF without a release) until no slot copy is in flight; then the slots are freed, the machine is UNBOUND again and acquires on the new geometry.
    // retry_ns: no acquire before this time (the kernel answers busy while the plane is changing).
    int revoke_pending; uint64_t retry_ns, revokes, revoke_busy;
} n48xi_t;
// ---- defined in Navi48CoreDisplay.m
struct N48X_s { n48x_call_t call; n48x_bohandle_t bohandle; n48xi_t i[3]; };
N48_SHARED extern struct N48X_s N48X;
#define N48XI(inst) (N48X.i[(inst)])
#ifndef N48N_SCANST_REVOKED
#define N48N_SCANST_REVOKED (1u << 3)   /* Metal 104 / kext 0.0.919 (Navi48NativeABI.h): the kernel released the instance because its plane changes size */
#endif
// ---- defined in Navi48CoreDisplay.m
N48_SHARED extern uint32_t n48_acc_port;
N48_SHARED int n48s_sdr10_277(void);
N48_SHARED extern _Atomic uint8_t n48auxfmt[N48N_SCAN_MAX_SLOTS];
N48_SHARED int n48aux10(void);
N48_SHARED int n48s_k10ok_277(void);
N48_SHARED void n48s_vivid278(void);
N48_SHARED extern uint32_t n48_acc_port;
N48_SHARED void n48s_dp_fault_locked(uint32_t why);
// ---- defined in Navi48CoreScanout.m
N48_SHARED extern _Atomic uint64_t n48_dispvram_n;
N48_SHARED BOOL n48_dispvram_on(void);

// Caller backtrace test (once per texture creation): any frame resolving (dladdr) to a symbol with both "DisplaySurface" and "GetMTLTexture" (CoreDisplay's
// DisplaySurface::GetMTLTexture). The first few candidates log their frames so a miss can be diagnosed.
// The verdict of each RETURN ADDRESS ("is this frame inside CoreDisplay's DisplaySurface::GetMTLTexture?") is remembered, so dladdr
// (a symbol search through the whole image: ~15 % of a WindowServer thread while Photoshop 2027 opened its windows, 30 Nov) runs once per
// address instead of once per frame of every new display-sized texture. Callers hold N48S.mu, which also guards this table. Open addressing,
// 1024 slots; when it is full the frame is resolved again (old behaviour). Kill file /private/tmp/n48m-nobtcache236 = no cache (checked per call).
#define N48BT_SLOTS 1024u
// Metal 251 (5 Dec 2026, a tester's RX 9060 XT, HDMI second display: after a resolution change the display showed the console buffer - backlight, no desktop - until the next change).
// The kernel takes an HDMI-class instance back at the START of a size change; the bundle learnt it only from its next present or from the 1 s keep-alive. WindowServer makes the
// surfaces of the new size right after the change: when their textures were made BEFORE that tick, the instance was still "acquired" here with the OLD geometry (the row of an
// acquired instance may not move), the surfaces were judged "no display" and stayed ordinary surfaces for good (log of 5 Dec, 07:38:50: the miss 0.5 s before "TAKEN BACK").
// So a surface of no known display size asks the kernel at once: one Status per ACQUIRED HDMI-class instance, N48X_MISS_ASK_NS apart at most. A revoke is noticed there (the slots
// are freed, the table is read again: n48x_revoke_finish_locked) and the caller judges the surface once more. Returns the mask of instances found taken back. N48S.mu held.
#define N48X_MISS_ASK_NS 20000000ull
// ---- defined in Navi48CoreScanout.m
N48_SHARED void n48s_surface_met(IOSurfaceRef s);   // Metal 300: a texture of a display surface was made (tells the kernel once per surface)
N48_SHARED int n48s_m6_inst_now(uint32_t sid);        // Metal 300: the display the kernel names for the surface now (reads the table; -1 = none, or two)
N48_SHARED BOOL n48s_classify(size_t w, size_t h, uint32_t spf, NSUInteger usage, size_t bpr, size_t alloc, unsigned sid, const void *base);
N48_SHARED extern _Atomic uint64_t n48s_imgcopies;
// ---- defined in Navi48CorePresent.m
N48_SHARED BOOL n48s_crc_on(void);
// ---- defined in Navi48CoreScanout.m
N48_SHARED BOOL n48s_disp_account(uint32_t mask, uint32_t sid, const char *fns, uint64_t cbno, const n48df_wr_t *wr, int *pinst, int *ptent, uint32_t *pgen);
// Lazy acquire of an HDMI instance at the first frame the table maps to it: n48x_acquire_run (n48_m6x.h, host-tested with failure injection at every step) over the real operations below: SCANX_ACQUIRE (+ the geometry cross-check),
// the pool budget (the kernel's FREE visible-VRAM figure), 3 slots of THE INSTANCE'S slot size in visible VRAM, SCANX_REGISTER each. Mutex held. Instance 0 must be ACTIVE (the kernel requires the session to hold it). ANY failure leaves
// THAT instance OFF and releases what it took; NO operation here touches the DP (instance 0 is only ever ACQUIRED first, through its own n48s_acquire_locked) or the other display. The slots are freed only while nothing was submitted.
typedef struct { int inst; uint64_t ao[5]; uint32_t nout; char why[160]; int rc; } n48x_acq_t;
// ---- defined in Navi48CoreScanout.m
N48_SHARED int n48s_damage_on(void);
// Metal 125 BEGIN early_state
#include "n48_early.h"      // pure rules; host test: tests/test-m125-early.c
// ---- defined in Navi48CorePresent.m
N48_SHARED extern __thread uint64_t n48pe_tl_waited;
N48_SHARED int n48s_plan(const n48df_wr_t *wr, int inst, int tent, int forcefull, uint32_t ggen, n48df_plan_t *pl, uint64_t *ticket);
N48_SHARED void n48s_record_copy(VkCommandBuffer cmd, VkBuffer src, const n48df_plan_t *pl);
// ---- opt-in per-frame CRC diagnostic (NATIVE-S5-FLIP.md "Tearing diagnostic (CRC)"). Off unless /private/tmp/n48m-crc exists (polled every 2 s, WindowServer only; the
// file may hold a row step (default 64) and the word "noslot" = skip the slot read, which is the expensive part: the slot is write-combined BAR memory). Per frame that carries a copy: A1 = sampled CRC of the display surface's import memory after the fence, B = the same rows of the
// slot, A2 = the surface again after B, C = the surface again just before scanout_present. Reads only; nothing here changes what is copied or presented.
#define N48_CRC_FILE "/private/tmp/n48m-crc"
typedef struct { IOSurfaceRef ios; const uint8_t *base; size_t pitch, rowbytes; uint32_t h, step, sid; int slot, unst; uint64_t seq; n48crc_samp_t a1; } n48crc_rec_t;
// ---- defined in Navi48CorePresent.m
struct N48C_s { pthread_mutex_t mu; n48crc_stats_t st; _Atomic int on; _Atomic uint32_t step; _Atomic uint64_t next; _Atomic uint64_t logged_p; _Atomic int noslot; int warmed, mapfail; struct { uint32_t sid; uint64_t seq; } surf[8]; };
N48_SHARED extern struct N48C_s N48C;
N48_SHARED void n48s_crc_note(uint32_t sid, uint64_t seq);


// The command buffer that carried the copy into `slot` ended (fence result r) or never ran: present on VK_SUCCESS only. `rec` (nil unless the CRC diagnostic runs) is consumed.

// ---------------------------------------------------------------------------------------------------------------
// native #12 Stage 0b: per-process command-buffer / present log and the cross-queue RAW-inversion counter.
// OFF unless /private/tmp/n48m-cblog exists (polled every 1 s by its own timer; removed -> the file is closed). Output goes to
// /private/var/tmp/n48m-cblog.<pid>.txt (a plain file, written with write(2) line by line: no os_log, so nothing is lost to log throttling), capped at 50 MB.
// Observation only: nothing it logs changes what is submitted or presented. All times are CLOCK_UPTIME_RAW ns (n48_now); "K" lines pair it with CLOCK_REALTIME every second.
// IOSurface ids are IOSurfaceGetID, the same ids the DTrace transaction log (tools/pc/txnlog.d) prints. Line types (key=value, one per line):
//   H header (pid, up, wall)     K clock pair + 10 s counters       C commit      S submit      F fence done      P present      X present skipped
//   I inversion case (first 20 per enable)       E end
// ---------------------------------------------------------------------------------------------------------------
#define N48_CBLOG_FLAG "/private/tmp/n48m-cblog"
#define N48_CBLOG_CAP (50ull << 20)
#define N48_CBLOG_INV_LOGGED 20
// ---- defined in Navi48CorePresent.m
struct N48CB_s { _Atomic int on; int fd; uint64_t bytes; int capped; uint64_t inv_logged; unsigned tick; pthread_mutex_t mu; n48cb_t trk; };
N48_SHARED extern struct N48CB_s N48CB;
N48_SHARED extern _Atomic uint64_t n48cb_ids;
N48_SHARED void n48cbl_line_locked(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
N48_SHARED void n48cbl_sids(char *o, size_t cap, const uint32_t *a, uint32_t k);
N48_SHARED void n48cbl_start(void);
N48_SHARED int n48cbl_on(void);
N48_SHARED void n48lum_record(VkCommandBuffer cmd, int sl);
N48_SHARED void n48cbl_wait(uint64_t cb, uint64_t ns, int slot);
typedef struct { uint64_t slept; } n48h_ctx;
// ---- defined in Navi48CorePresent.m
N48_SHARED void n48s_complete(int inst, int slot, VkResult r, uint64_t seq, uint32_t sid, n48crc_rec_t *rec, int cls, uint64_t tcommit, uint64_t ticket, unsigned proof);
N48_SHARED NSDictionary *n48s_stats(void);
N48_SHARED NSDictionary *n48s_release_request(void);
// ---- defined in Navi48CoreResources.m
N48_SHARED NSString *n48_sha256hex(NSData *d);
N48_SHARED extern __thread uint32_t n48_tl_rsc;
typedef struct { uint32_t prev; } n48_rsc_scope;
// ---- defined in Navi48CoreResources.m
N48_SHARED void n48_rsc_scope_end(n48_rsc_scope *sc);
#define N48_RSC_SCOPE(n) n48_rsc_scope rsc_ __attribute__((cleanup(n48_rsc_scope_end))) = { n48_tl_rsc }; n48_tl_rsc = (n)
// ---- defined in Navi48CoreResources.m
N48_SHARED BOOL n48_needs_rsc(NSData *bc);
N48_SHARED NSString *n48_rsc_key(NSString *sha, NSData *bc);

// N48_ONCE: one log line per call site per process (no-op stubs are called thousands of times a second by the compositor; moved up in build 6 for the dump helpers)
#define N48_ONCE(fmt, ...) do { static _Atomic int once_; if (!atomic_exchange(&once_, 1)) N48LOG(fmt, ##__VA_ARGS__); } while (0)
// ---- defined in Navi48CoreResources.m
N48_SHARED void n48_dump_function(id fn, const char *role, NSMutableArray *paths, NSMutableArray *notes);
N48_SHARED NSError *n48_dump_pipeline(MTLRenderPipelineDescriptor *d);
N48_SHARED extern _Atomic uint64_t n48_uid_ctr;
N48_SHARED extern _Atomic uint64_t n48_alloc_total;
// Heap membership (m11 H1): a resource made by -[N48Heap newBuffer.../newTexture...] is a normal VkBuffer/VkImage that carries its heap, the offset the heap
// assigned, the bytes it was charged and the block id; the budget goes back to the heap at -makeAliasable or at dealloc, whichever is first.
@interface N48Heap : _MTLHeap
- (void)n48Free:(uint64_t)bid;
@end
#include "n48_heap_memory.inc" // M65 declarations
#define N48_RES_IVARS uint64_t _busySer230; NSUInteger _prot; int _respPid; BOOL _respSet; uint64_t _uid; N48Heap *_hpHeap; NSUInteger _hpOff, _hpSize; uint64_t _hpId, _hpSeen; BOOL _hpAl;
// ---- defined in Navi48CommandBufferClass.m
N48_SHARED BOOL n48_is_gl_client(void);
// ---- defined in Navi48CommandBuffer.m
N48_SHARED void n48b_flush(int why);
// ---- defined in Navi48CoreResources.m
N48_SHARED BOOL n48res230_on(void);
N48_SHARED BOOL n48res230_done(uint64_t s);
N48_SHARED void n48res230_wait(uint64_t s);
#define N48_HEAP_DEALLOC if (_hpHeap && !_hpAl) { _hpAl = YES; [_hpHeap n48Free:_hpId]; }
#define N48_RESOURCE_SPI \
    - (id)heap { return _hpHeap; } \
    - (NSUInteger)heapOffset { return [_hpHeap isKindOfClass:[N48MemoryHeap class]] && [(id<MTLHeap>)_hpHeap type] == MTLHeapTypePlacement ? _hpOff : 0; } /* Apple-silicon: 0 for every resource of an automatic heap, although gpuAddress differs by the real offsets (measured) */ \
    - (BOOL)isAliasable { return _hpAl; } \
    - (void)makeAliasable { if (_hpHeap && !_hpAl) { n48_heap_alias(self, _hpHeap); _hpAl = YES; [_hpHeap n48Free:_hpId]; } } \
    - (NSUInteger)setPurgeableState:(NSUInteger)st { (void)st; return 2; } \
    - (BOOL)isPurgeable { return NO; } \
    - (int)setOwnerWithIdentity:(uint32_t)o { (void)o; return (int)0xE00002C2; } \
    - (BOOL)doesAliasResource:(id)o { (void)o; return NO; } \
    - (BOOL)doesAliasAnyResources:(const id __unsafe_unretained *)o count:(NSUInteger)n { (void)o; (void)n; return NO; } \
    - (BOOL)doesAliasAllResources:(const id __unsafe_unretained *)o count:(NSUInteger)n { (void)o; (void)n; return NO; } \
    - (BOOL)isComplete { return n48res230_done(__atomic_load_n(&_busySer230, __ATOMIC_ACQUIRE)); } \
    - (BOOL)isWriteComplete { return n48res230_done(__atomic_load_n(&_busySer230, __ATOMIC_ACQUIRE)); } \
    - (void)waitUntilComplete { n48res230_wait(__atomic_load_n(&_busySer230, __ATOMIC_ACQUIRE)); } \
    - (void)n48MarkBusy230:(uint64_t)s_ { uint64_t o_ = __atomic_load_n(&_busySer230, __ATOMIC_RELAXED); \
        while (s_ > o_ && !__atomic_compare_exchange_n(&_busySer230, &o_, s_, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {} } \
    - (NSUInteger)protectionOptions { return _prot; } \
    - (int)responsibleProcess { return _respSet ? _respPid : (int)getpid(); } \
    - (void)setResponsibleProcess:(int)p { _respPid = p; _respSet = YES; } \
    - (NSUInteger)unfilteredResourceOptions { return [self resourceOptions]; } \
    - (uint64_t)uniqueIdentifier { uint64_t u_ = __atomic_load_n(&_uid, __ATOMIC_ACQUIRE); if (!u_) { uint64_t nu_ = atomic_fetch_add(&n48_uid_ctr, 1) + 1; if (__atomic_compare_exchange_n(&_uid, &u_, nu_, 0, __ATOMIC_RELEASE, __ATOMIC_ACQUIRE)) u_ = nu_; } return u_; } \
    - (uint64_t)gpuAddress { /* Metal 52: the Vulkan device address when this buffer was created for one (0 = fall through). */ { uint64_t a52_ = n48_m3_buffer_address(self); if (a52_) return n48_m4_status() == N48M4_ENABLED ? n48_m81_export_address(self,a52_) : a52_; } /* Metal 51: opt-in API argument addresses, with the exact old disabled fallback. */ if (n48_m4_status() == N48M4_ENABLED) return n48_m4_buffer_address(self); N48_ONCE("gpuAddress requested: no GPU virtual address is exported (argument buffers / pointers are not implemented); returning 0"); return 0; }
// ---- defined in Navi48CoreDisplay.m
struct N48H_s { _Atomic int on, ms; uint64_t held, held_sup, held_pres, hold_ns; };   // switch state (atomics); counters are written by the present queue under N48S.mu
N48_SHARED extern struct N48H_s N48H;
N48_SHARED int n48s_10bit_on(void);
N48_SHARED int n48s_finalrule235(void);
N48_SHARED int n48s_hold238(void);
struct N48XG_s { uint32_t gen; int okLogged; uint64_t readNs, reads, fails, changes, pendUntilNs, pendStarts; };   // The instance-geometry table's state (gen counts changes of n48x_descs[]); all under N48S.mu
N48_SHARED extern struct N48XG_s N48XG;
N48_SHARED int n48x_missask251(void);
N48_SHARED int n48s_small252(void);
N48_SHARED void n48s_busy_trace_summary_locked(int final);
N48_SHARED int n48x_present_result(int inst, n48df_t *sm, int rc);
N48_SHARED uint32_t n48x_onmask_locked(void);
N48_SHARED uint32_t n48x_geom_refresh_locked(uint32_t may_mask, const char *why);
N48_SHARED uint32_t n48x_unbound_mask_locked(void);
N48_SHARED int n48x_k_acquire(int inst, uint64_t o[5], uint32_t *nout);
N48_SHARED int n48x_k_register(int inst, VkDeviceMemory mem, uint32_t pitch, uint32_t w, uint32_t h, uint32_t *slot, uint64_t *mc);
N48_SHARED extern _Atomic uint8_t n48s_kfmt[N48N_SCAN_MAX_SLOTS];
N48_SHARED extern _Atomic int n48s_fmt_fail;
N48_SHARED void n48s_fmt_note(int slot, uint64_t sid);
N48_SHARED int n48x_k_present(int inst, uint32_t slot, uint64_t o[3]);
N48_SHARED int n48x_k_status(int inst, struct n48n_scan_status *st, uint64_t o[4]);
N48_SHARED void n48x_do_release_locked(int inst);
N48_SHARED void n48x_off_locked(int inst, int reason, const char *why);
N48_SHARED void n48s_m6_refresh_async(void);
N48_SHARED void n48s_m6_skip_locked(int slot, uint32_t sid, int plan, n48df_t *sm);
N48_SHARED void n48_m6_report(void);
N48_SHARED const char *n48s_reason_name(int r);
N48_SHARED BOOL n48s_testmode(void);
N48_SHARED struct n48dpf_request n48s_dp_frame_request_locked(uint32_t slot,uint64_t ticket);
N48_SHARED int n48s_dp_frame_call(uint64_t op,const struct n48dpf_request *in,struct n48dpf_reply *out);
N48_SHARED void n48s_dp_control_stop_locked(void);
N48_SHARED void n48s_dp_return_wait_locked(const char *why);
N48_SHARED BOOL n48s_dp_poll_locked(void);
N48_SHARED void n48s_dp_attach_locked(void);
N48_SHARED void n48s_dp_control_start_locked(void);
N48_SHARED void n48s_do_release_locked(void);
N48_SHARED void n48s_off_locked(int reason, const char *why);
// ---- defined in Navi48CoreScanout.m
N48_SHARED void n48_scan_cc_counters(uint64_t *h, uint64_t *m, uint64_t *mm);
N48_SHARED BOOL n48s_status_locked(struct n48n_scan_status *st);
N48_SHARED BOOL n48s_acquire_locked(void);
N48_SHARED BOOL n48x_status_locked(int inst, struct n48n_scan_status *st);
N48_SHARED void n48x_revoke_begin_locked(int inst, const char *why);
N48_SHARED void n48x_revoke_finish_locked(int inst);
N48_SHARED int n48x_revoked_now_locked(int inst);
N48_SHARED BOOL n48x_acquire_locked(int inst);
// ---- defined in Navi48CorePresent.m
N48_SHARED void n48pe_log_locked(void);       // defined with the early-plan state, before n48s_plan
N48_SHARED void n48s_crc_summary(void);
