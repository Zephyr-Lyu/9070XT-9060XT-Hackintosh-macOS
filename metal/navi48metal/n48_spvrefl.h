/* n48_spvrefl.h - minimal SPIR-V reflection for Navi48Metal pipeline creation (native #11 step 11e).
 * Ported from tools/native/shader-compile-census/compile-census.c (validated on 274/274 compositor-set modules):
 * descriptor sets/bindings from OpVariable + Decoration, push-constant size from member Offsets, vertex inputs from Location,
 * fragment colour outputs from Location/FragDepth. Names are prefixed n48s_. Header-only, static.
 *
 * The module is DATA, not trusted: it comes out of the translator for a shader an application supplied, or out of a cache file.
 * A module that is not valid SPIR-V must end in "return 1" with a reason, never in a read outside the buffer or the id table:
 *   - every instruction is checked for the operands this file reads from it (N48S_NEED) before they are read;
 *   - an id is looked up only through n48s_at(): 0 or anything above the bound is one shared "unknown" entry;
 *   - a struct member's decorations are read only below N48S_MAXMEM, where they were stored;
 *   - type walks are bounded (n48s_tsize: depth and a call budget; array chains: N48S_MAXHOPS), so a type that contains
 *     itself ends instead of running for ever;
 *   - allocations are checked.
 * test-spvrefl.c feeds it valid, truncated and self-referencing modules (and random ones) under the address sanitizer. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef N48S_NO_VULKAN_H   /* the host test brings the few Vulkan names this file uses itself */
#include <vulkan/vulkan.h>
#endif
#define N48S_MAXMEM  4096u    /* struct members whose Offset / MatrixStride decorations are kept */
#define N48S_MAXHOPS 64u      /* nested array types followed from one variable */
#define N48S_BUDGET  200000u  /* n48s_tsize calls for one n48s_reflect */

/* ------------------------------------------------------------------------------------------------ SPIR-V model */
typedef struct {
   uint32_t op;        /* defining opcode (0 = unknown) */
   uint32_t width, n;  /* int/float width; vector/matrix/struct member count; array length id */
   uint32_t elem;      /* element / pointee / sampled type */
   uint32_t sc;        /* storage class (variable, pointer) */
   uint32_t dim, sampled, ms; /* ms: OpTypeImage MS operand (roadmap-4k160 Metal 38) */
   uint32_t cval;      /* OpConstant low word */
   uint32_t *mem;      /* struct members */
   uint32_t *moff, *mstride; /* member Offset / MatrixStride decorations (0xffffffff = none) */
   int set, bind, loc, builtin; /* -1 = none */
   int block, bufblock;
   int nw;             /* Metal 280: OpDecorate NonWritable on this variable (the translator marks buffers the body never writes) */
   uint32_t stride;    /* ArrayStride */
} N48sId;

typedef struct {
   uint32_t bound;
   N48sId *id;
   uint32_t ep_model, ep_id; char ep_name[128]; int has_ep;
   N48sId junk;        /* what an id outside 1..bound stands for: written to while parsing, "unknown" (op 0) afterwards */
   uint32_t budget;    /* n48s_tsize calls left */
} N48sMod;

static void n48s_unknown(N48sId *x) { memset(x, 0, sizeof *x); x->set = x->bind = x->loc = x->builtin = -1; }
/* the entry of an id; never outside the table */
static N48sId *n48s_at(N48sMod *m, uint32_t id) { return (id != 0 && id <= m->bound && m->id) ? &m->id[id] : &m->junk; }
/* words (the instruction's own word included) an opcode must have for the operands n48s_parse reads from it; 0 = not read */
static uint32_t n48s_need(uint32_t op)
{
   switch (op) {
   case 15: return 4;                 /* OpEntryPoint: model, id, at least one word of name */
   case 71: return 3;                 /* OpDecorate: target, decoration (its argument is checked where it is read) */
   case 72: return 4;                 /* OpMemberDecorate: struct, member, decoration */
   case 20: case 26: case 5341: case 30: return 2;
   case 21: case 22: case 27: case 29: return 3;
   case 23: case 24: case 28: case 32: case 43: case 59: return 4;
   case 25: return 8;                 /* OpTypeImage: ... MS at a[5], Sampled at a[6] */
   }
   return 0;
}
static uint32_t n48s_mul(uint32_t a, uint32_t b) { const uint64_t p = (uint64_t)a * b; return p > 0xffffffffull ? 0xffffffffu : (uint32_t)p; }


static int n48s_parse(const uint32_t *w, size_t nw, N48sMod *m, char *why, size_t whyn)
{
   memset(m, 0, sizeof *m); n48s_unknown(&m->junk);
   if (!w || nw < 5) { snprintf(why, whyn, "SPIR-V module of %zu words", nw); return 1; }
   if (w[0] != 0x07230203) { snprintf(why, whyn, "bad SPIR-V magic"); return 1; }
   if (w[3] > 1000000) { snprintf(why, whyn, "id bound %u", w[3]); return 1; }
   m->id = calloc((size_t)w[3] + 1, sizeof(N48sId));
   if (!m->id) { snprintf(why, whyn, "no memory for %u ids", w[3]); return 1; }
   m->bound = w[3];
   for (uint32_t i = 0; i <= m->bound; i++) { m->id[i].set = m->id[i].bind = m->id[i].loc = m->id[i].builtin = -1; }
   /* pass 1: decorations and definitions (decorations may precede type defs, so member arrays are sized lazily) */
   size_t p = 5;
   while (p < nw) {
      uint32_t op = w[p] & 0xffff, wc = w[p] >> 16;
      if (!wc || wc > nw - p) { snprintf(why, whyn, "truncated instruction at word %zu", p); return 1; }
      if (wc < n48s_need(op)) { snprintf(why, whyn, "instruction %u at word %zu has %u words", op, p, wc); return 1; }
      const uint32_t *a = w + p + 1;
      #define ID(x) n48s_at(m, (x))
      switch (op) {
      case 15: /* OpEntryPoint model id name... */
         if (!m->has_ep) {
            m->has_ep = 1; m->ep_model = a[0]; m->ep_id = a[1];
            size_t nb = (size_t)(wc - 3) * 4;   /* the name's bytes inside this instruction */
            if (nb > sizeof m->ep_name - 1) nb = sizeof m->ep_name - 1;
            memcpy(m->ep_name, (const char *)&a[2], nb); m->ep_name[nb] = 0;
         }
         break;
      case 71: { /* OpDecorate target decoration [args] */
         N48sId *t = ID(a[0]);
         const int arg = wc >= 4;   /* the decoration has an argument word */
         switch (a[1]) {
         case 11: if (arg) t->builtin = (int)a[2]; break;
         case 33: if (arg) t->bind = (int)a[2]; break;
         case 34: if (arg) t->set = (int)a[2]; break;
         case 30: if (arg) t->loc = (int)a[2]; break;
         case 2: t->block = 1; break;
         case 3: t->bufblock = 1; break;
         case 6: if (arg) t->stride = a[2]; break;
         case 24: t->nw = 1; break;   /* Metal 280: NonWritable */
         }
         break; }
      case 72: { /* OpMemberDecorate struct member decoration [args] */
         N48sId *t = ID(a[0]); uint32_t mi = a[1];
         if (mi < N48S_MAXMEM && wc >= 5) {
            if (!t->moff) {
               t->moff = malloc(N48S_MAXMEM * 4); t->mstride = malloc(N48S_MAXMEM * 4);
               if (!t->moff || !t->mstride) { free(t->moff); free(t->mstride); t->moff = t->mstride = NULL; snprintf(why, whyn, "no memory for member decorations"); return 1; }
               memset(t->moff, 0xff, N48S_MAXMEM * 4); memset(t->mstride, 0xff, N48S_MAXMEM * 4);
            }
            if (a[2] == 35) t->moff[mi] = a[3];
            if (a[2] == 7) t->mstride[mi] = a[3]; /* MatrixStride */
         }
         break; }
      case 21: { N48sId *t = ID(a[0]); t->op = op; t->width = a[1]; break; }
      case 22: { N48sId *t = ID(a[0]); t->op = op; t->width = a[1]; break; }
      case 20: { N48sId *t = ID(a[0]); t->op = op; t->width = 32; break; }
      case 23: case 24: { N48sId *t = ID(a[0]); t->op = op; t->elem = a[1]; t->n = a[2]; break; }
      case 25: { N48sId *t = ID(a[0]); t->op = op; t->elem = a[1]; t->dim = a[2]; t->ms = a[5]; t->sampled = a[6]; break; }
      case 26: case 5341: { N48sId *t = ID(a[0]); t->op = op; break; } /* M72: OpTypeAccelerationStructureKHR */
      case 27: { N48sId *t = ID(a[0]); t->op = op; t->elem = a[1]; break; }
      case 28: { N48sId *t = ID(a[0]); t->op = op; t->elem = a[1]; t->n = a[2]; break; }
      case 29: { N48sId *t = ID(a[0]); t->op = op; t->elem = a[1]; break; }
      case 30: { N48sId *t = ID(a[0]); free(t->mem); t->op = 0; t->n = 0;   /* a second definition of the id replaces the first */
                 t->mem = malloc(4 * ((size_t)wc - 2 + 1));
                 if (!t->mem) { snprintf(why, whyn, "no memory for a struct of %u members", wc - 2); return 1; }
                 t->op = op; t->n = wc - 2; for (uint32_t k = 0; k < t->n; k++) t->mem[k] = a[1 + k]; break; }
      case 32: { N48sId *t = ID(a[0]); t->op = op; t->sc = a[1]; t->elem = a[2]; break; }
      case 43: /* OpConstant type id value */ { N48sId *t = ID(a[1]); t->op = op; t->cval = a[2]; break; }
      case 59: /* OpVariable type id sc */ { N48sId *t = ID(a[1]); t->op = op; t->elem = a[0]; t->sc = a[2]; break; }
      }
      p += wc;
   }
   /* struct member decorations were attached to the struct id before its definition: nothing more to do (same N48sId slot). */
   free(m->junk.mem); free(m->junk.moff); free(m->junk.mstride); n48s_unknown(&m->junk);   /* ids outside the table: unknown from here on */
   return 0;
}

static uint32_t n48s_tsize(N48sMod *m, uint32_t t, int depth)
{
   if (depth > 32 || t == 0 || t > m->bound) return 0;
   if (m->budget == 0) return 0;   /* a type that contains itself: stop instead of walking it again and again */
   m->budget--;
   N48sId *x = n48s_at(m, t);
   switch (x->op) {
   case 21: case 22: return (x->width > 0xffffff00u ? 0 : (x->width + 7) / 8);
   case 20: return 4;
   case 23: return n48s_mul(x->n, n48s_tsize(m, x->elem, depth + 1));
   case 24: return n48s_mul(x->n, n48s_tsize(m, x->elem, depth + 1));
   case 28: { N48sId *len = n48s_at(m, x->n); uint32_t es = x->stride ? x->stride : n48s_tsize(m, x->elem, depth + 1); return n48s_mul(len->cval, es); }
   case 29: return 0;
   case 32: return 8;
   case 30: {
      uint32_t mx = 0;
      if (!x->mem) return 0;
      for (uint32_t k = 0; k < x->n; k++) {
         if (m->budget == 0) break;   /* each member costs one: the loop itself must end too, not only the calls it makes */
         m->budget--;
         const int deco = k < N48S_MAXMEM;   /* decorations are stored for the first N48S_MAXMEM members only */
         uint32_t off = (deco && x->moff && x->moff[k] != 0xffffffffu) ? x->moff[k] : 0;
         uint32_t s = n48s_tsize(m, x->mem[k], depth + 1);
         /* a matrix member with a MatrixStride occupies n * stride */
         N48sId *mt = n48s_at(m, x->mem[k]);
         if (mt->op == 24 && deco && x->mstride && x->mstride[k] != 0xffffffffu) s = n48s_mul(mt->n, x->mstride[k]);
         const uint64_t end = (uint64_t)off + s;
         if (end > 0xffffffffull) return 0xffffffffu;
         if ((uint32_t)end > mx) mx = (uint32_t)end;
      }
      return mx; }
   }
   return 0;
}

/* ------------------------------------------------------------------------------------------------ layout */
#define N48S_MAXSET 32
#define N48S_MAXBIND 1024
typedef struct { int used; VkDescriptorType type; uint32_t count; int ms; int wr; } N48sBind;   /* wr (Metal 280): a variable of this binding is not NonWritable (the shader may write it) */   /* ms: a sampled image declared multisampled (texture2d_ms), Metal 38 */
typedef struct {
   N48sBind bind[N48S_MAXSET][N48S_MAXBIND]; int maxset;
   uint32_t pc_size;
   VkVertexInputAttributeDescription va[32]; VkVertexInputBindingDescription vb[32]; int nva;
   int nout; int frag_depth; uint32_t outmask;   /* outmask: bit n set = the fragment stage writes output Location n (11e-2: an unwritten attachment keeps its contents, Metal semantics) */
   char why[256];
} N48sRefl;

static VkFormat n48s_fmt(N48sMod *m, uint32_t ty, uint32_t *ncomp)
{
   N48sId *x = n48s_at(m, ty); uint32_t n = 1;
   if (x->op == 23) { n = x->n; x = n48s_at(m, x->elem); }
   *ncomp = n;
   int flt = x->op == 22, sgn = 0;
   (void)sgn;
   /* OpTypeInt signedness is not stored: treat ints as UINT unless width says otherwise (dummy formats are fine) */
   if (flt && x->width == 32) { static const VkFormat f[] = { 0, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT }; return f[n > 4 ? 4 : n]; }
   if (flt && x->width == 16) { static const VkFormat f[] = { 0, VK_FORMAT_R16_SFLOAT, VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R16G16B16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT }; return f[n > 4 ? 4 : n]; }
   if (flt && x->width == 64) { static const VkFormat f[] = { 0, VK_FORMAT_R64_SFLOAT, VK_FORMAT_R64G64_SFLOAT, VK_FORMAT_R64G64B64_SFLOAT, VK_FORMAT_R64G64B64A64_SFLOAT }; return f[n > 4 ? 4 : n]; }
   if (x->op == 21 && x->width == 32) { static const VkFormat f[] = { 0, VK_FORMAT_R32_UINT, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32B32_UINT, VK_FORMAT_R32G32B32A32_UINT }; return f[n > 4 ? 4 : n]; }
   if (x->op == 21 && x->width == 16) { static const VkFormat f[] = { 0, VK_FORMAT_R16_UINT, VK_FORMAT_R16G16_UINT, VK_FORMAT_R16G16B16_UINT, VK_FORMAT_R16G16B16A16_UINT }; return f[n > 4 ? 4 : n]; }
   if (x->op == 21 && x->width == 8) { static const VkFormat f[] = { 0, VK_FORMAT_R8_UINT, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8B8_UINT, VK_FORMAT_R8G8B8A8_UINT }; return f[n > 4 ? 4 : n]; }
   return VK_FORMAT_R32G32B32A32_SFLOAT;
}

/* returns 0 ok, 1 = layout failure (reason in r->why) */
static int n48s_reflect(N48sMod *m, int stage /* 0 v, 1 f, 2 k */, N48sRefl *r)
{
   memset(r, 0, sizeof *r);
   r->maxset = -1;
   m->budget = N48S_BUDGET;
   for (uint32_t i = 1; i <= m->bound; i++) {
      N48sId *v = n48s_at(m, i);
      if (v->op != 59) continue;
      N48sId *ptr = n48s_at(m, v->elem);
      uint32_t pointee = ptr->elem;
      if (v->sc == 9) { /* PushConstant */
         uint32_t s = n48s_tsize(m, pointee, 0); s = (s + 3) & ~3u;
         if (s > r->pc_size) r->pc_size = s;
      } else if (v->sc == 0 || v->sc == 2 || v->sc == 12) { /* UniformConstant, Uniform, StorageBuffer */
         uint32_t count = 1, t = pointee, hops = 0;
         while (n48s_at(m, t)->op == 28 || n48s_at(m, t)->op == 29) {
            if (++hops > N48S_MAXHOPS) { snprintf(r->why, sizeof r->why, "descriptor variable %%%u: array types nested more than %u deep", i, N48S_MAXHOPS); return 1; }
            if (n48s_at(m, t)->op == 28) { const uint32_t c = n48s_at(m, n48s_at(m, t)->n)->cval; count = n48s_mul(count, c ? c : 1); }
            t = n48s_at(m, t)->elem;
         }
         N48sId *x = n48s_at(m, t);
         VkDescriptorType dt;
         if (x->op == 30) dt = (v->sc == 12 || x->bufblock) ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
         else if (x->op == 25) {
            if (x->dim == 6) dt = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
            else if (x->dim == 5) dt = x->sampled == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
            else dt = x->sampled == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
         }
         else if (x->op == 5341) dt = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR; /* M72 */
         else if (x->op == 26) dt = VK_DESCRIPTOR_TYPE_SAMPLER;
         else if (x->op == 27) dt = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
         else { snprintf(r->why, sizeof r->why, "unrecognised descriptor variable %%%u (sc %u, pointee op %u)", i, v->sc, x->op); return 1; }
         int set = v->set < 0 ? 0 : v->set, b = v->bind < 0 ? 0 : v->bind;
         if (set >= N48S_MAXSET) { snprintf(r->why, sizeof r->why, "set %d >= %d", set, N48S_MAXSET); return 1; }
         if (b >= N48S_MAXBIND) { snprintf(r->why, sizeof r->why, "binding %d >= %d", b, N48S_MAXBIND); return 1; }
         N48sBind *bd = &r->bind[set][b];
         if (bd->used && bd->type != dt) { snprintf(r->why, sizeof r->why, "set %d binding %d used as two descriptor types", set, b); return 1; }
         const int ms = x->op == 25 && dt == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && x->ms == 1;
         if (bd->used && bd->ms != ms) { snprintf(r->why, sizeof r->why, "set %d binding %d used as a multisampled and a single-sampled image", set, b); return 1; }
         if (!bd->used || count > bd->count) bd->count = count;
         bd->used = 1; bd->type = dt; bd->ms = ms;
         if (!v->nw) bd->wr = 1;   /* Metal 280 */
         if (set > r->maxset) r->maxset = set;
      } else if (v->sc == 1 && v->builtin < 0) { /* Input */
         if (stage != 0) continue;
         if (v->loc < 0) continue;
         uint32_t t = pointee, reps = 1, hops = 0;
         while (n48s_at(m, t)->op == 28) {
            if (++hops > N48S_MAXHOPS) { snprintf(r->why, sizeof r->why, "vertex input %%%u: array types nested more than %u deep", i, N48S_MAXHOPS); return 1; }
            const uint32_t c = n48s_at(m, n48s_at(m, t)->n)->cval; reps = n48s_mul(reps, c ? c : 1); t = n48s_at(m, t)->elem;
         }
         uint32_t cols = 1;
         if (n48s_at(m, t)->op == 24) { cols = n48s_at(m, t)->n; t = n48s_at(m, t)->elem; }
         uint32_t nc; VkFormat f = n48s_fmt(m, t, &nc);
         uint32_t slots = (n48s_at(m, n48s_at(m, t)->op == 23 ? n48s_at(m, t)->elem : t)->width == 64 && nc > 2) ? 2 : 1;
         const uint32_t total = n48s_mul(reps, cols);
         for (uint32_t k = 0; k < total; k++) {
            int loc = v->loc + (int)(k * slots);
            if (loc >= 32 || r->nva >= 32) { snprintf(r->why, sizeof r->why, "vertex input location %d >= 32", loc); return 1; }
            r->va[r->nva] = (VkVertexInputAttributeDescription){ (uint32_t)loc, (uint32_t)loc, f, 0 };
            r->vb[r->nva] = (VkVertexInputBindingDescription){ (uint32_t)loc, 32, VK_VERTEX_INPUT_RATE_VERTEX };
            r->nva++;
         }
      } else if (v->sc == 3 && stage == 1) { /* Output of a fragment shader */
         if (v->builtin == 22) { r->frag_depth = 1; continue; }
         if (v->builtin >= 0 || v->loc < 0) continue;
         uint32_t t = pointee, reps = 1, hops = 0;
         while (n48s_at(m, t)->op == 28) {
            if (++hops > N48S_MAXHOPS) { snprintf(r->why, sizeof r->why, "fragment output %%%u: array types nested more than %u deep", i, N48S_MAXHOPS); return 1; }
            const uint32_t c = n48s_at(m, n48s_at(m, t)->n)->cval; reps = n48s_mul(reps, c ? c : 1); t = n48s_at(m, t)->elem;
         }
         if (v->loc > 64 || reps > 64) { snprintf(r->why, sizeof r->why, "fragment output %%%u at location %d with %u elements", i, v->loc, reps); return 1; }
         if (v->loc + (int)reps > r->nout) r->nout = v->loc + (int)reps;
         for (uint32_t k = 0; k < reps && v->loc + k < 32; k++) r->outmask |= 1u << (v->loc + k);
      }
   }
   if (r->nout > 8) { snprintf(r->why, sizeof r->why, "fragment outputs need %d color attachments (> 8)", r->nout); return 1; }
   return 0;
}


static void n48s_free(N48sMod *m)
{
   free(m->junk.mem); free(m->junk.moff); free(m->junk.mstride); n48s_unknown(&m->junk);   /* a parse that stopped half way */
   if (!m->id) return;
   for (uint32_t k = 0; k <= m->bound; k++) { free(m->id[k].mem); free(m->id[k].moff); free(m->id[k].mstride); }
   free(m->id); m->id = NULL;
}
