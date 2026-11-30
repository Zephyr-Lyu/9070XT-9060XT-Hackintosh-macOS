/* M77 payload. No Vulkan calls: replay uses the existing direct encoders. */
_Static_assert(MTLIndirectCommandTypeDrawPatches==N48M77_PATCH && MTLIndirectCommandTypeDrawIndexedPatches==N48M77_INDEXED_PATCH,"M77 ICB command bits");
@interface N48M77ICBDraw : NSObject<NSCopying> {
@public uint64_t type; NSUInteger cp,start,count,patchOffset,indexOffset,instances,base,factorOffset,factorStride;
    id patches,indices,factors; MTLSize grid,objectLocal,meshLocal;
}
@end
@implementation N48M77ICBDraw
- (id)copyWithZone:(NSZone *)zone {
    (void)zone;N48M77ICBDraw *c=[N48M77ICBDraw new];
    c->type=type;c->cp=cp;c->start=start;c->count=count;c->patchOffset=patchOffset;c->indexOffset=indexOffset;c->instances=instances;c->base=base;c->factorOffset=factorOffset;c->factorStride=factorStride;
    c->patches=patches;c->indices=indices;c->factors=factors;c->grid=grid;c->objectLocal=objectLocal;c->meshLocal=meshLocal;return c;
}
@end
static id n48m77_save_extra(id);
static void n48m77_restore_extra(id,id);
static void n48m77_replay(id,N48M77ICBDraw *);
