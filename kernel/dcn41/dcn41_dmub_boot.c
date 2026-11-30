/* roadmap-4k160 D0: see dcn41_dmub_boot.h. Register numbers are ABSOLUTE dwords:
 * DCN BASE_IDX 2 (0x34c0) + dcn_4_1_0_offset.h, cross-checked by tests/regs_test against the AMD register DB. */
#include "dcn41_dmub_boot.h"

#define R_CNTL 0x36b6u
#define R_CNTL2 0x36c0u
#define R_MMHUBBUB_SOFT_RESET 0x3801u
#define R_GPINT_DATAIN1 0x36b8u
#define R_SCRATCH0 0x36a3u
#define R_SCRATCH7 0x36aau
#define R_SCRATCH14 0x36b1u
#define R_SCRATCH15 0x36b2u
#define R_INBOX1_BASE 0x3694u
#define R_INBOX1_SIZE 0x3695u
#define R_INBOX1_WPTR 0x3696u
#define R_INBOX1_RPTR 0x3697u
#define R_OUTBOX0_BASE 0x3698u
#define R_OUTBOX0_SIZE 0x3699u
#define R_OUTBOX0_WPTR 0x369au
#define R_OUTBOX0_RPTR 0x369bu
#define R_OUTBOX1_BASE 0x369cu
#define R_OUTBOX1_SIZE 0x369du
#define R_OUTBOX1_WPTR 0x369eu
#define R_OUTBOX1_RPTR 0x369fu
#define R_HOST_INTERRUPT_CSR 0x36e2u
#define R_REGION5_OFFSET 0x3658u
#define R_REGION5_OFFSET_HIGH 0x3659u
#define R_REGION6_OFFSET 0x365au
#define R_REGION6_OFFSET_HIGH 0x365bu
#define R_REGION5_TOP 0x3662u
#define R_REGION6_TOP 0x3663u
/* CW3..CW6: OFFSET, OFFSET_HIGH, BASE_ADDRESS, TOP_ADDRESS */
static const uint32_t kCw[4][4] = {
    {0x367bu, 0x367cu, 0x3668u, 0x3670u}, {0x367du, 0x367eu, 0x3669u, 0x3671u},
    {0x367fu, 0x3680u, 0x366au, 0x3672u}, {0x3681u, 0x3682u, 0x366bu, 0x3673u}};

/* fields */
#define CNTL_ENABLE (1u << 16)
#define CNTL_TRACEPORT_EN (1u << 19)
#define CNTL_PWAIT_MODE_STATUS (1u << 20)
#define CNTL2_SOFT_RESET (1u << 0)
#define DMUIF_SOFT_RESET (1u << 8)
#define CSR_INBOX0_RSP_INT_EN (1u << 0)
#define CSR_OUTBOX0_RDY_INT_EN (1u << 1)
#define TOP_MASK 0x1fffffffu
#define TOP_ENABLE 0x80000000u
#define BOOT_SKIP_PHY_ACCESS (1u << 3)
#define BOOT_SKIP_PHY_INIT_PANEL_SEQUENCE (1u << 5)
#define BOOT_Z10_DISABLE (1u << 6)
#define STATUS_DAL_FW (1u << 0)
#define STATUS_MAILBOX_RDY (1u << 1)

/* Linux dmub_srv.c / dmub_cmd.h constants */
#define PSP_HEADER_BYTES 0x100u
#define PSP_FOOTER_BYTES 0x100u
#define FW_META_MAGIC 0x444D5542u
#define FW_META_SIZE 64u
#define STACK_SIZE (128u * 1024u)
#define CONTEXT_SIZE (512u * 1024u)
#define RB_SIZE (64u * 128u)
#define MAILBOX_SIZE (2u * RB_SIZE)
#define SCRATCH_MEM_SIZE 1024u
#define HEADER_SHARED_STATE_SIZE 1280u
#define FW_STATE_SIZE_DEFAULT (64u * 1024u)
#define TRACE_BUFFER_SIZE_DEFAULT (64u * 1024u)
#define CW3_BASE 0x63000000u
#define CW4_BASE 0x64000000u
#define CW5_BASE 0x65000000u
#define CW6_BASE 0x66000000u
#define REGION5_BASE 0xA0000000u
#define TRACE_ENTRY_OFFSET 16u
#define GPINT_STOP_FW 2u
#define GPINT_STOP_FW_RESPONSE 0xDEADDEADu

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1u) / a * a; }

int dcn41_dmub_fw_parse(const uint8_t *bin, size_t size, struct dcn41_dmub_fw *o)
{
    uint32_t total, hdr, ver, arr, inst, bss, i;
    if (!bin || !o) return DCN41_DMUB_BOOT_E_ARG;
    for (i = 0; i < sizeof(*o); ++i) ((uint8_t *)o)[i] = 0;
    if (size < 40u) return DCN41_DMUB_BOOT_E_HEADER;
    total = le32(bin); hdr = le32(bin + 4); ver = le32(bin + 8);
    arr = le32(bin + 24); inst = le32(bin + 32); bss = le32(bin + 36);
    /* common_firmware_header: version 1.0, IP 4.0 (DCN 4.0.1 file) */
    if ((ver & 0xffffu) != 1u || (ver >> 16) != 0u || le32(bin + 12) != 0x00000004u) return DCN41_DMUB_BOOT_E_HEADER;
    if (total != size || hdr < 40u || arr < hdr || arr > size) return DCN41_DMUB_BOOT_E_SIZE;
    if (inst <= PSP_HEADER_BYTES + PSP_FOOTER_BYTES + FW_META_SIZE || (uint64_t)arr + inst + bss > size)
        return DCN41_DMUB_BOOT_E_SIZE;
    o->psp_image = bin + arr; o->psp_image_size = inst;
    o->inst_payload = bin + arr + PSP_HEADER_BYTES; o->inst_payload_size = inst - PSP_HEADER_BYTES - PSP_FOOTER_BYTES;
    o->bss_data = bss ? bin + arr + inst : NULL; o->bss_size = bss;
    o->ucode_version = le32(bin + 16);
    /* Linux dmub_get_fw_meta_info: legacy region in bss, otherwise end of inst payload, 0..15 byte padding */
    {
        const uint8_t *blob = bss ? o->bss_data : o->inst_payload;
        uint32_t n = bss ? bss : o->inst_payload_size;
        const uint8_t *m = NULL;
        if (bss) { if (n >= FW_META_SIZE + 0x24u && le32(blob + n - 0x24u - FW_META_SIZE) == FW_META_MAGIC) m = blob + n - 0x24u - FW_META_SIZE; }
        else for (i = 0; i < 16u && !m; ++i)
            if (n >= FW_META_SIZE + i && le32(blob + n - i - FW_META_SIZE) == FW_META_MAGIC) m = blob + n - i - FW_META_SIZE;
        if (!m) return DCN41_DMUB_BOOT_E_META;
        o->meta_fw_region_size = le32(m + 4); o->meta_trace_buffer_size = le32(m + 8);
        o->meta_fw_version = le32(m + 12); o->meta_dal_fw = m[16]; o->meta_shared_state_size = le32(m + 20);
        if (o->meta_dal_fw != 1u) return DCN41_DMUB_BOOT_E_NOT_DAL;
        if (!o->meta_fw_region_size || !o->meta_trace_buffer_size || o->meta_trace_buffer_size <= 64u ||
            o->meta_fw_region_size > (16u << 20) || o->meta_trace_buffer_size > (16u << 20) ||
            o->meta_shared_state_size > (1u << 20)) return DCN41_DMUB_BOOT_E_META;
    }
    return DCN41_DMUB_BOOT_OK;
}

int dcn41_dmub_layout_calc(const struct dcn41_dmub_fw *fw, uint32_t vbios_size, struct dcn41_dmub_layout *o)
{
    uint32_t sizes[DCN41_DMUB_WIN_COUNT], top = 0, i;
    if (!fw || !o || !fw->inst_payload_size) return DCN41_DMUB_BOOT_E_ARG;
    if (!vbios_size || vbios_size > (16u << 20)) return DCN41_DMUB_BOOT_E_LAYOUT;
    sizes[DCN41_DMUB_WIN_INST] = fw->inst_payload_size;
    sizes[DCN41_DMUB_WIN_STACK] = STACK_SIZE + CONTEXT_SIZE;
    sizes[DCN41_DMUB_WIN_BSS] = fw->bss_size;
    sizes[DCN41_DMUB_WIN_VBIOS] = vbios_size;
    sizes[DCN41_DMUB_WIN_MAILBOX] = MAILBOX_SIZE;
    sizes[DCN41_DMUB_WIN_TRACE] = fw->meta_trace_buffer_size ? fw->meta_trace_buffer_size : TRACE_BUFFER_SIZE_DEFAULT;
    sizes[DCN41_DMUB_WIN_FW_STATE] = fw->meta_fw_region_size ? fw->meta_fw_region_size : FW_STATE_SIZE_DEFAULT;
    sizes[DCN41_DMUB_WIN_SCRATCH] = SCRATCH_MEM_SIZE;
    sizes[DCN41_DMUB_WIN_SHARED] = fw->meta_shared_state_size > HEADER_SHARED_STATE_SIZE ? fw->meta_shared_state_size : HEADER_SHARED_STATE_SIZE;
    for (i = 0; i < DCN41_DMUB_WIN_COUNT; ++i) {
        o->win[i].base = align_up(top, 256u);
        o->win[i].top = o->win[i].base + align_up(sizes[i], 64u);
        top = o->win[i].top;
    }
    o->fb_size = align_up(top, 4096u);
    return DCN41_DMUB_BOOT_OK;
}

struct run { const struct dcn41_dmub_io *io; struct dcn41_dmub_boot_report *rep; bool ok; };
static bool rd(struct run *r, uint32_t a, uint32_t *v)
{
    if (!r->ok) return false;
    if (!r->io->read(r->io->ctx, a, v)) { r->ok = false; r->rep->err = DCN41_DMUB_BOOT_E_IO; return false; }
    r->rep->reads++; return true;
}
static bool wr(struct run *r, uint32_t a, uint32_t v)
{
    if (!r->ok) return false;
    if (!r->io->write(r->io->ctx, a, v)) { r->ok = false; r->rep->err = DCN41_DMUB_BOOT_E_IO; return false; }
    r->rep->writes++; return true;
}
static bool rmw(struct run *r, uint32_t a, uint32_t mask, uint32_t bits)
{
    uint32_t v; return rd(r, a, &v) && wr(r, a, (v & ~mask) | (bits & mask));
}
static bool step(struct run *r, unsigned s)
{
    if (!r->ok) return false;
    r->rep->step = s;
    if (r->io->guard && !r->io->guard(r->io->ctx)) { r->ok = false; r->rep->err = DCN41_DMUB_BOOT_E_GUARD; return false; }
    return true;
}

/* Linux dmub_dcn401_reset: STOP_FW via GPINT, wait 0xDEADDEAD in SCRATCH7, then PWAIT; ONE shared 1 s budget. */
static bool reset(struct run *r, unsigned idx, uint32_t timeout_us)
{
    uint32_t cntl, cntl2, v, i = 0;
    if (!rd(r, R_CNTL, &cntl) || !rd(r, R_CNTL2, &cntl2)) return false;
    r->rep->was_running[idx] = (cntl & CNTL_ENABLE) && !(cntl2 & CNTL2_SOFT_RESET);
    if (r->rep->was_running[idx]) {
        if (!wr(r, R_GPINT_DATAIN1, (1u << 28) | (GPINT_STOP_FW << 16))) return false;
        for (; i < timeout_us; i++) {
            if (!rd(r, R_SCRATCH7, &v)) return false;
            if (v == GPINT_STOP_FW_RESPONSE) break;
            r->io->udelay(r->io->ctx, 1);
        }
        for (; i < timeout_us; i++) {
            if (!rd(r, R_CNTL, &v)) return false;
            if (v & CNTL_PWAIT_MODE_STATUS) break;
            r->io->udelay(r->io->ctx, 1);
        }
        r->rep->stop_polls[idx] = i;
        /* Linux only BREAK_TO_DEBUGGER()s on timeout and continues; we stop before touching anything else. */
        if (i >= timeout_us) { r->ok = false; r->rep->err = DCN41_DMUB_BOOT_E_STOP_TIMEOUT; return false; }
    }
    return wr(r, R_INBOX1_RPTR, 0) && wr(r, R_INBOX1_WPTR, 0) && wr(r, R_OUTBOX1_RPTR, 0) &&
           wr(r, R_OUTBOX1_WPTR, 0) && wr(r, R_OUTBOX0_RPTR, 0) && wr(r, R_OUTBOX0_WPTR, 0) &&
           wr(r, R_SCRATCH0, 0) && wr(r, R_GPINT_DATAIN1, 0);
}

static bool window(struct run *r, const uint32_t regs[4], uint64_t off, uint32_t base, uint32_t top)
{
    return wr(r, regs[0], (uint32_t)off) && wr(r, regs[1], (uint32_t)(off >> 32)) && wr(r, regs[2], base) &&
           wr(r, regs[3], (top & TOP_MASK) | TOP_ENABLE);
}

int dcn41_dmub_boot_run(const struct dcn41_dmub_io *io, const struct dcn41_dmub_fw *fw,
                        const struct dcn41_dmub_layout *l, const struct dcn41_dmub_boot_params *p,
                        struct dcn41_dmub_boot_report *rep)
{
    struct run r;
    uint32_t i, v, size[DCN41_DMUB_WIN_COUNT];
    uint64_t gpu[DCN41_DMUB_WIN_COUNT];
    if (!rep) return DCN41_DMUB_BOOT_E_ARG;
    for (i = 0; i < sizeof(*rep); ++i) ((uint8_t *)rep)[i] = 0;
    if (!io || !io->read || !io->write || !io->udelay || !fw || !l || !p || !p->fb_gpu_base ||
        (p->fb_gpu_base & 0xfffu) || !p->vbios || !p->vbios_size || !p->stop_timeout_us || !p->autoload_timeout_us)
        return (int)(rep->err = DCN41_DMUB_BOOT_E_ARG);
    if (l->win[DCN41_DMUB_WIN_VBIOS].top - l->win[DCN41_DMUB_WIN_VBIOS].base < p->vbios_size)
        return (int)(rep->err = DCN41_DMUB_BOOT_E_LAYOUT);
    for (i = 0; i < DCN41_DMUB_WIN_COUNT; ++i) {
        if (l->win[i].top < l->win[i].base || l->win[i].top > l->fb_size) return (int)(rep->err = DCN41_DMUB_BOOT_E_LAYOUT);
        size[i] = l->win[i].top - l->win[i].base; gpu[i] = p->fb_gpu_base + l->win[i].base;
    }
    r.io = io; r.rep = rep; r.ok = true;

    /* 1. dm_dmub_hw_init memory preparation: bss (none for this file), VBIOS, zeroed mailbox/trace/state/shared. */
    if (!step(&r, 1)) return (int)rep->err;
    if (io->mem_copy && io->mem_zero) {
        if ((fw->bss_size && !io->mem_copy(io->ctx, l->win[DCN41_DMUB_WIN_BSS].base, fw->bss_data, fw->bss_size)) ||
            !io->mem_copy(io->ctx, l->win[DCN41_DMUB_WIN_VBIOS].base, p->vbios, p->vbios_size) ||
            !io->mem_zero(io->ctx, l->win[DCN41_DMUB_WIN_MAILBOX].base, size[DCN41_DMUB_WIN_MAILBOX]) ||
            !io->mem_zero(io->ctx, l->win[DCN41_DMUB_WIN_TRACE].base, size[DCN41_DMUB_WIN_TRACE]) ||
            !io->mem_zero(io->ctx, l->win[DCN41_DMUB_WIN_FW_STATE].base, size[DCN41_DMUB_WIN_FW_STATE]) ||
            !io->mem_zero(io->ctx, l->win[DCN41_DMUB_WIN_SHARED].base, size[DCN41_DMUB_WIN_SHARED]))
            return (int)(rep->err = DCN41_DMUB_BOOT_E_MEMORY);
    }
    /* 2. dmub_srv_hw_reset, then 3. the reset at the top of dmub_srv_hw_init (Linux runs both). */
    if (!step(&r, 2) || !reset(&r, 0, p->stop_timeout_us)) return (int)rep->err;
    if (!step(&r, 3) || !reset(&r, 1, p->stop_timeout_us)) return (int)rep->err;
    /* 4. dmub_dcn401_setup_windows: CW3 VBIOS, CW4 mailbox, CW5 trace (+REGION5), CW6 fw state, REGION6 shared. */
    if (!step(&r, 4) ||
        !window(&r, kCw[0], gpu[DCN41_DMUB_WIN_VBIOS], CW3_BASE, CW3_BASE + size[DCN41_DMUB_WIN_VBIOS]) ||
        !window(&r, kCw[1], gpu[DCN41_DMUB_WIN_MAILBOX], CW4_BASE, CW4_BASE + size[DCN41_DMUB_WIN_MAILBOX]) ||
        !window(&r, kCw[2], gpu[DCN41_DMUB_WIN_TRACE], CW5_BASE, CW5_BASE + size[DCN41_DMUB_WIN_TRACE]) ||
        !wr(&r, R_REGION5_OFFSET, (uint32_t)gpu[DCN41_DMUB_WIN_TRACE]) ||
        !wr(&r, R_REGION5_OFFSET_HIGH, (uint32_t)(gpu[DCN41_DMUB_WIN_TRACE] >> 32)) ||
        !wr(&r, R_REGION5_TOP, ((size[DCN41_DMUB_WIN_TRACE] - 1u) & TOP_MASK) | TOP_ENABLE) ||
        !window(&r, kCw[3], gpu[DCN41_DMUB_WIN_FW_STATE], CW6_BASE, CW6_BASE + size[DCN41_DMUB_WIN_FW_STATE]) ||
        !wr(&r, R_REGION6_OFFSET, (uint32_t)gpu[DCN41_DMUB_WIN_SHARED]) ||
        !wr(&r, R_REGION6_OFFSET_HIGH, (uint32_t)(gpu[DCN41_DMUB_WIN_SHARED] >> 32)) ||
        !wr(&r, R_REGION6_TOP, ((size[DCN41_DMUB_WIN_SHARED] - 1u) & TOP_MASK) | TOP_ENABLE))
        return (int)rep->err;
    /* 5. outbox0 (trace ring), inbox1, outbox1 */
    if (!step(&r, 5) ||
        !wr(&r, R_OUTBOX0_BASE, REGION5_BASE + TRACE_ENTRY_OFFSET) ||
        !wr(&r, R_OUTBOX0_SIZE, size[DCN41_DMUB_WIN_TRACE] - TRACE_ENTRY_OFFSET) ||
        !wr(&r, R_INBOX1_BASE, CW4_BASE) || !wr(&r, R_INBOX1_SIZE, RB_SIZE) ||
        !wr(&r, R_OUTBOX1_BASE, CW4_BASE + RB_SIZE) || !wr(&r, R_OUTBOX1_SIZE, RB_SIZE))
        return (int)rep->err;
    /* 6. HOST_INTERRUPT_CSR: inbox0 response + outbox0 ready interrupt enables */
    if (!step(&r, 6) || !rmw(&r, R_HOST_INTERRUPT_CSR, CSR_INBOX0_RSP_INT_EN, CSR_INBOX0_RSP_INT_EN) ||
        !rmw(&r, R_HOST_INTERRUPT_CSR, CSR_OUTBOX0_RDY_INT_EN, CSR_OUTBOX0_RDY_INT_EN))
        return (int)rep->err;
    /* 7. boot options (SCRATCH14), then skip_dmub_panel_power_sequence read-modify-write */
    if (!step(&r, 7) ||
        !wr(&r, R_SCRATCH14, (p->disable_z10 ? BOOT_Z10_DISABLE : 0u) | (p->disallow_phy_access ? BOOT_SKIP_PHY_ACCESS : 0u)) ||
        !rmw(&r, R_SCRATCH14, BOOT_SKIP_PHY_INIT_PANEL_SEQUENCE, p->skip_panel_power_sequence ? BOOT_SKIP_PHY_INIT_PANEL_SEQUENCE : 0u))
        return (int)rep->err;
    /* 8. dmub_dcn401_reset_release */
    if (!step(&r, 8) || !rmw(&r, R_MMHUBBUB_SOFT_RESET, DMUIF_SOFT_RESET, 0) ||
        !wr(&r, R_SCRATCH15, p->psp_version & 0x001100FFu) ||
        !rmw(&r, R_CNTL, CNTL_ENABLE | CNTL_TRACEPORT_EN, CNTL_ENABLE | CNTL_TRACEPORT_EN) ||
        !rmw(&r, R_CNTL2, CNTL2_SOFT_RESET, 0))
        return (int)rep->err;
    /* 9. dmub_srv_wait_for_auto_load: dal_fw && mailbox_rdy, 100 us steps (DCN401 has no hw-powered-up hook) */
    if (!step(&r, 9)) return (int)rep->err;
    for (i = 0; i <= p->autoload_timeout_us; i += 100u) {
        if (!rd(&r, R_SCRATCH0, &v)) return (int)rep->err;
        rep->autoload_polls++; rep->scratch0_final = v;
        if ((v & STATUS_DAL_FW) && (v & STATUS_MAILBOX_RDY)) { rep->step = 10; return (int)(rep->err = DCN41_DMUB_BOOT_OK); }
        io->udelay(io->ctx, 100);
    }
    return (int)(rep->err = DCN41_DMUB_BOOT_E_AUTOLOAD_TIMEOUT);
}
