// 0.1.5 / RDNA4FB 0.0.33: the private ABI of the main display's own rates (Navi48MainRates.h).
#include <cstdio>
#include <initializer_list>
#include "Navi48MainRates.h"
using namespace n48mainrates;
static int bad = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; std::printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
static Msg mk(std::initializer_list<uint32_t> mhz) {
    Msg m{}; m.op = OpTable; uint32_t id = 1;
    for (uint32_t r : mhz) { Row &x = m.rows[m.count++]; x.id = id++; x.milliHz = r; x.pixKhz = 148500; x.hTotal = 2200; x.vTotal = 1125; x.width = 1920; x.height = 1080; }
    return m;
}
int main() {
    CHECK(sizeof(Msg) == 472 && sizeof(Row) == 28);
    CHECK(table_ok(mk({ 60000u, 120000u, 144000u })));
    Msg m = mk({ 60000u, 144000u }); m.rows[0].id = 2; m.rows[1].id = 1; CHECK(!table_ok(m));          // row 0 must be id 1 (the boot mode)
    m = mk({ 60000u, 144000u }); m.rows[1].id = 1; CHECK(!table_ok(m));                                 // duplicate id
    m = mk({ 60000u, 144000u }); m.rows[1].width = 2560; CHECK(!table_ok(m));                           // all rows the boot size
    m = mk({ 60000u, 600000u }); CHECK(!table_ok(m));                                                   // rate out of range
    m = mk({ 60000u, 144000u }); m.pad = 1; CHECK(!table_ok(m));
    m = mk({ 60000u, 144000u }); m.version = 2; CHECK(!table_ok(m));
    m = mk({ 60000u, 144000u }); m.op = OpWant; CHECK(!table_ok(m));
    m = Msg{}; m.op = OpTable; CHECK(!table_ok(m));                                                       // empty
    Msg big = mk({ 60000u }); big.count = 16; CHECK(!table_ok(big));
    std::printf("main rates ABI: %d checks, %d failed\n", checks, bad);
    return bad != 0;
}
