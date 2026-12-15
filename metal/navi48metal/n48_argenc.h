#ifndef N48_ARGENC_H
#define N48_ARGENC_H
/* Metal 56: bounded AIR metadata reader. No allocation, ObjC or Vulkan.
 * Caller owns workspace, output, and immutable text (which must outlive both).
 * Limits are refusals, not truncation. Layout construction keeps count=0
 * until success; never use a result after any failed open/parse call.
 * This is intentionally a subset of LLVM metadata, not a general LLVM parser.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define N48AE_NODES 8192
#define N48AE_TOKENS 512
#define N48AE_MEMBERS 256
#define N48AE_MAX_ELEMENTS 131072u
#define N48AE_TEXT_MAX (16u * 1024u * 1024u)
#define N48AE_NONE UINT32_MAX
typedef struct { const char *p; size_t n; } n48ae_str;
typedef struct { n48ae_str body; } n48ae_node;
typedef struct { n48ae_node nodes[N48AE_NODES]; n48ae_str stages[3]; const char *reason; } n48ae_workspace;
enum n48ae_kind { N48AE_TEXTURE=1, N48AE_SAMPLER, N48AE_BUFFER, N48AE_CONSTANT, N48AE_OTHER };
enum n48ae_access { N48AE_ACCESS_NONE, N48AE_READ, N48AE_WRITE, N48AE_READ_WRITE, N48AE_SAMPLE };
enum n48ae_texture { N48AE_TEX_NONE, N48AE_TEX_1D, N48AE_TEX_1D_ARRAY, N48AE_TEX_2D, N48AE_TEX_2D_ARRAY, N48AE_TEX_2D_MS, N48AE_TEX_CUBE, N48AE_TEX_CUBE_ARRAY, N48AE_TEX_3D, N48AE_TEX_BUFFER };
typedef struct {
    uint32_t id, count, offset, element_size, size, declared_array_length;
    enum n48ae_kind kind; enum n48ae_access access; enum n48ae_texture texture;
    n48ae_str name, type; /* exact metadata bytes; not NUL terminated */
    uint32_t pointee_node; /* indirect_buffer node, not the struct-info list */
} n48ae_member;
typedef struct { uint32_t length, alignment, count; n48ae_member members[N48AE_MEMBERS]; } n48ae_layout;
typedef struct { int kind; uint32_t value; n48ae_str str; } n48ae_token; /* 1 uint, 2 reference, 3 string, 4 opaque */
static inline int n48ae_eq(n48ae_str a, const char *b) { return a.n == strlen(b) && !memcmp(a.p,b,a.n); }
static inline int n48ae_same(n48ae_str a, n48ae_str b) { return a.n==b.n && !memcmp(a.p,b.p,a.n); }
static inline int n48ae_fail(n48ae_workspace *w, const char *s) { w->reason=s; return 0; }
static inline int n48ae_space(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; }
static inline int n48ae_uint(const char **p, const char *e, uint32_t *v) {
    uint32_t x=0; const char *s=*p;
    if (s==e || *s<'0' || *s>'9') return 0;
    while (s<e && *s>='0' && *s<='9') { unsigned d=(unsigned)(*s++-'0'); if (x>(UINT32_MAX-d)/10) return 0; x=x*10+d; }
    *p=s; *v=x; return 1;
}
static inline int n48ae_tokens(n48ae_workspace *w, n48ae_str s, n48ae_token *t, size_t *count) {
    const char *p=s.p, *e=p+s.n; size_t n=0;
    while (p<e) {
        while (p<e && n48ae_space(*p)) p++;
        if (p==e) break;
        if (n==N48AE_TOKENS) return n48ae_fail(w,"metadata token limit");
        n48ae_token a={0,0,{NULL,0}};
        if (e-p>=2 && p[0]=='!' && p[1]=='"') {
            p+=2; a.kind=3; a.str.p=p;
            while (p<e && *p!='"') { if (*p=='\\' || (unsigned char)*p<32) return n48ae_fail(w,"escaped/control metadata string unsupported"); p++; }
            if (p==e) return n48ae_fail(w,"unterminated string");
            a.str.n=(size_t)(p-a.str.p); p++;
        } else if (*p=='!') { p++; a.kind=2; if (!n48ae_uint(&p,e,&a.value)) return n48ae_fail(w,"invalid node reference"); }
        else if (e-p>=4 && !memcmp(p,"i32 ",4)) { p+=4; a.kind=1; if (!n48ae_uint(&p,e,&a.value)) return n48ae_fail(w,"invalid unsigned i32"); }
        else { a.kind=4; a.str.p=p; while(p<e && *p!=',') p++; a.str.n=(size_t)(p-a.str.p); while(a.str.n && n48ae_space(a.str.p[a.str.n-1])) a.str.n--; }
        t[n++]=a;
        while(p<e && n48ae_space(*p)) p++;
        if (p<e) { if (*p++!=',') return n48ae_fail(w,"invalid token separator"); if(p==e) return n48ae_fail(w,"trailing comma"); }
    }
    *count=n; return 1;
}
static inline int n48ae_node_tokens(n48ae_workspace *w, uint32_t id, n48ae_token *t, size_t *n) {
    if (id>=N48AE_NODES || !w->nodes[id].body.p) return n48ae_fail(w,"missing/out-of-range metadata node");
    return n48ae_tokens(w,w->nodes[id].body,t,n);
}
/* Index only complete, line-start definitions. Never searches instruction text for a keyword. */
static inline int n48ae_open(n48ae_workspace *w, const char *text, size_t len) {
    memset(w,0,sizeof *w); w->reason="ok";
    if (!text || !len || len>N48AE_TEXT_MAX || memchr(text,0,len)) return n48ae_fail(w,"invalid text length or embedded NUL");
    const char *p=text, *e=text+len;
    while (p<e) {
        const char *line=p; while(p<e && *p!='\n') p++; const char *end=p; if(p<e) p++;
        while(line<end && n48ae_space(*line)) line++;
        if(line==end || *line!='!') continue;
        line++; uint32_t id=0; n48ae_str *dst=NULL;
        if(line<end && *line>='0' && *line<='9') {
            if(!n48ae_uint(&line,end,&id) || id>=N48AE_NODES) return n48ae_fail(w,"node number limit");
            dst=&w->nodes[id].body;
        } else {
            const char *b=line; while(line<end && *line!=' ' && *line!='=') line++;
            n48ae_str name={b,(size_t)(line-b)};
            if(n48ae_eq(name,"air.kernel")) dst=&w->stages[0];
            if(n48ae_eq(name,"air.vertex")) dst=&w->stages[1];
            if(n48ae_eq(name,"air.fragment")) dst=&w->stages[2];
            if(!dst) continue;
        }
        if(dst->p) return n48ae_fail(w,"duplicate metadata definition");
        while(line<end && n48ae_space(*line)) line++;
        if(line==end || *line++!='=') return n48ae_fail(w,"missing metadata equals");
        while(line<end && n48ae_space(*line)) line++;
        if(end-line>=9 && !memcmp(line,"distinct ",9)) line+=9;
        if(end-line<3 || line[0]!='!' || line[1]!='{') return n48ae_fail(w,"unsupported metadata definition");
        line+=2; const char *b=line; int quote=0;
        for(;line<end;line++) {
            if(*line=='\\' && quote) { if(line+1<end) line++; continue; }
            if(*line=='"') quote=!quote;
            if(*line=='}' && !quote) break;
        }
        if(line==end || quote) return n48ae_fail(w,"truncated metadata definition");
        *dst=(n48ae_str){b,(size_t)(line-b)}; line++;
        while(line<end && n48ae_space(*line)) line++;
        if(line!=end) return n48ae_fail(w,"trailing metadata text");
    }
    return 1;
}
/* Fields are unique and typed. Unknown fields refuse: don't interpret a new schema. */
typedef struct {
    uint32_t id,count,size,align,info,buffer_size; int has_location,has_size,has_align,has_buffer_size;
    enum n48ae_kind kind; enum n48ae_access access; int indirect;
    n48ae_str name,type;
} n48ae_fields;
static inline int n48ae_fields_read(n48ae_workspace *w,uint32_t node,n48ae_fields *f) {
    n48ae_token t[N48AE_TOKENS]; size_t n=0; unsigned seen=0; memset(f,0,sizeof *f); f->info=N48AE_NONE;
    if(!n48ae_node_tokens(w,node,t,&n)) return 0;
    if(n<2 || t[0].kind!=1 || t[1].kind!=3) return n48ae_fail(w,"invalid argument node");
    if(n48ae_eq(t[1].str,"air.texture")) f->kind=N48AE_TEXTURE;
    else if(n48ae_eq(t[1].str,"air.sampler")) f->kind=N48AE_SAMPLER;
    else if(n48ae_eq(t[1].str,"air.buffer")) f->kind=N48AE_BUFFER;
    else if(n48ae_eq(t[1].str,"air.indirect_buffer")) { f->kind=N48AE_BUFFER; f->indirect=1; }
    else if(n48ae_eq(t[1].str,"air.indirect_constant")) f->kind=N48AE_CONSTANT;
    else return n48ae_fail(w,"unsupported argument kind");
    for(size_t i=2;i<n;) {
        if(t[i].kind!=3) return n48ae_fail(w,"expected argument key");
        n48ae_str k=t[i++].str; unsigned bit=0; int ty=1; uint32_t *v=NULL; n48ae_str *s=NULL;
        if(n48ae_eq(k,"air.location_index")) { bit=1; v=&f->id; f->has_location=1; }
        else if(n48ae_eq(k,"air.arg_type_size")) { bit=2; v=&f->size; f->has_size=1; }
        else if(n48ae_eq(k,"air.arg_type_align_size")) { bit=4; v=&f->align; f->has_align=1; }
        else if(n48ae_eq(k,"air.struct_type_info")) { bit=8; v=&f->info; ty=2; }
        else if(n48ae_eq(k,"air.arg_name")) { bit=16; s=&f->name; ty=3; }
        else if(n48ae_eq(k,"air.arg_type_name")) { bit=32; s=&f->type; ty=3; }
        else if(n48ae_eq(k,"air.address_space")) { bit=64; }
        else if(n48ae_eq(k,"air.buffer_size")) { bit=128; v=&f->buffer_size; f->has_buffer_size=1; }
        else if(n48ae_eq(k,"air.arg_unused")) { bit=256; ty=0; }
        else if(n48ae_eq(k,"air.read") || n48ae_eq(k,"air.write") || n48ae_eq(k,"air.read_write") || n48ae_eq(k,"air.sample")) {
            bit=512; ty=0; f->access=n48ae_eq(k,"air.read")?N48AE_READ:n48ae_eq(k,"air.write")?N48AE_WRITE:n48ae_eq(k,"air.read_write")?N48AE_READ_WRITE:N48AE_SAMPLE;
        } else return n48ae_fail(w,"unsupported argument metadata key");
        if(seen&bit) return n48ae_fail(w,"duplicate argument key");
        seen|=bit;
        if(ty) {
            if(i==n || t[i].kind!=ty) return n48ae_fail(w,"missing/invalid argument value");
            if(v) *v=t[i].value;
            if(s) *s=t[i].str;
            i++;
            if(bit==1) { if(i==n || t[i].kind!=1 || !t[i].value) return n48ae_fail(w,"invalid location count"); f->count=t[i++].value; }
        }
    }
    if(!f->has_location || !f->name.p || !f->type.p || f->count>UINT32_MAX-f->id || f->count>N48AE_MAX_ELEMENTS) return n48ae_fail(w,"incomplete/overflowing argument metadata");
    return 1;
}
static inline enum n48ae_texture n48ae_texture_type(n48ae_str t) {
    if(t.n>6 && !memcmp(t.p,"array<",6)) { t.p+=6; t.n-=6; }
    const char *names[]={"texture1d<","texture1d_array<","texture2d<","texture2d_array<","texture2d_ms<","texturecube<","texturecube_array<","texture3d<","texture_buffer<","depth2d<","depth2d_array<","depthcube<","depthcube_array<"};
    const enum n48ae_texture types[]={N48AE_TEX_1D,N48AE_TEX_1D_ARRAY,N48AE_TEX_2D,N48AE_TEX_2D_ARRAY,N48AE_TEX_2D_MS,N48AE_TEX_CUBE,N48AE_TEX_CUBE_ARRAY,N48AE_TEX_3D,N48AE_TEX_BUFFER,N48AE_TEX_2D,N48AE_TEX_2D_ARRAY,N48AE_TEX_CUBE,N48AE_TEX_CUBE_ARRAY};
    for(size_t i=0;i<sizeof types/sizeof types[0];i++) if(t.n>=strlen(names[i]) && !memcmp(t.p,names[i],strlen(names[i]))) return types[i];
    return N48AE_TEX_NONE;
}
#define N48AE_MAX_DEPTH 8u
static inline int n48ae_append_struct(n48ae_workspace *w,uint32_t info_node,uint32_t base_offset,uint32_t struct_size,uint32_t base_id,unsigned depth,n48ae_layout *out,uint32_t *used_io) {
    if(depth>=N48AE_MAX_DEPTH) return n48ae_fail(w,"nested argument struct depth limit");
    n48ae_token t[N48AE_TOKENS]; size_t n=0;
    if(!n48ae_node_tokens(w,info_node,t,&n)) return 0;
    uint32_t used=*used_io;
    for(size_t i=0;i<n;) {
        uint32_t wrapper=N48AE_NONE;
        if(t[i].kind==3 && n48ae_eq(t[i].str,"air.struct_type_info")) {
            if(i+1>=n || t[i+1].kind!=2) return n48ae_fail(w,"invalid inline struct info");
            wrapper=t[i+1].value; i+=2;
        }
        if(n-i<7) return n48ae_fail(w,"incomplete member or member limit");
        if(t[i].kind!=1 || t[i+1].kind!=1 || t[i+2].kind!=1 || t[i+3].kind!=3 || t[i+4].kind!=3 || t[i+5].kind!=3 || !n48ae_eq(t[i+5].str,"air.indirect_argument")) return n48ae_fail(w,"unsupported struct member schema");
        n48ae_member m; memset(&m,0,sizeof m); m.pointee_node=N48AE_NONE;
        uint32_t rel_off=t[i].value; m.size=t[i+1].value; m.declared_array_length=t[i+2].value; m.type=t[i+3].str; m.name=t[i+4].str;
        if(!m.size || rel_off>struct_size || m.size>struct_size-rel_off || rel_off>UINT32_MAX-base_offset) return n48ae_fail(w,"member outside enclosing struct bounds");
        m.offset=base_offset+rel_off;
        n48ae_fields f;
        if(wrapper!=N48AE_NONE && n48ae_eq(m.type,"metal::array")) {
            /* Observed metal::array<device T*, N>: enclosing ID + __elems
             * offset/element-size/C-array length. No inferred pointer kinds. */
            if(used==N48AE_MEMBERS) return n48ae_fail(w,"incomplete member or member limit");
            n48ae_token a[N48AE_TOKENS]; size_t an=0;
            if(t[i+6].kind!=1 || m.declared_array_length || t[i+6].value>UINT32_MAX-base_id || !n48ae_node_tokens(w,wrapper,a,&an)) return n48ae_fail(w,"unsupported inline wrapper");
            if(an!=7 || a[0].kind!=1 || a[0].value!=0 || a[1].kind!=1 || a[1].value!=8 || a[2].kind!=1 || !a[2].value || a[3].kind!=3 || a[4].kind!=3 || !n48ae_eq(a[4].str,"__elems") || a[5].kind!=3 || !n48ae_eq(a[5].str,"air.indirect_argument") || a[6].kind!=2) return n48ae_fail(w,"unsupported wrapper element layout");
            if(!n48ae_fields_read(w,a[6].value,&f)) return 0;
            if(f.kind!=N48AE_BUFFER || f.indirect || f.id!=0 || f.count!=1 || !n48ae_same(f.type,a[3].str) || !n48ae_same(f.name,a[4].str) || (uint64_t)a[2].value*8!=m.size) return n48ae_fail(w,"inconsistent pointer array");
            m.id=base_id+t[i+6].value; m.count=a[2].value; m.element_size=8; m.declared_array_length=m.count;
        } else if(wrapper!=N48AE_NONE) {
            /* Inline nested MSL struct (e.g. ImageIO HDRImageConverter_Metal):
             * t[i+6] is the base [[id(N)]] of the nested struct, and `wrapper`
             * holds its relative member list. Flatten leaf members recursively. */
            if(t[i+6].kind!=1 || m.declared_array_length || t[i+6].value>UINT32_MAX-base_id) return n48ae_fail(w,"unsupported inline wrapper");
            if(!n48ae_append_struct(w,wrapper,m.offset,m.size,base_id+t[i+6].value,depth+1,out,&used)) return 0;
            i+=7; continue;
        } else {
            if(used==N48AE_MEMBERS) return n48ae_fail(w,"incomplete member or member limit");
            if(t[i+6].kind!=2 || !n48ae_fields_read(w,t[i+6].value,&f)) return n48ae_fail(w,"missing member argument node");
            if(!n48ae_same(f.type,m.type) || !n48ae_same(f.name,m.name) || f.id>UINT32_MAX-base_id) return n48ae_fail(w,"inconsistent member identity");
            m.id=base_id+f.id; m.count=f.count;
            if(m.type.n>=6 && !memcmp(m.type.p,"array<",6)) {
                const char *last=NULL, *end=m.type.p+m.type.n;
                for(const char *p=m.type.p;p<end;p++) if(*p==',') last=p;
                uint32_t declared=0;
                if(!last) return n48ae_fail(w,"missing array type count");
                last++; while(last<end && n48ae_space(*last)) last++;
                if(!n48ae_uint(&last,end,&declared) || last+1!=end || *last!='>' || declared!=m.count)
                    return n48ae_fail(w,"array type count disagrees with location count");
            } else if(m.count!=1) return n48ae_fail(w,"array count without an explicit array type");
            if(m.declared_array_length) {
                /* Only the wrapper form above establishes repeated pointer IDs.
                 * Other C-array ID conventions have no fixture here. */
                return n48ae_fail(w,"unverified direct C-array ID convention");
            }
            if(!m.count || m.size%m.count) return n48ae_fail(w,"nonintegral array stride");
            m.element_size=m.size/m.count;
            if(f.indirect) m.pointee_node=t[i+6].value;
        }
        m.kind=f.kind; m.access=f.access;
        if(m.kind==N48AE_TEXTURE) { m.texture=n48ae_texture_type(m.type); if(!m.texture || !m.access) return n48ae_fail(w,"unknown texture type/access"); }
        if(!m.size || !m.element_size || m.count>N48AE_MAX_ELEMENTS || m.count>UINT32_MAX-m.id || m.offset>out->length || m.size>out->length-m.offset) return n48ae_fail(w,"member outside encoded length or ID overflow");
        if(m.kind!=N48AE_CONSTANT && m.element_size!=8) return n48ae_fail(w,"resource element is not eight bytes");
        for(uint32_t j=0;j<used;j++) { n48ae_member *b=&out->members[j];
            if((m.offset<b->offset+b->size && b->offset<m.offset+m.size) || (m.id<b->id+b->count && b->id<m.id+m.count)) return n48ae_fail(w,"overlapping member bytes or IDs");
        }
        out->members[used++]=m; i+=7;
    }
    *used_io=used;
    return 1;
}
static inline int n48ae_layout_node(n48ae_workspace *w,uint32_t node,n48ae_layout *out) {
    out->count=0; n48ae_fields root;
    if(!n48ae_fields_read(w,node,&root)) return 0;
    if(!root.indirect || !root.has_size || !root.size || !root.has_align || !root.align || (root.align&(root.align-1)) || root.size%root.align || root.info==N48AE_NONE || (root.has_buffer_size && root.buffer_size!=root.size))
        return n48ae_fail(w,"no explicit argument-buffer size/alignment/struct layout");
    out->length=root.size; out->alignment=root.align;
    uint32_t used=0;
    if(!n48ae_append_struct(w,root.info,0,root.size,0,0,out,&used)) return 0;
    if(!used) return n48ae_fail(w,"empty argument-buffer layout");
    out->count=used; w->reason="ok"; return 1;
}
/* Select through the named stage -> function -> argument list, never by scanning
 * arbitrary nodes. Exact function name is mandatory; quoted names (e.g. C++
 * namespaces @"xdr::convert_image_to_image_reduce") must contain no escapes. */
static inline int n48ae_parse(n48ae_workspace *w,const char *name,uint32_t buffer,n48ae_layout *out) {
    out->count=0; uint32_t found=N48AE_NONE; int matched=0;
    if(!name || !*name) return n48ae_fail(w,"missing function name");
    for(int stage=0;stage<3;stage++) {
        if(!w->stages[stage].p) continue;
        n48ae_token entries[N48AE_TOKENS]; size_t en=0;
        if(!n48ae_tokens(w,w->stages[stage],entries,&en)) return 0;
        for(size_t j=0;j<en;j++) {
            n48ae_token fn[N48AE_TOKENS]; size_t nn=0;
            if(entries[j].kind!=2 || !n48ae_node_tokens(w,entries[j].value,fn,&nn)) return n48ae_fail(w,"invalid stage entry");
            if(nn!=3 || fn[0].kind!=4 || fn[1].kind!=2 || fn[2].kind!=2) return n48ae_fail(w,"unsupported function metadata");
            n48ae_str symbol=fn[0].str;
            if(symbol.n<5 || memcmp(symbol.p,"ptr @",5)) return n48ae_fail(w,"unsupported function symbol syntax");
            symbol.p+=5; symbol.n-=5;
            if(symbol.n>=2 && symbol.p[0]=='"' && symbol.p[symbol.n-1]=='"') {
                symbol.p++; symbol.n-=2;
                for(size_t q=0;q<symbol.n;q++) if(symbol.p[q]=='\\' || symbol.p[q]=='"' || (unsigned char)symbol.p[q]<32) return n48ae_fail(w,"escaped/control function symbol unsupported");
            }
            if(!n48ae_eq(symbol,name)) continue;
            if(matched++) return n48ae_fail(w,"duplicate function metadata");
            n48ae_token args[N48AE_TOKENS]; size_t an=0;
            if(!n48ae_node_tokens(w,fn[2].value,args,&an)) return 0;
            for(size_t k=0;k<an;k++) {
                n48ae_token at[N48AE_TOKENS]; size_t ac=0;
                if(args[k].kind!=2 || !n48ae_node_tokens(w,args[k].value,at,&ac)) return n48ae_fail(w,"invalid argument reference");
                if(ac<2 || at[0].kind!=1 || at[1].kind!=3) return n48ae_fail(w,"invalid function argument");
                if(!n48ae_eq(at[1].str,"air.indirect_buffer")) continue;
                n48ae_fields f; if(!n48ae_fields_read(w,args[k].value,&f)) return 0;
                if(f.id!=buffer) continue;
                if(f.count!=1 || found!=N48AE_NONE) return n48ae_fail(w,"ambiguous argument-buffer binding");
                found=args[k].value;
            }
        }
    }
    if(found==N48AE_NONE) return n48ae_fail(w,"requested binding is not an argument buffer");
    return n48ae_layout_node(w,found,out);
}
static inline int n48ae_lookup(const n48ae_layout *l,uint64_t index,n48ae_member *out) {
    for(uint32_t i=0;i<l->count;i++) { const n48ae_member *m=&l->members[i];
        if(index>=m->id && index-m->id<m->count) { *out=*m; out->offset+=(uint32_t)(index-m->id)*m->element_size; return 1; }
    }
    return 0;
}
/* All writes, including a returned constant-data span, use this one check.
 * Validates the entire binding plus the selected element; subtraction avoids overflow. */
static inline int n48ae_span(const n48ae_layout *l,uint64_t index,enum n48ae_kind kind,size_t buffer_length,size_t base,size_t *offset,size_t *size) {
    n48ae_member m;
    if(!n48ae_lookup(l,index,&m) || m.kind!=kind || !l->alignment || base%l->alignment || base>buffer_length || l->length>buffer_length-base || m.offset>l->length || m.element_size>l->length-m.offset) return 0;
    *offset=base+m.offset; *size=m.element_size; return 1;
}
static inline int n48ae_array_base(const n48ae_layout *l,size_t start,size_t element,size_t *base) {
    if(!l->length || element>(SIZE_MAX-start)/l->length) return 0;
    *base=start+element*l->length; return 1;
}
/* Metal 295: the layout of -[MTLDevice newArgumentEncoderWithArguments:] (MTLArgumentDescriptor list; MoltenVK, so Minecraft).
 * There is no shader to read it from, so it is the plain C struct a Tier 2 argument buffer is: the arguments in index order,
 * a buffer / texture / sampler is one 8-byte slot (GPU address or resource ID), an inline constant has its MSL size and
 * alignment (a 3-vector takes the space of a 4-vector), each at the next multiple of its alignment. An array of N takes N
 * consecutive indices and N slots. The shader-side struct of the same arguments in the same order gets the same offsets. */
typedef struct { uint32_t index, count, data_type, block_align; enum n48ae_access access; enum n48ae_texture texture; } n48ae_desc;
/* MTLDataType -> (kind, size, alignment) for what an argument buffer can hold; 0 = refused. */
static inline int n48ae_dtype(uint32_t t,enum n48ae_kind *kind,uint32_t *size,uint32_t *align) {
    *kind=N48AE_CONSTANT;
    if(t==58) { *kind=N48AE_TEXTURE; *size=*align=8; return 1; }   /* MTLDataTypeTexture */
    if(t==59) { *kind=N48AE_SAMPLER; *size=*align=8; return 1; }   /* MTLDataTypeSampler */
    if(t==60) { *kind=N48AE_BUFFER; *size=*align=8; return 1; }    /* MTLDataTypePointer */
    if(t==78 || t==79 || t==80 || (t>=115 && t<=118) || t==139 || t==140) { *kind=N48AE_OTHER; *size=*align=8; return 1; } /* pipeline/ICB/function-table/AS/DSS/tensor handles */
    uint32_t base=0, n=0, cols=1;
    if(t>=3 && t<=6) { base=4; n=t-2; }                            /* Float .. Float4 */
    else if(t>=7 && t<=15) { base=4; cols=2+(t-7)/3; n=2+(t-7)%3; }/* Float2x2 .. Float4x4: cols x float<rows> */
    else if(t>=16 && t<=19) { base=2; n=t-15; }                    /* Half .. Half4 */
    else if(t>=20 && t<=28) { base=2; cols=2+(t-20)/3; n=2+(t-20)%3; }
    else if(t>=29 && t<=36) { base=4; n=(t-29)%4+1; }              /* Int .. Int4, UInt .. UInt4 */
    else if(t>=37 && t<=44) { base=2; n=(t-37)%4+1; }              /* Short .. UShort4 */
    else if(t>=45 && t<=56) { base=1; n=(t-45)%4+1; }              /* Char .. UChar4, Bool .. Bool4 */
    else if(t>=81 && t<=88) { base=8; n=(t-81)%4+1; }              /* Long .. ULong4 */
    else if(t>=121 && t<=124) { base=2; n=t-120; }                 /* BFloat .. BFloat4 */
    else return 0;
    const uint32_t v=base*(n==3?4:n);
    *size=v*cols; *align=v; return 1;
}
static inline int n48ae_layout_descs(const n48ae_desc *d,size_t n,n48ae_layout *out,const char **why) {
    out->count=0; *why="ok";
    if(!d || !n || n>N48AE_MEMBERS) { *why="no arguments or too many"; return 0; }
    uint32_t order[N48AE_MEMBERS];
    for(uint32_t i=0;i<n;i++) {   /* insertion sort by index (stable); MoltenVK passes them sorted already */
        uint32_t j=i; while(j && d[order[j-1]].index>d[i].index) { order[j]=order[j-1]; j--; } order[j]=i;
    }
    uint64_t at=0; uint32_t maxa=1;
    for(uint32_t k=0;k<n;k++) {
        const n48ae_desc *a=&d[order[k]]; n48ae_member m; memset(&m,0,sizeof m); m.pointee_node=N48AE_NONE;
        uint32_t size=0, align=0;
        if(!n48ae_dtype(a->data_type,&m.kind,&size,&align)) { *why="argument data type an argument buffer cannot hold here"; return 0; }
        if(a->block_align) {
            if(m.kind!=N48AE_CONSTANT || (a->block_align&(a->block_align-1)) || a->block_align>4096) { *why="invalid constant block alignment"; return 0; }
            if(a->block_align>align) align=a->block_align;
        }
        m.count=a->count?a->count:1; m.id=a->index; m.access=a->access; m.texture=a->texture;
        if(m.count>N48AE_MAX_ELEMENTS || m.count>UINT32_MAX-m.id) { *why="array length or index overflow"; return 0; }
        if(k && m.id<out->members[k-1].id+out->members[k-1].count) { *why="overlapping argument indices"; return 0; }
        m.element_size=size;
        at=(at+align-1)&~(uint64_t)(align-1);
        const uint64_t bytes=(uint64_t)size*m.count;
        if(at+bytes>UINT32_MAX/2) { *why="argument buffer too large"; return 0; }
        m.offset=(uint32_t)at; m.size=(uint32_t)bytes; at+=bytes; if(align>maxa) maxa=align;
        out->members[k]=m;
    }
    at=(at+maxa-1)&~(uint64_t)(maxa-1);
    if(!at) { *why="empty argument buffer"; return 0; }
    out->length=(uint32_t)at; out->alignment=maxa; out->count=(uint32_t)n; return 1;
}
static inline int n48ae_write(const n48ae_layout *l,uint64_t index,enum n48ae_kind kind,void *bytes,size_t length,size_t base,uint64_t value) {
    size_t offset,size;
    if(kind==N48AE_CONSTANT || !bytes || !n48ae_span(l,index,kind,length,base,&offset,&size) || size!=8) return 0;
    /* Contract is little endian, independent of the host test architecture. */
    unsigned char *p=(unsigned char *)bytes+offset;
    for(unsigned i=0;i<8;i++) p[i]=(unsigned char)(value>>(8*i));
    return 1;
}
#endif
