/* Metal 248: an HDMI-class plane of 2400 lines is a plausible geometry (kernel 0.1.118, N48D1_MAX_H); everything else as 247. */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include "n48_m6x.h"
int main(void) {
    int bad = 0;
#define CK(x) do { if (!(x)) { bad++; printf("FAIL %s\n", #x); } } while (0)
    CK(n48x_geom_plausible(3840u, 2400u, 15360u)); CK(n48x_geom_plausible(1920u, 1200u, 7680u)); CK(n48x_geom_plausible(2560u, 1600u, 10240u));
    CK(n48x_geom_plausible(1920u, 1080u, 7680u)); CK(n48x_geom_plausible(3840u, 2160u, 15360u)); CK(n48x_geom_plausible(4096u, 2160u, 16384u));
    CK(!n48x_geom_plausible(3840u, 2408u, 15360u)); CK(!n48x_geom_plausible(3840u, 2400u, 15364u)); CK(!n48x_geom_plausible(4104u, 2400u, 16640u)); CK(!n48x_geom_plausible(1924u, 1200u, 7936u));
    CK(n48x_desc_set(N48X_INST_MONA, 3840u, 2400u, 15360u) == 1); CK(n48x_desc(N48X_INST_MONA)->w == 3840u && n48x_desc(N48X_INST_MONA)->h == 2400u);
    CK(n48x_frame_bytes(n48x_desc(N48X_INST_MONA)) == 36864000ull); CK(n48x_slot_bytes_for(15360u, 2400u) == 0x2330000ull);
    CK(n48x_desc_set(N48X_INST_MONA, 3840u, 2408u, 15360u) == -1); CK(n48x_desc(N48X_INST_MONA)->h == 2400u);
    CK(n48x_desc_set(N48X_INST_MONA, 1920u, 1080u, 7680u) == 1);
    printf("geom248: %d failed\n", bad);
    return bad ? 1 : 0;
}
