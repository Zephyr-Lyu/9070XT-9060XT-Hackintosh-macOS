// Host test of the VCN hint list accepted by setProperties and the boot parser.
#include "vcn_hint_pure.h"
#include <cstdio>
#include <cstring>

using namespace n48vhint;

static int failures;
#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); ++failures; } } while (0)

static int parse(const char *text, uint32_t out[kMaxHints]) {
    return parse_list(text, static_cast<unsigned>(std::strlen(text)), out);
}

int main() {
    struct Example {
        const char *text;
        uint32_t word, upMsg, downMsg, upParam, downParam;
    };
    const Example examples[] = {
        {"0x5dc0bb8",  0x05dc0bb8, 0x19, 0x19, 0x00bb8, 0x005dc}, // GFXCLK
        {"0x11a105c4", 0x11a105c4, 0x19, 0x19, 0x105c4, 0x101a1}, // SOCCLK
        {"0x31390960", 0x31390960, 0x19, 0x19, 0x30960, 0x30139}, // FCLK
        {"0x406407d0", 0x406407d0, 0x19, 0x19, 0x407d0, 0x40064}, // DCLK0
        {"0X506407D0", 0x506407d0, 0x19, 0x19, 0x507d0, 0x50064}, // VCLK0
        {"0x80000008", 0x80000008, 0x24, 0x24, 0x8,     0x1},    // implicit DEFAULT
        {"0x80010009", 0x80010009, 0x24, 0x24, 0x9,     0x1},
        {"0x90040000", 0x90040000, 0x0a, 0x08, 1u << 18, 1u << 18}, // GFXOFF
        {"0x90001000", 0x90001000, 0x0a, 0x08, 1u << 12, 1u << 12}, // DS_FCLK
        {"0x90000800", 0x90000800, 0x0a, 0x08, 1u << 11, 1u << 11}, // DS_SOCCLK
        {"0x90000400", 0x90000400, 0x0a, 0x08, 1u << 10, 1u << 10}, // DS_GFXCLK
    };
    uint32_t words[kMaxHints] = {};
    for (const auto &e : examples) {
        CHECK(parse(e.text, words) == 1 && words[0] == e.word);
        CHECK(entry_ok(e.word));
        CHECK(entry_msg(e.word) == e.upMsg && entry_msg(e.word, false) == e.upMsg);
        CHECK(entry_msg(e.word, true) == e.downMsg);
        CHECK(entry_param(e.word, false) == e.upParam && entry_param(e.word, true) == e.downParam);
    }

    // Every other single feature, and every pair of features, is outside the whitelist.
    for (unsigned i = 0; i < 28; ++i) {
        const uint32_t word = 0x90000000u | (1u << i);
        const bool allowed = i == 18 || i == 12 || i == 11 || i == 10;
        CHECK(entry_ok(word) == allowed);
        for (unsigned j = 0; j < i; ++j) {
            CHECK(!entry_ok(word | (1u << j)));
        }
    }

    CHECK(parse("0x0", words) == 0);
    CHECK(parse("0X00000000", words) == 0);
    CHECK(parse("0x406407d0,0x90040000", words) == 2);
    CHECK(words[0] == 0x406407d0 && words[1] == 0x90040000);
    CHECK(parse("0x80010009,0x90000400,0x31390960,0x406407d0", words) == 4);
    CHECK(words[0] == 0x80010009 && words[1] == 0x90000400 &&
          words[2] == 0x31390960 && words[3] == 0x406407d0);

    const char *invalid[] = {
        "0x90000000", "0x90042000", "0x90001400", "0x90004000", "0x9fffffff", "0xa0040000",
        "0x90040000,0x90040000", "0x90000400,0x90001000", "0x406407d0,0x406407d0",
        "0x406407d0,0x90040000,0x31390960,0x80010009,0x11a105c4",
        "0x0,0x90040000", "0x90040000,0x0", "0x0,0x0",
        "0x206407d0", "0x406407d1", "0x80000020", "0x80200009",
        "", "90040000", "0x", "0x9004000z", "0x090040000", "0x90040000,",
        ",0x90040000", "0x90040000,,0x406407d0", "0x90040000\n", "0x90040000, 0x406407d0",
    };
    for (const char *s : invalid) {
        if (parse(s, words) != -1) {
            std::fprintf(stderr, "unexpectedly accepted '%s'\n", s);
            ++failures;
        }
    }
    CHECK(parse_list(nullptr, 0, words) == -1);
    const char bounded[] = "0x90001000\0suffix";
    CHECK(parse_list(bounded, 10, words) == 1 && words[0] == 0x90001000);
    CHECK(parse_list(bounded, sizeof(bounded) - 1, words) == -1);

    // Claude (0.0.962 merge): the data-fabric C-state entry, kind 10.
    CHECK(parse("0x406407d0,0xa0000000", words) == 2 && words[1] == 0xA0000000u);
    CHECK(parse("0x406407d0,0x90040000,0xA0000000", words) == 3);
    CHECK(parse("0xa0000000,0xa0000000", words) == -1);
    CHECK(parse("0xa0000001", words) == -1);
    CHECK(n48vhint::entry_msg(0xA0000000u) == 0x3Bu && n48vhint::entry_param(0xA0000000u, false) == 0u && n48vhint::entry_param(0xA0000000u, true) == 1u);
    if (failures) return 1;
    std::puts("VCN hint tests passed");
    return 0;
}
