// Host test of src/amd/n48_idlex_pure.h (adaptive idle poke backoff & EOP kick coalescing).
#include "n48_idlex_pure.h"
#include <cstdio>
using namespace n48idlex;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
int main() {
    const uint32_t kickOn = kBitIdlePoke | kBitPokeKick;
    const uint32_t kickAndCpf80 = kBitIdlePoke | kBitPokeKick | kBitPokeCpf80;

    // Without bit 9 (EOP kick), tick stays at 1 ms across all states.
    CHECK(next_tick_ms(kBitIdlePoke, St::Idle, 100u, 0u, 10u, false, false) == kPokeTickMs);
    CHECK(next_tick_ms(kBitIdlePoke, St::Cpf80, 100u, 0u, 10u, false, false) == kPokeTickMs);
    CHECK(next_tick_ms(kBitIdlePoke, St::Work, 0u, 0u, 10u, true, false) == kPokeTickMs);

    // With bit 9: quiet Idle/Cpf80 stays 1 ms until kPokeQuietAfterTicks, then backs off to 8 ms.
    CHECK(next_tick_ms(kickOn, St::Idle, kPokeQuietAfterTicks - 1u, 0u, 10u, false, false) == kPokeTickMs);
    CHECK(next_tick_ms(kickOn, St::Idle, kPokeQuietAfterTicks, 0u, 10u, false, false) == kPokeTickBackoffMs);
    CHECK(next_tick_ms(kickOn, St::Cpf80, kPokeQuietAfterTicks - 1u, 0u, 10u, false, false) == kPokeTickMs);
    CHECK(next_tick_ms(kickOn, St::Cpf80, kPokeQuietAfterTicks, 0u, 10u, false, false) == kPokeTickBackoffMs);

    // Active work / stuck / other snap back to 1 ms immediately.
    CHECK(next_tick_ms(kickOn, St::Work, 100u, 0u, 10u, false, false) == kPokeTickMs);
    CHECK(next_tick_ms(kickOn, St::Stuck88, 100u, 0u, 10u, false, false) == kPokeTickMs);
    CHECK(next_tick_ms(kickOn, St::Other, 100u, 0u, 10u, false, false) == kPokeTickMs);

    // Bit 8 active cpf80 poke interval keeps 1 ms until episode pokes finish, then backs off.
    const uint64_t oddTick = kPokeStatsEveryTicks + 10ull;
    CHECK(cpf80_interval(oddTick));
    CHECK(next_tick_ms(kickAndCpf80, St::Cpf80, kPokeQuietAfterTicks, 0u, oddTick, false, false) == kPokeTickMs);
    CHECK(next_tick_ms(kickAndCpf80, St::Cpf80, kPokeQuietAfterTicks, kCpf80PokesPerEpisode, oddTick, false, false) == kPokeTickBackoffMs);
    CHECK(next_tick_ms(kickAndCpf80, St::Cpf80, kPokeQuietAfterTicks, 0u, 10ull, false, false) == kPokeTickBackoffMs);

    // Busy boost backs off to 8 ms unless WindowServer is waiting on the kernel ring.
    CHECK(next_tick_ms(kickOn, St::Work, 0u, 0u, 10u, true, false) == kPokeTickBoostMs);
    CHECK(next_tick_ms(kickOn, St::Stuck88, 0u, 0u, 10u, true, false) == kPokeTickBoostMs);
    CHECK(next_tick_ms(kickOn, St::Stuck88, 0u, 0u, 10u, true, true) == kPokeTickMs);
    CHECK(next_tick_ms(kickOn, St::Work, 0u, 0u, 10u, true, true) == kPokeTickMs);

    // EOP kick coalescing delay: immediate for first run, WindowServer, or >= 1 ms elapsed; trailing remainder inside 1 ms.
    const uint64_t t0 = 5000000000ull;
    CHECK(kick_delay_us(t0, 0ull, false) == 0u);
    CHECK(kick_delay_us(t0 + 100000ull, t0, true) == 0u);
    CHECK(kick_delay_us(t0 + kKickCoalesceNs, t0, false) == 0u);
    CHECK(kick_delay_us(t0 + 250000ull, t0, false) == 750u);
    CHECK(kick_delay_us(t0 + 999500ull, t0, false) == 1u);
    CHECK(kick_delay_us(t0 - 1ull, t0, false) == 0u);

    std::printf(fails ? "idlex_test: %d FAILED\n" : "idlex_test: all passed\n", fails);
    return fails ? 1 : 0;
}
