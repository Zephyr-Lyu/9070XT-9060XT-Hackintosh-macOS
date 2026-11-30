/* VT63 partial checkpoint: explicit 'create' may reach CreateDriver, which
 * always fails. Other modes retain the card-proven level (a) refusal. */
#include "avd_recovered.h"
#include "creation_probe.h"
#include "record.h"
#include <os/log.h>
#include <pthread.h>

static os_log_t logger;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void init_log(void) { logger = os_log_create("com.navi48.va", "abi-gate"); }

__attribute__((visibility("default")))
int AVD_CreateAVDAccelerator(struct n48_avd_api **out,
                           const struct n48_avd_create *args, struct n48_avd_caps *caps) {
    struct n48_record call;
    const uintptr_t words[] = {(uintptr_t)out, (uintptr_t)args, (uintptr_t)caps};
    n48_record_begin(&call, "AVD_CreateAVDAccelerator", words, 3);
    n48_record_dump(&call, "out_before", (uintptr_t)out, sizeof *out, NULL);
    struct n48_avd_create copy = {0};
    int have_args = n48_record_dump(&call, "create", (uintptr_t)args, sizeof copy, &copy);
    n48_record_dump(&call, "caps_before", (uintptr_t)caps, sizeof *caps, NULL);
    const char *note = "creation_refused_stage1a";
    uint32_t service_word = 0;
    int have_service = 0;
    if (have_args && copy.accelerator_index < 32 &&
        (copy.accelerator_mask & (UINT32_C(1) << copy.accelerator_index))) {
        uintptr_t base = (uintptr_t)copy.services;
        size_t offset = sizeof(uint32_t) * copy.accelerator_index;
        if (base && offset <= UINTPTR_MAX - base)
            have_service = n48_record_dump(&call, "service_selected", base + offset, sizeof(uint32_t), &service_word);
        else note = "services_address_invalid";
    } else if (have_args) note = "services_index_or_mask_invalid";
    /* Only the selected four-byte service entry is a proved read. The mask
     * is not evidence of the allocated array length. Never dump 32 entries. */
    struct n48_avd_api *zero = NULL;
    int cleared = out && n48_vm_write((uintptr_t)out, &zero, sizeof zero);
    if (n48_record_mode() == N48_RECORD_CREATE && cleared && have_service && service_word &&
        copy.accelerator_index == 0 && copy.accelerator_mask == UINT32_MAX &&
        !copy.unknown04 && !copy.unknown14 && !copy.unknown18 && !copy.unknown20) {
        int result = n48_creation_probe_publish(out, caps);
        n48_record_note(&call, result ? "probe_publish_failed" : "probe_stops_at_CreateDriver");
        n48_record_end(&call, result, result ? "out_cleared" : "probe_table_created");
        return result;
    }
    n48_record_note(&call, note);
    n48_record_end(&call, -1, !out ? "null_out" : cleared ? "out_cleared" : "out_unwritable");
    pthread_once(&once, init_log);
    os_log_error(logger, "VT63 checkpoint: AVD decode ABI incomplete; hardware unavailable (-1)");
    return -1; /* This exact creation refusal was exercised on card by gvatry2. */
}

__attribute__((visibility("default")))
int AVD_DestroyAVDAccelerator(struct n48_avd_api *api) {
    struct n48_record call;
    const uintptr_t words[] = {(uintptr_t)api};
    n48_record_begin(&call, "AVD_DestroyAVDAccelerator", words, 1);
    n48_record_dump(&call, "api", (uintptr_t)api, sizeof *api, NULL);
    int result = n48_creation_probe_destroy(api);
    n48_record_note(&call, result ? "unknown_accelerator" : "immutable_probe_released");
    n48_record_end(&call, result, "unchanged");
    return result;
}
