// varyings-job.c: the bundle's varyings job (Metal 149) on bitcode files, on the host.   varyings-job <libn48xlate.dylib> <file.bc>...
#include <CommonCrypto/CommonDigest.h>
#include <sys/time.h>
#include "n48_spvcheck.h"
#include "n48_xlate.h"
static double now(void) { struct timeval tv; gettimeofday(&tv, NULL); return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0; }
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    static n48x_engine eng; n48x_engine_init(&eng, NULL, NULL, NULL, argv[1], 64u << 20);
    for (int i = 2; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); uint8_t *air = malloc((size_t)n); fread(air, 1, (size_t)n, f); fclose(f);
        unsigned char dg[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(air, (CC_LONG)n, dg); char sha[65]; for (int k = 0; k < 32; k++) snprintf(sha + 2 * k, 3, "%02x", dg[k]);
        char err[256], *out = NULL; size_t ol = 0; const double t0 = now();
        const int rc = n48x_engine_run_vary(&eng, sha, air, (size_t)n, 5000, &out, &ol, err, sizeof err);
        printf("%.12s rc %d %.1f ms: %s %s\n", sha, rc, now() - t0, out ? out : "(none)", err);
        free(out); free(air);
    }
    return 0;
}
