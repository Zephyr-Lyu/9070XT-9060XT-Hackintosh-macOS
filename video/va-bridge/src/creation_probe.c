/* VT63: advance the recorder to CreateDriver, then stop. This is intentionally
 * NOT the requested H.264 creation chain. See VT63_REPORT.md for the missing
 * capability/abort-path proofs. There are no native-service dependencies. */
#include "creation_probe.h"
#include "record.h"
#include <string.h>

/* AMD 0x7ffb10b01492..014a8, external root is object+8. Empty counts ensure
 * enumeration cannot select ANY codec/function. Process-lifetime immutable
 * storage also covers shallow outer-caps copies made by GVA. */
static const struct n48_avd_capability_root empty_root;

static int create_driver(void **out, const struct n48_avd_driver_create *args) {
    struct n48_record r;
    uintptr_t words[] = {(uintptr_t)out, (uintptr_t)args};
    n48_record_begin(&r, "CreateDriver", words, 2);
    n48_record_dump(&r, "driver_out_before", (uintptr_t)out, sizeof *out, NULL);
    struct n48_avd_driver_create copy = {0};
    int readable = n48_record_dump(&r, "driver_create", (uintptr_t)args, sizeof copy, &copy);
    if (readable)
        n48_record_dump(&r, "accelerator_table", (uintptr_t)copy.accelerator,
                        sizeof(struct n48_avd_api), NULL);
    void *zero = NULL;
    int cleared = n48_vm_write((uintptr_t)out, &zero, sizeof zero);
    n48_record_note(&r, "stop_before_successful_driver");
    n48_record_end(&r, 1, cleared ? "driver_out_cleared" : "driver_out_unwritable");
    /* GVA 0x598c66..598c70 -> 598c72 cleanup; NULL driver skips +0x10.
     * Also 0x598dbb..598de0 for the enumerated-accelerator path. */
    return 1;
}

/* These slots are diagnostic guards, NOT working/fallback-safe implementations.
 * Every known caller is stopped before it can reach them: CreateDriver always
 * fails and the capability list is empty. In particular, do NOT remove that
 * stop or publish a codec without implementing the ignored-return outputs.
 * Dump only the proved list shell, or no data for an unrecovered argument. */
static int guard(const char *name, const uintptr_t *words, unsigned count, size_t shell) {
    struct n48_record r;
    n48_record_begin(&r, name, words, count);
    if (shell) n48_record_dump(&r, "argument_shell", words[1], shell, NULL);
    n48_record_note(&r, "unexpected_after_driver_stop");
    n48_record_end(&r, 5, "unchanged_unreachable_slot");
    return 5;
}
#define GUARD2(fn, name, shell) \
    static int fn(void *driver, void *arg) { \
        uintptr_t words[] = {(uintptr_t)driver, (uintptr_t)arg}; \
        return guard(name, words, 2, shell); \
    }
GUARD2(create_contexts, "CreateContexts", 16)
GUARD2(delete_contexts, "DeleteContexts", 16)
GUARD2(get_bitstream_info, "GetBitstreamBufferInfo", 0)
GUARD2(allocate_bitstream, "AllocateBitstreamBufferPool", 0)
GUARD2(get_pixel_info, "GetPixelBufferInfo", 0)
GUARD2(allocate_pixel, "AllocatePixelBufferPool", 0)
GUARD2(query_status, "QueryAVDCommandStatus", 16)
GUARD2(set_context, "SetContextParameter", 16)
GUARD2(get_context, "GetContextParameter", 16)
GUARD2(set_driver, "SetDriverParameter", 16)
GUARD2(get_driver, "GetDriverParameter", 16)
#undef GUARD2
static int delete_driver(void *driver) {
    uintptr_t words[] = {(uintptr_t)driver};
    return guard("DeleteDriver", words, 1, 0);
}
static int free_bitstream(void *driver, uint32_t type) {
    uintptr_t words[] = {(uintptr_t)driver, type};
    return guard("FreeBitstreamBufferPool", words, 2, 0);
}
static int free_pixel(void *driver, uint32_t type) {
    uintptr_t words[] = {(uintptr_t)driver, type};
    return guard("FreePixelBufferPool", words, 2, 0);
}
static int schedule(void *driver, void *commands, void *refcons) {
    struct n48_record r;
    uintptr_t words[] = {(uintptr_t)driver, (uintptr_t)commands, (uintptr_t)refcons};
    n48_record_begin(&r, "ScheduleAVDCommands", words, 3);
    n48_record_dump(&r, "commands", (uintptr_t)commands, 16, NULL);
    n48_record_dump(&r, "refcons", (uintptr_t)refcons, 16, NULL);
    n48_record_note(&r, "unexpected_after_driver_stop");
    n48_record_end(&r, 5, "unchanged_unreachable_slot");
    return 5;
}

static const struct n48_avd_api table = {
    .create_driver = (uintptr_t)create_driver,
    .delete_driver = (uintptr_t)delete_driver,
    .create_contexts = (uintptr_t)create_contexts,
    .delete_contexts = (uintptr_t)delete_contexts,
    .get_bitstream_info = (uintptr_t)get_bitstream_info,
    .allocate_bitstream_pool = (uintptr_t)allocate_bitstream,
    .free_bitstream_pool = (uintptr_t)free_bitstream,
    .get_pixel_info = (uintptr_t)get_pixel_info,
    .allocate_pixel_pool = (uintptr_t)allocate_pixel,
    .free_pixel_pool = (uintptr_t)free_pixel,
    .schedule_commands = (uintptr_t)schedule,
    .query_status = (uintptr_t)query_status,
    .set_context_parameter = (uintptr_t)set_context,
    .get_context_parameter = (uintptr_t)get_context,
    .set_driver_parameter = (uintptr_t)set_driver,
    .get_driver_parameter = (uintptr_t)get_driver,
};

int n48_creation_probe_publish(struct n48_avd_api **out, struct n48_avd_caps *caps) {
    uintptr_t a = (uintptr_t)out, b = (uintptr_t)caps;
    if (!a || !b || a > UINTPTR_MAX - sizeof *out || b > UINTPTR_MAX - sizeof *caps ||
        (a < b + sizeof *caps && b < a + sizeof *out)) return -1;
    struct n48_avd_caps result = {0};
    result.renderer_id = UINT32_C(0x01020002);
    result.capability_object = (void *)&empty_root;
    /* AMD writes 1 at +0x10, but no semantic reader was established in this
     * prefix. Leave this and every unproved numeric field zero in the probe. */
    memcpy(result.driver_name, "Navi48VADriver", sizeof "Navi48VADriver");
    if (!n48_vm_write((uintptr_t)caps, &result, sizeof result)) return -1;
    struct n48_avd_api *published = (void *)&table;
    if (!n48_vm_write((uintptr_t)out, &published, sizeof published)) return -1;
    return 0;
}

int n48_creation_probe_destroy(struct n48_avd_api *api) {
    /* No driver/BO/port/allocation exists. Immutable storage is shared between
     * simultaneous captures; deleting one cannot invalidate another's caps. */
    return !api || api == &table ? 0 : -1;
}
