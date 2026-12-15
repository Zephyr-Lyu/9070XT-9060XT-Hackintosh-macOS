// n48-reverify-one.c — standalone single-key quarantine-preserving shader reverify CLI.
//
// Translates one AIR bitcode input inside an isolated temporary staging directory using Apple's GPUCompiler
// libLLVM + libn48xlate.dylib + spirv-val + .meta.json schema validation. NEVER unlinks <sha>.crash or
// <sha>.retry before verification passes: only after full validation succeeds does it acquire Level-1 version
// LOCK_SH -> Level-2 <sha>.lock LOCK_EX, atomically publish a new generation (<sha>.g<gen>.{meta.json,spv} +
// <sha>.pub), and lift quarantine for that single 64-hex key.
//
// Build:
//   cc -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -pthread -I. n48-reverify-one.c -o n48-reverify-one
#define _DARWIN_C_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
#include "n48_xlate.h"

#define N48_DEFAULT_XLATE_DYLIB "/usr/local/navi48/libn48xlate.dylib"

static void usage(FILE *out, const char *prog) {
    fprintf(out,
        "Usage: %s --dir <cache-version-dir> --sha <64-hex> --air <bitcode-path> [options]\n"
        "\n"
        "Quarantine-preserving single-key shader reverify tool.\n"
        "Translates and validates one shader key in an isolated temporary staging directory.\n"
        "If translation, spirv-val, .meta.json validation, stage matching, or SIGKILL fails,\n"
        "existing <sha>.crash quarantine and any prior published generation remain untouched.\n"
        "On full pass, atomically publishes generation <gen> (<sha>.g<gen>.{meta.json,spv} +\n"
        "<sha>.pub) under version LOCK_SH -> <sha>.lock LOCK_EX and lifts quarantine.\n"
        "\n"
        "Required options:\n"
        "  --dir <path>            Target cache version directory (must exist and be owned by euid)\n"
        "  --sha <64-hex>          64 lowercase hex character shader cache key\n"
        "  --air <path>            Path to input AIR bitcode file (4 B .. 4 MiB)\n"
        "\n"
        "Optional options:\n"
        "  --name <func>           Metal function name (used for --local overrides; default: \"\")\n"
        "  --stage <stage>         Require .meta.json stage match: vertex | fragment | kernel\n"
        "  --dylib <path>          Path to libn48xlate.dylib (default: $N48X_LIB_PATH or\n"
        "                          " N48_DEFAULT_XLATE_DYLIB ")\n"
        "  --spirv-val <path>      Path to spirv-val binary (default: auto-discover /usr/local/navi48/spirv-val)\n"
        "  --reader <path>         Override libLLVM.dylib reader path (default: OS GPUCompiler.framework)\n"
        "  --sample-count <N>      Raster sample count for MSAA shaders (0..64; default: 0)\n"
        "  -h, --help              Show this help and exit 0\n"
        "\n"
        "Exit codes:\n"
        "  0  Verified, atomically published, and quarantine lifted\n"
        "  1  Reverify or validation failed (quarantine preserved)\n"
        "  2  Invalid CLI usage or unreadable input arguments\n"
        "\n"
        "Isolated scratch example (never point tests at live user caches):\n"
        "  WORK=$(mktemp -d /tmp/n48-reverify-demo.XXXXXX)\n"
        "  mkdir -p \"$WORK/1111111111111111\"\n"
        "  SHA=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"
        "  printf 'stopped automatic retries\\n' > \"$WORK/1111111111111111/$SHA.crash\"\n"
        "  %s \\\n"
        "    --dir \"$WORK/1111111111111111\" \\\n"
        "    --sha \"$SHA\" \\\n"
        "    --air /path/to/sample_kernel.air \\\n"
        "    --name test_add \\\n"
        "    --stage kernel \\\n"
        "    --dylib " N48_DEFAULT_XLATE_DYLIB " \\\n"
        "    --spirv-val /usr/local/navi48/spirv-val \\\n"
        "    --sample-count 0\n",
        prog, prog);
}

static int parse_opt_val(int argc, char **argv, int *idx, const char *name, const char **valOut) {
    const char *a = argv[*idx];
    const size_t nl = strlen(name);
    if (strcmp(a, name) == 0) {
        if (*idx + 1 >= argc) {
            fprintf(stderr, "error: option %s requires a value\n", name);
            return -1;
        }
        *valOut = argv[++(*idx)];
        return 1;
    }
    if (strncmp(a, name, nl) == 0 && a[nl] == '=') {
        *valOut = a + nl + 1;
        return 1;
    }
    return 0;
}

static int parse_sample_count(const char *s, uint32_t *out) {
    if (!s || !s[0]) return 0;
    const char *end = NULL; uint64_t v = 0;
    if (!n48x_parse_u64_dec(s, &end, &v, 1) || *end != '\0' || v > 64u) return 0;
    *out = (uint32_t)v;
    return 1;
}

static int stage_arg_valid(const char *s) {
    return !strcasecmp(s, "vertex") || !strcasecmp(s, "fragment") ||
           !strcasecmp(s, "kernel") || !strcasecmp(s, "compute");
}

int main(int argc, char **argv) {
    const char *prog = (argc > 0 && argv[0] && argv[0][0]) ? argv[0] : "n48-reverify-one";
    const char *dir = NULL;
    const char *sha = NULL;
    const char *airPath = NULL;
    const char *name = "";
    const char *stage = NULL;
    const char *dylib = getenv("N48X_LIB_PATH");
    if (!dylib || !dylib[0]) dylib = N48_DEFAULT_XLATE_DYLIB;
    const char *spirvVal = NULL;
    const char *reader = NULL;
    uint32_t sampleCount = 0;

    if (argc <= 1) {
        usage(stderr, prog);
        return 2;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(stdout, prog);
            return 0;
        }
        const char *val = NULL;
        int m = 0;
        if ((m = parse_opt_val(argc, argv, &i, "--dir", &val)) != 0) { if (m < 0) return 2; dir = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--sha", &val)) != 0) { if (m < 0) return 2; sha = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--air", &val)) != 0) { if (m < 0) return 2; airPath = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--name", &val)) != 0) { if (m < 0) return 2; name = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--stage", &val)) != 0) { if (m < 0) return 2; stage = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--dylib", &val)) != 0) { if (m < 0) return 2; dylib = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--spirv-val", &val)) != 0) { if (m < 0) return 2; spirvVal = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--reader", &val)) != 0) { if (m < 0) return 2; reader = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--sample-count", &val)) != 0) {
            if (m < 0) return 2;
            if (!parse_sample_count(val, &sampleCount)) {
                fprintf(stderr, "error: invalid --sample-count '%s' (expected 0..64)\n", val);
                return 2;
            }
            continue;
        }
        fprintf(stderr, "error: unknown option '%s' (use --help)\n", argv[i]);
        return 2;
    }

    if (!dir || !dir[0] || !sha || !sha[0] || !airPath || !airPath[0]) {
        fprintf(stderr, "error: --dir, --sha, and --air are required (use --help)\n");
        return 2;
    }
    if (!n48x_sha_ok(sha)) {
        fprintf(stderr, "error: --sha must be 64 lowercase hex characters\n");
        return 2;
    }
    if (stage && stage[0] && !stage_arg_valid(stage)) {
        fprintf(stderr, "error: invalid --stage '%s' (expected vertex|fragment|kernel)\n", stage);
        return 2;
    }

    struct stat dst;
    if (lstat(dir, &dst) != 0 || !S_ISDIR(dst.st_mode) || S_ISLNK(dst.st_mode) || dst.st_uid != geteuid()) {
        fprintf(stderr, "error: --dir '%s' is not an accessible directory owned by current user\n", dir);
        return 2;
    }

    size_t airLen = 0;
    uint8_t *air = n48x_slurp_reg(airPath, N48X_MAX_AIR, &airLen);
    if (!air || !n48x_air_size_ok(airLen)) {
        free(air);
        fprintf(stderr, "error: cannot read valid AIR bitcode from '%s' (must be 4 B .. 4 MiB)\n", airPath);
        return 2;
    }

    char err[512]; err[0] = 0;
    uint64_t pubGen = 0;
    int rc;
    if (stage && stage[0]) {
        rc = n48x_reverify_one_real_ex(dir, sha, name, stage, air, airLen, NULL, 0, sampleCount,
                                       N48X_GPUC_BASE, reader, dylib, spirvVal, &pubGen, err, sizeof err);
    } else {
        rc = n48x_reverify_one_real(dir, sha, name, air, airLen, NULL, 0, sampleCount,
                                    N48X_GPUC_BASE, reader, dylib, spirvVal, err, sizeof err);
    }
    free(air);

    char crashP[N48X_PATH_MAX];
    const int crashExists = n48x_file_path(crashP, sizeof crashP, dir, sha, N48X_EXT_CRASH) && n48x_exists(crashP);

    if (rc != N48X_OK) {
        fprintf(stderr, "FAIL sha=%s code=%d quarantine=%s reason=%s\n",
                sha, rc, crashExists ? "preserved" : "absent", err[0] ? err : "reverify failed");
        return 1;
    }

    n48x_cache_pair_t pair; char rwhy[256] = "";
    const int rrc = n48x_user_cache_read_pair_timed(dir, sha, -1, &pair, rwhy, sizeof rwhy);
    if (rrc != N48X_READ_OK) {
        fprintf(stderr, "FAIL sha=%s code=%d quarantine=%s reason=post-publish readback failed: %s\n",
                sha, rrc, crashExists ? "preserved" : "absent", rwhy[0] ? rwhy : "unreadable");
        return 1;
    }
    if (pubGen == 0) pubGen = pair.gen;
    printf("OK sha=%s gen=%llu spv=%zu meta=%zu quarantine=%s\n",
           sha, (unsigned long long)pubGen, pair.spvLen, pair.metaLen, crashExists ? "present" : "lifted");
    n48x_cache_pair_free(&pair);
    return 0;
}
