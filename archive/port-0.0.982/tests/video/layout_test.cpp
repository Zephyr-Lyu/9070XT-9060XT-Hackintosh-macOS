// host test (kernel 0.0.998): which display layouts the video power-up bracket admits (amd/vcn55_pure.h).
#include <cstdio>
#include "vcn55_pure.h"
using namespace n48vcn55;
static int fails;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
int main() {
 // second DP display on pipe 1 (no HDMI): the proven 165 Hz raster as before, with or without the engine's answer
 CHECK(layout(true, true, 2080, 1136, 0, 0, 389880000ull) == Pipe1Dp165); CHECK(layout(true, true, 2080, 1136, 0, 0) == Pipe1Dp165);
 // 1080p60 (2200 x 1125, 148.5 MHz), 120, 144, 50, 100: admitted when the dp2 engine names the mode
 CHECK(layout(true, true, 2200, 1125, 0, 0, 148500000ull) == Pipe1Dp165);
 CHECK(layout(true, true, 2640, 1125, 0, 0, 148500000ull) == Pipe1Dp165); CHECK(layout(true, true, 2640, 1125, 0, 0, 297000000ull) == Pipe1Dp165);
 CHECK(layout(true, true, 2080, 1111, 0, 0, 332760000ull) == Pipe1Dp165);
 // no mode known for the raster, or a faster pixel clock than the proven one: refused
 CHECK(layout(true, true, 2200, 1125, 0, 0, 0) == Unknown); CHECK(layout(true, true, 2200, 1125, 0, 0) == Unknown);
 CHECK(layout(true, true, 2720, 1481, 0, 0, 483000000ull) == Unknown); CHECK(layout(true, true, 0, 0, 0, 0, 148500000ull) == Unknown);
 // the other layouts are untouched
 CHECK(layout(true, false, 0, 0, 0, 0) == OneDisplay); CHECK(layout(true, false, 2200, 1125, 0, 0, 148500000ull) == Unknown);
 CHECK(layout(true, true, 2080, 1136, 2200, 1125, 389880000ull) == Unknown);
 CHECK(layout(false, false, 0, 0, 2080, 1136) == Hdmi165); CHECK(layout(false, false, 0, 0, 2200, 1125) == Hdmi60); CHECK(!qualified(Hdmi60));
 CHECK(layout(false, true, 2200, 1125, 0, 0, 148500000ull) == Unknown);
 CHECK(qualified(Pipe1Dp165) && pipe(Pipe1Dp165) == 1u);
 std::puts(fails ? "FAIL" : "PASS: display layouts for hardware video");
 return fails;
}
