/* SPDX-License-Identifier: MIT
 * Exported entry points. Without the switch file the bundle refuses creation
 * (the card-proven fallback). Switch text "create" = record run without
 * decoding, "decode" = real decode through the kernel VCN service. */
#include "n48avd.h"
#include "record.h"
#include <unistd.h>

__attribute__((visibility("default")))
int AVD_CreateAVDAccelerator(struct n48_avd_api **out, const struct n48_avd_create *args,
                             struct n48_avd_caps *caps) {
    enum n48_record_mode mode = n48_record_mode();
    const int dev = mode == N48_RECORD_CREATE || mode == N48_RECORD_DECODE;
#ifdef N48_DEFAULT_ON
    /* Installed build: hardware decode unless the off switch exists; the switch file only adds the call log. */
    const int refuse = access("/private/tmp/n48va-off", F_OK) == 0;
#else
    const int refuse = !dev;
#endif
    if (refuse) {
        if (out) *out = NULL;
        return -1;
    }
    n48avd_verbose(dev);
    n48t("AVD_CreateAVDAccelerator out=%p args=%p caps=%p mode=%d", (void *)out, (void *)args, (void *)caps, mode);
    n48b("Create.args", (uintptr_t)args, sizeof *args);
    if (args) n48b("Create.service", (uintptr_t)args->services, 4);
    if (!out || !args || !caps) return -1;
    return n48avd_publish(out, caps, mode != N48_RECORD_CREATE);
}

__attribute__((visibility("default")))
int AVD_DestroyAVDAccelerator(struct n48_avd_api *api) {
    return n48avd_destroy(api);
}
