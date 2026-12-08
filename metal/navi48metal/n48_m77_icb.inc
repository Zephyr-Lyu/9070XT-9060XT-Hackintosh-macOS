/* M77 payload. No Vulkan calls: replay uses the existing direct encoders. */
_Static_assert(MTLIndirectCommandTypeDrawPatches==N48M77_PATCH && MTLIndirectCommandTypeDrawIndexedPatches==N48M77_INDEXED_PATCH,"M77 ICB command bits");
@implementation N48M77ICBDraw
- (id)copyWithZone:(NSZone *)zone {
    (void)zone;N48M77ICBDraw *c=[N48M77ICBDraw new];
    c->type=type;c->cp=cp;c->start=start;c->count=count;c->patchOffset=patchOffset;c->indexOffset=indexOffset;c->instances=instances;c->base=base;c->factorOffset=factorOffset;c->factorStride=factorStride;
    c->patches=patches;c->indices=indices;c->factors=factors;c->grid=grid;c->objectLocal=objectLocal;c->meshLocal=meshLocal;return c;
}
@end
N48_SHARED id n48m77_save_extra(id);
N48_SHARED void n48m77_restore_extra(id,id);
N48_SHARED void n48m77_replay(id,N48M77ICBDraw *);
