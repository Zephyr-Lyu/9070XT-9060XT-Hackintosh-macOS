// n48_fresh.h - which never-written textures start from zeros. Pure; host test test-fresh250.c.
//
// The macOS drivers hand out zero-filled memory for a new texture, and applications lean on it: a first pass that loads or does not care,
// a first read of a texture nothing was written to. Our image memory comes from a recycling pool (n48_pool.h) and holds whatever its last
// owner left. Metal 45 / 123 / 124 made the FIRST use of a texture start from zeros for single-sample colour and for depth / stencil.
// Metal 250 (4 Dec 2026): a multisample colour attachment too, when its first pass loads or does not care. A user's Logic Pro mixer
// showed faint shapes of other controls inside empty slots (clean on a Mac); the one kind of colour render target the rule left out
// was the multisample one ("cleared by its pass" holds only for a pass that clears). The pass's own clear does it, at no extra command.
// NOT proven to be that application's cause: n48_fresh_missed logs what still starts from old memory.
#pragma once
enum { N48FR_OK = 0, N48FR_OFF = 1, N48FR_HEAP = 2, N48FR_FOREIGN = 3, N48FR_DS = 4, N48FR_COMPRESSED = 5, N48FR_MSAA = 6 };
// attachment: 1 = the first render pass (its load operation becomes a clear), 0 = the first layout transition (a clear command, which a
// multisample image does not get: nothing but a pass writes one). msaaOff: /private/tmp/n48m-nofreshmsaa.
static inline int n48fr_why(int off, int heapAlias, int ownMemory, int depthStencil, unsigned samples, int compressed, int attachment, int msaaOff) {
    if (off) return N48FR_OFF;
    if (heapAlias) return N48FR_HEAP;
    if (!ownMemory) return N48FR_FOREIGN;
    if (depthStencil) return N48FR_DS;
    if (compressed) return N48FR_COMPRESSED;
    if (samples > 1u && (!attachment || msaaOff)) return N48FR_MSAA;
    return N48FR_OK;
}
static inline const char *n48fr_name(int why) {
    static const char *const n[] = { "starts from zeros", "switched off", "heap alias", "not our memory", "depth / stencil", "compressed", "multisample" };
    return why >= 0 && why <= N48FR_MSAA ? n[why] : "?";
}
// Worth a log line: a texture of our own recycled memory that keeps its old contents (not the IOSurface ones, which are never ours to clear).
static inline int n48fr_log_worthy(int why) { return why == N48FR_HEAP || why == N48FR_COMPRESSED || why == N48FR_MSAA; }
