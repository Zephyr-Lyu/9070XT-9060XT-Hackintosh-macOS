#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>
#include <mach-o/dyld.h>
#include <uuid/uuid.h>
#include "n48_xlate.h"
extern bool _dyld_get_shared_cache_uuid(uuid_t);
int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        uint8_t xl[16], rd[16]; memset(rd, 0, sizeof rd);
        if (!n48x_file_uuid(argv[i], xl)) { printf("%s: no uuid\n", argv[i]); continue; }
        uuid_t cu; if (_dyld_get_shared_cache_uuid(cu)) memcpy(rd, cu, 16);
        char osv[64] = ""; size_t osn = sizeof osv; if (sysctlbyname("kern.osversion", osv, &osn, NULL, 0) != 0) osv[0] = 0;
        uint8_t ov[CC_SHA256_DIGEST_LENGTH]; n48x_override_hash(ov);
        char key[17]; n48x_key(key, xl, rd, ov, osv);
        printf("%s  %s\n", key, argv[i]);
    }
    return 0;
}
