// n48-reverify-one.c — standalone single-key quarantine-preserving shader reverify CLI.
//
// Derives the EXACT runtime cache key from the supplied AIR bitcode + --sample-count + optional linked
// dependencies (--linked-name / --linked-air) using the shared pure-C helpers in n48_xlate.h, treats --sha
// strictly as an expected assertion, and verifies the cache version directory key against the translator dylib,
// reader, override table, and OS version. If ANY key, context, or version-dir assertion fails, exits non-zero
// immediately without touching <sha>.crash, <sha>.pub, or any prior published files.
//
// Only after full key verification + isolated staging translation + spirv-val + .meta.json schema/stage validation
// succeed does it acquire Level-1 version LOCK_SH -> Level-2 <sha>.lock LOCK_EX, atomically publish a new
// generation (<sha>.g<gen>.{meta.json,spv} + <sha>.pub), and lift quarantine for that single 64-hex key.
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
        "Derives the exact runtime cache key from --air (+ --sample-count or --linked-name/--linked-air)\n"
        "and treats --sha strictly as an expected assertion. Verifies cache version directory key whenever\n"
        "--dir resides under com.navi48.xlate[-v2] or --verify-dir-key/--os-version/--expected-dir-key is given.\n"
        "Translates and validates one shader key in an isolated temporary staging directory.\n"
        "If key verification, version-dir verification, translation, spirv-val, .meta.json validation,\n"
        "stage matching, stale-generation check, or SIGKILL fails, existing <sha>.crash quarantine and\n"
        "any prior published generation remain untouched.\n"
        "On full pass, atomically publishes generation <gen> (<sha>.g<gen>.{meta.json,spv} +\n"
        "<sha>.pub) under version LOCK_SH -> <sha>.lock LOCK_EX and lifts quarantine.\n"
        "\n"
        "Required options:\n"
        "  --dir <path>              Target cache version directory (must exist and be owned by euid)\n"
        "  --sha <64-hex>            Expected 64 lowercase hex shader cache key (strictly asserted!)\n"
        "  --air <path>              Path to input AIR bitcode file (4 B .. 4 MiB)\n"
        "\n"
        "Optional options:\n"
        "  --name <func>             Metal function name (used for --local overrides; default: \"\")\n"
        "  --stage <stage>           Require .meta.json stage match: vertex | fragment | kernel\n"
        "  --dylib <path>            Path to libn48xlate.dylib (default: $N48X_LIB_PATH or\n"
        "                            " N48_DEFAULT_XLATE_DYLIB ")\n"
        "  --spirv-val <path>        Path to spirv-val binary (default: auto-discover /usr/local/navi48/spirv-val)\n"
        "  --reader <path>           Override libLLVM.dylib reader path (default: OS GPUCompiler.framework)\n"
        "  --sample-count <N>        Raster sample count for MSAA shaders (0..64; required >0 when AIR\n"
        "                            references air.get_num_samples; refused >0 for kernel/linked)\n"
        "  --linked-name <sym>       Linked dependency function name (repeatable; paired with --linked-air)\n"
        "  --linked-air <path>       Linked dependency AIR bitcode path (repeatable; paired with --linked-name)\n"
        "  --linked <sym>=<path>     Shorthand for paired --linked-name <sym> --linked-air <path>\n"
        "  --verify-dir-key          Force strict basename(--dir) == runtime cache version key check\n"
        "  --os-version <str>        Override kern.osversion for dir-key check (implies --verify-dir-key)\n"
        "  --expected-dir-key <hex>  Assert 16-hex cache version key (implies --verify-dir-key)\n"
        "  -h, --help                Show this help and exit 0\n"
        "\n"
        "Exit codes:\n"
        "  0  Key verified, translated, validated, atomically published, and quarantine lifted\n"
        "  1  Key/context/version-dir/reverify/validation failed (quarantine & prior files preserved)\n"
        "  2  Invalid CLI usage or unreadable input arguments\n"
        "\n"
        "Isolated scratch example (never point tests at live user caches):\n"
        "  WORK=$(mktemp -d /tmp/n48-reverify-demo.XXXXXX)\n"
        "  mkdir -p \"$WORK/1111111111111111\"\n"
        "  SHA=$(shasum -a 256 /path/to/sample_kernel.air | awk '{print $1}')\n"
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
    const char *osVersion = NULL;
    const char *expectedDirKey = NULL;
    int verifyDirKey = 0;
    uint32_t sampleCount = 0;
    int sampleCountExplicit = 0;

    const char *linkedNames[N48X_MAX_DEPS];
    const char *linkedPaths[N48X_MAX_DEPS];
    char *ownedLinkedNames[N48X_MAX_DEPS];
    size_t nLinkedNames = 0, nLinkedPaths = 0, nOwnedLinkedNames = 0;
    memset(linkedNames, 0, sizeof linkedNames);
    memset(linkedPaths, 0, sizeof linkedPaths);
    memset(ownedLinkedNames, 0, sizeof ownedLinkedNames);

    if (argc <= 1) {
        usage(stderr, prog);
        return 2;
    }

    int exitCode = 2;
    uint8_t *air = NULL;
    n48x_ldep *ld = NULL;
    size_t nld = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(stdout, prog);
            exitCode = 0;
            goto cleanup;
        }
        if (strcmp(argv[i], "--verify-dir-key") == 0) {
            verifyDirKey = 1;
            continue;
        }
        const char *val = NULL;
        int m = 0;
        if ((m = parse_opt_val(argc, argv, &i, "--dir", &val)) != 0) { if (m < 0) goto cleanup; dir = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--sha", &val)) != 0) { if (m < 0) goto cleanup; sha = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--air", &val)) != 0) { if (m < 0) goto cleanup; airPath = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--name", &val)) != 0) { if (m < 0) goto cleanup; name = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--stage", &val)) != 0) { if (m < 0) goto cleanup; stage = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--dylib", &val)) != 0) { if (m < 0) goto cleanup; dylib = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--spirv-val", &val)) != 0) { if (m < 0) goto cleanup; spirvVal = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--reader", &val)) != 0) { if (m < 0) goto cleanup; reader = val; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--os-version", &val)) != 0) { if (m < 0) goto cleanup; osVersion = val; verifyDirKey = 1; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--expected-dir-key", &val)) != 0) { if (m < 0) goto cleanup; expectedDirKey = val; verifyDirKey = 1; continue; }
        if ((m = parse_opt_val(argc, argv, &i, "--linked-name", &val)) != 0) {
            if (m < 0) goto cleanup;
            if (!val[0]) { fprintf(stderr, "error: --linked-name must be non-empty\n"); goto cleanup; }
            if (nLinkedNames >= N48X_MAX_DEPS) { fprintf(stderr, "error: too many --linked-name options (max %u)\n", N48X_MAX_DEPS); goto cleanup; }
            linkedNames[nLinkedNames++] = val;
            continue;
        }
        if ((m = parse_opt_val(argc, argv, &i, "--linked-air", &val)) != 0) {
            if (m < 0) goto cleanup;
            if (!val[0]) { fprintf(stderr, "error: --linked-air must be non-empty\n"); goto cleanup; }
            if (nLinkedPaths >= N48X_MAX_DEPS) { fprintf(stderr, "error: too many --linked-air options (max %u)\n", N48X_MAX_DEPS); goto cleanup; }
            linkedPaths[nLinkedPaths++] = val;
            continue;
        }
        if ((m = parse_opt_val(argc, argv, &i, "--linked", &val)) != 0) {
            if (m < 0) goto cleanup;
            const char *eq = strchr(val, '=');
            if (!eq || eq == val || !eq[1]) {
                fprintf(stderr, "error: --linked expects <symbol>=<air-path>\n");
                goto cleanup;
            }
            if (nLinkedNames >= N48X_MAX_DEPS || nLinkedPaths >= N48X_MAX_DEPS) {
                fprintf(stderr, "error: too many linked dependencies (max %u)\n", N48X_MAX_DEPS);
                goto cleanup;
            }
            const size_t slen = (size_t)(eq - val);
            char *symCopy = (char *)malloc(slen + 1);
            if (!symCopy) { fprintf(stderr, "error: out of memory\n"); goto cleanup; }
            memcpy(symCopy, val, slen); symCopy[slen] = 0;
            ownedLinkedNames[nOwnedLinkedNames++] = symCopy;
            linkedNames[nLinkedNames++] = symCopy;
            linkedPaths[nLinkedPaths++] = eq + 1;
            continue;
        }
        if ((m = parse_opt_val(argc, argv, &i, "--sample-count", &val)) != 0) {
            if (m < 0) goto cleanup;
            if (!parse_sample_count(val, &sampleCount)) {
                fprintf(stderr, "error: invalid --sample-count '%s' (expected 0..64)\n", val);
                goto cleanup;
            }
            sampleCountExplicit = 1;
            continue;
        }
        fprintf(stderr, "error: unknown option '%s' (use --help)\n", argv[i]);
        goto cleanup;
    }

    if (!dir || !dir[0] || !sha || !sha[0] || !airPath || !airPath[0]) {
        fprintf(stderr, "error: --dir, --sha, and --air are required (use --help)\n");
        goto cleanup;
    }
    if (!n48x_sha_ok(sha)) {
        fprintf(stderr, "error: --sha must be 64 lowercase hex characters\n");
        goto cleanup;
    }
    if (stage && stage[0] && !stage_arg_valid(stage)) {
        fprintf(stderr, "error: invalid --stage '%s' (expected vertex|fragment|kernel)\n", stage);
        goto cleanup;
    }
    if (expectedDirKey && expectedDirKey[0] && !n48x_key_ok(expectedDirKey)) {
        fprintf(stderr, "error: invalid --expected-dir-key '%s' (expected 16 lowercase hex)\n", expectedDirKey);
        goto cleanup;
    }
    if (nLinkedNames != nLinkedPaths) {
        fprintf(stderr, "error: mismatched linked dependency context (%zu --linked-name vs %zu --linked-air)\n",
                nLinkedNames, nLinkedPaths);
        goto cleanup;
    }

    struct stat dst;
    if (lstat(dir, &dst) != 0 || !S_ISDIR(dst.st_mode) || S_ISLNK(dst.st_mode) || dst.st_uid != geteuid()) {
        fprintf(stderr, "error: --dir '%s' is not an accessible directory owned by current user\n", dir);
        goto cleanup;
    }

    size_t airLen = 0;
    air = n48x_slurp_reg(airPath, N48X_MAX_AIR, &airLen);
    if (!air || !n48x_air_size_ok(airLen)) {
        fprintf(stderr, "error: cannot read valid AIR bitcode from '%s' (must be 4 B .. 4 MiB)\n", airPath);
        goto cleanup;
    }

    nld = nLinkedNames;
    if (nld > 0) {
        ld = (n48x_ldep *)calloc(nld, sizeof *ld);
        if (!ld) { fprintf(stderr, "error: out of memory\n"); goto cleanup; }
        size_t totDepAir = 0;
        for (size_t i = 0; i < nld; i++) {
            size_t dlen = 0;
            uint8_t *dbuf = n48x_slurp_reg(linkedPaths[i], N48X_MAX_AIR, &dlen);
            if (!dbuf || !n48x_air_size_ok(dlen)) {
                free(dbuf);
                fprintf(stderr, "error: cannot read valid linked AIR bitcode from '%s' (must be 4 B .. 4 MiB)\n", linkedPaths[i]);
                goto cleanup;
            }
            totDepAir += dlen;
            if (totDepAir > N48X_MAX_DEP_AIR) {
                free(dbuf);
                fprintf(stderr, "error: total linked dependency AIR size exceeds %u bytes\n", N48X_MAX_DEP_AIR);
                goto cleanup;
            }
            ld[i].symbol = linkedNames[i];
            ld[i].air = dbuf;
            ld[i].airLen = dlen;
        }
    }

    char err[512]; err[0] = 0;
    uint64_t pubGen = 0;
    const int rc = n48x_reverify_one_real_verified(dir, sha, name, stage, air, airLen, ld, nld, nld > 0 ? 1 : 0,
                                                   sampleCount, sampleCountExplicit,
                                                   N48X_GPUC_BASE, reader, dylib,
                                                   osVersion, expectedDirKey, verifyDirKey,
                                                   spirvVal, &pubGen, err, sizeof err);

    char crashP[N48X_PATH_MAX];
    const int crashExists = n48x_file_path(crashP, sizeof crashP, dir, sha, N48X_EXT_CRASH) && n48x_exists(crashP);

    if (rc != N48X_OK) {
        fprintf(stderr, "FAIL sha=%s code=%d quarantine=%s reason=%s\n",
                sha, rc, crashExists ? "preserved" : "absent", err[0] ? err : "reverify failed");
        exitCode = 1;
        goto cleanup;
    }

    n48x_cache_pair_t pair; char rwhy[256] = "";
    const int rrc = n48x_user_cache_read_pair_timed(dir, sha, -1, &pair, rwhy, sizeof rwhy);
    if (rrc != N48X_READ_OK) {
        fprintf(stderr, "FAIL sha=%s code=%d quarantine=%s reason=post-publish readback failed: %s\n",
                sha, rrc, crashExists ? "preserved" : "absent", rwhy[0] ? rwhy : "unreadable");
        exitCode = 1;
        goto cleanup;
    }
    if (pubGen == 0) pubGen = pair.gen;
    printf("OK sha=%s gen=%llu spv=%zu meta=%zu quarantine=%s\n",
           sha, (unsigned long long)pubGen, pair.spvLen, pair.metaLen, crashExists ? "present" : "lifted");
    n48x_cache_pair_free(&pair);
    exitCode = 0;

cleanup:
    free(air);
    if (ld) {
        for (size_t i = 0; i < nld; i++) free((void *)ld[i].air);
        free(ld);
    }
    for (size_t i = 0; i < nOwnedLinkedNames; i++) free(ownedLinkedNames[i]);
    return exitCode;
}
