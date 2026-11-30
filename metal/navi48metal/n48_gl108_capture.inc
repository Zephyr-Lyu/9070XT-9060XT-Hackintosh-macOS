// Opt-in reviewer evidence at GL pipeline/pass creation only. No draw/dispatch
// hooks and no work on a non-GL shader lookup. AIR/SPIR-V cache hashes remain
// those printed by the existing translator diagnostics.
static BOOL n48gl108_capture(void) {
    static dispatch_once_t once; static BOOL on;
    dispatch_once(&once,^{ const char *v=getenv("N48_GL108_CAPTURE"); on=v && !strcmp(v,"1"); });
    return on;
}
static void n48gl108_descriptor(id d, const char *kind) {
    if (!n48gl108_capture()) return;
    fprintf(stderr,"N48GL108 %s %p",kind,(__bridge void *)d);
    for (NSString *name in @[@"isPointCoordLowerLeft",@"isPointSizeOutputVS",@"pointCoordYFlipEnabled",@"sampleCoverageInvert",@"isAlphaToCoverageEnabled"]) {
        SEL s=NSSelectorFromString(name);
        if ([d respondsToSelector:s]) fprintf(stderr," %s=%d",name.UTF8String,((BOOL(*)(id,SEL))objc_msgSend)(d,s));
    }
    SEL coverage=NSSelectorFromString(@"sampleCoverage");
    if ([d respondsToSelector:coverage]) fprintf(stderr," sampleCoverage=%g",((float(*)(id,SEL))objc_msgSend)(d,coverage));
    for (NSString *name in @[@"sampleMask",@"rasterSampleCount"]) {
        SEL s=NSSelectorFromString(name);
        if ([d respondsToSelector:s]) fprintf(stderr," %s=0x%lx",name.UTF8String,(unsigned long)n48gl92_uint(d,name));
    }
    fprintf(stderr,"\n");
}
