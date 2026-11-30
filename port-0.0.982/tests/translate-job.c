// jobtest.c: runs the bundle's real translation job (n48_xlate.h, Metal 144) on bitcode files with a given translator library, into a
// fresh cache directory, and reports for each: the job's code, whether the installed module is flattened, its size.
//   jobtest <libn48xlate.dylib> <cache dir> <file.bc>...
#include <CommonCrypto/CommonDigest.h>
#include "n48_spvcheck.h"
#include "n48_xlate.h"
#include <sys/stat.h>
int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage\n"); return 2; }
    static n48x_real real; n48x_deps deps; char err[512]; err[0] = 0; memset(&deps, 0, sizeof deps);
    if (n48x_real_open(&real, &deps, N48X_GPUC_BASE, NULL, argv[1], err, sizeof err) != 0) { printf("open: %s\n", err); return 1; }
    printf("reader %s; simplified reader %s\n", real.rd.path, deps.air_to_text_simplified ? "available" : "NOT available");
    mkdir(argv[2], 0700);
    for (int i = 3; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb"); if (!f) { printf("%s: cannot read\n", argv[i]); continue; }
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); uint8_t *air = malloc((size_t)n); fread(air, 1, (size_t)n, f); fclose(f);
        unsigned char dg[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(air, (CC_LONG)n, dg); char sha[65]; for (int k = 0; k < 32; k++) snprintf(sha + 2 * k, 3, "%02x", dg[k]);
        const char *base = strrchr(argv[i], '/'); base = base ? base + 1 : argv[i];
        err[0] = 0; const int rc = n48x_translate_job(&deps, argv[2], sha, "kernel_main", air, (size_t)n, err, sizeof err);
        char path[1024]; snprintf(path, sizeof path, "%s/%s.spv", argv[2], sha); long sl = -1; int flat = -1;
        FILE *s = fopen(path, "rb"); if (s) { fseek(s, 0, SEEK_END); sl = ftell(s); fseek(s, 0, SEEK_SET); uint8_t *sp = malloc((size_t)sl); fread(sp, 1, (size_t)sl, s); fclose(s); flat = n48x_spv_flattened(sp, (size_t)sl); free(sp); }
        printf("%-34.34s rc %d spv %ld bytes flattened %d %s\n", base, rc, sl, flat, err);
        free(air);
    }
    return 0;
}
