// 0.0.33: the qualified monitor's list must be EXACTLY 0.0.32's (old header vs new header, every level / extra / id).
#include <cstdio>
#include "/tmp/modelist_old.hpp"
#include "modelist.hpp"
int main() {
	int fails = 0;
	for (unsigned level = 1; level <= 3; ++level)
		for (unsigned extra = 0; extra <= 3; ++extra) {
			const auto a = rdna4modes_old::list_x(level, extra); const auto b = rdna4modes::list_x(level, extra);
			if (a.count != b.count) { printf("count differs level %u extra %u\n", level, extra); ++fails; continue; }
			for (unsigned i = 0; i < a.count; ++i) if (a.ids[i] != b.ids[i]) { printf("id differs\n"); ++fails; }
			for (uint32_t id = 0; id < 0x100; ++id) {
				if (rdna4modes_old::known_x(level, extra, id) != rdna4modes::known_x(level, extra, id)) { printf("known_x differs %u %u %#x\n", level, extra, id); ++fails; }
				for (uint32_t cur = 0; cur < 0x50; cur += 7)
					if (rdna4modes_old::set_verdict_x(level, extra, cur, id, 0) != rdna4modes::set_verdict_x(level, extra, cur, id, 0)) { ++fails; }
			}
		}
	// level 0 with sizes (new): ids 1, 0x11, 0x21, 0x31, 0x41
	const auto l = rdna4modes::list_x(0, 4);
	if (l.count != 5 || l.ids[4] != 0x41) { printf("level 0 list wrong (%u)\n", l.count); ++fails; }
	if (!rdna4modes::known_x(0, 4, 0x41) || rdna4modes::known_x(0, 3, 0x41) || rdna4modes::known_x(0, 4, 0x51) || rdna4modes::known_x(0, 4, 0x12)) { printf("level 0 known_x wrong\n"); ++fails; }
	printf(fails ? "FAILED %d\n" : "qualified list identical to 0.0.32; level-0 list ok\n", fails);
	return fails != 0;
}
