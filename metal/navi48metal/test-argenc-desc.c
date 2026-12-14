// test-argenc-desc.c: Metal 295, the layout of -[MTLDevice newArgumentEncoderWithArguments:] (n48ae_layout_descs).
// The layout must be the C struct a Tier 2 argument buffer is, so that the shader-side struct of the same arguments matches.
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include "n48_argenc.h"
#include "n48_m3heap.h"
static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { fails++; printf("FAIL %s\n", name); } } while (0)
enum { TEX = 58, SMP = 59, PTR = 60, FLOAT = 3, FLOAT3 = 5, FLOAT4 = 6, F4X4 = 15, F2X3 = 8, HALF = 16, UINT = 33, UCHAR = 49, LONG = 81, BF16 = 121 };
static n48ae_desc D(uint32_t index, uint32_t type, uint32_t count) { n48ae_desc d = { index, count, type, 0, N48AE_READ, N48AE_TEX_2D }; return d; }
int main(void) {
    n48ae_layout l; const char *why;
    // struct AB { device const uint *p; texture2d<float> t; uint k; } -> 0, 8, 16; length 24, alignment 8 (the card suite's argbuf struct)
    { n48ae_desc d[] = { D(0, PTR, 0), D(1, TEX, 0), D(2, UINT, 0) };
      CHECK("struct AB lays out", n48ae_layout_descs(d, 3, &l, &why));
      CHECK("AB offsets 0/8/16", l.members[0].offset == 0 && l.members[1].offset == 8 && l.members[2].offset == 16);
      CHECK("AB length 24 alignment 8", l.length == 24 && l.alignment == 8);
      CHECK("AB kinds", l.members[0].kind == N48AE_BUFFER && l.members[1].kind == N48AE_TEXTURE && l.members[2].kind == N48AE_CONSTANT);
      size_t off, sz; CHECK("constant span of index 2", n48ae_span(&l, 2, N48AE_CONSTANT, 24, 0, &off, &sz) && off == 16 && sz == 4);
      unsigned char buf[48] = {0}; CHECK("write texture at index 1", n48ae_write(&l, 1, N48AE_TEXTURE, buf, sizeof buf, 24, 0x1122334455667788ull) && buf[32] == 0x88 && buf[39] == 0x11);
      CHECK("wrong kind refused", !n48ae_write(&l, 1, N48AE_BUFFER, buf, sizeof buf, 0, 1)); }
    // unsorted input, an array and a gap: textures [0..3], sampler 4, pointer 7 -> 0, 32, 40
    { n48ae_desc d[] = { D(7, PTR, 0), D(0, TEX, 4), D(4, SMP, 1) };
      CHECK("array/gap lays out", n48ae_layout_descs(d, 3, &l, &why));
      CHECK("sorted by index", l.members[0].id == 0 && l.members[1].id == 4 && l.members[2].id == 7);
      CHECK("array of 4 textures = 32 bytes", l.members[0].size == 32 && l.members[0].count == 4 && l.members[1].offset == 32 && l.members[2].offset == 40);
      n48ae_member m; CHECK("texture element 3 at 24", n48ae_lookup(&l, 3, &m) && m.offset == 24 && m.kind == N48AE_TEXTURE);
      CHECK("index 5 is nothing", !n48ae_lookup(&l, 5, &m)); CHECK("length 48", l.length == 48); }
    // MSL sizes / alignments: float 4/4, float3 16/16, float4x4 64/16, float2x3 32/16, half 2/2, uchar 1/1, long 8/8, bfloat 2/2
    { struct { uint32_t t, size, align; } k[] = { {FLOAT,4,4}, {FLOAT3,16,16}, {FLOAT4,16,16}, {F4X4,64,16}, {F2X3,32,16}, {HALF,2,2}, {UCHAR,1,1}, {LONG,8,8}, {BF16,2,2} };
      for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) { enum n48ae_kind kind; uint32_t s, a;
          int ok = n48ae_dtype(k[i].t, &kind, &s, &a); char name[64]; snprintf(name, sizeof name, "data type %u is %u/%u", k[i].t, k[i].size, k[i].align);
          CHECK(name, ok && kind == N48AE_CONSTANT && s == k[i].size && a == k[i].align); } }
    // float then float4: 0 and 16 (alignment padding); length 32, alignment 16
    { n48ae_desc d[] = { D(0, FLOAT, 0), D(1, FLOAT4, 0) };
      CHECK("float, float4", n48ae_layout_descs(d, 2, &l, &why) && l.members[1].offset == 16 && l.length == 32 && l.alignment == 16); }
    // an inline uniform block as uchar[N] with constantBlockAlignment 16 after a pointer: 0 and 16
    { n48ae_desc d[] = { D(0, PTR, 0), D(1, UCHAR, 20) }; d[1].block_align = 16;
      CHECK("uchar block aligned 16", n48ae_layout_descs(d, 2, &l, &why) && l.members[1].offset == 16 && l.members[1].size == 20 && l.length == 48 && l.alignment == 16); }
    // refusals
    { n48ae_desc d[] = { D(0, 80, 0) }; CHECK("indirect command buffer refused", !n48ae_layout_descs(d, 1, &l, &why) && l.count == 0); }
    { n48ae_desc d[] = { D(0, TEX, 4), D(2, PTR, 0) }; CHECK("overlapping indices refused", !n48ae_layout_descs(d, 2, &l, &why)); }
    { n48ae_desc d[] = { D(0, PTR, 0) }; d[0].block_align = 16; CHECK("block alignment on a pointer refused", !n48ae_layout_descs(d, 1, &l, &why)); }
    { n48ae_desc d[] = { D(0, UINT, 0) }; d[0].block_align = 12; CHECK("non-power-of-two alignment refused", !n48ae_layout_descs(d, 1, &l, &why)); }
    { n48ae_desc d[] = { D(UINT32_MAX, TEX, 2) }; CHECK("index overflow refused", !n48ae_layout_descs(d, 1, &l, &why)); }
    CHECK("empty list refused", !n48ae_layout_descs(NULL, 0, &l, &why));
    // Metal 295: heap binding 3 (uniform texel buffers) is served when the device has it; binding 4 stays refused
    { int used[5] = { 0, 0, 0, 1, 0 }; uint32_t type[5] = { 0, 0, 0, 4, 0 }; const char *w = NULL;
      CHECK("binding 3 served with texel heap", n48m3h_stage(2, 0, 0, 0, used, type, 1, 1, &w) == N48M3H_OK && !w);
      CHECK("binding 3 refused without texel heap", n48m3h_stage(2, 0, 0, 0, used, type, 1, 0, &w) == N48M3H_REFUSED && w);
      type[3] = 5; CHECK("binding 3 of the wrong type refused", n48m3h_stage(2, 0, 0, 0, used, type, 1, 1, &w) == N48M3H_REFUSED);
      int u4[5] = { 1, 0, 0, 0, 1 }; uint32_t t4[5] = { 2, 0, 0, 0, 5 };
      CHECK("binding 4 still refused", n48m3h_stage(2, 0, 0, 0, u4, t4, 1, 1, &w) == N48M3H_REFUSED && w && strstr(w, "binding 4"));
      int u0[5] = { 1, 1, 0, 1, 0 }; uint32_t t0[5] = { 2, 0, 0, 4, 0 };
      CHECK("texture, sampler and texel heap together", n48m3h_stage(2, 0, 0, 0, u0, t0, 0, 1, &w) == N48M3H_OK); }
    printf("%s: %d/%d checks\n", fails ? "FAIL" : "PASS", checks - fails, checks);
    return fails ? 1 : 0;
}
