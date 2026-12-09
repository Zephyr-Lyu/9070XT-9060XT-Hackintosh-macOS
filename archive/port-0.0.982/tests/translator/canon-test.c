// canon-test.c: runs the Position canonicaliser of Metal 174 (n48_spvcanon.h) on SPIR-V files.
//   cc -O1 -Wall -Wextra -I ../../metal-build/src -o /tmp/canon-test canon-test.c && /tmp/canon-test in.spv out.spv [in2.spv out2.spv ...]
// Prints, per module, how many sums / dot products were rewritten and the position's per-component hash (equal hashes in two modules = the
// same position expression up to the order of additions; after the rewrite both run the same operations in the same order).
#include <stdio.h>
#include "n48_spvcanon.h"
int main(int argc, char **argv) {
    int bad = 0;
    for (int a = 1; a + 1 < argc; a += 2) {
        FILE *f = fopen(argv[a], "rb"); if (!f) { printf("%s: cannot open\n", argv[a]); bad++; continue; }
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); uint32_t *w = malloc((size_t)n); if (fread(w, 1, (size_t)n, f) != (size_t)n) { fclose(f); bad++; continue; } fclose(f);
        size_t ow = 0; unsigned cnt[2] = { 0, 0 }; uint64_t h[4] = { 0, 0, 0, 0 };
        uint32_t *o = n48_spv_canon_position(w, (size_t)n / 4, &ow, cnt, h);
        if (!o) { printf("%s: unchanged (hash %016llx %016llx %016llx %016llx)\n", argv[a], (unsigned long long)h[0], (unsigned long long)h[1], (unsigned long long)h[2], (unsigned long long)h[3]); free(w); continue; }
        FILE *g = fopen(argv[a + 1], "wb"); fwrite(o, 4, ow, g); fclose(g);
        printf("%s: %u sums, %u dot products rewritten, %ld -> %zu words, hash %016llx %016llx %016llx %016llx\n", argv[a], cnt[0], cnt[1], n / 4, ow,
               (unsigned long long)h[0], (unsigned long long)h[1], (unsigned long long)h[2], (unsigned long long)h[3]);
        free(o); free(w);
    }
    return bad ? 1 : 0;
}
