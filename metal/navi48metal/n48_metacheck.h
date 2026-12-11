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
    if (!n48mc_dict(m, @"rt72", NULL)) N48MC_BAD(@"rt72 is not an object");
    #undef N48MC_BAD
    return nil;
}
static inline NSDictionary *n48_meta_checked(id j, NSString **why) {
    NSMutableDictionary *m = [j isKindOfClass:[NSDictionary class]] ? n48mc_strip(j) : nil;
    NSString *bad = m ? n48mc_why(m) : @"the meta is not an object";
    if (why) *why = bad;
    return bad ? nil : m;
}
