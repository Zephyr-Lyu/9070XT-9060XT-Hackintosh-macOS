// Metal 247: a display surface SMALLER than the plane (n48_m6x.h n48x_down_ok / n48x_dp_scaled_ok). cc -O1 -Wall -Wextra -Werror -o /tmp/t test-down247.c
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "n48_m6x.h"
static int bad = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
int main(void) {
    // exactly as before: larger than the plane
    CHECK(n48x_dp_scaled_ok(3840, 2160, 5120, 2880, 5120 * 4) && n48x_dp_scaled_ok(3840, 2160, 7680, 4320, 7680 * 4) && !n48x_dp_scaled_ok(3840, 2160, 7688, 4324, 7688 * 4));
    CHECK(!n48x_dp_scaled_ok(3840, 2160, 3840, 2160, 3840 * 4) && !n48x_dp_scaled_ok(3840, 2160, 5120, 2880, 5120 * 4 + 64) && !n48x_dp_scaled_ok(0, 0, 5120, 2880, 5120 * 4));
    // a 4K-class plane takes nothing smaller (its lower "looks like" sizes are HiDPI drawings)
    CHECK(!n48x_dp_scaled_ok(3840, 2160, 1920, 1080, 1920 * 4) && !n48x_dp_scaled_ok(3840, 2160, 2560, 1440, 2560 * 4) && !n48x_dp_scaled_ok(5120, 2880, 2560, 1440, 2560 * 4));
    // the sizes RDNA4FB 0.0.47 lists on a 2560 x 1440 and on a 1920 x 1080 panel
    const uint32_t a[][2] = { {2048, 1152}, {1920, 1080}, {1600, 900}, {1280, 720} };
    for (unsigned i = 0; i < 4; i++) CHECK(n48x_dp_scaled_ok(2560, 1440, a[i][0], a[i][1], a[i][0] * 4));
    CHECK(n48x_dp_scaled_ok(1920, 1080, 1600, 900, 6400) && n48x_dp_scaled_ok(1920, 1080, 1280, 720, 5120));
    CHECK(n48x_dp_scaled_ok(1920, 1200, 1680, 1050, 6720) && n48x_dp_scaled_ok(3440, 1440, 2580, 1080, 10320) && n48x_dp_scaled_ok(2560, 1080, 1920, 810, 7680));
    // not: another aspect, a padded row, below the classifier's floor, below a third, the plane itself
    CHECK(!n48x_dp_scaled_ok(2560, 1440, 1920, 1200, 7680) && !n48x_dp_scaled_ok(2560, 1440, 1920, 1080, 7684) && !n48x_dp_scaled_ok(2560, 1440, 1920, 1080, 8192));
    CHECK(!n48x_dp_scaled_ok(1920, 1080, 1024, 576, 4096) && !n48x_dp_scaled_ok(3440, 1440, 1024, 428, 4096) && !n48x_dp_scaled_ok(2560, 1440, 2560, 1440, 10240));
    CHECK(!n48x_down_ok(3840, 2160, 1920, 1080) && n48x_down_ok(2560, 1440, 1280, 720) && !n48x_down_ok(2560, 1440, 1282, 721));
    // the classify mask: the DP bit for such a surface (scale on), nothing with the switch off
    CHECK((n48x_classify_mask_s(1, 2560, 1440, 10240, 1u, 1920, 1080, 7680) & 1u) == 1u && (n48x_classify_mask_s(0, 2560, 1440, 10240, 1u, 1920, 1080, 7680) & 1u) == 0u);
    CHECK((n48x_classify_mask_s(1, 3840, 2160, 15360, 1u, 1920, 1080, 7680) & 1u) == 0u);
    printf("metal 247 down sizes: %d checks, %d failed\n", checks, bad);
    return bad != 0;
}
