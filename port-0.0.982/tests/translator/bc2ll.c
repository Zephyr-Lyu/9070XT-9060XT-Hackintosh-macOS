// bc2ll.c: prints a Metal bitcode module as LLVM text with the bundle's own reader.   bc2ll <libn48xlate.dylib> <file.bc>  > file.ll
#include <CommonCrypto/CommonDigest.h>
#include "n48_spvcheck.h"
#include "n48_xlate.h"
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    static n48x_real real; n48x_deps deps; char err[512]; err[0] = 0; memset(&deps, 0, sizeof deps);
    if (n48x_real_open(&real, &deps, N48X_GPUC_BASE, NULL, argv[1], err, sizeof err) != 0) { fprintf(stderr, "open: %s\n", err); return 1; }
    FILE *f = fopen(argv[2], "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); uint8_t *air = malloc((size_t)n); fread(air, 1, (size_t)n, f); fclose(f);
    char *t = NULL; size_t l = 0;
    if (deps.air_to_text(deps.ctx, air, (size_t)n, &t, &l, err, sizeof err) != 0 || !t) { fprintf(stderr, "reader: %s\n", err); return 1; }
    fwrite(t, 1, l, stdout); return 0;
}
