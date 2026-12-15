// probe-1a-abi.c: standalone, read-only C ABI & AIR bitcode probe for Batch 1A (llvm.bswap.i16 + 788ae24 SROA).
//
// Build (from metal/navi48metal/):
//   cc -O2 -Wall -Wextra -Werror -I. probe-1a-abi.c -o /tmp/probe-1a-abi
//
// Usage:
//   probe-1a-abi <libn48xlate.dylib> [--bswap <bswap16_defect.air>] [--sroa <sroa_788ae24.air>]
//                [--spirv-val <path>] [--expect-bswap-fail] [--no-spirv-val]
//   probe-1a-abi --assemble <input.ll> <output.air>
//
// Verifies through the real OS GPUCompiler.framework libLLVM.dylib reader (n48x_reader_print) and
// the target libn48xlate.dylib C ABI:
//   1. n48x_abi_version() == N48X_ABI_VERSION (2).
//   2. sroa_788ae24.air disassembles cleanly and translates to valid SPIR-V (n48_spv_valid + OpImageFetch + spirv-val).
//   3. bswap16_defect.air disassembles via n48x_reader_print to real "%swapped = tail call i16 @llvm.bswap.i16(i16 %val)".
//   4. Candidate libn48xlate lowers @llvm.bswap.i16 into ShiftLeftLogical + ShiftRightLogical + BitwiseOr and passes
//      n48_spv_valid + spirv-val --target-env vulkan1.2 (or with --expect-bswap-fail, proves unpatched library refuses it).
#include "n48_xlate.h"
#include "n48_spvcheck.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum {
    SPV_OP_IMAGE_FETCH = 95,
    SPV_OP_SHIFT_RIGHT_LOGICAL = 194,
    SPV_OP_SHIFT_LEFT_LOGICAL = 196,
    SPV_OP_BITWISE_OR = 197
};

static uint8_t *slurp_file(const char *fpath, size_t *out_len) {
    FILE *f = fopen(fpath, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return NULL; }
    buf[sz] = 0;
    fclose(f);
    *out_len = (size_t)sz;
    return buf;
}

static int has_spirv_opcode(const uint8_t *spv, size_t len, uint16_t target_op) {
    if (!spv || len < 20 || (len & 3u)) return 0;
    const uint32_t *w = (const uint32_t *)spv;
    size_t n = len / 4;
    size_t i = 5;
    while (i < n) {
        uint32_t wc = w[i] >> 16;
        uint16_t op = (uint16_t)(w[i] & 0xffffu);
        if (wc == 0 || wc > n - i) break;
        if (op == target_op) return 1;
        i += wc;
    }
    return 0;
}

static int run_spirv_val(const char *validator, const uint8_t *spv, size_t spv_len, const char *tag) {
    if (!validator || !validator[0]) return 0;
    char tmpl[] = "/tmp/n48-probe1a-spv.XXXXXX";
    int fd = mkstemp(tmpl);
    if (fd < 0) {
        fprintf(stderr, "FAIL [%s] mkstemp: %s\n", tag, strerror(errno));
        return 1;
    }
    size_t off = 0;
    while (off < spv_len) {
        ssize_t n = write(fd, spv + off, spv_len - off);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            close(fd);
            unlink(tmpl);
            fprintf(stderr, "FAIL [%s] write temp spv failed\n", tag);
            return 1;
        }
        off += (size_t)n;
    }
    close(fd);

    pid_t pid = fork();
    if (pid < 0) {
        unlink(tmpl);
        fprintf(stderr, "FAIL [%s] fork failed: %s\n", tag, strerror(errno));
        return 1;
    }
    if (pid == 0) {
        char *argv_val[5];
        argv_val[0] = (char *)validator;
        argv_val[1] = (char *)"--target-env";
        argv_val[2] = (char *)"vulkan1.2";
        argv_val[3] = tmpl;
        argv_val[4] = NULL;
        execv(validator, argv_val);
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) break;
    }
    unlink(tmpl);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "FAIL [%s] spirv-val failed (status=%d)\n", tag,
                WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        return 1;
    }
    printf("PASS [%s] spirv-val --target-env vulkan1.2\n", tag);
    return 0;
}

static int assemble_ll_to_air(const char *ll_path, const char *air_path) {
    char err[512] = "";
    n48x_reader rd;
    if (n48x_reader_load(&rd, N48X_GPUC_BASE, NULL, err, sizeof err) != 0) {
        fprintf(stderr, "FAIL reader load: %s\n", err);
        return 1;
    }
    typedef int (*parse_ir_fn)(void *, void *, void **, char **);
    typedef int (*write_bc_fn)(void *, const char *);
    parse_ir_fn parse_ir = NULL;
    write_bc_fn write_bc = NULL;
    *(void **)&parse_ir = dlsym(rd.h, "LLVMParseIRInContext");
    *(void **)&write_bc = dlsym(rd.h, "LLVMWriteBitcodeToFile");
    if (!parse_ir || !write_bc) {
        fprintf(stderr, "FAIL GPUCompiler libLLVM missing LLVMParseIRInContext/LLVMWriteBitcodeToFile\n");
        dlclose(rd.h);
        return 1;
    }

    size_t ll_len = 0;
    uint8_t *ll = slurp_file(ll_path, &ll_len);
    if (!ll) {
        fprintf(stderr, "FAIL cannot read %s\n", ll_path);
        dlclose(rd.h);
        return 1;
    }

    void *ctx = rd.ContextCreate();
    if (!ctx) {
        fprintf(stderr, "FAIL LLVMContextCreate\n");
        free(ll);
        dlclose(rd.h);
        return 1;
    }
    if (rd.SetOpaquePointers) rd.SetOpaquePointers(ctx, 1);
    const char *base_name = strrchr(ll_path, '/');
    base_name = base_name ? base_name + 1 : ll_path;
    void *mb = rd.CreateMemoryBufferWithMemoryRangeCopy((const char *)ll, ll_len, base_name);
    void *mod = NULL;
    char *msg = NULL;
    // LLVMParseIRInContext takes ownership of the memory buffer.
    if (!mb || parse_ir(ctx, mb, &mod, &msg) != 0 || !mod) {
        fprintf(stderr, "FAIL LLVMParseIRInContext(%s): %s\n", ll_path, msg ? msg : "unknown error");
        if (msg) rd.DisposeMessage(msg);
        rd.ContextDispose(ctx);
        free(ll);
        dlclose(rd.h);
        return 1;
    }
    int wrc = write_bc(mod, air_path);
    rd.DisposeModule(mod);
    rd.ContextDispose(ctx);
    free(ll);
    if (wrc != 0) {
        fprintf(stderr, "FAIL LLVMWriteBitcodeToFile(%s) rc=%d\n", air_path, wrc);
        dlclose(rd.h);
        return 1;
    }

    // Immediate round-trip verification via n48x_reader_print.
    size_t air_len = 0;
    uint8_t *air = slurp_file(air_path, &air_len);
    char *printed = NULL;
    size_t printed_len = 0;
    if (!air || n48x_reader_print(&rd, air, air_len, &printed, &printed_len, err, sizeof err) != 0) {
        fprintf(stderr, "FAIL round-trip n48x_reader_print(%s): %s\n", air_path, err);
        free(air);
        dlclose(rd.h);
        return 1;
    }
    printf("assembled %s -> %s (%zu bytes, round-trip IR %zu bytes)\n", ll_path, air_path, air_len, printed_len);
    free(printed);
    free(air);
    dlclose(rd.h);
    return 0;
}

static void print_usage(void) {
    fprintf(stderr,
        "usage:\n"
        "  probe-1a-abi <libn48xlate.dylib> [--bswap <file.air>] [--sroa <file.air>]\n"
        "               [--spirv-val <path>] [--expect-bswap-fail] [--no-spirv-val]\n"
        "  probe-1a-abi --assemble <input.ll> <output.air>\n");
}

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "--help") == 0) {
        print_usage();
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "--assemble") == 0) {
        return assemble_ll_to_air(argv[2], argv[3]);
    }
    if (argc < 2) {
        print_usage();
        return 2;
    }

    const char *dylib_path = argv[1];
    const char *bswap_path = "fixtures/bswap16_defect.air";
    const char *sroa_path = "fixtures/sroa_788ae24.air";
    const char *spirv_val_path = "/usr/local/navi48/spirv-val";
    int expect_bswap_fail = 0;
    int use_spirv_val = 1;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--bswap") == 0 && i + 1 < argc) {
            bswap_path = argv[++i];
        } else if (strcmp(argv[i], "--sroa") == 0 && i + 1 < argc) {
            sroa_path = argv[++i];
        } else if (strcmp(argv[i], "--spirv-val") == 0 && i + 1 < argc) {
            spirv_val_path = argv[++i];
            use_spirv_val = 1;
        } else if (strcmp(argv[i], "--expect-bswap-fail") == 0) {
            expect_bswap_fail = 1;
        } else if (strcmp(argv[i], "--no-spirv-val") == 0) {
            use_spirv_val = 0;
        } else {
            fprintf(stderr, "unknown argument: %s\n", argv[i]);
            print_usage();
            return 2;
        }
    }

    if (use_spirv_val && access(spirv_val_path, X_OK) != 0) {
        fprintf(stderr, "FAIL spirv-val not executable at %s (pass --spirv-val <path> or --no-spirv-val)\n", spirv_val_path);
        return 2;
    }

    int fails = 0;
    char err[512] = "";
    n48x_reader rd;
    n48x_xlib xl;

    if (n48x_reader_load(&rd, N48X_GPUC_BASE, NULL, err, sizeof err) != 0) {
        fprintf(stderr, "FAIL reader load: %s\n", err);
        return 1;
    }
    printf("PASS [reader] loaded %s\n", rd.path);

    if (n48x_xlib_load(&xl, dylib_path, err, sizeof err) != 0) {
        fprintf(stderr, "FAIL xlib load (%s): %s\n", dylib_path, err);
        dlclose(rd.h);
        return 1;
    }
    uint32_t abi = xl.abi_version();
    if (abi != N48X_ABI_VERSION) {
        fprintf(stderr, "FAIL [abi] got %u, expected %u\n", abi, N48X_ABI_VERSION);
        fails++;
    } else {
        printf("PASS [abi] n48x_abi_version() == %u (%s)\n", abi, dylib_path);
    }

    // --- Case 1: 788ae24 SROA regression AIR ---
    size_t sroa_air_len = 0;
    uint8_t *sroa_air = slurp_file(sroa_path, &sroa_air_len);
    if (!sroa_air) {
        fprintf(stderr, "FAIL [sroa] cannot read %s\n", sroa_path);
        fails++;
    } else {
        char *sroa_ll = NULL;
        size_t sroa_ll_len = 0;
        if (n48x_reader_print(&rd, sroa_air, sroa_air_len, &sroa_ll, &sroa_ll_len, err, sizeof err) != 0) {
            fprintf(stderr, "FAIL [sroa] n48x_reader_print: %s\n", err);
            fails++;
        } else {
            if (!strstr(sroa_ll, "inttoptr i64") || !strstr(sroa_ll, "!air.fragment")) {
                fprintf(stderr, "FAIL [sroa] disassembled IR missing expected inttoptr i64 / !air.fragment\n");
                fails++;
            } else {
                printf("PASS [sroa] n48x_reader_print (%zu B AIR -> %zu B IR)\n", sroa_air_len, sroa_ll_len);
            }
            uint8_t *spv = NULL, *meta = NULL;
            size_t spv_len = 0, meta_len = 0;
            err[0] = 0;
            int trc = xl.translate((const uint8_t *)sroa_ll, sroa_ll_len, NULL, &spv, &spv_len, &meta, &meta_len, err, sizeof err);
            if (trc != 0 || !spv || spv_len < 20 || !meta || meta_len < 2) {
                fprintf(stderr, "FAIL [sroa] n48x_translate rc=%d err=%s\n", trc, err);
                fails++;
            } else {
                char why[256] = "";
                int valid = n48_spv_valid(spv, spv_len, why, sizeof why);
                int has_fetch = has_spirv_opcode(spv, spv_len, SPV_OP_IMAGE_FETCH);
                int has_frag = memmem(meta, meta_len, "Fragment", 8) != NULL;
                if (!valid || !has_fetch || !has_frag) {
                    fprintf(stderr, "FAIL [sroa] valid=%d (%s) has_OpImageFetch=%d has_Fragment=%d\n",
                            valid, why, has_fetch, has_frag);
                    fails++;
                } else {
                    printf("PASS [sroa] translated (%zu B spv, %zu B meta, n48_spv_valid=OK, OpImageFetch=1)\n",
                           spv_len, meta_len);
                    if (use_spirv_val && run_spirv_val(spirv_val_path, spv, spv_len, "sroa") != 0) fails++;
                }
            }
            if (spv) xl.freep(spv, spv_len);
            if (meta) xl.freep(meta, meta_len);
            free(sroa_ll);
        }
        free(sroa_air);
    }

    // --- Case 2: 1A llvm.bswap.i16 defect AIR ---
    size_t bswap_air_len = 0;
    uint8_t *bswap_air = slurp_file(bswap_path, &bswap_air_len);
    if (!bswap_air) {
        fprintf(stderr, "FAIL [bswap16] cannot read %s\n", bswap_path);
        fails++;
    } else {
        char *bswap_ll = NULL;
        size_t bswap_ll_len = 0;
        if (n48x_reader_print(&rd, bswap_air, bswap_air_len, &bswap_ll, &bswap_ll_len, err, sizeof err) != 0) {
            fprintf(stderr, "FAIL [bswap16] n48x_reader_print: %s\n", err);
            fails++;
        } else {
            const char *needle = "%swapped = tail call i16 @llvm.bswap.i16(i16 %val)";
            if (!strstr(bswap_ll, needle)) {
                fprintf(stderr, "FAIL [bswap16] disassembled IR missing exact instruction: %s\n", needle);
                fails++;
            } else {
                printf("PASS [bswap16] n48x_reader_print verified: %s (%zu B AIR -> %zu B IR)\n",
                       needle, bswap_air_len, bswap_ll_len);
            }
            const uint32_t local_xyz[3] = { 64, 1, 1 };
            uint8_t *spv = NULL, *meta = NULL;
            size_t spv_len = 0, meta_len = 0;
            err[0] = 0;
            int trc = xl.translate((const uint8_t *)bswap_ll, bswap_ll_len, local_xyz,
                                   &spv, &spv_len, &meta, &meta_len, err, sizeof err);
            if (expect_bswap_fail) {
                if (trc == 1 && strstr(err, "llvm.bswap.i16") != NULL && spv == NULL && spv_len == 0) {
                    printf("PASS [bswap16-baseline] expected refusal rc=%d err=\"%s\"\n", trc, err);
                } else {
                    fprintf(stderr, "FAIL [bswap16-baseline] expected rc=1 mentioning llvm.bswap.i16, got rc=%d spv=%zu err=\"%s\"\n",
                            trc, spv_len, err);
                    fails++;
                }
            } else {
                if (trc != 0 || !spv || spv_len < 20 || !meta || meta_len < 2) {
                    fprintf(stderr, "FAIL [bswap16] n48x_translate rc=%d err=%s\n", trc, err);
                    fails++;
                } else {
                    char why[256] = "";
                    int valid = n48_spv_valid(spv, spv_len, why, sizeof why);
                    int has_shl = has_spirv_opcode(spv, spv_len, SPV_OP_SHIFT_LEFT_LOGICAL);
                    int has_shr = has_spirv_opcode(spv, spv_len, SPV_OP_SHIFT_RIGHT_LOGICAL);
                    int has_or  = has_spirv_opcode(spv, spv_len, SPV_OP_BITWISE_OR);
                    int has_kern = memmem(meta, meta_len, "Kernel", 6) != NULL;
                    if (!valid || !has_shl || !has_shr || !has_or || !has_kern) {
                        fprintf(stderr, "FAIL [bswap16] valid=%d (%s) shl=%d shr=%d or=%d kernel=%d\n",
                                valid, why, has_shl, has_shr, has_or, has_kern);
                        fails++;
                    } else {
                        printf("PASS [bswap16] translated (%zu B spv, %zu B meta, n48_spv_valid=OK, shl/shr/or=1)\n",
                               spv_len, meta_len);
                        if (use_spirv_val && run_spirv_val(spirv_val_path, spv, spv_len, "bswap16") != 0) fails++;
                    }
                }
            }
            if (spv) xl.freep(spv, spv_len);
            if (meta) xl.freep(meta, meta_len);
            free(bswap_ll);
        }
        free(bswap_air);
    }

    dlclose(xl.h);
    dlclose(rd.h);
    printf("probe-1a-abi: %s (%d failure(s))\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
