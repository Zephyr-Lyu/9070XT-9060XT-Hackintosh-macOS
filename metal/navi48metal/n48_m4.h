/* Metal 51: pure opt-in policy and SDK counter layout; no GPU or OS dependencies. */
#ifndef N48_M4_H
#define N48_M4_H
#include <stdint.h>

/* Metal 51: one latched decision; WindowServer is excluded regardless of the switch. */
enum n48m4_status {
    N48M4_ENABLED = 0,
    N48M4_WINDOWSERVER,
    N48M4_DISABLED,
    N48M4_OLD_OS
};
static inline enum n48m4_status n48m4_policy(int file_present, int windowserver, int os_available) {
    if (windowserver) return N48M4_WINDOWSERVER;
    if (!file_present) return N48M4_DISABLED;
    if (!os_available) return N48M4_OLD_OS;
    return N48M4_ENABLED;
}
static inline const char *n48m4_status_reason(enum n48m4_status status) {
    switch (status) {
        case N48M4_ENABLED: return "enabled";
        case N48M4_WINDOWSERVER: return "Metal 4 is excluded in WindowServer";
        case N48M4_DISABLED: return "Metal 4 is disabled (no root-owned switch: /private/tmp/n48m-metal4 or /Library/GPUBundles/Navi48Metal.metal4-on)";
        case N48M4_OLD_OS: return "Metal 4 requires macOS 26 or later";
        default: return "invalid Metal 4 gate state";
    }
}
/* Metal 51: MTL4Counters.h: Invalid=0, Timestamp=1; timestamp entry is one uint64_t.
 * This reports only the resolved data layout; it does not advertise counter heap support. */
static inline uint64_t n48m4_counter_entry_size(long type) {
    return type == 1 ? sizeof(uint64_t) : 0;
}
#endif
