/* Metal 51: pure preflight for the legacy render adapter. Reject unsupported
 * shapes before legacy creation can mutate image layouts or encode GPU work. */
#ifndef N48_M4RENDER_H
#define N48_M4RENDER_H
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <float.h>
#include <math.h>

enum n48m4render_error {
    N48M4RENDER_OK = 0, N48M4RENDER_INVALID, N48M4RENDER_TEXTURE,
    N48M4RENDER_SUBRESOURCE, N48M4RENDER_ATTACHMENT_GAP, N48M4RENDER_DIMENSIONS,
    N48M4RENDER_SAMPLES, N48M4RENDER_LOAD, N48M4RENDER_STORE,
    N48M4RENDER_RESOLVE, N48M4RENDER_ALIAS, N48M4RENDER_CLEAR,
    N48M4RENDER_PRIMITIVE, N48M4RENDER_DRAW_RANGE, N48M4RENDER_INDEX_TYPE,
    N48M4RENDER_INDEX_ALIGNMENT, N48M4RENDER_INDEX_RANGE, N48M4RENDER_INDEX_ZERO_FILL,
    N48M4RENDER_VIEWPORT, N48M4RENDER_SCISSOR, N48M4RENDER_PIPELINE
};
/* Metal 51: backing is internal allocation identity, not a public GPU address.
 * The ObjC shell checks ownership, color format/usage and the exact texture type.
 * Dimension 2 covers 2D, arrays, cube faces and their multisample variants. */
typedef struct {
    uint64_t backing, width, height, levels, layers, samples, format;
    int dimension, is_view;
} n48m4render_texture;
typedef struct {
    n48m4render_texture texture, resolve;
    uint64_t level, slice, depth_plane, resolve_level, resolve_slice, resolve_depth_plane;
    uint64_t load, store, store_options;
    double clear[4];
} n48m4render_attachment;
typedef struct { uint32_t width, height, count, samples; uint64_t formats[8]; } n48m4render_info;

/* Metal 51: only the legacy vertex/fragment state exists. Scalar setters that
 * the legacy encoder silently ignores must be refused before replay. */
#define N48M4RENDER_VERTEX_STAGE UINT64_C(1)
#define N48M4RENDER_FRAGMENT_STAGE UINT64_C(2)
#define N48M4RENDER_STAGES UINT64_C(3)
enum n48m4render_state_kind { N48M4RENDER_CULL, N48M4RENDER_WINDING, N48M4RENDER_CLIP, N48M4RENDER_FILL };
static inline int n48m4render_stages(uint64_t stages, int require_nonzero) {
    return !(stages & ~N48M4RENDER_STAGES) && (!require_nonzero || stages);
}
static inline uint64_t n48m4render_stages_add(uint64_t current, uint64_t stage) {
    return n48m4render_stages(current | stage,0) ? current | stage : current;
}
static inline int n48m4render_has_work(uint64_t count, uint64_t instances) { return count && instances; }
static inline int n48m4render_state(enum n48m4render_state_kind kind, uint64_t value) {
    switch (kind) {
        case N48M4RENDER_CULL: return value <= 2;
        case N48M4RENDER_WINDING: return value <= 1;
        case N48M4RENDER_CLIP: case N48M4RENDER_FILL: return !value;
        default: return 0;
    }
}
static inline int n48m4render_finite(const float *values, uint64_t count) {
    if (count && !values) return 0;
    for (uint64_t i = 0; i < count; i++) if (!isfinite(values[i])) return 0;
    return 1;
}
static inline int n48m4render_depth_bounds(float minimum, float maximum) { return minimum == 0 && maximum == 1; }
static inline int n48m4render_amplification(uint64_t count, uint64_t target_offset, uint64_t viewport_offset) {
    return count == 1 && !target_offset && !viewport_offset;
}
static inline int n48m4render_bias(float constant, float slope, float clamp, int clamp_supported) {
    return isfinite(constant) && isfinite(slope) && isfinite(clamp) && (!clamp || clamp_supported);
}
/* Metal 51: legacy input-attachment descriptors always bind level 0, slice 0;
 * other render subresources cannot exactly implement framebuffer fetch. */
static inline int n48m4render_fetch_subresource(uint64_t level, uint64_t slice) { return !level && !slice; }
/* Metal 51: after source views/A8 are refused, root sampling views are safe
 * attachments only for an unlayered single-level image. The replay shell must
 * detect the legacy getter's sampling-view fallback when a dedicated view is
 * required, and fail before the native render encoder changes layouts. */
static inline int n48m4render_dedicated_view(uint64_t levels, uint64_t layers, int layered_kind) {
    return levels > 1 || layers > 1 || layered_kind;
}
/* Metal 51: descriptor extent arithmetic is pure; the separate pipeline shape
 * check rejects holes rather than accidentally compacting output locations. */
static inline uint64_t n48m4render_color_count(const uint64_t formats[8]) {
    uint64_t count = 0;
    if (formats) for (unsigned i = 0; i < 8; i++) if (formats[i]) count = i + 1;
    return count;
}
static inline enum n48m4render_error n48m4render_pipeline(
    const uint64_t formats[8], uint64_t count, uint64_t samples, int has_ds, const n48m4render_info *info) {
    if (!formats || !info) return N48M4RENDER_INVALID;
    if (has_ds || !count || count > 8 || count != info->count || samples != info->samples) return N48M4RENDER_PIPELINE;
    for (unsigned i = 0; i < 8; i++) if (formats[i] != info->formats[i]) return N48M4RENDER_PIPELINE;
    return N48M4RENDER_OK;
}

static inline enum n48m4render_error n48m4render_clear(const double clear[4]) {
    if (!clear) return N48M4RENDER_INVALID;
    for (unsigned i = 0; i < 4; i++)
        if (!isfinite(clear[i]) || clear[i] > FLT_MAX || clear[i] < -FLT_MAX) return N48M4RENDER_CLEAR;
    return N48M4RENDER_OK;
}
/* Metal 51: Unknown cannot reach endEncoding without a final action. This
 * conservative adapter rejects it at creation rather than silently STOREing. */
static inline enum n48m4render_error n48m4render_store(uint64_t action, int has_resolve, uint64_t samples) {
    if (action <= 1) return N48M4RENDER_OK;
    if (action <= 3 && has_resolve && samples > 1) return N48M4RENDER_OK;
    return N48M4RENDER_STORE;
}
static inline enum n48m4render_error n48m4render_store_at(
    const n48m4render_info *info, uint64_t index, uint64_t action, int has_resolve) {
    if (!info) return N48M4RENDER_INVALID;
    if (index >= info->count || index >= 8) return N48M4RENDER_STORE;
    return n48m4render_store(action,has_resolve,info->samples);
}
static inline enum n48m4render_error n48m4render_surface(
    const n48m4render_texture *t, uint64_t level, uint64_t slice, uint64_t plane, uint32_t out[2]) {
    if (!t || !out) return N48M4RENDER_INVALID;
    if (!t->backing || !t->format || t->dimension != 2 || !t->width || !t->height ||
        t->width > UINT32_MAX || t->height > UINT32_MAX || !t->levels || t->levels > 64 ||
        !t->layers || t->layers > UINT32_MAX) return N48M4RENDER_TEXTURE;
    if (!t->samples || t->samples > 64 || (t->samples & (t->samples - 1))) return N48M4RENDER_SAMPLES;
    if (level >= t->levels || level >= 64 || slice >= t->layers || plane) return N48M4RENDER_SUBRESOURCE;
    uint64_t w = t->width >> level, h = t->height >> level;
    out[0] = (uint32_t)(w ? w : 1); out[1] = (uint32_t)(h ? h : 1);
    return N48M4RENDER_OK;
}
static inline enum n48m4render_error n48m4render_pass(
    const n48m4render_attachment colors[8], uint64_t requested_width, uint64_t requested_height,
    uint32_t max_width, uint32_t max_height, n48m4render_info *out) {
    if (!colors || !out) return N48M4RENDER_INVALID;
    if (requested_width || requested_height) return N48M4RENDER_DIMENSIONS;
    n48m4render_info info = {0}; uint64_t backings[16]; unsigned nb = 0; int gap = 0;
    for (unsigned i = 0; i < 8; i++) {
        const n48m4render_attachment *a = &colors[i];
        if (!a->texture.backing) { gap = 1; continue; }
        if (gap) return N48M4RENDER_ATTACHMENT_GAP;
        /* Metal 51: legacy n48AttViewLevel returns a texture view's sampling
         * view unchanged, potentially with a nonidentity component swizzle.
         * Vulkan attachments require identity swizzles; refuse every source
         * view until the backend supplies an exact attachment-view contract. */
        if (a->texture.is_view) return N48M4RENDER_TEXTURE;
        uint32_t size[2]; enum n48m4render_error e = n48m4render_surface(&a->texture,a->level,a->slice,a->depth_plane,size);
        if (e) return e;
        if (size[0] > max_width || size[1] > max_height) return N48M4RENDER_DIMENSIONS;
        if (info.count && (size[0] != info.width || size[1] != info.height)) return N48M4RENDER_DIMENSIONS;
        if (info.count && a->texture.samples != info.samples) return N48M4RENDER_SAMPLES;
        if (a->load > 2) return N48M4RENDER_LOAD;
        if (a->store_options) return N48M4RENDER_STORE;
        e = n48m4render_store(a->store,a->resolve.backing != 0,a->texture.samples); if (e) return e;
        if (a->load == 2 && (e = n48m4render_clear(a->clear))) return e;
        backings[nb++] = a->texture.backing;
        /* Metal 51: validate a supplied resolve target even when the initial
         * action does not resolve, since setColorStoreAction may enable it later. */
        if (a->resolve.backing) {
            uint32_t resolved[2];
            e = n48m4render_surface(&a->resolve,a->resolve_level,a->resolve_slice,a->resolve_depth_plane,resolved);
            if (e) return e;
            if (a->resolve.is_view || a->texture.samples <= 1 || a->resolve.samples != 1 ||
                a->texture.format != a->resolve.format || size[0] != resolved[0] || size[1] != resolved[1]) return N48M4RENDER_RESOLVE;
            backings[nb++] = a->resolve.backing;
        }
        info.width = size[0]; info.height = size[1]; info.samples = (uint32_t)a->texture.samples;
        info.formats[info.count++] = a->texture.format;
    }
    if (!info.count) return N48M4RENDER_TEXTURE;
    /* Metal 51: the legacy render pass has no attachment-alias declarations;
     * even distinct views/levels of one backing are conservatively refused. */
    for (unsigned i = 0; i < nb; i++) for (unsigned j = 0; j < i; j++)
        if (backings[i] == backings[j]) return N48M4RENDER_ALIAS;
    *out = info; return N48M4RENDER_OK;
}
static inline enum n48m4render_error n48m4render_draw(
    uint64_t primitive, uint64_t start, uint64_t count, uint64_t instances, uint64_t base_instance) {
    if (primitive > 4) return N48M4RENDER_PRIMITIVE;
    if (start > UINT32_MAX || count > UINT32_MAX || instances > UINT32_MAX || base_instance > UINT32_MAX ||
        (count && start > UINT32_MAX - (count - 1)) ||
        (instances && base_instance > UINT32_MAX - (instances - 1))) return N48M4RENDER_DRAW_RANGE;
    return N48M4RENDER_OK;
}
static inline enum n48m4render_error n48m4render_indexed(
    uint64_t primitive, uint64_t count, uint64_t index_type, uint64_t address,
    uint64_t declared_length, uint64_t buffer_offset, uint64_t buffer_length,
    uint64_t instances, int64_t base_vertex, uint64_t base_instance) {
    enum n48m4render_error e = n48m4render_draw(primitive,0,count,instances,base_instance); if (e) return e;
    if (base_vertex < INT32_MIN || base_vertex > INT32_MAX) return N48M4RENDER_DRAW_RANGE;
    if (index_type > 1) return N48M4RENDER_INDEX_TYPE;
    uint64_t stride = index_type ? 4 : 2;
    if (address % stride || buffer_offset % stride || declared_length % stride) return N48M4RENDER_INDEX_ALIGNMENT;
    if (!address || declared_length > UINT64_MAX - address || buffer_offset > buffer_length ||
        declared_length > buffer_length - buffer_offset) return N48M4RENDER_INDEX_RANGE;
    /* Metal 51: the SDK promises vertex_id zero beyond indexBufferLength.
     * Legacy vkCmdBindIndexBuffer has no declared bound; refuse this behavior. */
    if (count > declared_length / stride) return N48M4RENDER_INDEX_ZERO_FILL;
    return N48M4RENDER_OK;
}
static inline enum n48m4render_error n48m4render_viewport(
    const double v[6], const uint32_t max_dimensions[2], const float bounds[2]) {
    if (!v || !max_dimensions || !bounds) return N48M4RENDER_INVALID;
    for (unsigned i = 0; i < 6; i++) if (!isfinite(v[i]) || v[i] > FLT_MAX || v[i] < -FLT_MAX) return N48M4RENDER_VIEWPORT;
    if (!isfinite(bounds[0]) || !isfinite(bounds[1]) || bounds[0] > bounds[1] ||
        v[2] <= 0 || v[3] <= 0 || v[2] > max_dimensions[0] || v[3] > max_dimensions[1] ||
        v[4] < 0 || v[4] > 1 || v[5] < 0 || v[5] > 1) return N48M4RENDER_VIEWPORT;
    double xend = v[0] + v[2], yend = v[1] + v[3];
    if (!isfinite(xend) || !isfinite(yend) || v[0] < bounds[0] || v[1] < bounds[0] ||
        xend > bounds[1] || yend > bounds[1]) return N48M4RENDER_VIEWPORT;
    /* Metal 51: legacy emits float x, (y+h), w, -h. Validate the actual rounded
     * endpoints too: a representable double can round outside Vulkan's limits. */
    float x = (float)v[0], y = (float)yend, w = (float)v[2], h = (float)v[3];
    if (!isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h) || w <= 0 || h <= 0 ||
        (double)w > max_dimensions[0] || (double)h > max_dimensions[1] || x < bounds[0] ||
        (double)x + w > bounds[1] || (double)y - h < bounds[0] || y > bounds[1]) return N48M4RENDER_VIEWPORT;
    return N48M4RENDER_OK;
}
static inline enum n48m4render_error n48m4render_scissor(
    uint64_t x, uint64_t y, uint64_t width, uint64_t height, uint64_t target_width, uint64_t target_height) {
    if (x > INT32_MAX || y > INT32_MAX || width > UINT32_MAX || height > UINT32_MAX ||
        x > target_width || y > target_height || width > target_width - x || height > target_height - y ||
        width > (uint64_t)INT32_MAX - x || height > (uint64_t)INT32_MAX - y) return N48M4RENDER_SCISSOR;
    return N48M4RENDER_OK;
}
static inline const char *n48m4render_reason(enum n48m4render_error e) {
    switch (e) {
        case N48M4RENDER_OK: return "valid legacy render operation";
        case N48M4RENDER_INVALID: return "missing render validation input";
        case N48M4RENDER_TEXTURE: return "missing or unsupported color attachment texture";
        case N48M4RENDER_SUBRESOURCE: return "attachment level, slice or depth plane is unsupported";
        case N48M4RENDER_ATTACHMENT_GAP: return "color attachments must be contiguous from index zero";
        case N48M4RENDER_DIMENSIONS: return "render attachment dimensions differ or exceed legacy limits";
        case N48M4RENDER_SAMPLES: return "render attachment sample counts are invalid or differ";
        case N48M4RENDER_LOAD: return "unknown attachment load action";
        case N48M4RENDER_STORE: return "unknown or unsupported attachment store action/options";
        case N48M4RENDER_RESOLVE: return "resolve target is incompatible or is a texture view";
        case N48M4RENDER_ALIAS: return "render attachments share backing storage";
        case N48M4RENDER_CLEAR: return "clear color cannot be represented by the legacy float path";
        case N48M4RENDER_PRIMITIVE: return "unknown primitive type";
        case N48M4RENDER_DRAW_RANGE: return "draw parameters exceed legacy uint32/int32 ranges";
        case N48M4RENDER_INDEX_TYPE: return "unknown index type";
        case N48M4RENDER_INDEX_ALIGNMENT: return "index address, offset or length is not stride aligned";
        case N48M4RENDER_INDEX_RANGE: return "declared index buffer span is outside its live allocation";
        case N48M4RENDER_INDEX_ZERO_FILL: return "indexBufferLength zero-fill behavior has no legacy equivalent";
        case N48M4RENDER_VIEWPORT: return "viewport cannot be represented within GPU viewport limits";
        case N48M4RENDER_SCISSOR: return "scissor exceeds render target or legacy signed-coordinate limits";
        case N48M4RENDER_PIPELINE: return "pipeline color formats or sample count differ from the render pass";
        default: return "unknown render validation failure";
    }
}
#endif
