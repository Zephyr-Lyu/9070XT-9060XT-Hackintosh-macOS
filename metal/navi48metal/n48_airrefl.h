// n48_airrefl.h - Metal 177 (21 Nov 2026): the binding reflection of a function whose library carries NO reflection data, read from
// the AIR metadata of its bitcode (as LLVM text from the translator library's reader).
//
// Why: League of Legends ships stripped metallibs (no -reflectionData). It creates its pipelines with options:reflection: and binds
// every buffer, texture and sampler BY NAME, and fills its constant buffers member by member (PerFramePixelCB.vCamera ...). Metal 140
// hands out Apple's own reflection when the library has reflection data; for a stripped library it had nothing, the game bound nothing
// and its picture stayed black. The compiler leaves everything the reflection needs in the module's metadata:
//   !air.vertex / !air.fragment / !air.kernel = !{!N}            !N = !{ptr @fn, <outputs>, !ARGS}  (kernel: !{ptr @fn, !{}, !ARGS})
//   !ARGS = !{!a0, !a1, ...}
//   buffer:  !{i32 argno, !"air.buffer", !"air.buffer_size", i32 512, !"air.location_index", i32 17, i32 1, !"air.read",
//             !"air.address_space", i32 2, !"air.struct_type_info", !S, !"air.arg_type_size", i32 512,
//             !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"U", !"air.arg_name", !"Globals"}
//   texture: !{i32 argno, !"air.texture", !"air.location_index", i32 20, i32 4, !"air.sample",
//             !"air.arg_type_name", !"array<texture2d<float, sample>, 4>", !"air.arg_name", !"TA"}
//   sampler: !{i32 argno, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"Smp"}
//   struct:  !S = !{[!"air.struct_type_info", !T,] i32 offset, i32 size, i32 count, !"typename", !"member", ...}
//            (size = one element; count 0 = not an array; the optional struct_type_info describes the member that follows it)
// League of Legends' buffers carry no air.address_space; then the parameter's `ptr addrspace(N)` in the define line decides.
// Pure C (host-tested in test-airrefl.m against Apple's reflection of the same shader, lol-test/truth_*.txt).
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

enum { N48AIR_BUFFER = 0, N48AIR_TGMEM = 1, N48AIR_TEXTURE = 2, N48AIR_SAMPLER = 3 };   // = MTLBindingType
enum { N48AIR_MAXARG = 128, N48AIR_MAXMEM = 8192, N48AIR_MAXST = 1024, N48AIR_NAME = 128 };

typedef struct { char name[N48AIR_NAME], tname[64]; uint32_t off, size, count; int st; } n48air_member;   // st: struct index or -1
typedef struct { int first, n; } n48air_struct;
typedef struct {
    int kind; char name[N48AIR_NAME], tname[N48AIR_NAME];
    uint32_t argno, index, count, access, size, align, addrspace, hasSize; int st;
    int byval;   // Metal 219: an OpenCL by-value argument ("air.constant")
} n48air_arg;
typedef struct {
    n48air_arg arg[N48AIR_MAXARG]; int narg;
    n48air_member mem[N48AIR_MAXMEM]; int nmem;
    n48air_struct st[N48AIR_MAXST]; int nst;
    int stage;   // 1 vertex, 2 fragment, 3 kernel
} n48air_fn;

// ---- metadata lines: "!N = [distinct ]!{ ... }" -----------------------------------------------------------------------------------
typedef struct { const char *text; size_t len; const char **line; uint32_t nline; } n48air_md;

static inline int n48air_md_open(n48air_md *md, const char *text, size_t len) {
    memset(md, 0, sizeof *md); md->text = text; md->len = len;
    uint32_t maxid = 0;
    for (size_t i = 0; i + 1 < len; i++) {
        if ((i == 0 || text[i - 1] == '\n') && text[i] == '!' && text[i + 1] >= '0' && text[i + 1] <= '9') {
            uint32_t id = (uint32_t)strtoul(text + i + 1, NULL, 10); if (id > maxid) maxid = id;
        }
    }
    if (maxid > 4000000u) return -1;
    md->nline = maxid + 1; md->line = (const char **)calloc(md->nline, sizeof(char *));
    if (!md->line) return -1;
    for (size_t i = 0; i + 1 < len; i++) {
        if ((i == 0 || text[i - 1] == '\n') && text[i] == '!' && text[i + 1] >= '0' && text[i + 1] <= '9') {
            char *e; uint32_t id = (uint32_t)strtoul(text + i + 1, &e, 10);
            if (id < md->nline && !strncmp(e, " = ", 3)) md->line[id] = e + 3;
        }
    }
    return 0;
}
static inline void n48air_md_close(n48air_md *md) { free(md->line); md->line = NULL; }

// Tokens of one tuple body: I (i32 / i64 constant), S (string, unescaped), R (!N reference), P (ptr @name), O (anything else).
typedef struct { char k; uint64_t v; char s[N48AIR_NAME]; } n48air_tok;

// The body after "!{" up to its matching "}" (no nested tuples in the nodes we read; a nested "!{" is skipped as O).
static inline int n48air_tokens(const char *p, const char *end, n48air_tok *t, int max) {
    while (p < end && *p != '{') p++;
    if (p >= end) return -1;
    p++; int n = 0;
    while (p < end && *p != '}' && *p != '\n') {
        while (p < end && (*p == ' ' || *p == ',')) p++;
        if (p >= end || *p == '}' || *p == '\n') break;
        if (n >= max) return -1;
        n48air_tok *k = &t[n]; memset(k, 0, sizeof *k);
        if (!strncmp(p, "!\"", 2)) {   // string
            k->k = 'S'; p += 2; size_t o = 0;
            while (p < end && *p != '"') {
                char c = *p++;
                if (c == '\\' && p + 1 < end) {   // \HH escape
                    char h[3] = { p[0], p[1], 0 }; c = (char)strtol(h, NULL, 16); p += 2;
                }
                if (o + 1 < sizeof k->s) k->s[o++] = c;
            }
            k->s[o] = 0; if (p < end) p++;
        } else if (*p == '!' && p[1] >= '0' && p[1] <= '9') {
            k->k = 'R'; k->v = strtoull(p + 1, (char **)&p, 10);
        } else if (!strncmp(p, "i32 ", 4) || !strncmp(p, "i64 ", 4) || !strncmp(p, "i1 ", 3) || !strncmp(p, "i8 ", 3) || !strncmp(p, "i16 ", 4)) {
            while (*p != ' ') p++;
            p++; k->k = 'I'; k->v = (uint64_t)strtoll(p, (char **)&p, 10);
        } else if (!strncmp(p, "ptr @", 5)) {
            k->k = 'P'; p += 5; size_t o = 0;
            if (*p == '"') { p++; while (p < end && *p != '"') { if (o + 1 < sizeof k->s) k->s[o++] = *p; p++; } if (p < end) p++; }
            else while (p < end && *p != ',' && *p != '}' && *p != ' ') { if (o + 1 < sizeof k->s) k->s[o++] = *p; p++; }
            k->s[o] = 0;
        } else {   // skip one operand (nested tuple, null, constant expression); a typed function pointer "<type>* @name" is a P
            k->k = 'O'; int depth = 0; const char *b = p;
            while (p < end && *p != '\n') {
                if (*p == '{' || *p == '(' || *p == '[' || *p == '<') depth++;
                else if (*p == '}' || *p == ')' || *p == ']' || *p == '>') { if (!depth) break; depth--; }
                else if (*p == ',' && !depth) break;
                p++;
            }
            const char *at = NULL; for (const char *q = b; q < p; q++) if (q[0] == '*' && q + 2 < p && q[1] == ' ' && q[2] == '@') at = q + 3;
            if (at) {
                k->k = 'P'; size_t o = 0; const char *q = at;
                if (*q == '"') { q++; while (q < p && *q != '"') { if (o + 1 < sizeof k->s) k->s[o++] = *q; q++; } }
                else while (q < p && *q != ',' && *q != '}' && *q != ' ') { if (o + 1 < sizeof k->s) k->s[o++] = *q; q++; }
                k->s[o] = 0;
            }
        }
        n++;
    }
    return n;
}
static inline int n48air_node(const n48air_md *md, uint64_t id, n48air_tok *t, int max) {
    if (id >= md->nline || !md->line[id]) return -1;
    const char *p = md->line[id], *end = md->text + md->len, *nl = memchr(p, '\n', (size_t)(end - p));
    return n48air_tokens(p, nl ? nl : end, t, max);
}

// MTLDataType of a scalar / vector / matrix type name; 0 = unknown.
static inline uint32_t n48air_dtype(const char *n) {
    if (!strncmp(n, "packed_", 7)) n += 7;
    static const struct { const char *s; uint32_t base; } T[] = {
        {"float", 3}, {"half", 16}, {"int", 29}, {"uint", 33}, {"short", 37}, {"ushort", 41}, {"char", 45}, {"uchar", 49}, {"bool", 53},
        {"long", 81}, {"ulong", 85},
    };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        size_t l = strlen(T[i].s);
        if (strncmp(n, T[i].s, l)) continue;
        const char *r = n + l;
        if (!*r) return T[i].base;
        if (r[0] >= '2' && r[0] <= '4' && !r[1]) return T[i].base + (uint32_t)(r[0] - '1');
        if ((T[i].base == 3 || T[i].base == 16) && r[0] >= '2' && r[0] <= '4' && r[1] == 'x' && r[2] >= '2' && r[2] <= '4' && !r[3])
            return T[i].base + 4u + (uint32_t)(r[0] - '2') * 3u + (uint32_t)(r[2] - '2');
    }
    if (!strcmp(n, "atomic_int")) return 29;
    if (!strcmp(n, "atomic_uint")) return 33;
    return 0;
}

// One struct node -> st index (cached by node id through the 'seen' table). -1 = malformed.
static inline int n48air_struct_of(const n48air_md *md, n48air_fn *f, uint64_t id, int64_t *seen, int depth) {
    if (depth > 16 || id >= md->nline) return -1;
    for (int i = 0; i < f->nst; i++) if (seen[i] == (int64_t)id) return i;
    n48air_tok *t = (n48air_tok *)malloc(sizeof(n48air_tok) * 4096); if (!t) return -1;
    int n = n48air_node(md, id, t, 4096);
    if (n < 0 || f->nst >= N48AIR_MAXST) { free(t); return -1; }
    const int si = f->nst++; seen[si] = (int64_t)id;
    // members are appended after the nested structs are built, so collect first
    typedef struct { uint32_t off, size, count; const char *tn, *nm; int64_t sub; } M;
    M *ms = (M *)malloc(sizeof(M) * 1024); int nm = 0; int64_t pending = -1;
    if (!ms) { free(t); return -1; }
    for (int i = 0; i < n; ) {
        if (t[i].k == 'S' && i + 1 < n && t[i + 1].k == 'R') { if (!strcmp(t[i].s, "air.struct_type_info")) pending = (int64_t)t[i + 1].v; i += 2; continue; }
        if (t[i].k == 'S') { i++; continue; }   // another key (e.g. "air.indirect_argument") without a member after it
        if (i + 4 < n && t[i].k == 'I' && t[i + 1].k == 'I' && t[i + 2].k == 'I' && t[i + 3].k == 'S' && t[i + 4].k == 'S' && nm < 1024) {
            ms[nm].off = (uint32_t)t[i].v; ms[nm].size = (uint32_t)t[i + 1].v; ms[nm].count = (uint32_t)t[i + 2].v;
            ms[nm].tn = t[i + 3].s; ms[nm].nm = t[i + 4].s; ms[nm].sub = pending; pending = -1; nm++; i += 5; continue;
        }
        i++;
    }
    int sub[1024];
    for (int k = 0; k < nm; k++) sub[k] = ms[k].sub >= 0 ? n48air_struct_of(md, f, (uint64_t)ms[k].sub, seen, depth + 1) : -1;
    if (f->nmem + nm > N48AIR_MAXMEM) { free(ms); free(t); return -1; }
    f->st[si].first = f->nmem; f->st[si].n = nm;
    for (int k = 0; k < nm; k++) {
        n48air_member *m = &f->mem[f->nmem++];
        snprintf(m->name, sizeof m->name, "%s", ms[k].nm); snprintf(m->tname, sizeof m->tname, "%s", ms[k].tn);
        m->off = ms[k].off; m->size = ms[k].size; m->count = ms[k].count; m->st = sub[k];
    }
    free(ms); free(t);
    return si;
}

// The address space of parameter argno in "define ... @fn(...)": 0 = not found.
static inline uint32_t n48air_param_as(const char *text, size_t len, const char *fn, uint32_t argno) {
    char key[N48AIR_NAME + 4]; snprintf(key, sizeof key, "@%s(", fn);
    const char *p = text, *end = text + len;
    for (;;) {
        const char *d = strstr(p, "define "); if (!d || d >= end) return 0;
        const char *nl = memchr(d, '\n', (size_t)(end - d)); if (!nl) nl = end;
        const char *k = strstr(d, key);
        if (k && k < nl) {
            const char *q = k + strlen(key); uint32_t i = 0; int depth = 0; const char *start = q;
            for (; q < nl; q++) {
                if (*q == '(' || *q == '[' || *q == '{' || *q == '<') depth++;
                else if ((*q == ')' || *q == ']' || *q == '}' || *q == '>') && depth) depth--;
                else if ((*q == ',' && !depth) || (*q == ')' && !depth)) {
                    if (i == argno) {
                        const char *a = strstr(start, "addrspace(");
                        return (a && a < q) ? (uint32_t)strtoul(a + 10, NULL, 10) : 0;
                    }
                    i++; start = q + 1; if (*q == ')') break;
                }
            }
            return 0;
        }
        p = nl;
    }
}

// Parses the bindings of fn (NULL = the first function of the stage lists). 0 = ok.
static inline int n48air_parse(const char *text, size_t len, const char *fn, n48air_fn *f) {
    memset(f, 0, sizeof *f);
    n48air_md md; if (n48air_md_open(&md, text, len)) return -1;
    static const char *S[] = { "!air.vertex = ", "!air.fragment = ", "!air.kernel = " };
    uint64_t args = 0; char name[N48AIR_NAME] = "";
    n48air_tok t[256];
    for (int s = 0; s < 3 && !args; s++) {
        const char *l = strstr(text, S[s]); if (!l || l >= text + len) continue;
        const char *nl = memchr(l, '\n', (size_t)(text + len - l));
        n48air_tok list[64]; int nl2 = n48air_tokens(l, nl ? nl : text + len, list, 64);
        for (int i = 0; i < nl2 && !args; i++) {
            if (list[i].k != 'R') continue;
            int n = n48air_node(&md, list[i].v, t, 256);
            if (n < 2 || t[0].k != 'P') continue;
            if (fn && strcmp(fn, t[0].s)) continue;
            if (t[n - 1].k != 'R') continue;
            args = t[n - 1].v; snprintf(name, sizeof name, "%s", t[0].s); f->stage = s + 1;
        }
    }
    if (!args) { n48air_md_close(&md); return -2; }
    n48air_tok al[N48AIR_MAXARG + 8]; int na = n48air_node(&md, args, al, N48AIR_MAXARG + 8);
    int64_t *seen = (int64_t *)malloc(sizeof(int64_t) * N48AIR_MAXST);
    if (na < 0 || !seen) { free(seen); n48air_md_close(&md); return -3; }
    for (int i = 0; i < na; i++) {
        if (al[i].k != 'R') continue;
        int n = n48air_node(&md, al[i].v, t, 256);
        if (n < 2 || t[0].k != 'I' || t[1].k != 'S') continue;
        // Metal 218: OpenCL kernels (Apple's OpenCL runs on Metal) pass every by-value argument (int, float4, a struct) as
        // "air.constant" = a constant-address-space buffer the runtime fills with setBytes. Without it the argument list had holes and
        // Apple's OpenCL runtime indexed past its end (GLDKernelRec::initWithConfig NSRangeException) or never bound the value.
        const int isConst = !strcmp(t[1].s, "air.constant");
        int kind = (!strcmp(t[1].s, "air.buffer") || isConst) ? N48AIR_BUFFER : !strcmp(t[1].s, "air.texture") ? N48AIR_TEXTURE :
                   !strcmp(t[1].s, "air.sampler") ? N48AIR_SAMPLER : -1;
        if (kind < 0 || f->narg >= N48AIR_MAXARG) continue;
        n48air_arg *a = &f->arg[f->narg]; memset(a, 0, sizeof *a);
        a->kind = kind; a->argno = (uint32_t)t[0].v; a->count = 1; a->st = -1;
        int haveIndex = 0;
        for (int j = 2; j < n; j++) {
            if (t[j].k != 'S') continue;
            const char *k = t[j].s;
            if (!strcmp(k, "air.location_index") && j + 2 < n && t[j + 1].k == 'I') { a->index = (uint32_t)t[j + 1].v; if (t[j + 2].k == 'I') a->count = (uint32_t)t[j + 2].v; haveIndex = 1; j += 2; }
            else if (!strcmp(k, "air.buffer_size") && j + 1 < n && t[j + 1].k == 'I') { a->size = (uint32_t)t[j + 1].v; a->hasSize = 1; j++; }
            else if (!strcmp(k, "air.arg_type_size") && j + 1 < n && t[j + 1].k == 'I') { if (!a->hasSize) a->size = (uint32_t)t[j + 1].v; j++; }
            else if (!strcmp(k, "air.arg_type_align_size") && j + 1 < n && t[j + 1].k == 'I') { a->align = (uint32_t)t[j + 1].v; j++; }
            else if (!strcmp(k, "air.address_space") && j + 1 < n && t[j + 1].k == 'I') { a->addrspace = (uint32_t)t[j + 1].v; j++; }
            else if (!strcmp(k, "air.struct_type_info") && j + 1 < n && t[j + 1].k == 'R') { a->st = n48air_struct_of(&md, f, t[j + 1].v, seen, 0); j++; }
            else if (!strcmp(k, "air.arg_type_name") && j + 1 < n && t[j + 1].k == 'S') { snprintf(a->tname, sizeof a->tname, "%s", t[j + 1].s); j++; }
            else if (!strcmp(k, "air.arg_name") && j + 1 < n && t[j + 1].k == 'S') { snprintf(a->name, sizeof a->name, "%s", t[j + 1].s); j++; }
            else if (!strcmp(k, "air.read")) a->access = 0;
            else if (!strcmp(k, "air.sample")) a->access = 0;
            else if (!strcmp(k, "air.read_write")) a->access = 1;
            else if (!strcmp(k, "air.write")) a->access = 2;
        }
        if (!haveIndex || !a->name[0]) continue;
        if (isConst) { a->addrspace = 2; a->access = 0; a->byval = 1; }
        if (kind == N48AIR_BUFFER && !a->addrspace) a->addrspace = n48air_param_as(text, len, name, a->argno);
        // Metal 218: a threadgroup (OpenCL __local) pointer argument is threadgroup memory at its location index, not a buffer.
        if (kind == N48AIR_BUFFER && a->addrspace == 3) a->kind = N48AIR_TGMEM;
        f->narg++;
    }
    free(seen); n48air_md_close(&md);
    return 0;
}

// Texture type name -> MTLTextureType, MTLDataType of its component, depth flag. "array<texture2d<float, sample>, 4>" -> the element.
static inline void n48air_texture(const char *tn, uint32_t *ttype, uint32_t *dt, int *depth) {
    const char *p = tn; if (!strncmp(p, "array<", 6)) p += 6;
    *depth = !strncmp(p, "depth", 5);
    static const struct { const char *s; uint32_t t; } T[] = {
        {"texture1d_array<", 1}, {"texture1d<", 0}, {"texture2d_ms_array<", 8}, {"texture2d_ms<", 4}, {"texture2d_array<", 3}, {"texture2d<", 2},
        {"texturecube_array<", 6}, {"texturecube<", 5}, {"texture3d<", 7}, {"texture_buffer<", 9},
        {"depth2d_ms_array<", 8}, {"depth2d_ms<", 4}, {"depth2d_array<", 3}, {"depth2d<", 2}, {"depthcube_array<", 6}, {"depthcube<", 5},
    };
    *ttype = 2;
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) if (!strncmp(p, T[i].s, strlen(T[i].s))) { *ttype = T[i].t; p += strlen(T[i].s); break; }
    char comp[16] = ""; size_t o = 0; while (*p && *p != ',' && *p != '>' && o + 1 < sizeof comp) comp[o++] = *p++;
    comp[o] = 0; *dt = n48air_dtype(comp); if (!*dt) *dt = 3;
}
