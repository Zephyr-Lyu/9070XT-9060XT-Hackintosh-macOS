// n48_texmemo.h: which bound textures a draw need not visit again, as plain C (no Vulkan, no Foundation; host test: test-texmemo.c).
//
// Before every draw the render encoder visits each texture its pipeline samples (n48NeedTex:layout:). For a PLAIN texture (an ordinary
// image: no IOSurface, no buffer memory, no display surface, no heap placement, and neither has its root) that visit does one thing:
// it moves the image to the layout a sampled use needs, and it returns without recording anything when the image is there already.
//
// One entry per texture slot and stage remembers, for the object last seen in that slot, WHERE its layout is kept (`live`, the root's
// own variable, not a copy) and the layout a sampled use needs. A draw may skip the visit only when the slot holds the same object and
// the live layout is the needed one at that moment: exactly the case in which the visit would have returned at once. An attachment,
// a blit, a compute write or another encoder that moves the image changes the variable, and the next draw visits it as before.
//
// The entries live in the encoder. Every texture in a slot is retained by the command buffer until it has completed, so an address in
// an entry cannot be reused by another texture while the encoder can still draw. `live` is NULL for a texture that is not plain: it is
// visited at every draw, and only its view handle (fixed at creation) is taken from the entry.
#ifndef N48_TEXMEMO_H
#define N48_TEXMEMO_H
#include <stdint.h>

#define N48TM_SLOTS 128u   // N48StageState.tex

typedef struct { const void *tex; const unsigned *live; uint64_t view; unsigned want; } n48tm_ent;

// The entry describes this object (its view handle and, when plain, where its layout is kept).
static inline int n48tm_known(const n48tm_ent *e, const void *tex) { return tex && e->tex == tex; }
// The visit would do nothing. The object is compared first: `live` is read only while that object is bound.
static inline int n48tm_current(const n48tm_ent *e, const void *tex) { return n48tm_known(e, tex) && e->live && *e->live == e->want; }
static inline void n48tm_note(n48tm_ent *e, const void *tex, const unsigned *live, unsigned want, uint64_t view) {
    e->tex = tex; e->live = live; e->want = want; e->view = view;
}
#endif
