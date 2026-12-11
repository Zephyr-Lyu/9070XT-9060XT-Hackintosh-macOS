// test-metacheck.m - n48_metacheck.h: a .meta.json is data. What the pipeline readers index into must have the class they use,
// or the meta is refused; null is the same as absent. The second half walks the checked result exactly the way the readers do
// (the expressions are theirs), so a shape the checker lets through and a reader trips over shows up here as an exception.
// With a folder as its argument it also checks every *.meta.json in it (how the real caches were checked; not part of the suite).
#import "n48_metacheck.h"
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static id J(NSString *s) { return [NSJSONSerialization JSONObjectWithData:[s dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL]; }
static void readers(NSDictionary *meta) {   // the readers' own expressions (Navi48Pipelines.m n48_stage_dsl, Navi48PipelineStates.m compute, n48_rt_impl.inc)
    for (NSDictionary *bd in meta[@"bindings"]) {
        (void)[bd[@"kind"] isEqual:@"StaticSampler"]; (void)[bd[@"static_sampler"] isKindOfClass:[NSDictionary class]];
        (void)[bd[@"descriptor"][@"binding"] unsignedIntValue]; (void)[bd[@"descriptor"][@"count"] unsignedIntegerValue];
        (void)[bd[@"static_sampler"][@"lod_min_clamp"] floatValue]; (void)[bd[@"static_sampler"][@"lod_max_clamp"] floatValue];
        (void)[bd[@"static_sampler"][@"coordinates"] isEqual:@"Pixel"]; (void)[bd[@"metal_index"] unsignedIntValue];
    }
    id kd = meta[@"kernel_dispatch"];
    if ([kd isKindOfClass:[NSDictionary class]] && kd[@"ThreadsDynamic"]) (void)[kd[@"ThreadsDynamic"][@"offset"] unsignedIntValue];
    if ([meta[@"local_size"] isKindOfClass:[NSArray class]] && [meta[@"local_size"] count] == 3) for (int i = 0; i < 3; i++) (void)[meta[@"local_size"][i] unsignedIntValue];
    (void)meta[@"rt72"][@"function_shas"];
}
int main(int argc, char **argv) { @autoreleasepool {
    NSString *why = nil;
    if (argc > 1 && strcmp(argv[1], ".") != 0) {   // a cache folder: every meta in it must pass
        NSFileManager *fm = [NSFileManager defaultManager]; NSString *dir = @(argv[1]); unsigned n = 0, bad = 0;
        for (NSString *f in [fm enumeratorAtPath:dir]) {
            if (![f hasSuffix:@".meta.json"]) continue;
            NSData *d = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:f]]; if (!d.length) continue;
            id j = [NSJSONSerialization JSONObjectWithData:d options:0 error:NULL]; n++;
            NSDictionary *m = n48_meta_checked(j, &why);
            if (!m) { bad++; if (bad <= 5) printf("REFUSED %s: %s\n", f.UTF8String, why.UTF8String); } else readers(m);
        }
        printf("%s: %u meta files, %u refused\n", argv[1], n, bad); return bad ? 1 : 0;
    }
    NSString *good = @"{\"bindings\":[{\"kind\":\"Buffer\",\"metal_index\":0,\"access\":\"ReadOnly\",\"descriptor\":{\"set\":0,\"binding\":3,\"count\":1}},"
        "{\"kind\":\"StaticSampler\",\"descriptor\":{\"set\":0,\"binding\":7,\"count\":1},\"static_sampler\":{\"min_filter\":\"Linear\",\"lod_min_clamp\":0,\"lod_max_clamp\":1000.5,\"coordinates\":\"Pixel\"}},"
        "{\"kind\":\"EmbeddedArgBufferBuffer\",\"descriptor\":null,\"embedded_source\":{\"buffer_index\":2,\"field_offset\":8}}],"
        "\"kernel_dispatch\":{\"ThreadsDynamic\":{\"offset\":16}},\"local_size\":[8,8,1],\"rt72\":{\"functions\":[]},\"something_else\":[1,\"x\",null]}";
    NSDictionary *m = n48_meta_checked(J(good), &why);
    CHECK(m != nil && why == nil, "a well-formed meta is accepted (%s)", why.UTF8String);
    CHECK([m[@"bindings"] count] == 3 && [m[@"bindings"][1][@"descriptor"][@"binding"] unsignedIntValue] == 7 && [m[@"bindings"][1][@"static_sampler"][@"lod_max_clamp"] floatValue] == 1000.5f, "its values are kept");
    CHECK(m[@"bindings"][2][@"descriptor"] == nil, "a null descriptor reads as absent");
    CHECK([m[@"kernel_dispatch"][@"ThreadsDynamic"][@"offset"] unsignedIntValue] == 16 && [m[@"local_size"][2] unsignedIntValue] == 1, "kernel_dispatch and local_size are kept");
    CHECK([m[@"something_else"] count] == 3, "a key the checker does not name is copied as it is");
    CHECK([n48_meta_checked(J(@"{\"kernel_dispatch\":\"Workgroups\",\"local_size\":[1,1,1]}"), &why)[@"kernel_dispatch"] isEqual:@"Workgroups"], "kernel_dispatch as a string is accepted");
    CHECK(n48_meta_checked(J(@"{}"), &why) != nil && n48_meta_checked(J(@"{\"bindings\":[]}"), &why) != nil && n48_meta_checked(J(@"{\"bindings\":null,\"local_size\":null}"), &why) != nil, "empty and null-only metas are accepted");
    @try { readers(m); readers(n48_meta_checked(J(@"{\"bindings\":[{}]}"), &why)); checks++; } @catch (NSException *e) { fails++; printf("FAIL: a reader raised on an accepted meta: %s\n", e.reason.UTF8String); }

    NSArray *hostile = @[
        @"[1,2,3]", @"\"text\"", @"7", @"null",
        @"{\"bindings\":\"x\"}", @"{\"bindings\":{\"a\":1}}", @"{\"bindings\":[1]}", @"{\"bindings\":[\"row\"]}", @"{\"bindings\":[[{}]]}",
        @"{\"bindings\":[{\"kind\":5}]}", @"{\"bindings\":[{\"kind\":[\"StaticSampler\"]}]}",
        @"{\"bindings\":[{\"kind\":\"StaticSampler\",\"descriptor\":\"d\",\"static_sampler\":{}}]}",
        @"{\"bindings\":[{\"kind\":\"StaticSampler\",\"descriptor\":[1],\"static_sampler\":{}}]}",
        @"{\"bindings\":[{\"kind\":\"StaticSampler\",\"descriptor\":{\"binding\":\"7\"},\"static_sampler\":{}}]}",
        @"{\"bindings\":[{\"kind\":\"StaticSampler\",\"descriptor\":{\"binding\":[7]},\"static_sampler\":{}}]}",
        @"{\"bindings\":[{\"descriptor\":{\"count\":{}}}]}", @"{\"bindings\":[{\"descriptor\":{\"set\":\"0\"}}]}",
        @"{\"bindings\":[{\"static_sampler\":\"s\"}]}", @"{\"bindings\":[{\"static_sampler\":{\"lod_min_clamp\":[0]}}]}", @"{\"bindings\":[{\"static_sampler\":{\"lod_max_clamp\":{}}}]}",
        @"{\"bindings\":[{\"embedded_source\":3}]}", @"{\"bindings\":[{\"metal_index\":\"1\"}]}", @"{\"bindings\":[{\"metal_index\":[1]}]}",
        @"{\"kernel_dispatch\":5}", @"{\"kernel_dispatch\":[\"Workgroups\"]}", @"{\"kernel_dispatch\":{\"ThreadsDynamic\":\"x\"}}", @"{\"kernel_dispatch\":{\"ThreadsDynamic\":[16]}}",
        @"{\"kernel_dispatch\":{\"ThreadsDynamic\":{\"offset\":\"16\"}}}", @"{\"kernel_dispatch\":{\"ThreadsDynamic\":{\"offset\":{}}}}",
        @"{\"local_size\":7}", @"{\"local_size\":[1,2]}", @"{\"local_size\":[1,2,3,4]}", @"{\"local_size\":[1,\"2\",3]}", @"{\"local_size\":[1,null,3]}", @"{\"local_size\":{\"0\":1,\"1\":1,\"2\":1}}",
        @"{\"rt72\":\"x\"}", @"{\"rt72\":[1]}" ];
    for (NSString *h in hostile) {
        why = nil; NSDictionary *r = n48_meta_checked(J(h), &why);
        CHECK(r == nil && why.length, "refused: %s", h.UTF8String);
    }
    { NSMutableArray *rows = [NSMutableArray array]; for (int i = 0; i < 4097; i++) [rows addObject:@{}];
      CHECK(n48_meta_checked(@{ @"bindings": rows }, &why) == nil, "4097 bindings are refused"); }
    // every hostile meta, had it reached the readers unchecked, is the crash this header exists for: show it for one of them
    { BOOL raised = NO; @try { readers(J(@"{\"bindings\":[{\"kind\":\"StaticSampler\",\"descriptor\":\"d\",\"static_sampler\":{}}]}")); } @catch (NSException *e) { raised = YES; }
      CHECK(raised, "the unchecked readers do raise on a string where a dictionary is read (the test is not vacuous)"); }
    printf("test-metacheck: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
} }
