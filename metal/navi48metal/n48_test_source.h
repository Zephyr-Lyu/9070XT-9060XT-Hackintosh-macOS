/* n48_test_source.h - the bundle's Objective-C source as one text, for the host tests that pin how the glue is wired.
 * The bundle is built from several files (see SOURCES); a pin looks for its text in all of them:
 * every file of SOURCES in that order, then Navi48Internal.h and the topic headers it includes
 * (#include "Navi48Internal<Topic>.h", in that order), so that a search for a function finds its
 * definition, not its declaration. Returns a malloc'ed string, NULL on error. */
#ifndef N48_TEST_SOURCE_H
#define N48_TEST_SOURCE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *n48_test_append(char *all, size_t *len, const char *dir, const char *name) {
    char p[1024]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "rb"); if (!f) { free(all); return NULL; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = realloc(all, *len + (size_t)n + 2); if (!b) { fclose(f); free(all); return NULL; }
    if (fread(b + *len, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f); *len += (size_t)n; b[(*len)++] = '\n'; b[*len] = 0;
    return b;
}

static char *n48_bundle_source(const char *dir) {
    size_t len = 0; char *all = calloc(1, 1); if (!all) return NULL;
    char p[1024], line[256]; snprintf(p, sizeof p, "%s/SOURCES", dir);
    FILE *l = fopen(p, "r"); if (!l) { free(all); return NULL; }
    while (all && fgets(line, sizeof line, l)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] && line[0] != '#') all = n48_test_append(all, &len, dir, line);
    }
    fclose(l);
    // last: a pin finds a definition before its declaration
    if (!all || !(all = n48_test_append(all, &len, dir, "Navi48Internal.h"))) return NULL;
    snprintf(p, sizeof p, "%s/Navi48Internal.h", dir);
    FILE *h = fopen(p, "r"); if (!h) { free(all); return NULL; }
    while (all && fgets(line, sizeof line, h)) {
        char name[128];
        if (sscanf(line, "#include \"%127[^\"]\"", name) == 1 && !strncmp(name, "Navi48Internal", 14)) all = n48_test_append(all, &len, dir, name);
    }
    fclose(h);
    return all;
}
#endif
