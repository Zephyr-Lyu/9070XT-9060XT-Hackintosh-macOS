// M92: included inside N48SamplerState implementation.
- (id)n48GLMin:(float)lo max:(float)hi {
    if (!_gl92Desc || !isfinite(lo) || !isfinite(hi) || lo < 0 || hi < lo) return self;
    uint32_t bits[2]; memcpy(&bits[0], &lo, 4); memcpy(&bits[1], &hi, 4);
    NSNumber *key = @((uint64_t)bits[0] | (uint64_t)bits[1] << 32);
    @synchronized (self) {
        N48SamplerState *value = _gl92Lods[key];
        if (value) return value;
        MTLSamplerDescriptor *d = [_gl92Desc copy]; d.lodMinClamp = lo; d.lodMaxClamp = hi;
        NSError *e = nil; value = [[N48SamplerState alloc] initWithDevice:_dev descriptor:d error:&e];
        if (!value) { N48_ONCE("GL sampler LOD override failed: %s", e.localizedDescription.UTF8String); return self; }
        if (!_gl92Lods) _gl92Lods = [NSMutableDictionary new];
        _gl92Lods[key] = value;
        return value;
    }
}
