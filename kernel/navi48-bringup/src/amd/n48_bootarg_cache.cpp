// roadmap-4k160 0.0.948: the cached boot-argument reader (see n48_bootarg_cache_pure.h). The one place of the driver that calls the
// kernel's PE_parse_boot_argn itself.
// 0.0.991: an absent argument takes the built-in Navi 48 default (n48_bootarg_defaults.h) when a Navi 48 card is in the machine.
#include <pexpert/pexpert.h>
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include "n48_bootarg_cache_pure.h"
#include "n48_bootarg_defaults.h"
#undef PE_parse_boot_argn

static n48bootarg::Entry gBootArgCache[n48bootarg::kSlots];   // zero = every slot empty (constant-initialised)
static volatile int32_t gDefaults = -1;                       // -1 undecided, 0 off, 1 on

// 0.0.992: the service plane is walked (IORegistryIterator), NOT getMatchingServices: that returns only services in the matched state, and
// the card's own IOPCIDevice is still being matched (to this driver) when the first switch is read, so 0.0.991 never found it.
static bool navi48_in_machine() {
	bool found = false;
	IORegistryIterator *it = IORegistryIterator::iterateOver(gIOServicePlane, kIORegistryIterateRecursively);
	if (!it) return false;
	while (OSObject *o = it->getNextObject()) {
		IORegistryEntry *e = OSDynamicCast(IORegistryEntry, o);
		OSData *v = e ? OSDynamicCast(OSData, e->getProperty("vendor-id")) : nullptr, *d = e ? OSDynamicCast(OSData, e->getProperty("device-id")) : nullptr;
		if (!v || !d || v->getLength() < 2 || d->getLength() < 2) continue;
		const uint8_t *vb = static_cast<const uint8_t *>(v->getBytesNoCopy()), *db = static_cast<const uint8_t *>(d->getBytesNoCopy());
		const uint16_t ven = (uint16_t)(vb[0] | (vb[1] << 8)), dev = (uint16_t)(db[0] | (db[1] << 8));
		if (ven == 0x1002 && (dev == 0x7550 || dev == 0x7551)) { found = true; break; }
	}
	it->release();
	return found;
}
bool n48_bootarg_defaults_on() {
    int32_t d = __atomic_load_n(&gDefaults, __ATOMIC_ACQUIRE);
    if (d >= 0) return d == 1;
    uint32_t off = 0;
    const bool on = !(PE_parse_boot_argn("navi48-nodefaults", &off, sizeof(off)) && off != 0) && navi48_in_machine();
    __atomic_store_n(&gDefaults, on ? 1 : 0, __ATOMIC_RELEASE);
    return on;
}

// the boot-args line alone, without the defaults (what the user / OpenCore actually wrote)
bool n48_boot_argn_real(const char *name, void *value, int size) { return PE_parse_boot_argn(name, value, size) != 0; }

bool n48_boot_argn_cached(const char *name, void *value, int size) {
    return n48bootarg::parse(gBootArgCache, name, value, size,
        [](const char *n, void *v, int s) -> bool {
            if (PE_parse_boot_argn(n, v, s) != 0) return true;
            if (n == nullptr || v == nullptr || s <= 0 || s > 8) return false;
            const n48bootarg::Default *def = n48bootarg::default_for(n);
            if (!def || !n48_bootarg_defaults_on()) return false;
            n48bootarg::write_value(v, s, def->value);
            return true;
        },
        [](volatile uint32_t *st) -> bool { uint32_t expect = n48bootarg::kEmpty; return __atomic_compare_exchange_n(st, &expect, (uint32_t)n48bootarg::kFilling, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE); },
        [](volatile uint32_t *st) { __atomic_store_n(st, (uint32_t)n48bootarg::kReady, __ATOMIC_RELEASE); },
        [](volatile uint32_t *st) -> uint32_t { return __atomic_load_n(st, __ATOMIC_ACQUIRE); });
}
