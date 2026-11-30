// canon-hash.c: the Position hash (n48_spvcanon.h) of many SPIR-V files; file names come on stdin, one per line.
//   cc -O1 -Wall -Wextra -I ../../metal-build/src -o /tmp/canon-hash canon-hash.c && ls dir/*.spv | /tmp/canon-hash
// One line per module: <file> <R = rewritten | U = unchanged> <sums> <dots> <hash x y z w>. Equal hashes = the same position up to the order of additions.
#include <stdio.h>
#include <string.h>
#include "n48_spvcanon.h"
int main(void) {
    char p[2048];
    while (fgets(p, sizeof p, stdin)) {
        p[strcspn(p, "\n")] = 0; FILE *f = fopen(p, "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); uint32_t *w = malloc((size_t)n + 4); if (fread(w, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(w); continue; } fclose(f);
        size_t ow = 0; unsigned cnt[2] = { 0, 0 }; uint64_t h[4] = { 0, 0, 0, 0 };
        uint32_t *o = n48_spv_canon_position(w, (size_t)n / 4, &ow, cnt, h);
        const char *b = strrchr(p, '/'); b = b ? b + 1 : p;
        printf("%.16s %c %u %u %016llx %016llx %016llx %016llx\n", b, o ? 'R' : 'U', cnt[0], cnt[1], (unsigned long long)h[0], (unsigned long long)h[1], (unsigned long long)h[2], (unsigned long long)h[3]);
        free(o); free(w);
    }
    return 0;
}
