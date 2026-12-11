// native_s1c_shadow.inc — a part of native_s1c.cpp (included there, in its namespace): selectors 48 SHADOW_BIND and 49 SHADOW_SEED.
// The record table and shadow_put are in native_s1c.cpp above bo_release; the rules for who may attach are amd/native_shadow_pure.h.
// ---- roadmap-4k160 0.0.963: selector 48 SHADOW_BIND / 49 SHADOW_SEED (the shared VRAM shadows; the record table is above bo_release) ----
// BIND: `handle` is a FRESH VRAM BO of this session (the bundle allocated it for this one purpose and has not used it on the GPU yet), at least as large as the
// surface. If a shadow of that IOSurface exists, the BO's mappings are re-pointed at the shared range (pt_map over the same addresses, then one TLB flush) and the
// BO's own range goes back to its pool: out[0] = 0. Else, when the caller may create one (flags bit 0, and WindowServer has announced, or the caller IS
// WindowServer, or the test bit 1), this BO's range BECOMES the shadow (taken off the session budgets, counted in gShadowBytes): out[0] = 1. Else out[0] = 2
// (none; the BO is unchanged) or 3 (refused: cap, table full, size mismatch). out[1] record id, out[2] seed, out[3] seed valid.
// 0.1.164: "a shadow of that IOSurface" = the record with this geometry AND `token` (what the caller read on the surface; 0 = it found none).
// The token travels in the upper halves of the words bpr and pf, with flags bit 2 (the shipped RADV library passes exactly seven words). A call
// without that flag is a bundle before Metal 289: answered 2, nothing attached or created (amd/native_shadow_pure.h).
IOReturn n1c_shadow_bind(const N1cRef &ref, uint64_t handle, uint64_t sid, uint64_t wh, uint64_t bpr, uint64_t pf, uint64_t alloc, uint64_t flags, uint64_t out[4]) {
    if (!sess_hello(ref)) return kIOReturnNotReady;
    if ((flags & ~n48native::shadow::kFlagsAll) != 0ull) return kIOReturnBadArgument;
    const bool tokenForm = (flags & n48native::shadow::kFlagToken) != 0ull;
    const uint64_t token = n48native::shadow::take_token(flags, bpr, pf);
    if (handle == 0ull || handle > 0xFFFFFFFFull || sid == 0ull || sid > 0xFFFFFFFFull || bpr == 0ull || bpr > 0xFFFFFFFFull || pf > 0xFFFFFFFFull ||
        alloc < kShadowMinBytes || alloc > (1ull << 30)) return kIOReturnBadArgument;
    Session *s = sess_lock(ref, true);
    if (s == nullptr) return kIOReturnNotReady;
    IOReturn rc = (IOReturn)gpu_gate(s);
    out[0] = 3; out[1] = 0; out[2] = 0; out[3] = 0;
    IOLockLock(gCliLock);
    do {
        if (rc != kIOReturnSuccess) break;
        const uint32_t h = (uint32_t)handle;
        if (!id_live(s->boUsed, N48N_MAX_BOS - 1, h)) { rc = kIOReturnNotFound; break; }
        Bo &b = s->bo[h];
        bool fenced = false;
        for (uint32_t i = 0; i < N48N_FENCE_SLOTS; i++) if (s->fslot[i].used && s->fslot[i].handle == h) fenced = true;
        if ((b.kind != kBoVis && b.kind != kBoHi) || b.shadowRid != 0u || b.vmd != nullptr || b.pinMask != 0u || b.pinMask1 != 0u || b.pinMask2 != 0u || b.pinLeak != 0u ||
            fenced || b.size < alloc) { rc = kIOReturnBadArgument; break; }
        const uint32_t w = (uint32_t)(wh & 0xFFFFFFFFull), hh = (uint32_t)(wh >> 32);
        if (s->ws && !gShadowWsSeen) { gShadowWsSeen = true; N1C_LOG("shadow: WindowServer uses shared IOSurface shadows (first bind, slot %u): applications may now create them", s->slot); }
        if (!tokenForm) {
            if (n48native::g4::wsvram_log(gShadowLegacy++)) N1C_LOG("shadow: a bind without the token flag (a Metal bundle before 289, slot %u) gets no shadow", s->slot);
            out[0] = 2; break;
        }
        const n48native::shadow::Key key{ (uint32_t)sid, w, hh, (uint32_t)bpr, (uint32_t)pf, alloc };
        const int ai = n48native::shadow::attach_index(gShadow, kShadowMax, key, token);
        ShadowRec *r = ai >= 0 ? &gShadow[ai] : nullptr;
        if (r != nullptr) {
            if (r->size != b.size) { gShadowRefused++; out[0] = 3; break; }
            PtMem mem{ s };
            uint32_t pr = kOk; bool touched = false;
            const uint64_t newPa = pa_of_mc(r->a.gpu_va), oldPa = pa_of_mc(b.mc);
            for (uint32_t i = 0; i < s->mapsHi && pr == kOk; i++) {
                const VaEnt &e = s->maps[i];
                if (!va_ent_used(e) || e.handle != h) continue;
                pr = pt_map(s->rootPa, e.start, e.size / kPage, newPa + e.off, leaf_flags(e.flags, b.uc, false), mem);
                touched = true;
            }
            if (pr != kOk) {   // put every mapping back on the BO's own range (the tables exist now: pt_map cannot fail for lack of memory)
                for (uint32_t i = 0; i < s->mapsHi; i++) {
                    const VaEnt &e = s->maps[i];
                    if (va_ent_used(e) && e.handle == h) (void)pt_map(s->rootPa, e.start, e.size / kPage, oldPa + e.off, leaf_flags(e.flags, b.uc, false), mem);
                }
                amdgpu_hdp_flush(*gCtx->dev); (void)sess_flush(s);
                rc = (IOReturn)pr; break;
            }
            uint32_t f = kOk;
            if (touched) { amdgpu_hdp_flush(*gCtx->dev); f = sess_flush(s); }
            if (f == kOk) { if (b.kind == kBoHi) gCtx->gmc.vram_alloc_hi.free(b.a); else gCtx->gmc.vram_alloc.free(b.a); }   // a flush that did not acknowledge (HUNG): the old range leaks
            budget_release(b);
            b.a = r->a; b.mc = r->a.gpu_va; b.kind = r->kind; b.shadowRid = r->rid;
            r->refs++; gShadowAttached++;
            out[0] = 0; out[1] = r->rid; out[2] = r->seed; out[3] = r->seedValid;
            if (f != kOk) rc = (IOReturn)f;
            break;
        }
        const bool mayCreate = (flags & 1ull) != 0ull && (s->ws || gShadowWsSeen || (flags & 2ull) != 0ull);
        if (!mayCreate) { out[0] = 2; break; }
        uint32_t slot = kShadowMax;
        for (uint32_t i = 0; i < kShadowMax; i++) if (gShadow[i].rid == 0u) { slot = i; break; }
        if (slot == kShadowMax || gShadowBytes + b.size > kShadowCapBytes) {
            if (n48native::g4::wsvram_log(gShadowRefused++))
                N1C_LOG("shadow: not created for IOSurface %u (%ux%u, %llu KiB): %s (%llu KiB held by shadows)", (uint32_t)sid, w, hh, (unsigned long long)(b.size >> 10),
                        slot == kShadowMax ? "the table is full" : "the shadow cap would be passed", (unsigned long long)(gShadowBytes >> 10));
            out[0] = 3; break;
        }
        budget_release(b);   // the range belongs to the record from now on (outside every session budget)
        ShadowRec &x = gShadow[slot];
        x.rid = gShadowNextRid++; if (gShadowNextRid == 0u) gShadowNextRid = 1u;
        x.refs = 1u; x.sid = (uint32_t)sid; x.w = w; x.h = hh; x.bpr = (uint32_t)bpr; x.pf = (uint32_t)pf; x.seed = 0u; x.seedValid = 0u;
        x.kind = b.kind; x.alloc = alloc; x.size = b.size; x.created = now_ns(); x.a = b.a;
        uint64_t tk = 0ull;
        for (int tries = 0; tries < 8 && !n48native::shadow::token_usable(gShadow, kShadowMax, tk); tries++) read_random(&tk, (u_int)sizeof(tk));
        if (!n48native::shadow::token_usable(gShadow, kShadowMax, tk)) tk = 0ull;   // eight unusable draws do not happen; 0 = nobody can ever attach (the record stays this session's alone)
        x.token = tk;
        b.shadowRid = x.rid;
        gShadowBytes += b.size; gShadowCreated++;
        if (n48native::g4::wsvram_log(gShadowCreated - 1ull))
            N1C_LOG("shadow %u created: IOSurface %u %ux%u bpr %u pf %#x, %llu KiB %s VRAM, slot %u (%s); %llu shadow(s) created, %llu KiB held", x.rid, x.sid, w, hh, x.bpr, x.pf,
                    (unsigned long long)(x.size >> 10), x.kind == kBoHi ? "hi" : "visible", s->slot, s->ws ? "WindowServer" : "app", (unsigned long long)gShadowCreated, (unsigned long long)(gShadowBytes >> 10));
        out[0] = 1; out[1] = x.rid;
    } while (false);
    IOLockUnlock(gCliLock);
    sess_unlock(s);
    return rc;
}
// SEED: in [0] op (0 get, 1 set = the shadow equals the surface's pages at seed [2], 2 announce (WindowServer: applications may create), 3 invalidate) [1] a BO of this
// session bound to the record (ignored by op 2) [2] seed. out [0] seed [1] valid [2] holders [3] record id.
// 0.1.164: op 4 = the record's token, out[0] (to a session that already has the record's memory mapped: its creator stores it on the IOSurface); op 2 also answers
// out[2] = kProtoTokens (this kernel wants the token in selector 48).
IOReturn n1c_shadow_seed(const N1cRef &ref, uint64_t op, uint64_t handle, uint64_t seed, uint64_t out[4]) {
    if (!sess_hello(ref)) return kIOReturnNotReady;
    if (op > 4ull || seed > 0xFFFFFFFFull) return kIOReturnBadArgument;
    Session *s = sess_lock(ref, true);
    if (s == nullptr) return kIOReturnNotReady;
    IOReturn rc = kIOReturnSuccess;
    out[0] = out[1] = out[2] = out[3] = 0;
    IOLockLock(gCliLock);
    do {
        if (op == 2ull) {
            if (s->ws && !gShadowWsSeen) { gShadowWsSeen = true; N1C_LOG("shadow: WindowServer announced shared IOSurface shadows (slot %u): applications may now create them", s->slot); }
            out[1] = gShadowWsSeen ? 1u : 0u; out[0] = (uint64_t)(gShadowBytes >> 20); out[2] = n48native::shadow::kProtoTokens;
            break;
        }
        if (handle == 0ull || handle > 0xFFFFFFFFull || !id_live(s->boUsed, N48N_MAX_BOS - 1, (uint32_t)handle)) { rc = kIOReturnNotFound; break; }
        ShadowRec *r = shadow_by_rid(s->bo[(uint32_t)handle].shadowRid);
        if (r == nullptr) { rc = kIOReturnNotFound; break; }
        if (op == 4ull) { out[0] = r->token; out[3] = r->rid; break; }
        if (op == 1ull) { r->seed = (uint32_t)seed; r->seedValid = 1u; }
        else if (op == 3ull) r->seedValid = 0u;
        out[0] = r->seed; out[1] = r->seedValid; out[2] = r->refs; out[3] = r->rid;
    } while (false);
    IOLockUnlock(gCliLock);
    sess_unlock(s);
    return rc;
}
