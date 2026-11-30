#pragma once
#include "avd_recovered.h"

/* VT63 partial checkpoint: ONLY the checked CreateDriver failure boundary is
 * exposed. No successful driver, context, codec capability or pool exists. */
int n48_creation_probe_publish(struct n48_avd_api **out, struct n48_avd_caps *caps);
int n48_creation_probe_destroy(struct n48_avd_api *api);

