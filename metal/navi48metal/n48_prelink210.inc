// Metal 210 (22 Nov 2026): COMPUTE PIPELINES WITH LINKED FUNCTIONS ARE LINKED AND INLINED BEFORE TRANSLATION ("prelink").
// MPS / MPSGraph link prefix / postfix / middlefix hooks (stitched functions) as linkedFunctions.privateFunctions into every NDArray
// kernel. The kernel puts its buffer arguments into a private pointer array (%arg.array) and hands the hooks a _MPSKernelInOut that
// refers to it; the hooks load buffers[k] from there and read / write through them. The translator cannot follow device pointers kept
// in private memory: it replaced them with Private dummy variables, so the hooks' loads read 0 and their stores (the kernel's OUTPUT)
// went nowhere: convolutions, softmax, reductions, normalization wrote zeros (lol-test/mlops 18 of 46 wrong on 208/209; Geekbench 7
// Background Blur / Face Tracking / Super Resolution failed validation). Now the entry and its linked functions are linked and
// optimised by the OS's own LLVM (GPUCompiler libLLVM: always-inline, SROA, instcombine), which folds the pointer array away, and the
// result is handed on as a plain one-function library without linkedFunctions (lol-test/mpsfix probe: 45 of 46). Anything unexpected
// (binary functions, a reference left over, a parse / verify error) keeps the old path. Kill file /private/tmp/n48m-noprelink (read once).
static BOOL n48pl_off(void) { static int v = -1; if (v < 0) v = access("/private/tmp/n48m-noprelink", F_OK) == 0 ? 1 : 0; return v == 1; }
typedef void *N48PLP;
static struct {
    N48PLP (*ctx)(void); N48PLP (*buf)(const char *, size_t, const char *); int (*pbc)(N48PLP, N48PLP, N48PLP *); int (*pir)(N48PLP, N48PLP, N48PLP *, char **);
    char *(*print)(N48PLP); void (*dmsg)(char *); int (*link)(N48PLP, N48PLP); N48PLP (*f0)(N48PLP); N48PLP (*fn)(N48PLP); int (*isdecl)(N48PLP); const char *(*name)(N48PLP, size_t *);
    void (*setlink)(N48PLP, int); N48PLP (*pbo)(void); N48PLP (*run)(N48PLP, const char *, N48PLP, N48PLP); char *(*emsg)(N48PLP); N48PLP (*wbc)(N48PLP); const char *(*bstart)(N48PLP); size_t (*bsize)(N48PLP);
    int (*verify)(N48PLP, int, char **); void (*dmod)(N48PLP); void (*dctx)(N48PLP);
} N48PL;
static BOOL n48pl_llvm(void) {
    static int ok = -1; if (ok >= 0) return ok;
    void *h = dlopen("/System/Library/PrivateFrameworks/GPUCompiler.framework/Versions/Current/Libraries/libLLVM.dylib", RTLD_NOW | RTLD_LOCAL);
    if (!h) { ok = 0; return NO; }
#define S(f, n) *(void **)&N48PL.f = dlsym(h, n); if (!N48PL.f) { N48LOG("Metal 210: prelink unavailable: libLLVM has no %s", n); ok = 0; return NO; }
    S(ctx, "LLVMContextCreate") S(buf, "LLVMCreateMemoryBufferWithMemoryRangeCopy") S(pbc, "LLVMParseBitcodeInContext2") S(pir, "LLVMParseIRInContext")
    S(print, "LLVMPrintModuleToString") S(dmsg, "LLVMDisposeMessage") S(link, "LLVMLinkModules2") S(f0, "LLVMGetFirstFunction") S(fn, "LLVMGetNextFunction")
    S(isdecl, "LLVMIsDeclaration") S(name, "LLVMGetValueName2") S(setlink, "LLVMSetLinkage") S(pbo, "LLVMCreatePassBuilderOptions") S(run, "LLVMRunPasses")
    S(emsg, "LLVMGetErrorMessage") S(wbc, "LLVMWriteBitcodeToMemoryBuffer") S(bstart, "LLVMGetBufferStart") S(bsize, "LLVMGetBufferSize") S(verify, "LLVMVerifyModule")
    S(dmod, "LLVMDisposeModule") S(dctx, "LLVMContextDispose")
#undef S
    ok = 1; return YES;
}
static NSData *n48pl_bc(id f) { SEL s = sel_registerName("bitcodeData"); return [f respondsToSelector:s] ? ((id(*)(id, SEL))objc_msgSend)(f, s) : nil; }
static NSString *n48pl_text(N48PLP m) { char *t = N48PL.print(m); NSString *s = [NSString stringWithUTF8String:t]; N48PL.dmsg(t); return s; }
static N48PLP n48pl_parse(N48PLP c, NSString *t, NSString **err) {
    const char *u = t.UTF8String; N48PLP m = NULL; char *e = NULL;
    if (N48PL.pir(c, N48PL.buf(u, strlen(u), "mpsfix"), &m, &e)) { if (err) *err = e ? @(e) : @"parse"; return NULL; } return m;
}
// entry text: every "@X.MTL_VISIBLE_FN_REF" becomes "@X" (the linked function), the reference list goes
static NSString *n48pl_edit_entry(NSString *t) {
    NSMutableArray *out = [NSMutableArray array];
    for (NSString *l0 in [t componentsSeparatedByString:@"\n"]) {
        NSString *l = l0;
        if ([l hasPrefix:@"!air.visible_function_references"]) continue;
        if ([l hasPrefix:@"!"] && [l containsString:@"!\"air.visible_function_reference\""]) continue;
        if ([l hasPrefix:@"declare"] && [l containsString:@".MTL_VISIBLE_FN_REF("]) l = [l stringByReplacingOccurrencesOfString:@" section \"air.externally_defined\"" withString:@""];
        l = [l stringByReplacingOccurrencesOfString:@".MTL_VISIBLE_FN_REF" withString:@""];
        [out addObject:l];
    }
    return [out componentsJoinedByString:@"\n"];
}
// after linking: the hooks' own named metadata goes (air.visible), air.signature keeps the entry's node only
static NSString *n48pl_edit_final(NSString *t) {
    NSMutableArray *out = [NSMutableArray array];
    for (NSString *l in [t componentsSeparatedByString:@"\n"]) {
        if ([l hasPrefix:@"!air.visible = "]) continue;
        if ([l hasPrefix:@"!air.signature = !{"]) { NSRange c = [l rangeOfString:@","]; if (c.location != NSNotFound) { [out addObject:[[l substringToIndex:c.location] stringByAppendingString:@"}"]]; continue; } }
        [out addObject:l];
    }
    return [out componentsJoinedByString:@"\n"];
}
static NSData *n48pl_metallib(NSData *bc, NSString *entry) {
    // Apple bitcode wrapper + one-function metallib (layout of lol-test/fd/mkmetallib.py)
    NSMutableData *w = [NSMutableData data]; if (bc.length >= 4 && *(const uint32_t *)bc.bytes == 0x0B17C0DE) [w appendData:bc]; else { uint32_t hd[5] = { 0x0B17C0DE, 0, 20, (uint32_t)bc.length, 0xFFFFFFFF }; [w appendBytes:hd length:20]; [w appendData:bc]; }   // Apple LLVM already writes the wrapper
    NSData *nm = [[entry stringByAppendingString:@"\0"] dataUsingEncoding:NSUTF8StringEncoding];
    uint8_t hash[32]; CC_SHA256(w.bytes, (CC_LONG)w.length, hash);
    NSMutableData *en = [NSMutableData data];
    void (^tag)(const char *, const void *, uint16_t) = ^(const char *t, const void *d, uint16_t n) { [en appendBytes:t length:4]; [en appendBytes:&n length:2]; [en appendBytes:d length:n]; };
    uint8_t ty = 2; uint64_t offt[3] = { 0, 0, 0 }, mdsz = w.length; const uint8_t vers[8] = { 1, 0, 8, 0, 1, 0, 1, 0 };
    tag("NAME", nm.bytes, (uint16_t)nm.length); tag("TYPE", &ty, 1); tag("HASH", hash, 32); tag("OFFT", offt, 24); tag("VERS", vers, 8); tag("MDSZ", &mdsz, 8);
    NSMutableData *fl = [NSMutableData data]; uint32_t one = 1, esz = (uint32_t)en.length + 8; [fl appendBytes:&one length:4]; [fl appendBytes:&esz length:4]; [fl appendData:en];
    const uint64_t fl_off = 88, fl_size = fl.length, pub_off = fl_off + fl_size + 4, prv_off = pub_off + 8, bc_off = prv_off + 8, total = bc_off + w.length;
    NSMutableData *o = [NSMutableData data]; [o appendBytes:"MTLB" length:4]; uint16_t v[4] = { 0x8001, 2, 2, 0 }; [o appendBytes:v length:8]; uint32_t z = 0; [o appendBytes:&z length:4];
    uint64_t q[9] = { total, fl_off, fl_size, pub_off, 8, prv_off, 8, bc_off, w.length }; [o appendBytes:q length:72];
    [o appendData:fl]; [o appendBytes:"ENDT" length:4]; uint32_t eight = 8; for (int i = 0; i < 2; i++) { [o appendBytes:&eight length:4]; [o appendBytes:"ENDT" length:4]; } [o appendData:w];
    return o.length == total ? o : nil;
}
static MTLComputePipelineDescriptor *n48pl_build(id dev, MTLComputePipelineDescriptor *d, NSString **why) {
    MTLLinkedFunctions *lf = d.linkedFunctions; NSMutableArray *fns = [NSMutableArray array];
    if (lf.functions) [fns addObjectsFromArray:lf.functions]; if (lf.privateFunctions) [fns addObjectsFromArray:lf.privateFunctions];
    for (id k in lf.groups) [fns addObjectsFromArray:lf.groups[k]];
    if (!fns.count) return nil;
    if (lf.binaryFunctions.count) { *why = @"binary functions are linked"; return nil; }
    if (!n48pl_llvm()) { *why = @"the OS's libLLVM is unavailable"; return nil; }
    id ef = d.computeFunction; NSString *entry = [ef name]; NSData *ebc = n48pl_bc(ef); if (!entry.length || !ebc.length) { *why = @"the entry has no name or bitcode"; return nil; }
    N48PLP c = N48PL.ctx(), em = NULL; MTLComputePipelineDescriptor *res = nil;
    do {
        if (N48PL.pbc(c, N48PL.buf(ebc.bytes, ebc.length, "entry"), &em)) { *why = @"the entry bitcode does not parse"; break; }
        NSString *et0 = n48pl_text(em); N48PL.dmod(em);
        if (![et0 containsString:@".MTL_VISIBLE_FN_REF"]) { *why = nil; break; }   // nothing to link: the old path
        if ([et0 containsString:@"air.visible_function_table"] || [et0 containsString:@"air.intersection_function_table"]) { *why = @"function tables"; break; }
        N48PLP m = n48pl_parse(c, n48pl_edit_entry(et0), why); if (!m) break;
        NSMutableSet *seen = [NSMutableSet set]; BOOL bad = NO;
        for (id f in fns) { NSString *n = [f name]; if (!n.length || [seen containsObject:n]) continue; [seen addObject:n];
            NSData *b = n48pl_bc(f); N48PLP dm = NULL;
            if (!b.length || N48PL.pbc(c, N48PL.buf(b.bytes, b.length, "dep"), &dm)) { *why = [NSString stringWithFormat:@"linked function %@ has no usable bitcode", n]; bad = YES; break; }
            if (N48PL.link(m, dm)) { *why = [NSString stringWithFormat:@"linking %@ failed", n]; bad = YES; break; } }
        if (bad) { N48PL.dmod(m); break; }
        for (N48PLP f = N48PL.f0(m); f; f = N48PL.fn(f)) { size_t ln = 0; const char *nm = N48PL.name(f, &ln);
            if (!N48PL.isdecl(f) && !(ln == strlen(entry.UTF8String) && !memcmp(nm, entry.UTF8String, ln))) N48PL.setlink(f, 8 /* LLVMInternalLinkage */); }
        // Metal 216 (23 Nov 2026): FULL UNROLLING of constant-trip loops before the last SROA. MPS's AMD convolution kernels
        // (AMDConvolution::ndArrayConvolution2DAMD_NHWC, depthwiseConv*: Geekbench 7 Background Blur / Face Tracking / Super Resolution) keep a
        // per-thread accumulator float[32][32][4][4][4] (256 KB, the template's upper bound) indexed by loop counters whose trip counts are
        // function constants. Apple's compiler unrolls those loops, the indices become constants and the array becomes registers. Without
        // unrolling it stayed an indexed array: RADV put it in scratch (128 KB per wave, every accumulator access a memory access).
        // Kill file /private/tmp/n48m-nounroll216 (read per prelink); a pass string the system's LLVM rejects falls back to 210's.
        static const char *P210 = "always-inline,globaldce,function(sroa,early-cse,instcombine,simplifycfg,sroa,instcombine),globaldce";
        static const char *P216 = "always-inline,globaldce,function(sroa,early-cse,instcombine,simplifycfg,sroa,instcombine,loop-simplify,lcssa,"
                                  "loop(loop-rotate,indvars,loop-unroll-full),sroa,instcombine,simplifycfg,early-cse,sroa,instcombine,simplifycfg),globaldce";
        const BOOL u216 = access("/private/tmp/n48m-nounroll216", F_OK) != 0;
        N48PLP err = N48PL.run(m, u216 ? P216 : P210, NULL, N48PL.pbo());
        if (err && u216) { static _Atomic int said216; if (atomic_fetch_add(&said216, 1) < 2) N48LOG("Metal 216: the unrolling pass string was refused (%s); 210's passes", N48PL.emsg(err)); err = N48PL.run(m, P210, NULL, N48PL.pbo()); }
        if (err) { *why = [NSString stringWithFormat:@"LLVM passes: %s", N48PL.emsg(err)]; N48PL.dmod(m); break; }
        NSString *ft = n48pl_edit_final(n48pl_text(m)); N48PL.dmod(m);
        if ([ft containsString:@".MTL_VISIBLE_FN_REF"]) { *why = @"a visible-function reference is left"; break; }
        N48PLP m2 = n48pl_parse(c, ft, why); if (!m2) break;
        char *ve = NULL; if (N48PL.verify(m2, 2, &ve)) { *why = [NSString stringWithFormat:@"verifier: %.200s", ve ?: "?"]; N48PL.dmod(m2); break; }
        N48PLP mb = N48PL.wbc(m2); NSData *nbc = [NSData dataWithBytes:N48PL.bstart(mb) length:N48PL.bsize(mb)]; N48PL.dmod(m2);
        NSData *lib = n48pl_metallib(nbc, entry); if (!lib) { *why = @"metallib"; break; }
        dispatch_data_t dd = dispatch_data_create(lib.bytes, lib.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT); NSError *e = nil;
        id<MTLLibrary> l = [(id<MTLDevice>)dev newLibraryWithData:dd error:&e]; if (!l) { *why = [NSString stringWithFormat:@"library: %@", e.localizedDescription]; break; }
        id<MTLFunction> nf = [l newFunctionWithName:entry]; if (!nf) { *why = @"the rebuilt library has no entry"; break; }
        res = [d copy]; res.computeFunction = nf; res.linkedFunctions = nil;
    } while (0);
    N48PL.dctx(c);
    return res;
}
// The descriptor the pipeline is made from: the prelinked one, or d itself. Results are kept per (entry, linked functions) bitcode.
static MTLComputePipelineDescriptor *n48pl_rewrite(id dev, MTLComputePipelineDescriptor *d) {
    if (!d || n48pl_off() || ![d isKindOfClass:[MTLComputePipelineDescriptor class]]) return d;
    MTLLinkedFunctions *lf = d.linkedFunctions; if (!(lf.functions.count || lf.privateFunctions.count || lf.groups.count)) return d;
    static NSMutableDictionary *cache; static NSLock *lk; static dispatch_once_t once; dispatch_once(&once, ^{ cache = [NSMutableDictionary dictionary]; lk = [NSLock new]; });
    NSMutableString *key = [NSMutableString stringWithString:n48_sha256hex(n48pl_bc(d.computeFunction) ?: [NSData data])];
    NSMutableArray *fns = [NSMutableArray array]; if (lf.functions) [fns addObjectsFromArray:lf.functions]; if (lf.privateFunctions) [fns addObjectsFromArray:lf.privateFunctions];
    for (id k in lf.groups) [fns addObjectsFromArray:lf.groups[k]];
    for (id f in fns) [key appendFormat:@"|%@:%@", [f name], n48_sha256hex(n48pl_bc(f) ?: [NSData data])];
    [lk lock]; id hit = cache[key]; [lk unlock];
    if (hit) { if (hit == [NSNull null]) return d; MTLComputePipelineDescriptor *r = [d copy]; r.computeFunction = hit; r.linkedFunctions = nil; return r; }
    NSString *why = nil; const uint64_t t0 = n48_now(); MTLComputePipelineDescriptor *r = n48pl_build(dev, d, &why);
    static _Atomic int said; const int k = atomic_fetch_add(&said, 1);
    if (k < 16) N48LOG("Metal 210: prelink of '%s' (%lu linked functions): %s (%.1f ms)", [[d.computeFunction name] UTF8String] ?: "?", (unsigned long)fns.count,
                       r ? "linked and inlined, translated as a plain kernel" : why ? why.UTF8String : "nothing to link", (double)(n48_now() - t0) / 1e6);
    [lk lock]; if (cache.count < 4096) cache[key] = r ? (id)r.computeFunction : (id)[NSNull null]; [lk unlock];
    return r ?: d;
}
