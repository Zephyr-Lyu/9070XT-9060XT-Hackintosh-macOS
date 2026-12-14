#include "bridge.h"
#include "native_subset.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <stdarg.h>
#include <stdio.h>
#include <os/log.h>
#include <pthread.h>
#include <sys/mman.h>
/* 0.5.9: a few lines about the surface output path, always in the unified log (subsystem com.navi48.va, category bridge) */
static os_log_t g_bridge_log;
static pthread_once_t g_bridge_log_once = PTHREAD_ONCE_INIT;
static void bridge_log_init(void) { g_bridge_log = os_log_create("com.navi48.va", "bridge"); }
__attribute__((format(printf, 1, 2))) static void n48e_bridge(const char *format, ...) {
    pthread_once(&g_bridge_log_once, bridge_log_init);
    char text[400]; va_list ap; va_start(ap, format); vsnprintf(text, sizeof text, format, ap); va_end(ap);
    os_log_error(g_bridge_log, "N48VA: %{public}s", text);
}
static uint64_t now_ns(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

#define MAX_BO_BYTES (64u * 1024u * 1024u)
#define HUGE_OUTPUT_BYTES (128u * 1024u * 1024u) /* kernel 0.1.170: an 8192x4352 P010 layout (never allocated: names-only BOs) */
#define N48_NATIVE_NORESOURCES UINT32_C(0xe00002be)
struct bo { uint32_t handle; uint8_t *data; size_t bytes; };
struct n48_bridge {
    struct n48_io io;
    struct n48_h264 *parser;
    struct n48_vp9 *vp9;
    struct n48_hevc *hevc;
    struct n48_av1 *av1;   /* AV1 stream state (kernel 0.1.91+) */
    int av1_pending;       /* n48_bridge_av1_next gave DECODE: n48_bridge_decode_av1 decodes it */
    uint32_t service_flags; /* STATUS reply flags at connect */
    uint32_t out_mask;      /* 0.5.14: kernel-confirmed session output contract (N48V_OPENED_OUT_*) */
    uint32_t last_reason;   /* last service failure reason code */
    int last_rc;            /* last service transport return code */
    atomic_flag busy;       /* same-bridge caller reentrancy guard only */
    pthread_mutex_t lease_mu; /* serializes owner session/IO ops on this bridge (never nested with another bridge's lease_mu) */
    uint32_t connection, session;
    int dead;
    enum n48_lease_state lease_state; /* protected by g_probe_mu: NONE / PARKED / ACTIVE_PLAYBACK / REAPING / CLOSED */
    unsigned owner_busy;              /* protected by g_probe_mu: owner op holds/is acquiring lease_mu */
    int in_probe_list;                /* protected by g_probe_mu: linked in g_probe_head */
    uint64_t probe_origin_ns;         /* protected by g_probe_mu: creation timestamp of parked lease */
    uint64_t probe_deadline_ns;       /* protected by g_probe_mu: hard expiration deadline (never extended) */
    uint64_t probe_ttl_ns;            /* protected by g_probe_mu: configured TTL (clamped to N48_PROBE_LEASE_MAX_NS) */
    uint64_t (*probe_clock)(void *);  /* protected by g_probe_mu: NULL = CLOCK_UPTIME_RAW */
    void *probe_clock_opaque;         /* protected by g_probe_mu */
    struct n48_bridge *probe_next;    /* protected by g_probe_mu */
    struct bo input, output;
    struct n48v_create config;
    struct n48v_reply layout;
    uint64_t t_call, t_copy, kernel_us, wait_us; /* reviewer: last picture's timing (ns, ns, kernel-reported us, firmware wait us) */
    const uint8_t *view; /* REVIEW 936: the session's system-memory picture, mapped read-only by the kernel (NULL = BO output) */
    uint8_t *in;         /* REVIEW 940 (kernel 0.0.940+): the view's writable bitstream tail (NULL = bitstream BO) */
    int small_bos;       /* kernel 0.0.943+: the two BOs are names only (64 KiB); every picture must come through the view */
    int surface_ok;      /* 0.5.8 (kernel 0.0.999+): the decoder may write the picture straight into the caller's surface */
    unsigned surface_mode; /* 0.5.10 (kernel 0.1.0+, N48V_FLAG_SURFACE_ANY): N48_SURF_* bits, read once per session */
    int surface_any;     /* the kernel has N48V_FLAG_SURFACE_ANY (0.1.0+); without it pitch and plane distance must be multiples of 256 (0.0.999) */
    int huge;            /* kernel 0.1.170, N48V_FLAG_HUGE: a session over 4096x2304 (8K HEVC): pictures only into the caller's surface */
    uint8_t *stage;      /* kernel 0.1.170: the huge session's own aligned picture (the decoder writes it, the bridge copies it out) */
    size_t stage_bytes;
    uint64_t surfaced, unsurfaced; /* pictures written into the surface / that still went through the view */
    int hash_left, hash_n; /* 0.5.10 test aid: /private/tmp/n48va-hash at session creation = log a hash of the first 24 pictures */
};

#define N48_REAPER_CUSTOM_POLL_NS UINT64_C(1000000) /* 1 ms poll cadence while a custom test clock lease is parked */
enum n48_reaper_state { REAPER_STOPPED = 0, REAPER_RUNNING = 1, REAPER_STOPPING = 2 };

/* Global lock order (strict DAG, depth 2):
 *   1. bridge->lease_mu (at most ONE bridge's lease_mu ever held by a thread)
 *   2. g_probe_mu
 * No thread ever acquires any bridge->lease_mu while holding g_probe_mu, and no thread ever holds
 * two bridges' lease_mu simultaneously. Active expiration claims a parked bridge atomically under
 * g_probe_mu (PARKED -> REAPING with owner_busy == 0), which grants exclusive happens-before
 * teardown ownership without acquiring victim->lease_mu; owner ops and n48_bridge_free wait on
 * g_probe_drain_cv while lease_state == N48_LEASE_REAPING before touching the bridge. */
static pthread_mutex_t g_probe_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_probe_cv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_probe_drain_cv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_reaper_ctrl_cv = PTHREAD_COND_INITIALIZER;
static struct n48_bridge *g_probe_head;
static pthread_t g_reaper_thread;
static enum n48_reaper_state g_reaper_state = REAPER_STOPPED;
static unsigned g_live_bridges = 0;
static unsigned g_reaping_count = 0;
static uint64_t g_reap_epoch = 0;

static uint64_t probe_now_ns_locked(const struct n48_bridge *b) {
    return b->probe_clock ? b->probe_clock(b->probe_clock_opaque) : now_ns();
}
static uint64_t probe_effective_ttl_ns(uint64_t ttl_ns) {
    return ttl_ns > N48_PROBE_LEASE_MAX_NS ? N48_PROBE_LEASE_MAX_NS : ttl_ns;
}
static uint64_t probe_add_clamp_ns(uint64_t base, uint64_t delta) {
    return (UINT64_MAX - base < delta) ? UINT64_MAX : (base + delta);
}
static void probe_list_add_locked(struct n48_bridge *b) {
    if (!b->in_probe_list) {
        b->probe_next = g_probe_head;
        g_probe_head = b;
        b->in_probe_list = 1;
    }
}
static void probe_list_unlink_locked(struct n48_bridge *b) {
    if (!b->in_probe_list) return;
    struct n48_bridge **pp = &g_probe_head;
    while (*pp) {
        if (*pp == b) { *pp = b->probe_next; break; }
        pp = &(*pp)->probe_next;
    }
    b->probe_next = NULL;
    b->in_probe_list = 0;
}
static void bridge_lock_owner(struct n48_bridge *b, int for_close) {
    pthread_mutex_lock(&g_probe_mu);
    while (b->lease_state == N48_LEASE_REAPING) {
        pthread_cond_wait(&g_probe_drain_cv, &g_probe_mu);
    }
    b->owner_busy++;
    if (for_close) {
        probe_list_unlink_locked(b);
        b->lease_state = N48_LEASE_CLOSED;
        b->probe_origin_ns = 0;
        b->probe_deadline_ns = 0;
    }
    pthread_mutex_unlock(&g_probe_mu);
    pthread_mutex_lock(&b->lease_mu);
}
static void bridge_unlock_owner(struct n48_bridge *b) {
    pthread_mutex_unlock(&b->lease_mu);
    pthread_mutex_lock(&g_probe_mu);
    if (b->owner_busy > 0) b->owner_busy--;
    if (b->owner_busy == 0 && b->lease_state == N48_LEASE_PARKED &&
        probe_now_ns_locked(b) >= b->probe_deadline_ns) {
        pthread_cond_signal(&g_probe_cv);
    }
    pthread_mutex_unlock(&g_probe_mu);
}
static void bridge_set_lease_state(struct n48_bridge *b, enum n48_lease_state st) {
    pthread_mutex_lock(&g_probe_mu);
    if (b->lease_state != N48_LEASE_CLOSED) {
        if (st != N48_LEASE_PARKED) {
            probe_list_unlink_locked(b);
            b->probe_origin_ns = 0;
            b->probe_deadline_ns = 0;
        }
        b->lease_state = st;
    }
    pthread_mutex_unlock(&g_probe_mu);
}
static int is_resources_failure(const struct n48_bridge *b) {
    return (uint32_t)b->last_rc == N48_NATIVE_NORESOURCES ||
           b->last_reason == N48V_REASON_RESOURCES || b->last_reason == 12u;
}
static void drop_session_io_only(struct n48_bridge *b);
static void drop_session(struct n48_bridge *b) {
    bridge_set_lease_state(b, N48_LEASE_NONE);
    drop_session_io_only(b);
}
static void reap_finish_victim(struct n48_bridge *victim) {
    drop_session_io_only(victim);
    pthread_mutex_lock(&g_probe_mu);
    victim->lease_state = N48_LEASE_NONE;
    if (g_reaping_count > 0) g_reaping_count--;
    g_reap_epoch++;
    pthread_cond_broadcast(&g_probe_drain_cv);
    pthread_mutex_unlock(&g_probe_mu);
}
static void *reaper_thread_main(void *arg) {
    (void)arg;
    pthread_mutex_lock(&g_probe_mu);
    while (g_reaper_state == REAPER_RUNNING) {
        struct n48_bridge *victim = NULL;
        int has_custom_clock = 0;
        int has_owner_busy_expired = 0;
        uint64_t earliest_wall_deadline = UINT64_MAX;
        uint64_t wall_now = 0;
        int have_wall_now = 0;

        struct n48_bridge **pp = &g_probe_head;
        while (*pp) {
            struct n48_bridge *c = *pp;
            if (c->lease_state != N48_LEASE_PARKED) {
                pp = &c->probe_next;
                continue;
            }
            uint64_t cur;
            if (c->probe_clock) {
                has_custom_clock = 1;
                cur = c->probe_clock(c->probe_clock_opaque);
            } else {
                if (!have_wall_now) { wall_now = now_ns(); have_wall_now = 1; }
                cur = wall_now;
            }
            if (cur >= c->probe_deadline_ns) {
                if (c->owner_busy == 0) {
                    *pp = c->probe_next;
                    c->probe_next = NULL;
                    c->in_probe_list = 0;
                    c->lease_state = N48_LEASE_REAPING;
                    c->probe_origin_ns = 0;
                    c->probe_deadline_ns = 0;
                    g_reaping_count++;
                    victim = c;
                    break;
                }
                has_owner_busy_expired = 1;
            } else if (!c->probe_clock && c->probe_deadline_ns < earliest_wall_deadline) {
                earliest_wall_deadline = c->probe_deadline_ns;
            }
            pp = &c->probe_next;
        }

        if (victim) {
            pthread_mutex_unlock(&g_probe_mu);
            reap_finish_victim(victim);
            pthread_mutex_lock(&g_probe_mu);
            continue;
        }

        if (!g_probe_head) {
            /* 0% CPU when no probe leases are parked. */
            pthread_cond_wait(&g_probe_cv, &g_probe_mu);
            continue;
        }

        uint64_t wait_ns;
        if (has_owner_busy_expired || has_custom_clock) {
            wait_ns = N48_REAPER_CUSTOM_POLL_NS;
            if (!has_owner_busy_expired && earliest_wall_deadline != UINT64_MAX) {
                if (!have_wall_now) { wall_now = now_ns(); have_wall_now = 1; }
                if (earliest_wall_deadline <= wall_now) continue;
                const uint64_t wall_rem = earliest_wall_deadline - wall_now;
                if (wall_rem < wait_ns) wait_ns = wall_rem;
            }
        } else if (earliest_wall_deadline != UINT64_MAX) {
            if (!have_wall_now) { wall_now = now_ns(); have_wall_now = 1; }
            if (earliest_wall_deadline <= wall_now) continue;
            wait_ns = earliest_wall_deadline - wall_now;
        } else {
            pthread_cond_wait(&g_probe_cv, &g_probe_mu);
            continue;
        }

        struct timespec rel;
        rel.tv_sec = (time_t)(wait_ns / UINT64_C(1000000000));
        rel.tv_nsec = (long)(wait_ns % UINT64_C(1000000000));
        (void)pthread_cond_timedwait_relative_np(&g_probe_cv, &g_probe_mu, &rel);
    }
    pthread_mutex_unlock(&g_probe_mu);
    return NULL;
}
static int reaper_ensure_started_locked(void) {
    while (g_reaper_state == REAPER_STOPPING) {
        pthread_cond_wait(&g_reaper_ctrl_cv, &g_probe_mu);
    }
    if (g_reaper_state == REAPER_RUNNING) return 1;
    g_reaper_state = REAPER_RUNNING;
    if (pthread_create(&g_reaper_thread, NULL, reaper_thread_main, NULL) != 0) {
        g_reaper_state = REAPER_STOPPED;
        return 0;
    }
    return 1;
}
static void reaper_stop_and_join_if_idle(int force) {
    pthread_t tid;
    int do_join = 0;
    pthread_mutex_lock(&g_probe_mu);
    if (!force && g_live_bridges > 0) {
        pthread_mutex_unlock(&g_probe_mu);
        return;
    }
    while (g_reaper_state == REAPER_STOPPING) {
        pthread_cond_wait(&g_reaper_ctrl_cv, &g_probe_mu);
    }
    if (g_reaper_state == REAPER_RUNNING && (force || g_live_bridges == 0)) {
        g_reaper_state = REAPER_STOPPING;
        tid = g_reaper_thread;
        do_join = 1;
        pthread_cond_broadcast(&g_probe_cv);
    }
    pthread_mutex_unlock(&g_probe_mu);
    if (do_join) {
        (void)pthread_join(tid, NULL);
        pthread_mutex_lock(&g_probe_mu);
        g_reaper_state = REAPER_STOPPED;
        pthread_cond_broadcast(&g_reaper_ctrl_cv);
        pthread_mutex_unlock(&g_probe_mu);
    }
}
static void reaper_on_bridge_freed(void) {
    pthread_mutex_lock(&g_probe_mu);
    if (g_live_bridges > 0) g_live_bridges--;
    const int empty = (g_live_bridges == 0);
    pthread_mutex_unlock(&g_probe_mu);
    if (empty) reaper_stop_and_join_if_idle(0);
}
__attribute__((destructor)) static void bridge_reaper_shutdown(void) {
    reaper_stop_and_join_if_idle(1);
}
static unsigned reap_expired_probes(struct n48_bridge *skip) {
    unsigned reaped = 0;
    for (;;) {
        struct n48_bridge *victim = NULL;
        pthread_mutex_lock(&g_probe_mu);
        struct n48_bridge **pp = &g_probe_head;
        while (*pp) {
            struct n48_bridge *c = *pp;
            if (c != skip && c->lease_state == N48_LEASE_PARKED && c->owner_busy == 0) {
                const uint64_t now = probe_now_ns_locked(c);
                if (now >= c->probe_deadline_ns) {
                    *pp = c->probe_next;
                    c->probe_next = NULL;
                    c->in_probe_list = 0;
                    c->lease_state = N48_LEASE_REAPING;
                    c->probe_origin_ns = 0;
                    c->probe_deadline_ns = 0;
                    g_reaping_count++;
                    victim = c;
                    break;
                }
            }
            pp = &c->probe_next;
        }
        if (!victim) {
            if (g_reaping_count > 0 && (reaped == 0 || skip == NULL)) {
                const uint64_t start_epoch = g_reap_epoch;
                while (g_reaping_count > 0 && g_reap_epoch == start_epoch) {
                    pthread_cond_wait(&g_probe_drain_cv, &g_probe_mu);
                }
                if (g_reap_epoch != start_epoch) {
                    reaped++;
                    pthread_mutex_unlock(&g_probe_mu);
                    continue;
                }
            }
            pthread_mutex_unlock(&g_probe_mu);
            break;
        }
        pthread_mutex_unlock(&g_probe_mu);
        reap_finish_victim(victim);
        reaped++;
    }
    return reaped;
}

const char *n48_reason_name(uint32_t reason) {
    /* Only 9 is named by the supplied task evidence. vcn_runtime.h, which
     * declares the other names, was not supplied. Preserve the numeric code. */
    if (reason == 0) return "none";
    if (reason == 9) return "owner-unavailable";
    if (reason == UINT32_MAX) return "reply-unavailable";
    return "service-refusal";
}

static void event(struct n48_bridge *b, const char *stage, int status, uint32_t why) {
    if (b->io.log) b->io.log(b->io.opaque, stage, status, why);
}

static int service(struct n48_bridge *b, uint32_t selector, const void *in,
                   size_t bytes, uint64_t handle, struct n48v_reply *out) {
    const char *stage = selector == N48V_CREATE ? "CREATE" :
                        selector == N48V_DECODE ? "DECODE" :
                        selector == N48V_DESTROY ? "DESTROY" : "STATUS";
    b->last_rc = 0;
    b->last_reason = 0;
    for (unsigned attempt = 0; attempt < N48_BUSY_ATTEMPTS; ++attempt) {
        size_t n = sizeof *out;
        memset(out, 0, sizeof *out);
        int rc = b->io.call(b->io.opaque, b->connection, selector,
                            bytes ? NULL : &handle, bytes ? 0 : 1, in, bytes,
                            NULL, NULL, out, &n);
        int valid = n == sizeof *out && out->version == N48V_VERSION;
        if (!rc && valid && !out->reason) return 1;
        /* 935 may omit the structured reply on Busy. The rc itself, not a
         * potentially stale global registry reason, proves non-submission.
         * Refuse contradictory/incompatible structured replies conservatively. */
        int busy = (uint32_t)rc == N48_NATIVE_BUSY;
        /* 0.4.4: STATUS and DESTROY are retried too (Busy = the service was running another caller's call: nothing happened). */
        int retry = busy &&
            ((!valid && out->version == 0) ||
             (valid && (out->reason == 0 || out->reason == 9) && !(out->flags & 4)));
        const uint32_t why = valid ? out->reason : UINT32_MAX;
        if (busy) memset(out, 0, sizeof *out); /* No session was acquired. */
        if (retry && attempt + 1 < N48_BUSY_ATTEMPTS && (b->io.wait_ms || b->io.wait_us)) {
            /* 0.4.6: a retried Busy is silent; short waits first. */
            int wait_rc = (b->io.wait_us && attempt < N48_BUSY_FAST) ? b->io.wait_us(b->io.opaque, N48_BUSY_FAST_US) :
                          b->io.wait_ms ? b->io.wait_ms(b->io.opaque, N48_BUSY_DELAY_MS) : b->io.wait_us(b->io.opaque, N48_BUSY_DELAY_MS * 1000u);
            if (!wait_rc) continue;
            event(b, "busy-delay", wait_rc, UINT32_MAX);
        }
        b->last_rc = rc;
        b->last_reason = why;
        event(b, stage, rc ? rc : N48_ERROR, why);
        if (b->io.diagnostic) b->io.diagnostic(b->io.opaque, b->connection, selector);
        return 0;
    }
    b->last_rc = (int)N48_NATIVE_BUSY;
    b->last_reason = 9u;
    return 0;
}

static int free_bo(struct n48_bridge *b, struct bo *bo) {
    int ok = 1;
    if (bo->data) {
        int rc = b->io.unmap(b->io.opaque, b->connection, bo->handle, bo->data);
        if (rc) { event(b, "unmap", rc, UINT32_MAX); ok = 0; }
    }
    if (bo->handle) {
        uint64_t handle = bo->handle;
        int rc = b->io.call(b->io.opaque, b->connection, N48N_SEL_BOFREE,
                            &handle, 1, NULL, 0, NULL, NULL, NULL, NULL);
        if (rc) { event(b, "BOFREE", rc, UINT32_MAX); ok = 0; }
    }
    memset(bo, 0, sizeof *bo);
    return ok;
}

static int make_bo(struct n48_bridge *b, size_t bytes, struct bo *bo) {
    if (!bytes || bytes > MAX_BO_BYTES) return 0;
    struct n48n_gem_create_in in = {bytes, 4096, N48N_GEM_DOMAIN_VRAM,
        N48N_GEM_CPU_ACCESS_REQUIRED | N48N_GEM_UNCACHED};
    uint64_t out[4] = {0};
    uint32_t count = 4;
    int rc = b->io.call(b->io.opaque, b->connection, N48N_SEL_BOCREATE,
                        NULL, 0, &in, sizeof in, out, &count, NULL, NULL);
    if (out[0] && (out[0] == b->input.handle || out[0] == b->output.handle)) {
        /* A repeated handle names the BO already owned here. Do not acquire a
         * second cleanup obligation or map it a second time. */
        event(b, "BOCREATE-duplicate", N48_ERROR, UINT32_MAX);
        return 0;
    }
    if (out[0] && out[0] < 4096) bo->handle = (uint32_t)out[0];
    if (rc || count != 4 || !bo->handle || out[1] < bytes ||
        out[1] > MAX_BO_BYTES || out[2] != N48N_GEM_DOMAIN_VRAM) {
        event(b, "BOCREATE", rc ? rc : N48_ERROR, UINT32_MAX);
        return 0;
    }
    rc = b->io.map(b->io.opaque, b->connection, bo->handle, &bo->data, &bo->bytes);
    if (rc || !bo->data || bo->bytes < bytes || bo->bytes > MAX_BO_BYTES ||
        bo->bytes > UINTPTR_MAX - (uintptr_t)bo->data) {
        event(b, "map", rc ? rc : N48_ERROR, UINT32_MAX);
        return 0;
    }
    return 1;
}

static int connect_service(struct n48_bridge *b) {
    int rc = b->io.open(b->io.opaque, &b->connection);
    if (rc || !b->connection) { event(b, "open", rc ? rc : N48_ERROR, UINT32_MAX); return 0; }
    const uint64_t in[2] = {N48N_ABI_VERSION, 0};
    uint64_t out[4] = {0};
    uint32_t count = 4;
    rc = b->io.call(b->io.opaque, b->connection, N48N_SEL_HELLO,
                    in, 2, NULL, 0, out, &count, NULL, NULL);
    if (rc || count != 4 || out[0] != N48N_ABI_VERSION) {
        event(b, "Hello", rc ? rc : N48_ERROR, UINT32_MAX);
        return 0;
    }
    struct n48v_reply status;
    if (!service(b, N48V_STATUS, NULL, 0, 0, &status)) return 0;
    b->service_flags = status.flags;
    if (!(status.flags & 1) || (status.flags & 4)) {
        event(b, "service-disabled-or-quarantined", N48_ERROR, status.reason);
        return 0;
    }
    return 1;
}

static unsigned surface_mode_now(int kernel_caches); /* 0.5.10, below */
static int create_session(struct n48_bridge *b, const struct n48v_create *config) {
    if (!n48_create_valid(config) || (!b->connection && !connect_service(b))) return 0;
    b->huge = 0;
    b->out_mask = 0;
    /* Keep saved b->config.reserved == 0 for byte-wise memcmp; negotiate ONLY on a separate wire copy when advertised. */
    struct n48v_create req = *config;
    if (b->service_flags & N48V_CAP_OUT_CONTRACT)
        req.reserved |= N48V_CREATE_F_SYS_OUT;
    if (!n48_create_req_valid(&req)) return 0;
    struct n48v_reply r;
    if (!service(b, N48V_CREATE, &req, sizeof req, 0, &r)) {
        if (is_resources_failure(b) && reap_expired_probes(b) > 0 &&
            service(b, N48V_CREATE, &req, sizeof req, 0, &r)) {
            /* reclaimed an expired idle probe lease and succeeded */
        } else {
            /* A valid partial CREATE reply may still own a session. Close will also
             * retire it, but use DESTROY when the reply unambiguously names one. */
            if (r.version == 1) b->session = r.handle;
            return 0;
        }
    }
    b->session = r.handle;
    /* Kernel 0.1.170: a session over 4096x2304 has no picture in the view (N48V_FLAG_HUGE): it needs the names-only BOs, the
     * writable view (bitstream) and surface output with SURFACE_ANY. The layout's output_bytes (~100 MiB for 8K) is then only a number. */
    const int huge = (r.flags & N48V_FLAG_HUGE) != 0;
    const int over = config->width > 4096u || config->height > 2304u;
    if (over && (!huge || !(r.flags & N48V_FLAG_SMALL_OUTPUT_BO) || !(r.flags & N48V_FLAG_SYSTEM_INPUT) || !(r.flags & N48V_FLAG_SURFACE_ANY) ||
                 !(r.flags & N48V_FLAG_SURFACE_CACHE) || !r.reserved[0] || access("/private/tmp/n48va-nosurface", F_OK) == 0)) {
        event(b, "CREATE-huge", N48_ERROR, r.flags);
        return 0;
    }
    if (!r.handle || r.width != config->width || r.height != config->height ||
        !(r.flags & 1) || (r.flags & 4) || !r.pitch || r.pitch > 16384 ||
        (r.pitch & 255) || r.pitch < config->width * ((config->codec == N48V_CODEC_HEVC || config->codec == N48V_CODEC_VP9 || config->codec == N48V_CODEC_AV1) && config->profile == 2 ? 2u : 1u) || (r.chroma_offset & 4095) ||
        r.chroma_offset < (uint64_t)r.pitch * config->height ||
        !r.output_bytes || r.output_bytes > (huge ? HUGE_OUTPUT_BYTES : MAX_BO_BYTES) ||
        (uint64_t)r.chroma_offset + (uint64_t)r.pitch * (config->height / 2) > r.output_bytes) {
        event(b, "CREATE-layout", N48_ERROR, r.reason);
        return 0;
    }
    b->config = *config;
    b->layout = r;
    /* REVIEW 936 (kernel 0.0.936+): reading the VRAM output BO costs ~22 MB/s; the kernel can leave the picture in a
     * system-memory buffer it maps into this process. Older kernels return 0 here and keep the BO output. */
    b->view = (const uint8_t *)(uintptr_t)((uint64_t)r.reserved[0] | (uint64_t)r.reserved[1] << 32);
    /* REVIEW 940: reading the VRAM bitstream BO back costs the kernel 0.13 us per byte (a 500 KB frame = 65 ms); a kernel
     * that says so takes the frame from the view's tail instead. */
    b->in = b->view && (r.flags & N48V_FLAG_SYSTEM_INPUT) ? (uint8_t *)(uintptr_t)b->view +
        ((r.flags & N48V_FLAG_BIG_VIEW) ? N48V_IN_OFFSET_BIG : N48V_IN_OFFSET) : NULL; /* kernel 0.0.942: a picture over 16 MiB moves the tail */
    /* Kernel 0.0.943+: with the system-memory picture the output BO is only a name (never sized or written), so a small
     * one does; a 4K 10-bit decoder would otherwise need 24 MiB of CPU-visible VRAM in one piece and not get it. The
     * bitstream BO is likewise only a name once the frame travels in the view. */
    const int names_only = b->view && b->in && (r.flags & N48V_FLAG_SMALL_OUTPUT_BO);
    b->small_bos = names_only;
    b->surface_ok = b->view && (r.flags & N48V_FLAG_SURFACE) && access("/private/tmp/n48va-nosurface", F_OK) != 0; /* 0.5.8 */
    b->hash_left = access("/private/tmp/n48va-hash", F_OK) == 0 ? 24 : 0; b->hash_n = 0;
    /* 0.5.10: an older kernel takes page-aligned, 256-pitch surfaces only. 0.5.11: the proven set is on by itself only on a kernel that
     * keeps the surfaces wired (0.1.1, N48V_FLAG_SURFACE_CACHE): on 0.1.0 surface output was 5-12 % SLOWER than the copy. */
    b->surface_any = (r.flags & N48V_FLAG_SURFACE_ANY) != 0;
    b->surface_mode = (r.flags & N48V_FLAG_SURFACE_ANY) ? surface_mode_now((r.flags & N48V_FLAG_SURFACE_CACHE) != 0) : 0u;
    b->huge = huge;
    if (huge && (!names_only || !b->surface_ok || !b->surface_mode)) { event(b, "CREATE-huge", N48_ERROR, r.flags); return 0; }
    if (r.flags & N48V_OPENED_CONTRACT) {
        b->out_mask = r.flags & N48V_OPENED_OUT_MASK;
    } else {
        b->out_mask = (huge ? 0u : N48V_OPENED_OUT_CPU) |
                      ((b->view && !huge) ? N48V_OPENED_OUT_SYS : 0u) |
                      ((b->surface_ok || !names_only) ? N48V_OPENED_OUT_DIRECT : 0u);
    }
    if (!b->out_mask) { event(b, "CREATE-contract", N48_ERROR, r.flags); return 0; }
    if (!(b->out_mask & N48V_OPENED_OUT_CPU)) {
        const int sys_pic_ok = (b->out_mask & N48V_OPENED_OUT_SYS) != 0 && b->view != NULL && !huge;
        const int dir_surf_ok = (b->out_mask & N48V_OPENED_OUT_DIRECT) != 0 && b->view != NULL &&
                                b->surface_ok && (!huge || b->surface_mode != 0u);
        if (!sys_pic_ok && !dir_surf_ok) { event(b, "CREATE-contract", N48_ERROR, r.flags); return 0; }
    }
    return make_bo(b, names_only ? 65536u : N48V_MAX_BITSTREAM, &b->input) &&
           make_bo(b, names_only ? 65536u : r.output_bytes, &b->output) &&
           b->input.handle != b->output.handle;
}

static int open_or_fail_session(struct n48_bridge *b, const struct n48v_create *cfg, int *rc_out) {
    if (create_session(b, cfg)) return 1;
    const int is_res = is_resources_failure(b);
    const uint32_t saved_reason = b->last_reason;
    const int saved_rc = b->last_rc;
    drop_session(b);
    b->last_reason = saved_reason;
    b->last_rc = saved_rc;
    *rc_out = is_res ? N48_RESOURCES : N48_ERROR;
    return 0;
}
static int open_playback_session(struct n48_bridge *b, const struct n48v_create *cfg, int *rc_out) {
    if (!open_or_fail_session(b, cfg, rc_out)) return 0;
    bridge_set_lease_state(b, N48_LEASE_ACTIVE_PLAYBACK);
    return 1;
}

/* Reconciles any bounded-TTL probe lease before frame 1:
 *  - promotes the parked lease to N48_LEASE_ACTIVE_PLAYBACK in place when unexpired and stream cfg matches (memcmp == 0);
 *  - releases the parked lease cleanly (N48_LEASE_NONE) when expired or when real SPS/PPS cfg differs. */
static void reconcile_probe_lease(struct n48_bridge *b, const struct n48v_create *want_cfg) {
    int need_drop = 0;
    pthread_mutex_lock(&g_probe_mu);
    if (b->lease_state == N48_LEASE_PARKED) {
        const uint64_t now = probe_now_ns_locked(b);
        if (now >= b->probe_deadline_ns || memcmp(&b->config, want_cfg, sizeof *want_cfg) != 0) {
            probe_list_unlink_locked(b);
            b->probe_origin_ns = 0;
            b->probe_deadline_ns = 0;
            b->lease_state = N48_LEASE_NONE;
            need_drop = 1;
        } else {
            probe_list_unlink_locked(b);
            b->probe_origin_ns = 0;
            b->probe_deadline_ns = 0;
            b->lease_state = N48_LEASE_ACTIVE_PLAYBACK;
        }
    }
    pthread_mutex_unlock(&g_probe_mu);
    if (need_drop) drop_session_io_only(b);
}

/* Guards mid-stream b->view invalidation: when OUT_CPU is omitted (arena 4 in high VRAM) or BOs are names-only,
 * b->view == NULL must NEVER silently fall back to CPU BAR0 readback. On a sequence-restarting key/IDR/IRAP frame
 * we cleanly rebuild the session; otherwise we fail deterministically without submitting N48V_DECODE. */
static int guard_runtime_view(struct n48_bridge *b, const struct n48v_create *cfg, int can_rebuild, int *rebuilt, int *rc_out) {
    if (rebuilt) *rebuilt = 0;
    if (b->view) return 1;
    b->in = NULL; /* b->in points into b->view's tail */
    if ((b->out_mask & N48V_OPENED_OUT_CPU) && !b->small_bos && !b->huge) return 1;
    if (can_rebuild) {
        drop_session(b);
        if (!open_playback_session(b, cfg, rc_out)) return 0;
        if (rebuilt) *rebuilt = 1;
        return 1;
    }
    event(b, "DECODE-no-cpu-fallback", N48_ERROR, b->out_mask);
    *rc_out = N48_ERROR;
    return 0;
}

struct n48_bridge *n48_bridge_new(const struct n48_io *io) {
    if (!io || !io->open || !io->close || !io->call || !io->map || !io->unmap) return NULL;
    struct n48_bridge *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->io = *io;
    b->lease_state = N48_LEASE_NONE;
    b->probe_ttl_ns = N48_PROBE_LEASE_TTL_NS;
    atomic_flag_clear(&b->busy);
    if (pthread_mutex_init(&b->lease_mu, NULL) != 0) { free(b); return NULL; }
    b->parser = n48_h264_new();
    if (!b->parser) { pthread_mutex_destroy(&b->lease_mu); free(b); return NULL; }
    pthread_mutex_lock(&g_probe_mu);
    g_live_bridges++;
    pthread_mutex_unlock(&g_probe_mu);
    return b;
}

/* 0.5.10: what a real picture surface looks like (measured 24 Nov 2026 on AppleGVA's and VideoToolbox's two-plane IOSurfaces): a 32-byte
 * header, then the luma plane with rows exactly as wide as the picture (1920 for 1080p: not a multiple of 256), the second plane
 * align(height, 16) rows later. Kernel 0.1.0 takes such a surface; whether the DECODER does is proven per layout on the card, so each
 * relaxation is a bit, and the bits come from switch files (looked for when a session is created):
 *   /private/tmp/n48va-surf-a = luma inside its page, given in the target address     -o = the same, as plane offsets in the message
 *   /private/tmp/n48va-surf-p = pitch any multiple of 16 (default: of 128 samples)            -0 = forget the built-in set
 * The files ADD to the proven set below (review 0.1.0 L5); -o wins over -a. */
enum { N48_SURF_ADDRESS = 1u, N48_SURF_PLANES = 2u, N48_SURF_PITCH16 = 4u };
/* Card, 24 Nov 2026 (kernel 0.1.0, video10/tools/surftest.sh: every picture compared with the software decoder's): the luma plane 32
 * bytes into its page, given in the target address, is right for H.264, HEVC 8/10-bit and pitches 1280, 1920, 2560, 3840; pitches 960
 * and 1088 (multiples of 64 but not of 128) gave WRONG pictures. So: address mode on, and the pitch must be a multiple of 128 SAMPLES
 * (the kernel's own HEVC Main10 layout uses 128 too). */
#define N48_SURF_PROVEN N48_SURF_ADDRESS
static unsigned surface_mode_now(int kernel_caches) {
    /* names only (access()): the decoder service's sandbox lets it see these files but perhaps not read them */
    unsigned m = access("/private/tmp/n48va-surf-0", F_OK) == 0 ? 0u : (kernel_caches ? N48_SURF_PROVEN : 0u);   /* -0 = start from nothing, whatever is built in */
    if (access("/private/tmp/n48va-surf-a", F_OK) == 0) m |= N48_SURF_ADDRESS;
    if (access("/private/tmp/n48va-surf-o", F_OK) == 0) m |= N48_SURF_PLANES;
    if (access("/private/tmp/n48va-surf-p", F_OK) == 0) m |= N48_SURF_PITCH16;
    if (m & N48_SURF_PLANES) m &= ~N48_SURF_ADDRESS;
    return m;
}
/* 0.5.8 (kernel 0.0.999, N48V_OUT_SURFACE): ask the decoder to write the picture straight into the caller's locked surface, so the
 * copy out of the view (n48_nv12_copy: the one remaining CPU copy of every picture) goes away. The request names the LUMA plane's
 * address, the pitch both planes share and the second plane's distance from the first. When the surface does not qualify, or the
 * kernel cannot wire it this time (no N48V_FLAG_SURFACE in the reply), the picture comes through the view and is copied as before. */
static int surface_target(struct n48_bridge *b, const struct n48_nv12_view *dst, uint32_t height, uint32_t sample, struct n48v_decode *d) {
    if (!b->surface_ok || !b->view || !dst || !dst->base) return 0;
    const char *why = NULL;
    const unsigned mode = b->surface_mode;
    const uintptr_t luma = (uintptr_t)dst->base + dst->y_offset;
    const uint64_t h16 = ((uint64_t)height + 15u) & ~15ull, h64 = ((uint64_t)height + 63u) & ~63ull;
    uint64_t chroma = 0, need = 0;
    /* review 0.1.1 L2/L3: 128 samples (256 bytes for 10-bit) on a kernel with SURFACE_ANY, else kernel 0.0.999's 256 bytes */
    const uint32_t unit = b->surface_any ? 128u * (sample == 2 ? 2u : 1u) : 256u;
    if (dst->y_offset > dst->bytes || dst->uv_offset < dst->y_offset) why = "plane offsets";
    else if ((luma & 15u) || ((luma & 4095u) && !(mode & (N48_SURF_ADDRESS | N48_SURF_PLANES)))) why = "luma not page-aligned";
    else if (dst->y_pitch != dst->uv_pitch) why = "plane pitches differ";
    else if ((dst->y_pitch & 15u) || ((dst->y_pitch % unit) && !(mode & N48_SURF_PITCH16)) || dst->y_pitch > 16384u || dst->width > dst->y_pitch) why = "pitch";
    else if (((chroma = (uint64_t)(dst->uv_offset - dst->y_offset)) & 15u) || ((chroma % unit) && !(mode & N48_SURF_PITCH16))) why = "chroma offset alignment";
    else if (chroma < (uint64_t)dst->y_pitch * h16) why = "chroma before row align(h,16)";
    else {
        /* the surface must hold what the kernel wires (its pages are whole: no rounding here), and the kernel refuses a request whose
         * farthest possible write (pitch rounded to 512, rows to 64, 96 rows and a page more) leaves its 32 MiB window: same sum here */
        /* (kernel surfaceReach(): keep the two sums the same. Pitch to 512 = 256 samples of a 10-bit picture.) */
        const uint64_t p256 = ((uint64_t)dst->y_pitch + 511u) & ~511ull, lumaEnd = p256 * h64;
        need = chroma + (uint64_t)dst->y_pitch * (h16 / 2u);
        if (need > dst->bytes - dst->y_offset) why = "size";
        else if ((luma & 4095u) + (chroma > lumaEnd ? chroma : lumaEnd) + p256 * (h64 / 2u) + p256 * 96u + 4096u >
                 (b->huge ? (124ull << 20) : (32ull << 20))) why = "window"; /* kernel 0.1.170: a huge session's surface has its own range, up to 124 MiB */
    }
    if (why) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 6)
            n48e_bridge("surface output not used (%s, mode %u): base %p y_off %zu uv_off %zu pitch %zu/%zu width %u height %u alloc %zu", why, mode,
                        (void *)dst->base, dst->y_offset, dst->uv_offset, dst->y_pitch, dst->uv_pitch, dst->width, height, dst->bytes);
        return 0;
    }
    d->reserved |= N48V_OUT_SURFACE | (((luma & 4095u) && (mode & N48_SURF_PLANES)) ? N48V_SURFACE_PLANES : 0u);
    d->output_offset = (uint64_t)luma;
    d->output_pitch = (uint32_t)dst->y_pitch;
    d->output_chroma_offset = (uint32_t)chroma;
    {   static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 3)
            n48e_bridge("surface output asked (mode %u): luma %u bytes into its page, pitch %zu, second plane at %llu, %llu KiB", mode, (unsigned)(luma & 4095u),
                        dst->y_pitch, (unsigned long long)chroma, (unsigned long long)(need >> 10)); }
    return 1;
}
/* Kernel 0.1.170, a huge (8K HEVC) session. CoreVideo gives an 8K surface rows only 32 bytes apart from the picture's width (7652 P010 =
 * 15328 bytes, 7704 = 15424), and the decoder writes right pictures only at a pitch of whole 128 samples (card, 24 Nov 2026). So the
 * decoder writes this bridge's own picture (pitch = the row rounded up to 256 bytes, page-aligned luma) through the surface path, where
 * the kernel keeps it wired and mapped as ONE cached surface for the whole session (an IOSurface pool of ~105 MiB surfaces would not fit
 * the 256 MiB GART arena together), and n48_nv12_copy (parallel bands, streaming stores) puts it into the caller's surface. */
static int stage_view(struct n48_bridge *b, uint32_t width_bytes, uint32_t height, struct n48_nv12_view *v) {
    const size_t pitch = ((size_t)width_bytes + 255u) & ~(size_t)255u, h16 = ((size_t)height + 15u) & ~(size_t)15u;
    const size_t chroma = pitch * h16, bytes = (chroma + pitch * (h16 / 2u) + 4095u) & ~(size_t)4095u;
    if (b->stage && b->stage_bytes != bytes) { munmap(b->stage, b->stage_bytes); b->stage = NULL; b->stage_bytes = 0; }
    if (!b->stage) {
        void *m = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (m == MAP_FAILED) return 0;
        b->stage = m; b->stage_bytes = bytes;
    }
    *v = (struct n48_nv12_view){b->stage, bytes, 0, chroma, pitch, pitch, width_bytes, height};
    return n48_nv12_valid(v);
}
/* 0.5.10 test aid: the same stream must give the same hashes whether the decoder wrote the surface itself or the picture was copied
 * out of the view (compare two runs: with and without /private/tmp/n48va-nosurface). Visible samples only. */
static void picture_hash(struct n48_bridge *b, const struct n48_nv12_view *dst, int surfaced) {
    if (b->hash_left <= 0 || !dst || !dst->base) return;
    b->hash_left--;
    uint64_t h[2] = {14695981039346656037ull, 14695981039346656037ull};
    for (int plane = 0; plane < 2; plane++) {
        const uint8_t *q = dst->base + (plane ? dst->uv_offset : dst->y_offset);
        const size_t pitch = plane ? dst->uv_pitch : dst->y_pitch, rows = plane ? dst->height / 2u : dst->height;
        for (size_t y = 0; y < rows; y++) { const uint8_t *r = q + y * pitch; for (uint32_t x = 0; x < dst->width; x++) { h[plane] ^= r[x]; h[plane] *= 1099511628211ull; } }
    }
    n48e_bridge("picture %d: %ux%u %s luma %016llx chroma %016llx", b->hash_n++, dst->width, dst->height, surfaced ? "surface" : "copied",
                (unsigned long long)h[0], (unsigned long long)h[1]);
}
static void surface_count(struct n48_bridge *b, int asked, int served) {
    if (!asked) return;
    if (served) b->surfaced++; else b->unsurfaced++;
}

int n48_bridge_decode(struct n48_bridge *b, const uint8_t *au, size_t bytes,
                      const struct n48_nv12_view *dst, uint64_t cookie,
                      struct n48_completion *completion) {
    if (completion) memset(completion, 0, sizeof *completion);
    if (!b || !completion || !n48_nv12_valid(dst)) return N48_ARGUMENT;
    if (atomic_flag_test_and_set(&b->busy)) return N48_BUSY;
    bridge_lock_owner(b, 0);
    int rc = N48_ERROR;
    if (b->dead) { rc = N48_DEAD; goto done; }
    const struct n48_h264_picture *p;
    if (!n48_h264_prepare(b->parser, au, bytes, &p)) { rc = N48_UNSUPPORTED; goto done; }
    if (p->config.width != dst->width || p->config.height != dst->height) {
        rc = N48_ARGUMENT;
        goto cancel;
    }
    reconcile_probe_lease(b, &p->config);
    if (b->dead) { rc = N48_DEAD; goto cancel; }
    if (!b->session && !open_playback_session(b, &p->config, &rc)) goto poison;
    if (memcmp(&b->config, &p->config, sizeof b->config)) { rc = N48_UNSUPPORTED; goto cancel; }
    if (!guard_runtime_view(b, &p->config, (p->request.pic.flags & N48V_FLAG_IDR) != 0, NULL, &rc)) goto poison;
    const int use_sys = b->view && ((b->out_mask & N48V_OPENED_OUT_SYS) || b->surface_ok);
    struct n48v_decode d = p->request;
    d.handle = b->session;
    d.bitstream_bo = b->input.handle;
    d.output_bo = b->output.handle;
    d.output_pitch = b->layout.pitch;
    d.output_chroma_offset = b->layout.chroma_offset;
    d.reserved = use_sys ? 1u : 0u; /* N48V_OUT_SYSTEM */
    const int surf = surface_target(b, dst, p->config.height, 1u, &d);
    if (!surf && use_sys && !(b->out_mask & N48V_OPENED_OUT_SYS)) {
        if (b->small_bos || !(b->out_mask & N48V_OPENED_OUT_CPU)) {
            event(b, "DECODE-direct-unavailable", N48_ERROR, b->out_mask);
            rc = N48_UNSUPPORTED;
            goto cancel;
        }
        d.reserved &= ~1u;
    }
    if (p->bytes > (b->in ? (size_t)N48V_MAX_BITSTREAM : b->input.bytes)) goto poison;
    struct n48_nv12_view src = {b->output.data, b->output.bytes, 0,
        b->layout.chroma_offset, b->layout.pitch, b->layout.pitch,
        p->config.width, p->config.height};
    if (b->small_bos) { src.base = (uint8_t *)(uintptr_t)b->view; src.bytes = b->layout.output_bytes; }
    /* Validate source and cross-mapping aliasing before submission. */
    if (!n48_nv12_valid(&src) ||
        ((uintptr_t)dst->base < (uintptr_t)src.base + src.bytes &&
         (uintptr_t)src.base < (uintptr_t)dst->base + dst->bytes) ||
        ((uintptr_t)dst->base < (uintptr_t)b->input.data + b->input.bytes &&
         (uintptr_t)b->input.data < (uintptr_t)dst->base + dst->bytes) ||
        ((uintptr_t)src.base < (uintptr_t)b->input.data + b->input.bytes &&
         (uintptr_t)b->input.data < (uintptr_t)src.base + src.bytes)) {
        rc = N48_ARGUMENT;
        goto cancel;
    }
    if (b->in) { memcpy(b->in, p->bitstream, p->bytes); d.reserved |= N48V_IN_SYSTEM; d.bitstream_offset = 0; }
    else memcpy(b->input.data, p->bitstream, p->bytes);
    struct n48v_reply reply;
    uint64_t t0 = now_ns();
    if (!service(b, N48V_DECODE, &d, sizeof d, 0, &reply)) goto poison;
    uint64_t t1 = now_ns();
    if (reply.handle != b->session || reply.fence != d.fence || (reply.flags & 4)) {
        event(b, "DECODE-fence", N48_ERROR, reply.reason);
        goto poison;
    }
    surface_count(b, surf, (reply.flags & N48V_FLAG_SURFACE) != 0);
    if (surf && (reply.flags & N48V_FLAG_SURFACE)) {
        /* 0.5.8: the picture is already in the caller's surface */
    } else {
    if (b->view && (reply.flags & 32u) && (b->out_mask & N48V_OPENED_OUT_SYS)) { /* N48V_FLAG_SYSTEM_OUTPUT: the picture is in the mapped system buffer */
        src.base = (uint8_t *)(uintptr_t)b->view;
        src.bytes = b->layout.output_bytes;
        if (!n48_nv12_valid(&src)) goto poison;
    } else if (b->small_bos || !(b->out_mask & N48V_OPENED_OUT_CPU)) {
        /* Arena 4 in high VRAM (or names-only BOs): never silently clear b->view to fall back to CPU BAR0 readback. */
        event(b, "DECODE-out-contract", N48_ERROR, reply.flags);
        goto poison;
    } else if (b->view) { b->view = NULL; b->in = NULL; } /* OUT_CPU confirmed & full-size BOs: stay on the BO from now on */
    if (!n48_nv12_copy(dst, &src)) goto poison;
    }
    picture_hash(b, dst, surf && (reply.flags & N48V_FLAG_SURFACE));
    b->t_call = t1 - t0;
    b->t_copy = now_ns() - t1;
    b->kernel_us = reply.elapsed_us;
    b->wait_us = reply.wait_us;
    struct n48_completion result = {d.fence, cookie, p->display_poc};
    if (!n48_h264_commit(b->parser)) goto poison;
    *completion = result;
    rc = N48_OK;
    goto done;
poison:
    b->dead = 1; /* Firmware may have seen the picture. Never resubmit or advance DPB. */
cancel:
    n48_h264_cancel(b->parser);
done:
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}

/* VP9 (kernel 0.0.939+). Same transport as H.264: frame into the input BO, one synchronous DECODE, picture out of the
 * session's system-memory view (or the output BO). */
int n48_bridge_decode_vp9(struct n48_bridge *b, const uint8_t *frame, size_t bytes,
                          const struct n48_nv12_view *dst, struct n48_vp9_result *result) {
    if (result) memset(result, 0, sizeof *result);
    if (!b || !result || !frame || !bytes) return N48_ARGUMENT;
    if (atomic_flag_test_and_set(&b->busy)) return N48_BUSY;
    bridge_lock_owner(b, 0);
    int rc = N48_ERROR;
    if (b->dead) { rc = N48_DEAD; goto done; }
    if (!b->vp9 && !(b->vp9 = n48_vp9_new())) goto done;
    struct n48_vp9_info info;
    struct n48v_decode d;
    const int kind = n48_vp9_prepare(b->vp9, frame, bytes, &info, &d);
    if (kind == N48_VP9_BAD) { rc = N48_UNSUPPORTED; goto done; }
    result->fence = info.fence; result->slot = info.slot; result->width = info.width; result->height = info.height;
    if (kind == N48_VP9_SHOW) { result->show_existing = result->show = 1; rc = N48_OK; goto done; }
    /* 0.5.7: profile 2 = 10-bit samples in 16-bit words (P010): the views count BYTES per row, as for HEVC Main10. */
    const uint32_t sample = info.profile == 2 ? 2u : 1u;
    if (!n48_nv12_valid(dst) || info.width * sample != dst->width || info.height != dst->height) { rc = N48_ARGUMENT; goto cancel; }
    const struct n48v_create config = {N48V_VERSION, N48V_CODEC_VP9, info.width, info.height, info.profile, 0, N48V_VP9_SLOTS, 0};
    reconcile_probe_lease(b, &config);
    if (b->dead) { rc = N48_DEAD; goto cancel; }
    if (b->session && memcmp(&b->config, &config, sizeof config)) {
        /* Another size. Only a key frame starts over (it replaces every reference); the old session goes first. */
        if (!info.key) { rc = N48_UNSUPPORTED; goto cancel; }
        struct n48v_reply gone;
        if (!service(b, N48V_DESTROY, NULL, 0, b->session, &gone)) goto poison;
        b->session = 0; b->view = NULL; b->in = NULL; b->out_mask = 0;
        bridge_set_lease_state(b, N48_LEASE_NONE);
        if (!free_bo(b, &b->output) || !free_bo(b, &b->input)) goto poison;
    }
    if (!b->session) {
        if (!n48_create_valid(&config)) { rc = N48_UNSUPPORTED; goto cancel; }
        if (!open_playback_session(b, &config, &rc)) goto poison;
    }
    if (!guard_runtime_view(b, &config, info.key != 0, NULL, &rc)) goto poison;
    const int use_sys = b->view && ((b->out_mask & N48V_OPENED_OUT_SYS) || b->surface_ok);
    d.handle = b->session;
    d.bitstream_bo = b->input.handle;
    d.output_bo = b->output.handle;
    d.output_pitch = b->layout.pitch;
    d.output_chroma_offset = b->layout.chroma_offset;
    d.reserved = use_sys ? 1u : 0u;
    const int surf = surface_target(b, dst, info.height, b->config.profile == 2 ? 2u : 1u, &d);
    if (!surf && use_sys && !(b->out_mask & N48V_OPENED_OUT_SYS)) {
        if (b->small_bos || !(b->out_mask & N48V_OPENED_OUT_CPU)) {
            event(b, "DECODE-direct-unavailable", N48_ERROR, b->out_mask);
            rc = N48_UNSUPPORTED;
            goto cancel;
        }
        d.reserved &= ~1u;
    }
    if (bytes > (b->in ? (size_t)N48V_MAX_BITSTREAM : b->input.bytes)) goto poison;
    struct n48_nv12_view src = {b->output.data, b->output.bytes, 0, b->layout.chroma_offset, b->layout.pitch,
        b->layout.pitch, info.width * sample, info.height};
    if (b->small_bos) { src.base = (uint8_t *)(uintptr_t)b->view; src.bytes = b->layout.output_bytes; }
    if (!n48_nv12_valid(&src)) { rc = N48_ARGUMENT; goto cancel; }
    if (b->in) { memcpy(b->in, frame, bytes); d.reserved |= N48V_IN_SYSTEM; d.bitstream_offset = 0; }
    else memcpy(b->input.data, frame, bytes);
    struct n48v_reply reply;
    uint64_t t0 = now_ns();
    if (!service(b, N48V_DECODE, &d, sizeof d, 0, &reply)) goto poison;
    uint64_t t1 = now_ns();
    if (reply.handle != b->session || reply.fence != d.fence || (reply.flags & 4)) {
        event(b, "DECODE-fence", N48_ERROR, reply.reason);
        goto poison;
    }
    surface_count(b, surf, (reply.flags & N48V_FLAG_SURFACE) != 0);
    if (surf && (reply.flags & N48V_FLAG_SURFACE)) {
        /* 0.5.8: the picture is already in the caller's surface */
    } else {
    if (b->view && (reply.flags & 32u) && (b->out_mask & N48V_OPENED_OUT_SYS)) {
        src.base = (uint8_t *)(uintptr_t)b->view;
        src.bytes = b->layout.output_bytes;
        if (!n48_nv12_valid(&src)) goto poison;
    } else if (b->small_bos || !(b->out_mask & N48V_OPENED_OUT_CPU)) {
        event(b, "DECODE-out-contract", N48_ERROR, reply.flags);
        goto poison;
    } else if (b->view) { b->view = NULL; b->in = NULL; }
    if (!n48_nv12_copy(dst, &src)) goto poison;
    }
    picture_hash(b, dst, surf && (reply.flags & N48V_FLAG_SURFACE));
    b->t_call = t1 - t0;
    b->t_copy = now_ns() - t1;
    b->kernel_us = reply.elapsed_us;
    b->wait_us = reply.wait_us;
    n48_vp9_commit(b->vp9);
    result->decoded = 1; result->show = info.show_frame; result->key = info.key;
    rc = N48_OK;
    goto done;
poison:
    b->dead = 1;
cancel:
    n48_vp9_cancel(b->vp9);
done:
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}

uint32_t n48_bridge_service_flags(const struct n48_bridge *cb) {
    if (!cb) return 0;
    struct n48_bridge *b = (struct n48_bridge *)cb;
    bridge_lock_owner(b, 0);
    const uint32_t v = b->service_flags;
    bridge_unlock_owner(b);
    return v;
}

/* HEVC (kernel 0.0.941+). */
int n48_bridge_decode_hevc(struct n48_bridge *b, const struct n48_hevc_in *in, const uint8_t *au, size_t bytes,
                           const uint8_t *lists, const struct n48_nv12_view *dst, struct n48_hevc_result *result) {
    if (result) memset(result, 0, sizeof *result);
    if (!b || !result || !in || !au || !bytes || bytes > N48V_MAX_BITSTREAM) return N48_ARGUMENT;
    if (atomic_flag_test_and_set(&b->busy)) return N48_BUSY;
    bridge_lock_owner(b, 0);
    int rc = N48_ERROR;
    if (b->dead) { rc = N48_DEAD; goto done; }
    if (!b->hevc && !(b->hevc = n48_hevc_new())) goto done;
    struct n48v_create config;
    struct n48v_decode d;
    unsigned missing = 0;
    if (!n48_hevc_prepare(b->hevc, in, &config, &d, &missing)) { rc = N48_UNSUPPORTED; goto done; }
    /* Main10: 16-bit samples; the views count bytes per row. A kernel before 0.0.942 refuses the session creation. */
    const uint32_t sample = config.profile == 2 ? 2u : 1u;
    if (!n48_nv12_valid(dst) || in->width * sample != dst->width || in->height != dst->height || !n48_create_valid(&config) ||
        (lists != NULL) != ((in->pic.sps_flags & 1u) != 0) || (lists && bytes > N48V_SIDE_OFFSET)) { rc = N48_UNSUPPORTED; goto cancel; }
    reconcile_probe_lease(b, &config);
    if (b->dead) { rc = N48_DEAD; goto cancel; }
    if (b->session && memcmp(&b->config, &config, sizeof config)) {
        /* Another size or buffering: a new coded video sequence (IRAP picture) starts over in a new session. */
        if (in->nal_type < 16 || in->nal_type > 21) { rc = N48_UNSUPPORTED; goto cancel; }
        struct n48v_reply gone;
        if (!service(b, N48V_DESTROY, NULL, 0, b->session, &gone)) goto poison;
        b->session = 0; b->view = NULL; b->in = NULL; b->out_mask = 0;
        bridge_set_lease_state(b, N48_LEASE_NONE);
        if (!free_bo(b, &b->output) || !free_bo(b, &b->input)) goto poison;
        n48_hevc_reset(b->hevc);
        if (!n48_hevc_prepare(b->hevc, in, &config, &d, &missing)) { rc = N48_UNSUPPORTED; goto done; }
    }
    if (!b->session && !open_playback_session(b, &config, &rc)) goto poison;
    int hevc_rebuilt = 0;
    if (!guard_runtime_view(b, &config, in->nal_type >= 16 && in->nal_type <= 21, &hevc_rebuilt, &rc)) goto poison;
    if (hevc_rebuilt) {
        n48_hevc_reset(b->hevc);
        if (!n48_hevc_prepare(b->hevc, in, &config, &d, &missing)) { rc = N48_UNSUPPORTED; goto done; }
    }
    if (lists && !b->in) { rc = N48_UNSUPPORTED; goto cancel; } /* the lists travel in the system-memory view (kernel 0.0.940+) */
    const int use_sys = b->view && ((b->out_mask & N48V_OPENED_OUT_SYS) || b->surface_ok);
    struct n48v_hevc *p = (struct n48v_hevc *)(void *)&d.pic;
    p->flags = lists ? 1u : 0u;
    d.handle = b->session;
    d.bitstream_bo = b->input.handle;
    d.output_bo = b->output.handle;
    d.bitstream_bytes = (uint32_t)bytes;
    d.output_pitch = b->layout.pitch;
    d.output_chroma_offset = b->layout.chroma_offset;
    d.reserved = use_sys ? 1u : 0u;
    /* kernel 0.1.170: a huge session's picture goes into the bridge's own aligned picture (stage_view), then into dst */
    struct n48_nv12_view stage;
    const int staged = b->huge && stage_view(b, in->width * sample, in->height, &stage);
    const int surf = surface_target(b, staged ? &stage : dst, in->height, b->config.profile == 2 ? 2u : 1u, &d);
    if (b->huge && (!staged || !surf)) { rc = N48_UNSUPPORTED; goto cancel; }   /* nothing submitted */
    if (!surf && use_sys && !(b->out_mask & N48V_OPENED_OUT_SYS)) {
        if (b->small_bos || !(b->out_mask & N48V_OPENED_OUT_CPU)) {
            event(b, "DECODE-direct-unavailable", N48_ERROR, b->out_mask);
            rc = N48_UNSUPPORTED;
            goto cancel;
        }
        d.reserved &= ~1u;
    }
    if (bytes > (b->in ? (size_t)N48V_MAX_BITSTREAM : b->input.bytes)) goto poison;
    struct n48_nv12_view src = {b->output.data, b->output.bytes, 0, b->layout.chroma_offset, b->layout.pitch,
        b->layout.pitch, in->width * sample, in->height};
    if (b->small_bos) { src.base = (uint8_t *)(uintptr_t)b->view; src.bytes = b->layout.output_bytes; }
    if (!b->huge && !n48_nv12_valid(&src)) { rc = N48_ARGUMENT; goto cancel; } /* huge: the view has no picture, src is never read */
    if (b->in) {
        memcpy(b->in, au, bytes);
        if (lists) memcpy(b->in + N48V_SIDE_OFFSET, lists, 992);
        d.reserved |= N48V_IN_SYSTEM; d.bitstream_offset = 0;
    } else memcpy(b->input.data, au, bytes);
    struct n48v_reply reply;
    uint64_t t0 = now_ns();
    if (!service(b, N48V_DECODE, &d, sizeof d, 0, &reply)) goto poison;
    uint64_t t1 = now_ns();
    if (reply.handle != b->session || reply.fence != d.fence || (reply.flags & 4)) {
        event(b, "DECODE-fence", N48_ERROR, reply.reason);
        goto poison;
    }
    surface_count(b, surf, (reply.flags & N48V_FLAG_SURFACE) != 0);
    if (surf && (reply.flags & N48V_FLAG_SURFACE)) {
        /* 0.5.8: the picture is already in the caller's surface (kernel 0.1.170, huge: in the stage, copied out here) */
        if (staged && !n48_nv12_copy(dst, &stage)) goto poison;
    } else if (b->huge) goto poison; /* kernel 0.1.170: never a picture in the view (it is smaller than this picture) */
    else {
    if (b->view && (reply.flags & 32u) && (b->out_mask & N48V_OPENED_OUT_SYS)) {
        src.base = (uint8_t *)(uintptr_t)b->view;
        src.bytes = b->layout.output_bytes;
        if (!n48_nv12_valid(&src)) goto poison;
    } else if (b->small_bos || !(b->out_mask & N48V_OPENED_OUT_CPU)) {
        event(b, "DECODE-out-contract", N48_ERROR, reply.flags);
        goto poison;
    } else if (b->view) { b->view = NULL; b->in = NULL; }
    if (!n48_nv12_copy(dst, &src)) goto poison;
    }
    picture_hash(b, dst, surf && !staged && (reply.flags & N48V_FLAG_SURFACE));
    b->t_call = t1 - t0;
    b->t_copy = now_ns() - t1;
    b->kernel_us = reply.elapsed_us;
    b->wait_us = reply.wait_us;
    n48_hevc_commit(b->hevc);
    result->fence = d.fence; result->slot = p->slot; result->missing = missing; result->poc = p->poc;
    rc = N48_OK;
    goto done;
poison:
    b->dead = 1;
cancel:
    n48_hevc_cancel(b->hevc);
done:
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}

int n48_bridge_start_vp9(struct n48_bridge *b, uint32_t width, uint32_t height, int ten) {
    if (!b) return N48_ARGUMENT;
    if (atomic_flag_test_and_set(&b->busy)) return N48_BUSY;
    bridge_lock_owner(b, 0);
    const struct n48v_create config = {N48V_VERSION, N48V_CODEC_VP9, width, height, ten ? 2u : 0u, 0, N48V_VP9_SLOTS, 0};
    int rc = N48_OK;
    if (b->dead) rc = N48_DEAD;
    else if (!n48_create_valid(&config)) rc = N48_UNSUPPORTED;
    else {
        reconcile_probe_lease(b, &config);
        if (b->dead) rc = N48_DEAD;
        else if (!b->session && !open_playback_session(b, &config, &rc)) b->dead = 1;
    }
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}

int n48_bridge_probe(struct n48_bridge *b, const struct n48v_create *config) {
    if (!b || !config) return N48_ARGUMENT;
    if (atomic_flag_test_and_set(&b->busy)) return N48_BUSY;
    bridge_lock_owner(b, 0);
    int rc = N48_OK;
    if (b->dead) {
        rc = N48_DEAD;
    } else if (!n48_create_valid(config)) {
        rc = N48_UNSUPPORTED;
    } else {
        int parked_valid = 0;
        int need_drop = 0;
        uint64_t eff_ttl = 0;
        pthread_mutex_lock(&g_probe_mu);
        eff_ttl = probe_effective_ttl_ns(b->probe_ttl_ns);
        if (b->lease_state == N48_LEASE_PARKED) {
            const uint64_t now = probe_now_ns_locked(b);
            if (now >= b->probe_deadline_ns || memcmp(&b->config, config, sizeof *config) != 0 || eff_ttl == 0) {
                probe_list_unlink_locked(b);
                b->probe_origin_ns = 0;
                b->probe_deadline_ns = 0;
                b->lease_state = N48_LEASE_NONE;
                need_drop = 1;
            } else {
                /* Repeat probe for same unexpired config: reuse parked lease WITHOUT extending probe_deadline_ns
                 * (hard residency cap remains probe_origin_ns + min(ttl_ns, N48_PROBE_LEASE_MAX_NS)). */
                parked_valid = 1;
            }
        }
        pthread_mutex_unlock(&g_probe_mu);

        if (need_drop) drop_session_io_only(b);

        if (b->dead) {
            rc = N48_DEAD;
        } else if (parked_valid || b->session) {
            rc = N48_OK;
        } else if (!open_or_fail_session(b, config, &rc)) {
            event(b, "probe", rc, b->last_reason);
        } else if (eff_ttl == 0) {
            /* Zero TTL requested: immediately release after confirming creation. */
            drop_session(b);
            if (b->dead) rc = N48_ERROR;
        } else {
            pthread_mutex_lock(&g_probe_mu);
            const uint64_t origin = probe_now_ns_locked(b);
            b->probe_origin_ns = origin;
            b->probe_deadline_ns = probe_add_clamp_ns(origin, eff_ttl);
            b->lease_state = N48_LEASE_PARKED;
            probe_list_add_locked(b);
            if (!reaper_ensure_started_locked()) {
                probe_list_unlink_locked(b);
                b->probe_origin_ns = 0;
                b->probe_deadline_ns = 0;
                b->lease_state = N48_LEASE_NONE;
                pthread_mutex_unlock(&g_probe_mu);
                drop_session_io_only(b);
                if (b->dead) rc = N48_ERROR;
            } else {
                pthread_cond_signal(&g_probe_cv);
                pthread_mutex_unlock(&g_probe_mu);
            }
        }
    }
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}

uint32_t n48_bridge_out_mask(const struct n48_bridge *cb) {
    if (!cb) return 0;
    struct n48_bridge *b = (struct n48_bridge *)cb;
    bridge_lock_owner(b, 0);
    const uint32_t v = b->out_mask;
    bridge_unlock_owner(b);
    return v;
}
uint32_t n48_bridge_last_reason(const struct n48_bridge *cb) {
    if (!cb) return 0;
    struct n48_bridge *b = (struct n48_bridge *)cb;
    bridge_lock_owner(b, 0);
    const uint32_t v = b->last_reason;
    bridge_unlock_owner(b);
    return v;
}
enum n48_lease_state n48_bridge_lease_state(const struct n48_bridge *cb) {
    if (!cb) return N48_LEASE_NONE;
    pthread_mutex_lock(&g_probe_mu);
    const enum n48_lease_state st = cb->lease_state;
    pthread_mutex_unlock(&g_probe_mu);
    return st;
}
unsigned n48_bridge_poll_expired_leases(void) {
    return reap_expired_probes(NULL);
}
int n48_bridge_has_probe_lease(const struct n48_bridge *cb) {
    if (!cb) return 0;
    struct n48_bridge *b = (struct n48_bridge *)cb;
    for (;;) {
        pthread_mutex_lock(&g_probe_mu);
        while (b->lease_state == N48_LEASE_REAPING) {
            pthread_cond_wait(&g_probe_drain_cv, &g_probe_mu);
        }
        if (b->lease_state != N48_LEASE_PARKED) {
            pthread_mutex_unlock(&g_probe_mu);
            return 0;
        }
        const uint64_t now = probe_now_ns_locked(b);
        if (now < b->probe_deadline_ns) {
            pthread_mutex_unlock(&g_probe_mu);
            return 1;
        }
        if (b->owner_busy > 0) {
            pthread_mutex_unlock(&g_probe_mu);
            return 0;
        }
        probe_list_unlink_locked(b);
        b->lease_state = N48_LEASE_REAPING;
        b->probe_origin_ns = 0;
        b->probe_deadline_ns = 0;
        g_reaping_count++;
        pthread_mutex_unlock(&g_probe_mu);
        reap_finish_victim(b);
        return 0;
    }
}
void n48_bridge_set_probe_clock(struct n48_bridge *b, uint64_t (*clock_ns)(void *), void *opaque, uint64_t ttl_ns) {
    if (!b) return;
    bridge_lock_owner(b, 0);
    int need_drop = 0;
    pthread_mutex_lock(&g_probe_mu);
    b->probe_clock = clock_ns;
    b->probe_clock_opaque = opaque;
    b->probe_ttl_ns = ttl_ns;
    if (b->lease_state == N48_LEASE_PARKED) {
        const uint64_t eff_ttl = probe_effective_ttl_ns(ttl_ns);
        if (eff_ttl == 0) {
            probe_list_unlink_locked(b);
            b->probe_origin_ns = 0;
            b->probe_deadline_ns = 0;
            b->lease_state = N48_LEASE_NONE;
            need_drop = 1;
        } else {
            const uint64_t cap = probe_add_clamp_ns(b->probe_origin_ns, eff_ttl);
            if (cap < b->probe_deadline_ns) b->probe_deadline_ns = cap;
            pthread_cond_signal(&g_probe_cv);
        }
    }
    pthread_mutex_unlock(&g_probe_mu);
    if (need_drop) drop_session_io_only(b);
    bridge_unlock_owner(b);
}
void n48_bridge_invalidate_view(struct n48_bridge *b) {
    if (!b) return;
    bridge_lock_owner(b, 0);
    b->view = NULL;
    b->in = NULL;
    bridge_unlock_owner(b);
}

int n48_bridge_free(struct n48_bridge *b) {
    if (!b) return N48_OK;
    bridge_lock_owner(b, 1 /* for_close: drains any in-flight REAPING, unlinks, marks CLOSED */);
    int ok = 1;
    if (b->session) {
        struct n48v_reply reply;
        ok = service(b, N48V_DESTROY, NULL, 0, b->session, &reply);
        b->session = 0;
    }
    /* vcn_service.h: no caller BO is retained after the synchronous call;
     * uncertain internal firmware resources are the kernel's responsibility. */
    if (!free_bo(b, &b->output)) ok = 0;
    if (!free_bo(b, &b->input)) ok = 0;
    if (b->connection) {
        int rc = b->io.close(b->io.opaque, b->connection);
        if (rc) { event(b, "close", rc, UINT32_MAX); ok = 0; }
        b->connection = 0;
    }
    n48_h264_free(b->parser);
    n48_vp9_free(b->vp9);
    n48_hevc_free(b->hevc);
    n48_av1_free(b->av1);
    /* kernel 0.1.170: after DESTROY and close the kernel has dropped the session's cached surfaces (a page it still had to keep wired
     * stays wired by the kernel's own descriptor; unmapping here never frees a page the decoder can reach) */
    if (b->stage) munmap(b->stage, b->stage_bytes);
    pthread_mutex_unlock(&b->lease_mu);
    pthread_mutex_destroy(&b->lease_mu);
    free(b);
    reaper_on_bridge_freed();
    return ok ? N48_OK : N48_ERROR;
}

/* Reviewer (16 Nov): the AVD driver injects parsed parameter sets. */
struct n48_h264 *n48_bridge_parser(struct n48_bridge *b) { return b ? b->parser : NULL; }
void n48_bridge_timing(const struct n48_bridge *cb, uint64_t *call_ns, uint64_t *copy_ns, uint64_t *kernel_us) {
    if (!cb) { *call_ns = *copy_ns = *kernel_us = 0; return; }
    struct n48_bridge *b = (struct n48_bridge *)cb;
    bridge_lock_owner(b, 0);
    *call_ns = b->t_call; *copy_ns = b->t_copy; *kernel_us = b->kernel_us;
    bridge_unlock_owner(b);
}

/* Reviewer (16 Nov, card run m1): the kernel hands out a limited number of native sessions. Connect when the decoder
 * is CREATED, so that "no session left / service off" becomes a creation failure (VideoToolbox then uses its software
 * decoder) instead of failed pictures later. */
uint64_t n48_bridge_wait_us(const struct n48_bridge *cb) {
    if (!cb) return 0;
    struct n48_bridge *b = (struct n48_bridge *)cb;
    bridge_lock_owner(b, 0);
    const uint64_t v = b->wait_us;
    bridge_unlock_owner(b);
    return v;
} /* last picture: time the firmware took */
int n48_bridge_connect(struct n48_bridge *b) {
    if (!b) return N48_ARGUMENT;
    if (atomic_flag_test_and_set(&b->busy)) return N48_BUSY;
    bridge_lock_owner(b, 0);
    int rc = N48_OK;
    if (!b->connection && !connect_service(b)) {
        if (b->connection) b->io.close(b->io.opaque, b->connection);
        b->connection = 0;
        rc = N48_ERROR;
    }
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}

/* ---------------------------------------------------------------- AV1 (kernel 0.1.91+, N48V_CODEC_AV1) */
/* Releases session and both BOs while keeping the connection open; lease_state is managed by caller. */
static void drop_session_io_only(struct n48_bridge *b) {
    if (b->session) {
        struct n48v_reply gone;
        if (!service(b, N48V_DESTROY, NULL, 0, b->session, &gone)) b->dead = 1;
        b->session = 0;
    }
    if (!free_bo(b, &b->output) || !free_bo(b, &b->input)) b->dead = 1;
    memset(&b->config, 0, sizeof b->config);
    memset(&b->layout, 0, sizeof b->layout);
    b->view = NULL; b->in = NULL; b->small_bos = 0; b->huge = 0; b->out_mask = 0;
    b->surface_ok = 0; b->surface_any = 0; b->surface_mode = 0;
}
static int av1_session(struct n48_bridge *b, uint32_t width, uint32_t height, int ten) {
    const struct n48v_create config = {N48V_VERSION, N48V_CODEC_AV1, width, height, ten ? 2u : 0u, 0, N48V_AV1_SLOTS, 0};
    if (!n48_create_valid(&config)) return N48_UNSUPPORTED;
    if (!b->connection && !connect_service(b)) {
        if (b->connection) b->io.close(b->io.opaque, b->connection);
        b->connection = 0;
        return N48_ERROR;
    }
    if (!(b->service_flags & N48V_FLAG_AV1)) { event(b, "AV1: the kernel has no AV1", N48_UNSUPPORTED, UINT32_MAX); return N48_UNSUPPORTED; }
    /* A refused CREATE (no session left in view slots 0..3: Resources) is a refusal of the decoder, not a broken bridge. */
    if (!create_session(b, &config)) { drop_session(b); return b->dead ? N48_ERROR : N48_UNSUPPORTED; }
    const uint32_t need = N48V_FLAG_SYSTEM_INPUT | N48V_FLAG_AV1;
    if ((b->layout.flags & need) != need || !b->in || !b->view) {
        event(b, "AV1: session without the writable view", N48_UNSUPPORTED, b->layout.reason);
        drop_session(b);
        return b->dead ? N48_ERROR : N48_UNSUPPORTED;
    }
    bridge_set_lease_state(b, N48_LEASE_ACTIVE_PLAYBACK);
    return N48_OK;
}

int n48_bridge_start_av1(struct n48_bridge *b, uint32_t width, uint32_t height, int ten) {
    if (!b) return N48_ARGUMENT;
    if (atomic_flag_test_and_set(&b->busy)) return N48_BUSY;
    bridge_lock_owner(b, 0);
    const struct n48v_create cfg = {N48V_VERSION, N48V_CODEC_AV1, width, height, ten ? 2u : 0u, 0, N48V_AV1_SLOTS, 0};
    int rc = N48_OK;
    if (b->dead) rc = N48_DEAD;
    else if (!b->av1 && !(b->av1 = n48_av1_new())) rc = N48_ERROR;
    else {
        reconcile_probe_lease(b, &cfg);
        if (b->dead) rc = N48_DEAD;
        else if (b->session) {
            const uint32_t need = N48V_FLAG_SYSTEM_INPUT | N48V_FLAG_AV1;
            if (b->config.codec != N48V_CODEC_AV1 || b->config.width != width || b->config.height != height ||
                b->config.profile != (ten ? 2u : 0u)) {
                rc = N48_UNSUPPORTED;
            } else if ((b->layout.flags & need) != need || !b->in || !b->view) {
                drop_session(b);
                rc = b->dead ? N48_DEAD : av1_session(b, width, height, ten);
            }
        } else {
            rc = av1_session(b, width, height, ten);
        }
    }
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}

struct n48_av1 *n48_bridge_av1(struct n48_bridge *b) {
    if (b && !b->av1) b->av1 = n48_av1_new();
    return b ? b->av1 : NULL;
}

struct n48_vp9 *n48_bridge_vp9(struct n48_bridge *b) {
    if (b && !b->vp9) b->vp9 = n48_vp9_new();
    return b ? b->vp9 : NULL;
}

int n48_bridge_av1_config(struct n48_bridge *b, const uint8_t *av1c, size_t bytes) {
    if (!b || !av1c) return N48_AV1_BAD;
    if (atomic_flag_test_and_set(&b->busy)) return N48_AV1_BAD;
    bridge_lock_owner(b, 0);
    int rc = N48_AV1_BAD;
    if (b->av1 || (b->av1 = n48_av1_new())) rc = n48_av1_config(b->av1, av1c, bytes);
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}

int n48_bridge_av1_next(struct n48_bridge *b, const uint8_t *tu, size_t bytes, size_t *pos, struct n48_av1_info *info) {
    if (!b || !info) return N48_AV1_BAD;
    if (atomic_flag_test_and_set(&b->busy)) { memset(info, 0, sizeof *info); info->why = "busy"; return N48_AV1_BAD; }
    bridge_lock_owner(b, 0);
    int kind = N48_AV1_BAD;
    if (b->av1_pending) { n48_av1_cancel(b->av1); b->av1_pending = 0; } /* a DECODE that was never submitted */
    if (!b->av1 && !(b->av1 = n48_av1_new())) { memset(info, 0, sizeof *info); info->why = "out of memory"; goto done; }
    kind = n48_av1_next(b->av1, tu, bytes, pos, info);
    if (kind == N48_AV1_SHOW) n48_av1_commit(b->av1);
    else if (kind == N48_AV1_DECODE) {
        const uint32_t ten = info->bit_depth > 8 ? 2u : 0u;
        const struct n48v_create want = {N48V_VERSION, N48V_CODEC_AV1, info->width, info->height, ten, 0, N48V_AV1_SLOTS, 0};
        reconcile_probe_lease(b, &want);
        /* the session is fixed: every frame has its size and bit depth (none yet: made at the first frame) */
        if (b->session && (b->config.codec != N48V_CODEC_AV1 || info->width != b->config.width ||
                           info->height != b->config.height || ten != b->config.profile)) {
            n48_av1_cancel(b->av1);
            info->why = "frame size or bit depth is not the session's";
            kind = N48_AV1_UNSUPPORTED;
        } else b->av1_pending = 1;
    }
done:
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return kind;
}

int n48_bridge_decode_av1(struct n48_bridge *b, const struct n48_nv12_view *dst, struct n48_av1_result *result) {
    if (result) memset(result, 0, sizeof *result);
    if (!b || !result) return N48_ARGUMENT;
    if (atomic_flag_test_and_set(&b->busy)) return N48_BUSY;
    bridge_lock_owner(b, 0);
    int rc = N48_ERROR;
    if (!b->av1_pending || !b->av1) { rc = N48_ARGUMENT; goto done; }
    b->av1_pending = 0;
    if (b->dead) { rc = N48_DEAD; goto cancel; }
    const struct n48v_decode *req = n48_av1_request(b->av1);
    const struct n48v_av1 *pic = (const struct n48v_av1 *)(const void *)&req->pic;
    const rvcn_dec_message_av1_t *msg = n48_av1_message(b->av1);
    const uint32_t width = msg->width, height = msg->height, ten = msg->bit_depth_luma_minus8 ? 1u : 0u;
    const uint32_t sample = ten ? 2u : 1u;
    if (!n48_nv12_valid(dst) || width * sample != dst->width || height != dst->height) { rc = N48_ARGUMENT; goto cancel; }
    const struct n48v_create av1_cfg = {N48V_VERSION, N48V_CODEC_AV1, width, height, ten ? 2u : 0u, 0, N48V_AV1_SLOTS, 0};
    reconcile_probe_lease(b, &av1_cfg);
    if (b->dead) { rc = N48_DEAD; goto cancel; }
    if (!b->session) {
        rc = av1_session(b, width, height, (int)ten);
        if (rc != N48_OK) { if (rc == N48_ERROR) b->dead = 1; goto cancel; }
        rc = N48_ERROR;
    }
    int av1_rebuilt = 0;
    if (!b->view || !b->in) {
        const struct n48_av1_hdr *hdr = n48_av1_header(b->av1);
        if (msg->frame_type == 0 && hdr && hdr->refresh_frame_flags == 0xff) {
            drop_session(b);
            if (b->dead) { rc = N48_DEAD; goto cancel; }
            rc = av1_session(b, width, height, (int)ten);
            if (rc != N48_OK) { if (rc == N48_ERROR) b->dead = 1; goto cancel; }
            rc = N48_ERROR;
            av1_rebuilt = 1;
        } else {
            event(b, "DECODE-av1-no-view", N48_ERROR, b->out_mask);
            rc = N48_ERROR;
            goto cancel;
        }
    }
    size_t tiles = 0;
    const uint8_t *tile_data = n48_av1_tiles(b->av1, &tiles);
    /* Mesa hands the firmware a bitstream size aligned to 128; the padding is zero */
    const size_t padded = (tiles + 127u) & ~(size_t)127u;
    if (!tiles || padded > N48V_AV1_SIDE_OFFSET) { rc = N48_UNSUPPORTED; goto cancel; }
    struct n48v_decode d = *req;
    rvcn_dec_message_av1_t msg_copy = *msg;
    if (av1_rebuilt) {
        struct n48v_av1 *dp = (struct n48v_av1 *)(void *)&d.pic;
        for (int i = 0; i < 8; i++) {
            dp->ref_slot[i] = N48V_AV1_NONE;
            dp->ref_fence[i] = 0;
            msg_copy.ref_frame_map[i] = N48V_AV1_NONE;
        }
    }
    d.handle = b->session;
    d.bitstream_bo = b->input.handle;
    d.output_bo = b->output.handle;
    d.output_pitch = b->layout.pitch;
    d.output_chroma_offset = b->layout.chroma_offset;
    d.bitstream_offset = 0;
    d.bitstream_bytes = (uint32_t)padded;
    d.reserved = N48V_OUT_SYSTEM | N48V_IN_SYSTEM;
    const int surf = surface_target(b, dst, height, sample, &d);
    if (!surf && !(b->out_mask & N48V_OPENED_OUT_SYS)) {
        event(b, "DECODE-direct-unavailable", N48_ERROR, b->out_mask);
        rc = N48_UNSUPPORTED;
        goto cancel;
    }
    struct n48_nv12_view src = {(uint8_t *)(uintptr_t)b->view, b->layout.output_bytes, 0, b->layout.chroma_offset, b->layout.pitch,
        b->layout.pitch, width * sample, height};
    if (!n48_nv12_valid(&src)) { rc = N48_ARGUMENT; goto cancel; }
    memcpy(b->in, tile_data, tiles);
    memset(b->in + tiles, 0, padded - tiles);
    memcpy(b->in + N48V_AV1_SIDE_OFFSET, &msg_copy, N48V_AV1_MSG_BYTES);
    memcpy(b->in + N48V_AV1_SIDE_OFFSET + N48V_AV1_FG_OFFSET, n48_av1_segfg(b->av1), N48V_AV1_FG_BYTES);
    struct n48v_reply reply;
    const uint64_t t0 = now_ns();
    if (!service(b, N48V_DECODE, &d, sizeof d, 0, &reply)) goto poison;
    const uint64_t t1 = now_ns();
    if (reply.handle != b->session || reply.fence != d.fence || (reply.flags & 4)) {
        event(b, "DECODE-fence", N48_ERROR, reply.reason);
        goto poison;
    }
    surface_count(b, surf, (reply.flags & N48V_FLAG_SURFACE) != 0);
    if (!(surf && (reply.flags & N48V_FLAG_SURFACE))) {
        if (!(reply.flags & N48V_FLAG_SYSTEM_OUTPUT)) goto poison; /* an AV1 session always has the view */
        if (!n48_nv12_copy(dst, &src)) goto poison;
    }
    picture_hash(b, dst, surf && (reply.flags & N48V_FLAG_SURFACE));
    b->t_call = t1 - t0;
    b->t_copy = now_ns() - t1;
    b->kernel_us = reply.elapsed_us;
    b->wait_us = reply.wait_us;
    n48_av1_commit(b->av1);
    result->decoded = 1;
    result->fence = d.fence;
    result->slot = pic->slot;
    result->width = width;
    result->height = height;
    result->show = (msg->frame_header_flags & RDECODE_FRAME_HDR_INFO_AV1_SHOW_FRAME_MASK) != 0;
    result->key = msg->frame_type == 0;
    result->grain = msg->film_grain.apply_grain;
    rc = N48_OK;
    goto done;
poison:
    b->dead = 1; /* the firmware may have seen the frame: never resubmit, never advance the references */
cancel:
    n48_av1_cancel(b->av1);
done:
    bridge_unlock_owner(b);
    atomic_flag_clear(&b->busy);
    return rc;
}
