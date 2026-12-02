// 0.1.91 AV1 host tests (b)-(d) for the kernel VCN service:
//  (b) the four default frame contexts the kernel writes at CREATE (av1Defaults) are byte-identical to what Mesa's own
//      ac_vcn_av1_init_probs(VER_2) produces, and Av1Frame / Av1Context equal Mesa's frame-context / context sizes (mesa_side.c);
//  (c) createValid / layout / admission / claim / av1Valid / av1SideValid / completed, including refusals;
//  (d) the decode message of a synthetic frame, field by field (overwritten fields, reference addresses, prob-table offset, IB).
#include "vcn_service_pure.h"
#include <cstdio>
#include <cstring>
#include <vector>
extern "C" {
unsigned mesa_av1_frame_ctx_size(unsigned version);
unsigned mesa_av1_ctx_size(unsigned version);
void mesa_av1_init_probs(unsigned version, uint8_t *prob);
unsigned mesa_av1_ver2(void);
}
using namespace n48vcn48;
using n48vcn46::rvcn_dec_message_av1_t;
static int fails, checks;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static n48v_create cr(uint32_t w, uint32_t h, uint32_t profile) {
  n48v_create c{}; c.version = 1; c.codec = N48V_CODEC_AV1; c.width = w; c.height = h; c.profile = profile; c.max_dpb = N48V_AV1_SLOTS; return c;
}
static n48v_av1 &pic(n48v_decode &d) { return *reinterpret_cast<n48v_av1 *>(&d.pic); }
static uint64_t fnv(const uint8_t *p, size_t n) { uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; } return h; }

// ---------------------------------------------------------------- (b)
static void probs() {
  const unsigned v2 = mesa_av1_ver2();
  CHECK(v2 == 2);
  CHECK(mesa_av1_frame_ctx_size(v2) == Av1Frame);
  CHECK(mesa_av1_ctx_size(v2) == Av1Context);
  CHECK(Av1Context == 36688896u);
  std::vector<uint8_t> mesa(4 * Av1Frame, 0), ours(4 * Av1Frame, 0xee);
  mesa_av1_init_probs(v2, mesa.data());
  for (unsigned i = 0; i < 4; ++i) av1Defaults(i, ours.data() + i * Av1Frame);
  CHECK(mesa == ours);
  size_t nz = 0, first = SIZE_MAX;
  for (size_t i = 0; i < mesa.size(); ++i) { nz += mesa[i] != 0; if (mesa[i] != ours[i] && first == SIZE_MAX) first = i; }
  if (first != SIZE_MAX) std::printf("  first differing byte %zu (context %zu, offset %zu)\n", first, first / Av1Frame, first % Av1Frame);
  std::printf("  %zu of %zu bytes non-zero\n", nz, mesa.size());
  CHECK(nz > 4 * 8000);                                           // really filled
  CHECK(std::memcmp(mesa.data(), mesa.data() + Av1Frame, Av1Frame) != 0);   // the q-contexts differ
  for (unsigned i = 0; i < 4; ++i)                                  // padding after the struct stays zero
    for (unsigned b = sizeof(n48vcn46::rvcn_av1_vcn4_frame_context_t); b < Av1Frame; ++b) if (ours[i * Av1Frame + b]) { CHECK(!"padding"); break; }
  std::vector<uint8_t> z(Av1Frame, 0xee); av1Defaults(4, z.data());
  bool allz = true; for (auto b : z) allz = allz && !b; CHECK(allz);
  // the test can tell layouts apart: Mesa's VER_0 layout gives other bytes
  std::vector<uint8_t> v0(4 * mesa_av1_frame_ctx_size(0) + 4 * Av1Frame, 0);
  mesa_av1_init_probs(0, v0.data());
  CHECK(std::memcmp(v0.data(), mesa.data(), Av1Frame) != 0);
  std::printf("  default frame contexts: 4 x %u bytes, fnv64 %016llx (Mesa) %016llx (ours)\n", Av1Frame,
              (unsigned long long)fnv(mesa.data(), mesa.size()), (unsigned long long)fnv(ours.data(), ours.size()));
}

// ---------------------------------------------------------------- (c)
static void create() {
  CHECK(createValid(cr(16, 16, 0)) && createValid(cr(4096, 2304, 0)) && createValid(cr(4096, 2304, 2)) && createValid(cr(1920, 1080, 2)));
  n48v_create c;
  c = cr(1921, 1080, 0); CHECK(!createValid(c));
  c = cr(1920, 1081, 0); CHECK(!createValid(c));
  c = cr(4098, 1080, 0); CHECK(!createValid(c));
  c = cr(1920, 2306, 0); CHECK(!createValid(c));
  c = cr(14, 16, 0); CHECK(!createValid(c));
  c = cr(16, 14, 0); CHECK(!createValid(c));
  c = cr(1920, 1080, 1); CHECK(!createValid(c));
  c = cr(1920, 1080, 3); CHECK(!createValid(c));
  c = cr(1920, 1080, 0); c.level = 1; CHECK(!createValid(c));
  c = cr(1920, 1080, 0); c.max_dpb = 8; CHECK(!createValid(c));
  c = cr(1920, 1080, 0); c.max_dpb = 10; CHECK(!createValid(c));
  c = cr(1920, 1080, 0); c.reserved = 1; CHECK(!createValid(c));
  c = cr(1920, 1080, 0); c.version = 2; CHECK(!createValid(c));
  CHECK(!layout(cr(1921, 1080, 0)).context);
}
static void layouts() {
  for (unsigned prof : {0u, 2u}) for (auto wh : {std::pair<uint32_t, uint32_t>{3840, 2160}, {1920, 1080}, {4096, 2304}, {16, 16}, {1278, 718}}) {
    const auto c = cr(wh.first, wh.second, prof); const auto l = layout(c); const bool ten = prof == 2;
    const uint32_t pitch = (ten ? 2 : 1) * ((wh.first + 255) & ~255u), h64 = (wh.second + 63) & ~63u, dp = (wh.first + 63) & ~63u;
    CHECK(l.pitch == pitch && l.chroma == pitch * h64 && l.output == ((pitch * h64 * 3 / 2 + 4095) & ~4095u));
    CHECK(l.dpbPitch == dp && l.dpbUV == dp / 2 && l.dpbH == h64);
    CHECK(l.dpb == ((ten ? dp * h64 * 3 : dp * h64 * 3 / 2) + 4095 & ~4095u) * 9u);
    CHECK(l.hw == Av1Context && l.context == ((131072u + Av1Context + 4095) & ~4095u) && l.msg == 28672u && !l.enc);
    CHECK(bytes(l) == 32768ull + N48V_MAX_BITSTREAM + align(l.context, 16384) + align(l.dpb, 16384) + align(l.output, 16384));
    CHECK(l.output <= (32u << 20));                                 // fits the session's 32 MiB view (SysBytes)
    CHECK(rowBytes(c) == (ten ? 2 : 1) * wh.first);
  }
  // the message arena: message page, then the segment / film-grain buffer the IB names
  CHECK(Av1Probs == 4096 && Av1Probs + sizeof(n48vcn46::rvcn_dec_av1_segment_fg_t) <= Av1MessageArena && Av1MessageArena == 28672);
  CHECK(N48V_AV1_SIDE_OFFSET + N48V_AV1_FG_OFFSET + N48V_AV1_FG_BYTES <= N48V_MAX_BITSTREAM);
}
static void admission() {
  // four 4K 10-bit AV1 sessions fit both budgets
  const auto l = layout(cr(3840, 2160, 2));
  uint64_t all = 0, vis = 0;
  for (unsigned i = 0; i < 4; ++i) { CHECK(admits(i, all, vis, l)); all += bytes(l); vis += visibleBytes(l); }
  CHECK(all <= Budget && vis <= VisibleBudget);
  CHECK(!admits(kDecodeSlots, 0, 0, l));
  CHECK(!admits(0, 0, VisibleBudget - visibleBytes(l) + 1, l));
  CHECK(!admits(0, Budget - bytes(l) + 1, 0, l));
  CHECK(admits(0, Budget - bytes(l), VisibleBudget - visibleBytes(l), l));
  // AV1 only in the slots with a view (0..kSysSlots-1)
  Sessions ss{};
  for (unsigned i = 0; i < kSysSlots; ++i) { auto *s = ss.claim(1, cr(1920, 1080, 0)); CHECK(s && unsigned(s - ss.s) == i); }
  CHECK(ss.claim(1, cr(1920, 1080, 0)) == nullptr);
  n48v_create v{}; v.version = 1; v.codec = N48V_CODEC_VP9; v.width = 1920; v.height = 1080; v.max_dpb = N48V_VP9_SLOTS;
  auto *s4 = ss.claim(1, v); CHECK(s4 && unsigned(s4 - ss.s) == kSysSlots);
  ss.s[1] = {};                                                     // a view slot frees up
  auto *s1 = ss.claim(2, cr(1920, 1080, 2)); CHECK(s1 && unsigned(s1 - ss.s) == 1);
  Sessions t{};
  for (unsigned i = 0; i < kSysSlots; ++i) CHECK(t.claim(1, v) != nullptr);   // decoders of other codecs fill the view slots ...
  CHECK(t.claim(1, cr(1920, 1080, 0)) == nullptr);                  // ... and AV1 is refused although slots 4..7 are free
  CHECK(!ss.claim(1, cr(1921, 1080, 0)));
}
static Session sess(uint32_t w, uint32_t h, uint32_t prof) {
  Session s{}; s.live = true; s.config = cr(w, h, prof); s.handle = 7; s.lastFence = 10;
  s.slots[0] = {3, 0, {0, 0}, true}; s.slots[1] = {5, 0, {0, 0}, true}; s.slots[4] = {9, 0, {0, 0}, true}; s.slots[2] = {1, 0, {0, 0}, true};
  return s;
}
static n48v_decode dec(const Session &s) {
  n48v_decode d{}; d.version = 1; d.handle = s.handle; d.bitstream_bo = 1; d.output_bo = 2; d.bitstream_bytes = 1000; d.fence = 11;
  const auto l = layout(s.config); d.output_pitch = l.pitch; d.output_chroma_offset = l.chroma; d.reserved = N48V_IN_SYSTEM | N48V_OUT_SYSTEM;
  auto &p = pic(d); p.slot = 3;
  const uint32_t rs[8] = {0, 1, N48V_AV1_NONE, 4, 0, 1, N48V_AV1_NONE, 4};
  for (unsigned j = 0; j < 8; ++j) { p.ref_slot[j] = rs[j]; p.ref_fence[j] = rs[j] == N48V_AV1_NONE ? 0 : s.slots[rs[j]].fence; }
  const uint8_t fr[7] = {0, 1, 3, 4, 5, 7, 0};
  for (unsigned i = 0; i < 7; ++i) p.frame_refs[i] = fr[i];
  return d;
}
static bool ok(const Session &s, const n48v_decode &d) { return pictureValid(s, d, N48V_MAX_BITSTREAM, ~0ull); }
static void valid() {
  const Session s = sess(1920, 1080, 0);
  const n48v_decode base = dec(s);
  CHECK(ok(s, base));
  n48v_decode d;
#define REFUSE(...) do { d = base; __VA_ARGS__; CHECK(!ok(s, d)); } while (0)
  REFUSE(d.reserved = N48V_OUT_SYSTEM);                             // no view bitstream
  REFUSE(d.reserved = N48V_IN_SYSTEM | 4u);                         // surface without system output
  REFUSE(d.bitstream_offset = N48V_AV1_SIDE_OFFSET - 999);          // runs into the side area
  REFUSE(d.bitstream_bytes = N48V_AV1_SIDE_OFFSET + 1);
  REFUSE(d.bitstream_bytes = 0);
  REFUSE(d.fence = 10);
  REFUSE(d.handle = 8);
  REFUSE(d.version = 0);
  REFUSE(d.bitstream_bo = 0);
  REFUSE(d.output_bo = d.bitstream_bo);
  REFUSE(pic(d).slot = 9);
  REFUSE(pic(d).flags = 1);
  REFUSE(pic(d).pad[3] = 1);
  REFUSE(reinterpret_cast<uint8_t *>(&d.pic)[sizeof(n48v_av1)] = 1);
  REFUSE(reinterpret_cast<uint8_t *>(&d.pic)[sizeof(d.pic) - 1] = 1);
  REFUSE(pic(d).ref_slot[0] = 3);                                   // the current slot
  REFUSE(pic(d).ref_slot[0] = 9);
  REFUSE(pic(d).ref_fence[1] = 4);                                  // stale fence
  REFUSE(pic(d).ref_slot[3] = 5; pic(d).ref_fence[3] = 0);          // slot never written
  REFUSE(pic(d).ref_fence[2] = 3);                                  // NONE with a fence
  REFUSE(pic(d).frame_refs[0] = 8);
  REFUSE(pic(d).frame_refs[2] = 2);                                 // names a reference that holds nothing
  REFUSE(pic(d).frame_refs[6] = 6);
  { Session u = s; u.uncertain = true; CHECK(!ok(u, base)); Session w = s; w.live = false; CHECK(!ok(w, base)); }
  // the current slot may hold an older picture (it is overwritten) and several names may share a slot
  d = base; pic(d).slot = 2; CHECK(ok(s, d));
  // an intra frame: nothing named
  d = base; for (auto &r : pic(d).ref_slot) r = N48V_AV1_NONE; for (auto &f : pic(d).ref_fence) f = 0; for (auto &f : pic(d).frame_refs) f = N48V_AV1_NONE; CHECK(ok(s, d));
  d.bitstream_offset = N48V_AV1_SIDE_OFFSET - 1000; CHECK(ok(s, d));
  // 10-bit: P010 output pitch
  const Session t = sess(1920, 1080, 2);
  d = dec(t); CHECK(ok(t, d) && d.output_pitch == 4096);
  d.output_pitch = 2048; d.output_chroma_offset = 2048 * 1088; d.reserved = N48V_IN_SYSTEM; CHECK(!ok(t, d));
  d.output_pitch = 4096; d.output_chroma_offset = 4096 * 1088; CHECK(outputValid(t.config, d, ~0ull));
  d.output_pitch = 3840; CHECK(!outputValid(t.config, d, ~0ull));
#undef REFUSE
}
static rvcn_dec_message_av1_t side() {
  rvcn_dec_message_av1_t m{}; m.chroma_format = 1; m.tile_cols = 2; m.tile_rows = 1; m.frame_type = 1; m.primary_ref_frame = 0;
  m.context_update_tile_id = 1; m.tile_info[0] = {0, 400}; m.tile_info[1] = {400, 600}; return m;
}
static void sideValid() {
  const Session s = sess(1920, 1080, 0);
  const n48v_decode d = dec(s);                                     // bitstream 1000 bytes, an inter frame (7 references)
  const rvcn_dec_message_av1_t base = side();
  CHECK(av1SideValid(d, base));
  rvcn_dec_message_av1_t m;
#define SREFUSE(...) do { m = base; __VA_ARGS__; CHECK(!av1SideValid(d, m)); } while (0)
  SREFUSE(m.chroma_format = 0);
  SREFUSE(m.chroma_format = 2);
  SREFUSE(m.tile_cols = 0);
  SREFUSE(m.tile_rows = 0);
  SREFUSE(m.tile_cols = 65);
  SREFUSE(m.tile_rows = 65);
  SREFUSE(m.tile_cols = 16; m.tile_rows = 32);                      // 512 tiles
  SREFUSE(m.tile_info[1].size = 0);
  SREFUSE(m.tile_info[1].size = 601);                               // past the bitstream
  SREFUSE(m.tile_info[1] = {0xffffffffu, 2});                       // no wrap-around
  SREFUSE(m.tile_info[2] = {0, 1});                                 // past the tile count
  SREFUSE(m.tile_info[255].offset = 1);
  SREFUSE(m.context_update_tile_id = 2);
  SREFUSE(m.frame_type = 4);
  SREFUSE(m.primary_ref_frame = 8);
  SREFUSE(m.frame_type = 0);                                        // key frame with references
  SREFUSE(m.frame_type = 2);                                        // intra-only frame with references
  m = base; m.tile_info[1].size = 600; CHECK(av1SideValid(d, m));   // exactly to the end
  // intra: no references, primary_ref_frame 7
  n48v_decode di = d; for (auto &f : pic(di).frame_refs) f = N48V_AV1_NONE;
  m = base; m.frame_type = 0; m.primary_ref_frame = 7; CHECK(av1SideValid(di, m));
  m.frame_type = 2; CHECK(av1SideValid(di, m));
  m.primary_ref_frame = 0; CHECK(!av1SideValid(di, m));
  m = base; CHECK(!av1SideValid(di, m));                            // an inter frame without references
  n48v_decode dp = d; pic(dp).frame_refs[3] = N48V_AV1_NONE; CHECK(!av1SideValid(dp, base));
  // 64 x 4 = 256 one-byte tiles
  m = base; m.tile_cols = 64; m.tile_rows = 4; m.context_update_tile_id = 255;
  for (unsigned i = 0; i < 256; ++i) m.tile_info[i] = {i, 1};
  n48v_decode d256 = d; d256.bitstream_bytes = 256; CHECK(av1SideValid(d256, m));
  d256.bitstream_bytes = 255; CHECK(!av1SideValid(d256, m));
#undef SREFUSE
}
static void complete() {
  Session s = sess(1920, 1080, 0); const n48v_decode d = dec(s);
  const Session before = s;
  completed(s, d);
  CHECK(s.lastFence == 11 && s.slots[3].valid && s.slots[3].fence == 11);
  for (unsigned i = 0; i < 17; ++i) if (i != 3) CHECK(s.slots[i].valid == before.slots[i].valid && s.slots[i].fence == before.slots[i].fence);
  n48v_decode e = dec(s); e.fence = 12; pic(e).ref_slot[3] = 3; pic(e).ref_fence[3] = 11; pic(e).slot = 2; CHECK(ok(s, e));
  e.fence = 11; CHECK(!ok(s, e));
}

// ---------------------------------------------------------------- (d)
static void messages() {
  for (unsigned prof : {0u, 2u}) {
    const Session s = sess(1920, 1080, prof); const n48v_decode d = dec(s); const auto l = layout(s.config); const bool ten = prof == 2;
    rvcn_dec_message_av1_t m;
    auto *mb = reinterpret_cast<uint8_t *>(&m);
    for (unsigned i = 0; i < sizeof m; ++i) mb[i] = uint8_t(i * 7 + 3);          // every byte the caller's, recognisably
    m.chroma_format = 1;
    const uint64_t dpb = 0x123400000ull; const uint32_t area = l.dpb / 9;
    static uint32_t out[1024];
    for (auto &w : out) w = 0xdeadbeef;
    CHECK(message(s, d, out, dpb, nullptr) == 0);                   // AV1 without the kernel's copy: nothing built
    for (auto &w : out) w = 0xdeadbeef;
    const unsigned n = message(s, d, out, dpb, &m);
    const auto *b = reinterpret_cast<const uint8_t *>(out);
    const uint32_t at = 72 + sizeof(n48vcn46::rvcn_dec_message_decode_t) + sizeof(n48vcn46::rvcn_dec_message_dynamic_dpb_t2_t);
    CHECK(at == 428 && n == at + 3584 && n <= Av1Probs);
    bool tail = true; for (unsigned i = n; i < 4096; ++i) tail = tail && !b[i]; CHECK(tail);
    const auto *h = reinterpret_cast<const n48vcn46::rvcn_dec_message_header_t *>(out);
    CHECK(h->header_size == 40 && h->total_size == n && h->num_buffers == 3 && h->msg_type == 1 && h->stream_handle == 7);
    CHECK(h->index[0].message_id == 2 && h->index[0].offset == 72 && h->index[0].size == 188 && !h->index[0].filled);
    const auto *ic = reinterpret_cast<const n48vcn46::rvcn_dec_message_index_t *>(b + 40), *id = reinterpret_cast<const n48vcn46::rvcn_dec_message_index_t *>(b + 56);
    CHECK(ic->message_id == 0x11 && ic->offset == at && ic->size == 3584 && !ic->filled);
    CHECK(id->message_id == 0x10 && id->offset == 260 && id->size == 168 && !id->filled);
    const auto *dm = reinterpret_cast<const n48vcn46::rvcn_dec_message_decode_t *>(b + 72);
    CHECK(dm->stream_type == 0x13 && dm->decode_flags == 1 && dm->width_in_samples == 1920 && dm->height_in_samples == 1080);
    CHECK(dm->bsd_size == 1024 && dm->dt_size == l.output && dm->hw_ctxt_size == Av1Context && dm->sw_ctxt_size == 131072 && dm->decode_buffer_flags == 0x180d);
    CHECK(dm->db_pitch == 1920 && dm->db_pitch_uv == 960 && dm->db_aligned_height == 1088 && dm->db_swizzle_mode == 1 && dm->db_array_mode == 3);
    CHECK(dm->dt_pitch == (ten ? 2048u : 2048u) && dm->dt_uv_pitch == (ten ? 1024u : 1024u) && dm->dt_array_mode == 3 && dm->dt_chroma_top_offset == l.chroma && dm->mif_wrc_en == 1);
    CHECK(!dm->dpb_size && !dm->dt_luma_top_offset && !dm->dt_swizzle_mode);
    const auto *t = reinterpret_cast<const n48vcn46::rvcn_dec_message_dynamic_dpb_t2_t *>(b + 260);
    CHECK(t->dpbArraySize == 8 && t->dpbLumaPitch == 1920 && t->dpbLumaAlignedHeight == 1088 && t->dpbChromaPitch == 960 && t->dpbChromaAlignedHeight == 544);
    CHECK(t->dpbLumaAlignedSize == 1920u * 1088u * (ten ? 2u : 1u) && t->dpbChromaAlignedSize == 1920u * 1088u / 2u * (ten ? 2u : 1u));
    CHECK((uint64_t(t->dpbCurrHi) << 32 | t->dpbCurrLo) == dpb + 3ull * area);
    const auto &p = *reinterpret_cast<const n48v_av1 *>(&d.pic);
    for (unsigned j = 0; j < 16; ++j) {
      const uint64_t a = uint64_t(t->dpbAddrHi[j]) << 32 | t->dpbAddrLo[j];
      if (j >= 8 || p.ref_slot[j] == N48V_AV1_NONE) CHECK(a == 0); else CHECK(a == dpb + uint64_t(p.ref_slot[j]) * area);
    }
    CHECK(!t->dpbConfigFlags);
    // the codec message: the caller's bytes, but every field the ABI names written from the session
    rvcn_dec_message_av1_t e = m;
    e.curr_pic_idx = 3;
    const uint8_t map[8] = {0, 1, 0x7f, 4, 0, 1, 0x7f, 4}, refs[7] = {0, 1, 4, 0, 1, 4, 0};
    std::memcpy(e.ref_frame_map, map, 8); std::memcpy(e.frame_refs, refs, 7);
    e.max_width = e.width = e.superres_upscaled_width = 1920; e.max_height = e.height = 1080; e.superres_scale_denominator = 8;
    e.bit_depth_luma_minus8 = e.bit_depth_chroma_minus8 = ten ? 2 : 0; e.p010_mode = e.msb_mode = ten ? 1 : 0; e.luma_10to8 = e.chroma_10to8 = 0;
    e.tile_size_bytes = 0xff; e.is_annexb = 0; e.current_frame_id = 0; e.uncompressed_header_size = 0; e.av1_intrabc_workaround = 0;
    CHECK(std::memcmp(b + at, &e, sizeof e) == 0);
    for (unsigned i = 0; i < sizeof e; ++i) if (b[at + i] != reinterpret_cast<const uint8_t *>(&e)[i]) { std::printf("  message byte %u differs\n", i); break; }
    // surface output: the decode struct at 72 is rewritten (P010: pitches in samples)
    messageSurface(s, out, 4096, 4096 * 1088, 4096 * 1088 * 3 / 2, 0);
    CHECK(dm->dt_pitch == (ten ? 2048u : 4096u) && dm->dt_uv_pitch == (ten ? 1024u : 2048u) && dm->dt_chroma_top_offset == 4096u * 1088u);
    // the CREATE message
    uint32_t cm[14]; sessionMessage(s, false, cm);
    CHECK(cm[10] == 0x13 && cm[12] == 1920 && cm[13] == 1080 && cm[4] == 7);
    sessionMessage(s, true, cm); CHECK(cm[1] == 0x18 && cm[4] == 7);
  }
  // the IB: probability table = message + Av1Probs, Mesa's AV1 / VP9 buffer flags, no DPB / scaling-list address
  n48vcn46::Resources rr{0x10000000ull, 0x20000000ull, 0x30000000ull, 0x40000000ull, 0x50000000ull, 0x60000000ull, 0x70000000ull};
  uint32_t ib[64];
  const unsigned len = n48vcn46::ib(rr, true, ib, Av1Probs, 0);
  const auto *bb = reinterpret_cast<const n48vcn46::rvcn_decode_buffer_t *>(ib + 10);
  CHECK(len == 43 && bb->valid_buf_flag == 0x10180d);
  CHECK(bb->prob_tbl_buffer_address_lo == 0x10000000u + 4096u && !bb->prob_tbl_buffer_address_hi);
  CHECK(!bb->dpb_buffer_address_lo && !bb->it_sclr_table_buffer_address_lo && bb->msg_buffer_address_lo == 0x10000000u);
  CHECK(bb->context_buffer_address_lo == 0x30000000u + 131072u && bb->session_contex_buffer_address_lo == 0x30000000u);
  CHECK(bb->bitstream_buffer_address_lo == 0x20000000u && bb->target_buffer_address_lo == 0x50000000u);
}

int main() {
  probs(); create(); layouts(); admission(); valid(); sideValid(); complete(); messages();
  std::printf("av1_test: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
