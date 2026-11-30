/* n48_m3apps.h — roadmap-4k160 "Metal 65": the per-application Metal 3 switch.
 *
 * /private/tmp/n48m-metal3 switches Metal 3 on for every application of a boot (WindowServer excluded). Until the family answer can be
 * given, single applications that need argument buffers today (the GPU process of a Chromium browser: ANGLE's uniform-buffer argument
 * buffer aborts in Apple's own newArgumentEncoderWithBufferIndex: when our encoder is not installed) are switched on by NAME:
 * a root-owned list next to the bundle, one process name per line, '#' comments, a trailing '*' = prefix. The list is read once per
 * process, where the bundle's file is readable (a sandboxed GPU process can read /Library/GPUBundles). Pure C, tested on the host.
 */
#ifndef N48_M3APPS_H
#define N48_M3APPS_H
#include <string.h>
#define N48M3A_PATH "/Library/GPUBundles/Navi48Metal.metal3-apps.txt"
#define N48M3A_MAX_FILE 65536
/* One line of the list against a process name. Blank lines, comments, a bare "*" and an empty name match nothing. */
static inline int n48m3a_line_matches(const char *line, size_t len, const char *name) {
    while (len && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t')) len--;
    while (len && (*line == ' ' || *line == '\t')) { line++; len--; }
    if (!len || *line == '#' || !name || !*name) return 0;
    const size_t nl = strlen(name);
    if (line[len - 1] == '*') { len--; return len > 0 && nl >= len && !memcmp(line, name, len); }
    return nl == len && !memcmp(line, name, len);
}
static inline int n48m3a_text_matches(const char *text, size_t n, const char *name) {
    size_t i = 0;
    while (text && i < n) { size_t j = i; while (j < n && text[j] != '\n') j++; if (n48m3a_line_matches(text + i, j - i, name)) return 1; i = j + 1; }
    return 0;
}
/* The list is trusted only as a regular file owned by root that nobody else can write, of a sane size. */
static inline int n48m3a_file_ok(int is_regular, unsigned uid, unsigned mode, long long size) {
    return is_regular && uid == 0 && !(mode & 022u) && size > 0 && size <= N48M3A_MAX_FILE;
}
#endif
