#ifndef DCN41_DMUB_BOOT_H
#define DCN41_DMUB_BOOT_H
/* roadmap-4k160 D0: DAL DMCUB firmware bring-up for DCN 4.0.1 (Navi48), modelled on Linux v6.16
 * dm_dmub_hw_init -> dmub_srv_hw_reset -> dmub_srv_hw_init (dmub_dcn401 hw funcs) -> wait_for_auto_load,
 * PSP-load flavour (the signed instruction image is placed by PSP LOAD_IP_FW type 51 beforehand; this
 * module never programs CW0/CW1 and never back-door loads).
 * Freestanding C: no allocation, no OS calls. All register access is ABSOLUTE dword addresses through io.
 * Every wait is bounded; the first failure is final (no retry). */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { DCN41_DMUB_WIN_INST=0, DCN41_DMUB_WIN_STACK, DCN41_DMUB_WIN_BSS, DCN41_DMUB_WIN_VBIOS,
       DCN41_DMUB_WIN_MAILBOX, DCN41_DMUB_WIN_TRACE, DCN41_DMUB_WIN_FW_STATE, DCN41_DMUB_WIN_SCRATCH,
       DCN41_DMUB_WIN_SHARED, DCN41_DMUB_WIN_COUNT };

enum dcn41_dmub_boot_err {
    DCN41_DMUB_BOOT_OK=0, DCN41_DMUB_BOOT_E_ARG, DCN41_DMUB_BOOT_E_HEADER, DCN41_DMUB_BOOT_E_SIZE,
    DCN41_DMUB_BOOT_E_META, DCN41_DMUB_BOOT_E_NOT_DAL, DCN41_DMUB_BOOT_E_LAYOUT, DCN41_DMUB_BOOT_E_GUARD,
    DCN41_DMUB_BOOT_E_IO, DCN41_DMUB_BOOT_E_STOP_TIMEOUT, DCN41_DMUB_BOOT_E_AUTOLOAD_TIMEOUT,
    DCN41_DMUB_BOOT_E_MEMORY
};

/* Parsed dcn_4_0_1_dmcub.bin (dmcub_firmware_header_v1_0). */
struct dcn41_dmub_fw {
    const uint8_t *psp_image;      /* inst_const incl. 256-byte PSP header and footer: what PSP gets */
    uint32_t psp_image_size;
    const uint8_t *inst_payload;   /* inst_const without PSP header/footer (Linux fw_inst_const) */
    uint32_t inst_payload_size;
    const uint8_t *bss_data; uint32_t bss_size;
    uint32_t ucode_version;
    /* dmub_fw_meta_info */
    uint32_t meta_fw_region_size, meta_trace_buffer_size, meta_fw_version, meta_shared_state_size;
    uint8_t meta_dal_fw;
};

struct dcn41_dmub_window { uint32_t base, top; };   /* byte offsets inside the FB allocation */
struct dcn41_dmub_layout {
    struct dcn41_dmub_window win[DCN41_DMUB_WIN_COUNT];
    uint32_t fb_size;                                 /* bytes, 4 KiB aligned */
};

struct dcn41_dmub_io {
    void *ctx;
    bool (*read)(void *ctx, uint32_t addr, uint32_t *value);
    bool (*write)(void *ctx, uint32_t addr, uint32_t value);
    void (*udelay)(void *ctx, uint32_t us);
    bool (*guard)(void *ctx);                          /* owner/time guard, checked between steps */
    /* FB memory preparation (CPU view of the allocation). May be NULL in register-only tests. */
    bool (*mem_copy)(void *ctx, uint32_t offset, const void *src, uint32_t size);
    bool (*mem_zero)(void *ctx, uint32_t offset, uint32_t size);
};

struct dcn41_dmub_boot_params {
    uint64_t fb_gpu_base;          /* MC address of the FB allocation (dmub_fb.gpu_addr of window 0's region) */
    const uint8_t *vbios; uint32_t vbios_size;
    uint32_t psp_version;          /* Linux: dmcu->psp_version; DCN401 has no DMCU -> 0 */
    bool disable_z10, disallow_phy_access, skip_panel_power_sequence;   /* Linux DCN401 defaults: all false */
    uint32_t stop_timeout_us;      /* Linux 1 s */
    uint32_t autoload_timeout_us;  /* Linux 100 ms */
};

struct dcn41_dmub_boot_report {
    enum dcn41_dmub_boot_err err;
    unsigned step;                 /* last step reached */
    uint32_t writes, reads;
    uint32_t stop_polls[2], autoload_polls;
    uint32_t scratch0_final;
    bool was_running[2];
};

/* Pure: header, sizes, PSP framing and the embedded firmware meta (dal_fw must be 1). */
int dcn41_dmub_fw_parse(const uint8_t *bin, size_t size, struct dcn41_dmub_fw *out);
/* Pure: Linux dmub_srv_calc_region_info for an all-FB window set. */
int dcn41_dmub_layout_calc(const struct dcn41_dmub_fw *fw, uint32_t vbios_size, struct dcn41_dmub_layout *out);
/* Hardware: memory prep + reset (x2, as Linux) + windows + mailboxes + boot options + release + auto-load wait. */
int dcn41_dmub_boot_run(const struct dcn41_dmub_io *io, const struct dcn41_dmub_fw *fw,
                        const struct dcn41_dmub_layout *layout, const struct dcn41_dmub_boot_params *p,
                        struct dcn41_dmub_boot_report *rep);

#ifdef __cplusplus
}
#endif
#endif
