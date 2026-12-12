/* n48_metacheck.h - the shape of a shader's .meta.json before the pipeline code reads it.
 *
 * The file is DATA: it sits in a cache folder beside the translated SPIR-V. The readers (n48_stage_dsl, the compute pipeline,
 * n48eb_parse, the GL reflection) index into it as "an array of dictionaries with numbers in them"; an Objective-C object of
 * another class there (a string where a dictionary is read, null where a number is read) raises "unrecognized selector" and
 * takes the process down, WindowServer included. n48_meta_checked returns a copy in which
 *   - every JSON null is gone (so "absent" and "null" are one case: nil, which every reader already handles),
 *   - each key the readers use has the class they use it as,
 * or nil with a reason when it cannot (the pipeline then fails with an NSError, as for a missing file).
 * Keys this file does not name are copied as they are: a reader of such a key checks it itself.
 * Metal 291: the keys of the ray-tracing contract (rt72), of the visible function tables and of the Metal 4 threadgroup
 * extra are named here too, and a meta that the translator returns IN THE PROCESS (n48_meta_from_translator) goes through the
 * same check as one read from a cache file, before any of those readers sees it. Not this format, and not checked here: the
 * PACKAGE a tessellation or mesh translation returns (n48_tess_impl.inc, n48_mesh_impl.inc: version / stages / layout); it
 * comes only from the translator library in the same process, never from a file, and each stage's own meta inside it is read
 * by n48_stage_dsl, which checks every class itself.
 * Header-only; test-metacheck.m is its host test. */
#import <Foundation/Foundation.h>
#define N48MC_MAX_ROWS 4096u

static inline NSMutableDictionary *n48mc_strip(NSDictionary *d) {   /* a mutable copy without null values */
    NSMutableDictionary *m = [NSMutableDictionary dictionaryWithCapacity:d.count];
    for (id k in d) { id v = d[k]; if ([k isKindOfClass:[NSString class]] && v != [NSNull null]) m[k] = v; }
    return m;
}
static inline BOOL n48mc_num(id v) { return v == nil || [v isKindOfClass:[NSNumber class]]; }
/* key `k` of `m`: absent, or a dictionary (replaced by its null-free copy, returned through *out) */
static inline BOOL n48mc_dict(NSMutableDictionary *m, NSString *k, NSMutableDictionary **out) {
    id v = m[k]; if (out) *out = nil;
    if (v == nil) return YES;
    if (![v isKindOfClass:[NSDictionary class]]) return NO;
    NSMutableDictionary *c = n48mc_strip(v); m[k] = c; if (out) *out = c;
    return YES;
}
/* key `k` of `m`: absent, or an array of at most N48MC_MAX_ROWS numbers */
static inline BOOL n48mc_nums(NSDictionary *m, NSString *k) {
    id v = m[k]; if (v == nil) return YES;
    if (![v isKindOfClass:[NSArray class]] || [v count] > N48MC_MAX_ROWS) return NO;
    for (id e in (NSArray *)v) if (![e isKindOfClass:[NSNumber class]]) return NO;
    return YES;
}
/* key `k` of `m`: absent, or an array of at most N48MC_MAX_ROWS objects (replaced by null-free copies); in each, every key of
 * `numKeys` is absent or a number and every key of `strKeys` is absent or a string */
static inline BOOL n48mc_rows(NSMutableDictionary *m, NSString *k, NSArray<NSString *> *numKeys, NSArray<NSString *> *strKeys) {
    id v = m[k]; if (v == nil) return YES;
    if (![v isKindOfClass:[NSArray class]] || [v count] > N48MC_MAX_ROWS) return NO;
    NSMutableArray *rows = [NSMutableArray arrayWithCapacity:[v count]];
    for (id row in (NSArray *)v) {
        if (![row isKindOfClass:[NSDictionary class]]) return NO;
        NSMutableDictionary *r = n48mc_strip(row);
        for (NSString *nk in numKeys) if (!n48mc_num(r[nk])) return NO;
        for (NSString *sk in strKeys) if (r[sk] != nil && ![r[sk] isKindOfClass:[NSString class]]) return NO;
        [rows addObject:r];
    }
    m[k] = rows;
    return YES;
}
/* the reason `m` (already null-free at its top level) cannot be read, or nil; replaces the parts it checks by null-free copies */
static inline NSString *n48mc_why(NSMutableDictionary *m) {
    #define N48MC_BAD(...) return [NSString stringWithFormat:__VA_ARGS__]
    id b = m[@"bindings"];
    if (b != nil) {
        if (![b isKindOfClass:[NSArray class]]) N48MC_BAD(@"bindings is not an array");
        if ([b count] > N48MC_MAX_ROWS) N48MC_BAD(@"%lu bindings", (unsigned long)[b count]);
        NSMutableArray *rows = [NSMutableArray arrayWithCapacity:[b count]];
        for (id row in (NSArray *)b) {
            if (![row isKindOfClass:[NSDictionary class]]) N48MC_BAD(@"a binding is not an object");
            NSMutableDictionary *r = n48mc_strip(row), *d = nil, *ss = nil;
            if (r[@"kind"] != nil && ![r[@"kind"] isKindOfClass:[NSString class]]) N48MC_BAD(@"a binding's kind is not a string");
            if (!n48mc_dict(r, @"descriptor", &d)) N48MC_BAD(@"a binding's descriptor is not an object");
            if (d && (!n48mc_num(d[@"binding"]) || !n48mc_num(d[@"set"]) || !n48mc_num(d[@"count"]))) N48MC_BAD(@"a descriptor's set / binding / count is not a number");
            if (!n48mc_dict(r, @"static_sampler", &ss)) N48MC_BAD(@"a static sampler is not an object");
            if (ss && (!n48mc_num(ss[@"lod_min_clamp"]) || !n48mc_num(ss[@"lod_max_clamp"]))) N48MC_BAD(@"a static sampler's lod clamp is not a number");
            if (!n48mc_dict(r, @"embedded_source", NULL)) N48MC_BAD(@"a binding's embedded_source is not an object");
            if (!n48mc_num(r[@"metal_index"])) N48MC_BAD(@"a binding's metal_index is not a number");
            [rows addObject:r];
        }
        m[@"bindings"] = rows;
    }
    id kd = m[@"kernel_dispatch"];
    if (kd != nil && ![kd isKindOfClass:[NSString class]]) {
        NSMutableDictionary *k = nil, *td = nil;
        if (!n48mc_dict(m, @"kernel_dispatch", &k)) N48MC_BAD(@"kernel_dispatch is neither a string nor an object");
        if (!n48mc_dict(k, @"ThreadsDynamic", &td)) N48MC_BAD(@"kernel_dispatch.ThreadsDynamic is not an object");
        if (td && !n48mc_num(td[@"offset"])) N48MC_BAD(@"kernel_dispatch.ThreadsDynamic.offset is not a number");
    }
    id ls = m[@"local_size"];
    if (ls != nil) {
        if (![ls isKindOfClass:[NSArray class]] || [ls count] != 3) N48MC_BAD(@"local_size is not an array of three");
        for (id v in (NSArray *)ls) if (![v isKindOfClass:[NSNumber class]]) N48MC_BAD(@"local_size holds something that is not a number");
    }
    NSMutableDictionary *rt = nil;
    if (!n48mc_dict(m, @"rt72", &rt)) N48MC_BAD(@"rt72 is not an object");
    if (rt) {   /* the readers: n48_rt_impl.inc (n48_rt_handle, n48_rt_table, the draw-time contract check) */
        if (!n48mc_num(rt[@"signature"]) || !n48mc_num(rt[@"as_binding"])) N48MC_BAD(@"rt72's signature / as_binding is not a number");
        if (!n48mc_nums(rt, @"tables") || !n48mc_nums(rt, @"buffers")) N48MC_BAD(@"rt72's tables / buffers is not an array of numbers");
        if (!n48mc_rows(rt, @"functions", @[@"id"], @[@"name", @"sha"])) N48MC_BAD(@"rt72's functions is not an array of {name, id}");
        NSMutableDictionary *fs = nil;
        if (!n48mc_dict(rt, @"function_shas", &fs)) N48MC_BAD(@"rt72's function_shas is not an object");
        for (id k in fs) if (![fs[k] isKindOfClass:[NSString class]]) N48MC_BAD(@"rt72's function_shas holds something that is not a string");
    }
    /* the visible function tables (n48_vft_impl.inc) and the Metal 4 threadgroup extra (n48_m4tg104.inc) */
    if (!n48mc_num(m[@"visible_table_version"]) || !n48mc_num(m[@"m104_workgroup_bytes"])) N48MC_BAD(@"visible_table_version / m104_workgroup_bytes is not a number");
    if (!n48mc_rows(m, @"visible_candidates", @[@"id"], @[@"symbol"])) N48MC_BAD(@"visible_candidates is not an array of {id, symbol}");
    if (!n48mc_rows(m, @"visible_tables", @[@"metal_index"], @[])) N48MC_BAD(@"visible_tables is not an array of {metal_index}");
    #undef N48MC_BAD
    return nil;
}
static inline NSDictionary *n48_meta_checked(id j, NSString **why) {
    NSMutableDictionary *m = [j isKindOfClass:[NSDictionary class]] ? n48mc_strip(j) : nil;
    NSString *bad = m ? n48mc_why(m) : @"the meta is not an object";
    if (why) *why = bad;
    return bad ? nil : m;
}
/* The meta a translator job returned in this process (bytes of JSON): parsed and checked like a cache file's. nil with *error
 * set (when asked for) if it is not JSON or not the shape the readers use. */
static inline NSMutableDictionary *n48_meta_from_translator(const void *bytes, size_t len, NSError **error) {
    id j = (bytes && len) ? [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:bytes length:len] options:0 error:error] : nil;
    if (!j) return nil;
    NSString *why = nil; NSMutableDictionary *m = (NSMutableDictionary *)n48_meta_checked(j, &why);
    if (!m && error) *error = [NSError errorWithDomain:@"Navi48Metal" code:291 userInfo:@{ NSLocalizedDescriptionKey: [NSString stringWithFormat:@"the translator's meta is not usable: %@", why] }];
    return m;
}
