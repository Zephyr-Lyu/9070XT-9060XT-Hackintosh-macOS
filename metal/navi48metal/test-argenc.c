// test-argenc.c: host unit tests for n48_argenc.h (ImageIO C++ namespaced kernels +
// multi-level inline nested MSL structs, metal::array<device T*, N> wrappers,
// WebGPU descriptor-driven MTLArgumentDescriptor layouts, and bundle source pins).
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "n48_argenc.h"
#include "n48_test_source.h"

static int fails = 0, runs = 0;
#define CHECK(name, cond) do { \
    int ok_ = (cond) ? 1 : 0; runs++; \
    if (!ok_) { printf("FAIL %s\n", (name)); fails++; } \
} while (0)

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";

    // 1. ImageIO HDRImageConverter_Metal fixture: quoted C++ function symbol @"xdr::convert_image_to_image_reduce"
    // and 2-level nested inline structs (xdr::imageIn -> HDRPixelTransformIn -> HDRPixelRange).
    static const char *imageio_air =
        "!air.kernel = !{!15}\n"
        "!15 = !{ptr @\"xdr::convert_image_to_image_reduce\", !16, !17}\n"
        "!16 = !{}\n"
        "!17 = !{!18, !29}\n"
        "!18 = !{i32 0, !\"air.indirect_buffer\", !\"air.buffer_size\", i32 144, !\"air.location_index\", i32 1, i32 1, !\"air.read\", !\"air.address_space\", i32 2, !\"air.struct_type_info\", !19, !\"air.arg_type_size\", i32 144, !\"air.arg_type_align_size\", i32 16, !\"air.arg_type_name\", !\"xdr::imageIn\", !\"air.arg_name\", !\"imgIn\"}\n"
        "!19 = !{i32 0, i32 8, i32 0, !\"texture2d<float, sample>\", !\"plane0\", !\"air.indirect_argument\", !20, i32 8, i32 8, i32 0, !\"texture2d<float, sample>\", !\"plane1\", !\"air.indirect_argument\", !21, !\"air.struct_type_info\", !22, i32 16, i32 128, i32 0, !\"HDRPixelTransformIn\", !\"pix\", !\"air.indirect_argument\", i32 3}\n"
        "!20 = !{i32 0, !\"air.texture\", !\"air.location_index\", i32 1, i32 1, !\"air.sample\", !\"air.arg_type_name\", !\"texture2d<float, sample>\", !\"air.arg_name\", !\"plane0\"}\n"
        "!21 = !{i32 1, !\"air.texture\", !\"air.location_index\", i32 2, i32 1, !\"air.sample\", !\"air.arg_type_name\", !\"texture2d<float, sample>\", !\"air.arg_name\", !\"plane1\"}\n"
        "!22 = !{i32 0, i32 4, i32 0, !\"uint\", !\"type\", !\"air.indirect_argument\", !23, !\"air.struct_type_info\", !24, i32 16, i32 32, i32 0, !\"HDRPixelRange\", !\"range\", !\"air.indirect_argument\", i32 1, i32 48, i32 48, i32 0, !\"float3x3\", !\"yccMatrix\", !\"air.indirect_argument\", !27, i32 96, i32 24, i32 0, !\"float3x2\", !\"affineTransform\", !\"air.indirect_argument\", !28}\n"
        "!23 = !{i32 0, !\"air.indirect_constant\", !\"air.location_index\", i32 0, i32 1, !\"air.arg_type_name\", !\"uint\", !\"air.arg_name\", !\"type\"}\n"
        "!24 = !{i32 0, i32 16, i32 0, !\"float4\", !\"scale\", !\"air.indirect_argument\", !25, i32 16, i32 16, i32 0, !\"float4\", !\"offset\", !\"air.indirect_argument\", !26}\n"
        "!25 = !{i32 0, !\"air.indirect_constant\", !\"air.location_index\", i32 0, i32 1, !\"air.arg_type_name\", !\"float4\", !\"air.arg_name\", !\"scale\"}\n"
        "!26 = !{i32 1, !\"air.indirect_constant\", !\"air.location_index\", i32 1, i32 1, !\"air.arg_type_name\", !\"float4\", !\"air.arg_name\", !\"offset\"}\n"
        "!27 = !{i32 2, !\"air.indirect_constant\", !\"air.location_index\", i32 3, i32 1, !\"air.arg_type_name\", !\"float3x3\", !\"air.arg_name\", !\"yccMatrix\"}\n"
        "!28 = !{i32 3, !\"air.indirect_constant\", !\"air.location_index\", i32 4, i32 1, !\"air.arg_type_name\", !\"float3x2\", !\"air.arg_name\", !\"affineTransform\"}\n"
        "!29 = !{i32 1, !\"air.indirect_buffer\", !\"air.buffer_size\", i32 32, !\"air.location_index\", i32 3, i32 1, !\"air.read\", !\"air.address_space\", i32 2, !\"air.struct_type_info\", !30, !\"air.arg_type_size\", i32 32, !\"air.arg_type_align_size\", i32 8, !\"air.arg_type_name\", !\"PtrArr\", !\"air.arg_name\", !\"ptrs\"}\n"
        "!30 = !{!\"air.struct_type_info\", !31, i32 0, i32 32, i32 0, !\"metal::array\", !\"arr\", !\"air.indirect_argument\", i32 5}\n"
        "!31 = !{i32 0, i32 8, i32 4, !\"float*\", !\"__elems\", !\"air.indirect_argument\", !32}\n"
        "!32 = !{i32 0, !\"air.buffer\", !\"air.location_index\", i32 0, i32 1, !\"air.read\", !\"air.address_space\", i32 1, !\"air.arg_type_name\", !\"float*\", !\"air.arg_name\", !\"__elems\"}\n";

    n48ae_workspace *ws = calloc(1, sizeof *ws);
    CHECK("alloc workspace", ws != NULL);
    if (!ws) return 2;
    CHECK("open ImageIO AIR fixture", n48ae_open(ws, imageio_air, strlen(imageio_air)) == 1);

    n48ae_layout lay;
    CHECK("parse quoted C++ kernel buffer(1)", n48ae_parse(ws, "xdr::convert_image_to_image_reduce", 1, &lay) == 1);
    CHECK("ImageIO buffer(1) non-zero power-of-two alignment 16 and length 144",
          lay.length == 144 && lay.alignment == 16 && (lay.alignment & (lay.alignment - 1)) == 0);
    // Verify exact flattened argument indices & byte offsets used by HDRImageConverter_Metal:
    uint8_t backing[256]; memset(backing, 0, sizeof backing);
    size_t off = 0, sz = 0;
    CHECK("ImageIO plane0 texture id=1 at offset 0",
          n48ae_write(&lay, 1, N48AE_TEXTURE, backing, sizeof backing, 16, 0x1122334455667788ull));
    CHECK("ImageIO plane1 texture id=2 at offset 8",
          n48ae_write(&lay, 2, N48AE_TEXTURE, backing, sizeof backing, 16, 0x99aabbccddeeff00ull));
    CHECK("ImageIO pix constantDataAtIndex:3 resolves to offset 16+16=32",
          n48ae_span(&lay, 3, N48AE_CONSTANT, sizeof backing, 16, &off, &sz) && off == 32 && sz == 4);
    CHECK("ImageIO pix.range.scale id=4 at offset 16+32=48",
          n48ae_span(&lay, 4, N48AE_CONSTANT, sizeof backing, 16, &off, &sz) && off == 48 && sz == 16);
    CHECK("ImageIO pix.range.offset id=5 at offset 16+48=64",
          n48ae_span(&lay, 5, N48AE_CONSTANT, sizeof backing, 16, &off, &sz) && off == 64 && sz == 16);
    CHECK("ImageIO pix.yccMatrix id=6 at offset 16+64=80",
          n48ae_span(&lay, 6, N48AE_CONSTANT, sizeof backing, 16, &off, &sz) && off == 80 && sz == 48);
    CHECK("ImageIO pix.affineTransform id=7 at offset 16+112=128",
          n48ae_span(&lay, 7, N48AE_CONSTANT, sizeof backing, 16, &off, &sz) && off == 128 && sz == 24);

    // 2. Verify metal::array<device T*, 4> wrapper still works cleanly
    n48ae_layout alay;
    CHECK("parse metal::array<device float*, 4> wrapper at buffer(3)",
          n48ae_parse(ws, "xdr::convert_image_to_image_reduce", 3, &alay) == 1 &&
          alay.length == 32 && alay.alignment == 8 && alay.count == 1 && alay.members[0].id == 5 && alay.members[0].count == 4);

    // 3. Cyclic inline struct metadata is bounded and refused cleanly without stack overflow
    static const char *cyclic_air =
        "!air.kernel = !{!1}\n"
        "!1 = !{ptr @cyc, !2, !3}\n"
        "!2 = !{}\n"
        "!3 = !{!4}\n"
        "!4 = !{i32 0, !\"air.indirect_buffer\", !\"air.buffer_size\", i32 16, !\"air.location_index\", i32 0, i32 1, !\"air.read\", !\"air.address_space\", i32 2, !\"air.struct_type_info\", !5, !\"air.arg_type_size\", i32 16, !\"air.arg_type_align_size\", i32 8, !\"air.arg_type_name\", !\"S\", !\"air.arg_name\", !\"s\"}\n"
        "!5 = !{!\"air.struct_type_info\", !5, i32 0, i32 16, i32 0, !\"S\", !\"self\", !\"air.indirect_argument\", i32 0}\n";
    CHECK("open cyclic AIR fixture", n48ae_open(ws, cyclic_air, strlen(cyclic_air)) == 1);
    CHECK("cyclic inline struct refused at depth limit",
          n48ae_parse(ws, "cyc", 0, &lay) == 0 && !strcmp(ws->reason, "nested argument struct depth limit"));
    free(ws);

    // 4. WebGPU / ICB descriptor-driven layout via upstream n48ae_layout_descs (including MTLDataTypeIndirectCommandBuffer = 80)
    const n48ae_desc descs[] = {
        { .index = 0, .count = 0, .data_type = 60, .block_align = 0, .access = N48AE_READ_WRITE, .texture = N48AE_TEX_NONE }, // Pointer
        { .index = 1, .count = 2, .data_type = 58, .block_align = 0, .access = N48AE_READ,       .texture = N48AE_TEX_2D },   // Texture2D[2]
        { .index = 3, .count = 0, .data_type = 80, .block_align = 0, .access = N48AE_READ,       .texture = N48AE_TEX_NONE }, // IndirectCommandBuffer
    };
    n48ae_layout dlay; const char *why = NULL;
    CHECK("n48ae_layout_descs accepts Pointer + Texture2D[2] + ICB handle (type 80)",
          n48ae_layout_descs(descs, sizeof descs / sizeof descs[0], &dlay, &why) == 1 &&
          dlay.count == 3 && dlay.alignment == 8 && dlay.length == 32 &&
          dlay.members[2].kind == N48AE_OTHER && dlay.members[2].offset == 24);

    // 5. Bundle source pins for WebGPU device methods
    char *src = n48_bundle_source(dir);
    CHECK("bundle sources readable", src != NULL);
    if (src) {
        CHECK("pin: Navi48Device implements newArgumentEncoderWithArguments:structType: + abort guard",
              strstr(src, "newArgumentEncoderWithArguments:(NSArray<MTLArgumentDescriptor *> *)arguments\n") != NULL &&
              strstr(src, "newIndirectArgumentEncoderWithLayout:(id)layout") != NULL);
        free(src);
    }

    printf("test-argenc: %d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
