// test-spvrefl.c - n48_spvrefl.h reads SPIR-V that is data, not trusted (a translated application shader, a cache file). Built with
// the address and undefined-behaviour sanitizers (run-host-tests.sh): a read outside the module or the id table stops the test.
//   1. a valid vertex and fragment module give the layout the pipeline code relies on (so the hardening changed no answer);
//   2. modules that are cut short, name ids outside the table, or hold a type that contains itself end in an error or a
//      harmless answer, quickly;
//   3. 30000 modules of random instructions go through parse + reflect for the three stages.
#include <time.h>
#define N48S_NO_VULKAN_H
typedef enum { VK_FORMAT_R8_UINT = 13, VK_FORMAT_R8G8_UINT = 20, VK_FORMAT_R8G8B8_UINT = 27, VK_FORMAT_R8G8B8A8_UINT = 41, VK_FORMAT_R16_UINT = 74,
   VK_FORMAT_R16_SFLOAT = 76, VK_FORMAT_R16G16_UINT = 81, VK_FORMAT_R16G16_SFLOAT = 83, VK_FORMAT_R16G16B16_UINT = 88, VK_FORMAT_R16G16B16_SFLOAT = 90,
   VK_FORMAT_R16G16B16A16_UINT = 95, VK_FORMAT_R16G16B16A16_SFLOAT = 97, VK_FORMAT_R32_UINT = 98, VK_FORMAT_R32_SFLOAT = 100, VK_FORMAT_R32G32_UINT = 101,
   VK_FORMAT_R32G32_SFLOAT = 103, VK_FORMAT_R32G32B32_UINT = 104, VK_FORMAT_R32G32B32_SFLOAT = 106, VK_FORMAT_R32G32B32A32_UINT = 107,
   VK_FORMAT_R32G32B32A32_SFLOAT = 109, VK_FORMAT_R64_SFLOAT = 112, VK_FORMAT_R64G64_SFLOAT = 115, VK_FORMAT_R64G64B64_SFLOAT = 118,
   VK_FORMAT_R64G64B64A64_SFLOAT = 121 } VkFormat;
typedef enum { VK_DESCRIPTOR_TYPE_SAMPLER = 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER = 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE = 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE = 3,
   VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER = 4, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER = 5, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER = 6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER = 7,
   VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT = 10, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR = 1000150000 } VkDescriptorType;
typedef enum { VK_VERTEX_INPUT_RATE_VERTEX = 0 } VkVertexInputRate;
#include <stdint.h>
typedef struct { uint32_t location, binding; VkFormat format; uint32_t offset; } VkVertexInputAttributeDescription;
typedef struct { uint32_t binding, stride; VkVertexInputRate inputRate; } VkVertexInputBindingDescription;
#include "n48_spvrefl.h"
#include "n48_indexguard.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t W[400000]; static size_t NW;
static void begin(uint32_t bound) { NW = 0; W[NW++] = 0x07230203; W[NW++] = 0x00010500; W[NW++] = 0; W[NW++] = bound; W[NW++] = 0; }
static void ins(uint32_t op, uint32_t n, const uint32_t *a) { W[NW++] = ((n + 1) << 16) | op; for (uint32_t i = 0; i < n; i++) W[NW++] = a[i]; }
#define I(op, ...) do { const uint32_t a_[] = { __VA_ARGS__ }; ins(op, (uint32_t)(sizeof a_ / sizeof a_[0]), a_); } while (0)
#define MAIN 0x6e69616du   /* "main" */
static N48sRefl *R;
static int run(int stage, char *why, size_t whyn) {   // parse + reflect; 0 ok, 1 parse refused, 2 reflect refused
   N48sMod m; int rc = 0; why[0] = 0;
   if (n48s_parse(W, NW, &m, why, whyn)) rc = 1; else if (n48s_reflect(&m, stage, R)) rc = 2;
   n48s_free(&m); return rc;
}
// ids: 1 main, 2 float, 3 vec4, 4 mat4, 5 struct{mat4, vec4}, 6 ptr Uniform, 7 var, 8 struct{vec4, float}, 9 ptr PushConstant, 10 var,
// 11 ptr Input vec4, 12 var in loc 0, 13 vec3, 14 ptr Input vec3, 15 var in loc 1, 16 image, 17 sampled image, 18 uint, 19 const 4,
// 20 array[4] of 17, 21 ptr UniformConstant, 22 var, 23 ptr Output vec4, 24 out loc 0, 25 out loc 1
static void valid_module(uint32_t model) {
   begin(40);
   I(15, model, 1, MAIN, 0);
   I(71, 5, 2); I(72, 5, 0, 35, 0); I(72, 5, 0, 7, 16); I(72, 5, 1, 35, 64);
   I(71, 7, 34, 0); I(71, 7, 33, 2);
   I(72, 8, 0, 35, 0); I(72, 8, 1, 35, 16);
   I(71, 12, 30, 0); I(71, 15, 30, 1);
   I(71, 22, 34, 0); I(71, 22, 33, 3);
   I(71, 24, 30, 0); I(71, 25, 30, 1);
   I(22, 2, 32); I(23, 3, 2, 4); I(24, 4, 3, 4); I(30, 5, 4, 3); I(32, 6, 2, 5); I(59, 6, 7, 2);
   I(30, 8, 3, 2); I(32, 9, 9, 8); I(59, 9, 10, 9);
   I(32, 11, 1, 3); I(59, 11, 12, 1); I(23, 13, 2, 3); I(32, 14, 1, 13); I(59, 14, 15, 1);
   I(25, 16, 2, 1, 0, 0, 0, 1, 0); I(27, 17, 16); I(21, 18, 32, 0); I(43, 18, 19, 4); I(28, 20, 17, 19); I(32, 21, 0, 20); I(59, 21, 22, 0);
   I(32, 23, 3, 3); I(59, 23, 24, 3); I(59, 23, 25, 3);
}

// GLIR uniforms become a NonWritable StorageBuffer containing one runtime array.
static void gl_block(void) {
   begin(32);
   I(15, 0, 1, MAIN, 0, 8);
   I(71, 5, 6, 4); I(71, 6, 2); I(72, 6, 0, 35, 0);
   I(71, 8, 34, 0); I(71, 8, 33, 19); I(71, 8, 24);
   I(21, 2, 32, 0); I(43, 2, 3, 0); I(43, 2, 4, 15);
   I(29, 5, 2); I(30, 6, 5); I(32, 7, 12, 6); I(59, 7, 8, 12);
   I(32, 9, 12, 2); I(54, 2, 1, 0, 16);
   I(65, 9, 10, 8, 3, 3); I(83, 9, 11, 10); I(61, 2, 12, 11);
   I(66, 9, 13, 8, 3, 4); I(61, 2, 14, 13);
}
static uint32_t gl_range(uint32_t slots, uint32_t limit) {
   char why[256]; N48sMod m;
   int rc = n48s_parse(W, NW, &m, why, sizeof why) || n48s_reflect(&m, 0, R);
   if (!rc) n48s_gl_ranges(&m, W, NW, 0, R, &slots, limit);
   n48s_free(&m);
   return rc ? UINT32_MAX : R->glRange[19];
}

// Small compute entry with the translator's dispatch block. A group barrier
// or an unrecognised layout must prevent rounding up the grid.
static void check_index_guard(void) {
    for (int k = 0; k < 4; k++) {
        begin(16);
        I(17, 1); I(14, 0, 1); I(15, 5, 14, MAIN, 0, 8, 11);
        I(16, 14, 17, 64, 1, 1);
        I(71, 8, 11, k == 1 ? 27 : 28); I(71, 9, 2);
        for (int i = 0; i < 12; i++) I(72, 9, i, 35, i*4 + (k == 2 ? 4 : 0));
        I(19, 1); I(20, 2); I(21, 3, 32, 0); I(43, 3, 4, 0); I(43, 3, 5, 2);
        I(23, 6, 3, 3); I(32, 7, 1, 6); I(59, 7, 8, 1);
        I(30, 9, 3,3,3,3,3,3,3,3,3,3,3,3); I(32, 10, 9, 9); I(59, 10, 11, 9);
        I(32, 12, 9, 3); I(33, 13, 1); I(54, 1, 14, 0, 13); I(248, 15);
        if (k == 3) I(224, 5, 5, 4);
        ins(253, 0, NULL); ins(56, 0, NULL);
        N48sMod m; char why[64]; size_t nw = 0;
        CHECK(!n48s_parse(W, NW, &m, why, sizeof why), "compute fixture %d", k);
        uint32_t *out = n48_index_guard(W, NW, &m, &nw);
        CHECK((out != NULL) == (k == 0), "guard eligibility %d", k);
        if (out) {
            N48sMod copy;
            CHECK(nw > NW && out[3] > W[3] && !memcmp(out + nw - 4, W + NW - 4, 16), "guard preserves original entry");
            CHECK(!n48s_parse(out, nw, &copy, why, sizeof why) && copy.ep_id == m.ep_id, "guarded compute entry");
            n48s_free(&copy); free(out);
        }
        n48s_free(&m);
    }
}

static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }

// 4. the slots that become moving ones (n48_setcache.h): only single storage buffers, in the fixed order, never more than the device allows
static void slots(void) {
   static N48sRefl v, f; memset(&v, 0, sizeof v); memset(&f, 0, sizeof f);
   for (uint32_t b = 0; b < 8; b++) { v.bind[0][b] = (N48sBind){ .used = 1, .type = 7, .count = 1 }; f.bind[1][b] = (N48sBind){ .used = 1, .type = 7, .count = 1 }; }
   v.bind[0][2].type = 6; f.bind[1][4].count = 2; f.bind[1][3].used = 0;
   CHECK(n48s_moving_slots(&v, &f, 0) == 0 && !v.glRange[4], "no room, but a slot was taken");
   CHECK(n48s_moving_slots(&v, &f, 1) == 1 && v.glRange[4] == N48S_WHOLE && !v.glRange[3], "room for one");
   memset(v.glRange, 0, sizeof v.glRange);
   CHECK(n48s_moving_slots(&v, &f, 8) == 3, "three slots qualify");
   for (uint32_t b = 0; b < 8; b++) CHECK(!v.glRange[b] == !(b == 3 || b == 4) && !f.glRange[b] == (b != 2), "slot %u", b);
}
int main(void) {
   slots();
   check_index_guard();
   char why[256]; R = calloc(1, sizeof *R); if (!R) return 2;
   // 1. valid modules: the answers
   valid_module(0);
   CHECK(run(0, why, sizeof why) == 0, "valid vertex module refused: %s%s", why, R->why);
   CHECK(R->bind[0][2].used && R->bind[0][2].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && R->bind[0][2].count == 1, "uniform block at set 0 binding 2");
   CHECK(R->bind[0][3].used && R->bind[0][3].type == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER && R->bind[0][3].count == 4, "sampler array of 4 at binding 3 (count %u)", R->bind[0][3].count);
   CHECK(R->pc_size == 20, "push constants are 20 bytes (got %u)", R->pc_size);
   CHECK(R->maxset == 0, "highest set 0 (got %d)", R->maxset);
   CHECK(R->nva == 2 && R->va[0].location == 0 && R->va[0].format == VK_FORMAT_R32G32B32A32_SFLOAT && R->va[1].location == 1 && R->va[1].format == VK_FORMAT_R32G32B32_SFLOAT,
         "two vertex inputs, vec4 at 0 and vec3 at 1 (nva %d)", R->nva);
   { N48sMod m; CHECK(n48s_parse(W, NW, &m, why, sizeof why) == 0 && m.has_ep && m.ep_model == 0 && !strcmp(m.ep_name, "main"), "entry point main, vertex"); 
     m.budget = N48S_BUDGET; CHECK(n48s_tsize(&m, 5, 0) == 80, "struct {mat4 stride 16 @0, vec4 @64} is 80 bytes (got %u)", n48s_tsize(&m, 5, 0)); n48s_free(&m); }
   valid_module(4);
   CHECK(run(1, why, sizeof why) == 0 && R->nout == 2 && R->outmask == 3 && R->nva == 0, "fragment: two outputs, mask 3, no vertex inputs (nout %d mask %u)", R->nout, R->outmask);

   gl_block();
   CHECK(gl_range(1, 64) == 64, "GL scalar accesses at indices 0 and 15 require 64 bytes");
   CHECK(gl_range(0, 64) == 0 && gl_range(1, 63) == 0, "respect pipeline slot and storage range limits");
   I(12, 2, 18, 17, 8, 12);
   CHECK(gl_range(1, 64) == 64, "OpExtInst literal matching the buffer id is not a pointer use");
   I(65, 9, 15, 8, 3, 12);
   CHECK(gl_range(1, 128) == 0, "one data-dependent index makes the entire binding static");
   gl_block(); I(68, 2, 15, 8, 0);
   CHECK(gl_range(1, 128) == 0, "OpArrayLength observes the full original range");
   gl_block(); I(57, 2, 15, 16, 11);
   CHECK(gl_range(1, 128) == 0, "pointer passed to a function escapes the known accesses");
   gl_block(); I(43, 2, 17, 0xffffffffu); I(65, 9, 15, 8, 3, 17);
   CHECK(gl_range(1, UINT32_MAX) == 0, "a large index cannot wrap the range");
   gl_block(); I(59, 7, 17, 12); I(71, 17, 33, 19); I(71, 17, 34, 0); I(71, 17, 24);
   CHECK(gl_range(1, 128) == 0, "two variables sharing a binding keep the static descriptor");

   // 2a. too short, no magic, NULL
   { N48sMod m; CHECK(n48s_parse(NULL, 0, &m, why, sizeof why) == 1, "NULL module refused"); n48s_free(&m);
     begin(8); CHECK(n48s_parse(W, 4, &m, why, sizeof why) == 1, "four words refused"); n48s_free(&m);
     begin(8); W[0] = 0; CHECK(n48s_parse(W, NW, &m, why, sizeof why) == 1, "bad magic refused"); n48s_free(&m);
     begin(2000000); CHECK(n48s_parse(W, NW, &m, why, sizeof why) == 1, "an id bound of two million refused"); n48s_free(&m); }
   // 2b. every opcode this file reads, one word shorter than what it reads, as the LAST instruction of an exactly sized buffer
   { static const uint32_t ops[] = { 15, 71, 72, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 32, 43, 59, 5341 };
     for (unsigned k = 0; k < sizeof ops / sizeof ops[0]; k++) {
        const uint32_t need = n48s_need(ops[k]); CHECK(need >= 2, "opcode %u has a word count", ops[k]);
        for (uint32_t wc = 1; wc < need; wc++) {
           uint32_t *buf = malloc((5 + wc) * 4); buf[0] = 0x07230203; buf[1] = 0x10500; buf[2] = 0; buf[3] = 8; buf[4] = 0;
           buf[5] = (wc << 16) | ops[k]; for (uint32_t i = 1; i < wc; i++) buf[5 + i] = 3;
           N48sMod m; CHECK(n48s_parse(buf, 5 + wc, &m, why, sizeof why) == 1, "opcode %u with %u words refused", ops[k], wc); n48s_free(&m); free(buf);
        }
     } }
   // 2c. a decoration without its argument; an instruction longer than the module; an entry point name that never ends
   { N48sMod m;
     begin(8); I(71, 3, 33); CHECK(n48s_parse(W, NW, &m, why, sizeof why) == 0 && m.id[3].bind == -1, "OpDecorate Binding without a value changes nothing"); n48s_free(&m);
     begin(8); I(72, 3, 0, 35); CHECK(n48s_parse(W, NW, &m, why, sizeof why) == 0 && m.id[3].moff == NULL, "OpMemberDecorate Offset without a value changes nothing"); n48s_free(&m);
     begin(8); W[NW++] = (9u << 16) | 71; W[NW++] = 3; CHECK(n48s_parse(W, NW, &m, why, sizeof why) == 1, "an instruction longer than the module refused"); n48s_free(&m);
     begin(8); { uint32_t a[202]; a[0] = 0; a[1] = 1; for (int i = 2; i < 202; i++) a[i] = 0x41414141; ins(15, 202, a); }
     { uint32_t *buf = malloc(NW * 4); memcpy(buf, W, NW * 4);   // exactly sized: a read past the name is a read past the buffer
       CHECK(n48s_parse(buf, NW, &m, why, sizeof why) == 0 && strlen(m.ep_name) == sizeof m.ep_name - 1, "an endless entry point name is cut at %zu bytes", sizeof m.ep_name - 1); n48s_free(&m); free(buf); }
     begin(8); I(15, 0, 1, 0x41414141);   // one word of name, no NUL in it, last instruction
     { uint32_t *buf = malloc(NW * 4); memcpy(buf, W, NW * 4);
       CHECK(n48s_parse(buf, NW, &m, why, sizeof why) == 0 && !strcmp(m.ep_name, "AAAA"), "a name without its end is cut at the instruction's end (got '%s')", m.ep_name); n48s_free(&m); free(buf); } }
   // 2d. ids outside the table in every position of the valid module
   for (int stage = 0; stage < 3; stage++) for (uint32_t bad = 0; bad < 3; bad++) {
      valid_module(stage == 1 ? 4 : 0);
      const uint32_t v = bad == 0 ? 0 : bad == 1 ? 41 : 0xfffffff0u; int rc;
      for (size_t i = 5; i < NW; i++) { const uint32_t keep = W[i]; if ((keep >> 16) != 0 && (keep & 0xffff) < 6000 && keep > 0xffff) continue; W[i] = v; rc = run(stage, why, sizeof why); (void)rc; W[i] = keep; }
      checks++;
   }
   // 2e. a struct that contains itself 60000 times; an array of itself; a pointer chain to itself
   { begin(16); I(15, 0, 1, MAIN, 0);
     { static uint32_t a[60001]; a[0] = 5; for (int i = 1; i <= 60000; i++) a[i] = 5; ins(30, 60001, a); }
     I(72, 5, 4095, 35, 8); I(72, 5, 4096, 35, 8); I(72, 5, 70000, 35, 8);
     I(32, 6, 9, 5); I(59, 6, 7, 9);
     const clock_t t0 = clock(); const int rc = run(0, why, sizeof why); const double s = (double)(clock() - t0) / CLOCKS_PER_SEC;
     CHECK(rc == 0 && s < 5.0, "a push-constant struct of 60000 copies of itself ends (rc %d, %.2f s)", rc, s); }
   { begin(16); I(15, 0, 1, MAIN, 0); I(21, 2, 32, 0); I(43, 2, 3, 4); I(28, 4, 4, 3); I(32, 5, 2, 4); I(59, 5, 6, 2);
     CHECK(run(0, why, sizeof why) == 2 && strstr(R->why, "nested"), "an array of itself as a descriptor is refused (%s)", R->why); }
   { begin(16); I(15, 0, 1, MAIN, 0); I(21, 2, 32, 0); I(43, 2, 3, 4); I(28, 4, 4, 3); I(32, 5, 1, 4); I(59, 5, 6, 1); I(71, 6, 30, 0);
     CHECK(run(0, why, sizeof why) == 2, "an array of itself as a vertex input is refused"); }
   { begin(16); I(15, 4, 1, MAIN, 0); I(21, 2, 32, 0); I(43, 2, 3, 4); I(28, 4, 4, 3); I(32, 5, 3, 4); I(59, 5, 6, 3); I(71, 6, 30, 0);
     CHECK(run(1, why, sizeof why) == 2, "an array of itself as a fragment output is refused"); }
   { begin(16); I(15, 4, 1, MAIN, 0); I(22, 2, 32); I(23, 3, 2, 4); I(32, 5, 3, 3); I(59, 5, 6, 3); I(71, 6, 30, 0x7ffffff0);
     CHECK(run(1, why, sizeof why) == 2, "a fragment output at location two thousand million is refused"); }
   { begin(16); I(15, 0, 1, MAIN, 0); I(30, 5, 6); I(30, 5, 6, 6); I(30, 5);   // the same struct id defined three times
     CHECK(run(0, why, sizeof why) == 0, "a struct id defined again replaces the first definition"); }

   // 3. random modules
   { static const uint32_t ops[] = { 15, 71, 72, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 32, 43, 59, 5341, 71, 72, 59, 59, 32, 28, 30 };
     static const uint32_t deco[] = { 2, 3, 6, 7, 11, 24, 30, 33, 34, 35 }; int rcs[3] = { 0, 0, 0 };
     for (int it = 0; it < 30000; it++) {
        const uint32_t bound = 1 + rnd() % 24; begin(bound);
        const int n = 1 + (int)(rnd() % 40);
        for (int k = 0; k < n; k++) {
           const uint32_t op = ops[rnd() % (sizeof ops / sizeof ops[0])]; uint32_t a[12]; uint32_t na = rnd() % 11;
           if (rnd() % 4) { const uint32_t need = n48s_need(op); if (na + 1 < need) na = need - 1 + rnd() % 3; }
           for (uint32_t i = 0; i < na; i++) { const uint32_t r = rnd() % 16; a[i] = r < 10 ? rnd() % (bound + 2) : r < 12 ? deco[rnd() % 10] : r < 14 ? rnd() % 14 : r == 14 ? rnd() : 0xffffffffu - rnd() % 3; }
           ins(op, na, a);
        }
        uint32_t *buf = malloc(NW * 4); memcpy(buf, W, NW * 4);
        N48sMod m; why[0] = 0;
        if (n48s_parse(buf, NW, &m, why, sizeof why)) rcs[1]++; else { int bad = 0; for (int st = 0; st < 3; st++) bad |= n48s_reflect(&m, st, R); rcs[bad ? 2 : 0]++; }
        n48s_free(&m); free(buf);
     }
     CHECK(rcs[0] > 100 && rcs[1] > 100 && rcs[2] > 100, "the random modules reach all three outcomes (ok %d, parse refused %d, reflect refused %d)", rcs[0], rcs[1], rcs[2]);
     printf("random modules: %d reflected, %d refused by parse, %d refused by reflect\n", rcs[0], rcs[1], rcs[2]); }

   printf("test-spvrefl: %d checks, %d failed\n", checks, fails);
   free(R); return fails ? 1 : 0;
}
