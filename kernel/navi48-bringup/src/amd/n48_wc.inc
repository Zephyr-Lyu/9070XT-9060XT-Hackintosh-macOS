// 0.1.3: write-combining that really combines (included by Navi48Bringup.cpp).
//
// Card, 25 Nov 2026: a store into VRAM through BAR0 took 0.13 - 0.4 us, i.e. every 8-byte page-table entry was its own bus write: mapping
// a 63 MiB surface into a client's GPU address space (16 k entries) cost 4 - 6 ms, pointing the decoder's GART window 0.8 ms. The BAR0
// map asks for kIOMapWriteCombineCache, and XNU gives such a mapping PAT entry 6, which stock XNU sets to WC (pat_init: "Change PA6
// attribute field to WC"). On this AMD machine OpenCore's "Fix PAT" kernel patch (the Shaneee variant) makes XNU write 06 (WB) into
// EVERY PAT entry instead; BAR0 lies above TOM2 where the MTRR default type is UC, and WB over UC is UC. So nothing here was ever
// write-combined.
//
// This puts PAT entry 6 back to WC on every CPU, with the sequence XNU's own mtrr_update_action uses (no-fill cache mode, cache and TLB
// flush, the write, flush again). Only entry 6 changes, so only mappings that ask for write combining change, to what they are on a
// real Mac. XNU rewrites the PAT (with the patch's value) when the CPUs come back from sleep: apply() runs again at wake.
// Off: boot-arg navi48-wc=0. mp_rendezvous_no_intrs is exported by com.apple.kpi.unsupported (kmutil libraries, 25.6.0);
// mtrr_range_add is not, which is why this is the PAT and not an MTRR over BAR0.
extern "C" void mp_rendezvous_no_intrs(void (*action_func)(void *), void *arg);
namespace n48wc {
static uint32_t gChanged = 0, gAlready = 0, gRuns = 0;
static uint64_t gPatBefore = 0, gPatAfter = 0;
static inline uint64_t rdmsr_(uint32_t m) { uint32_t lo, hi; __asm__ __volatile__("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m)); return (static_cast<uint64_t>(hi) << 32) | lo; }
static inline void wrmsr_(uint32_t m, uint64_t v) { __asm__ __volatile__("wrmsr" : : "c"(m), "a"(static_cast<uint32_t>(v)), "d"(static_cast<uint32_t>(v >> 32))); }
constexpr uint32_t kMsrPat = 0x277u;
constexpr uint64_t kPa6Mask = 0xFFull << 48, kPa6Wc = 0x01ull << 48;
// Runs on every CPU at once with interrupts off (mp_rendezvous_no_intrs).
static void action(void *) {
	const uint64_t pat = rdmsr_(kMsrPat);
	if (!__atomic_fetch_add(&gRuns, 1u, __ATOMIC_RELAXED)) gPatBefore = pat;
	if ((pat & kPa6Mask) == kPa6Wc) { __atomic_fetch_add(&gAlready, 1u, __ATOMIC_RELAXED); return; }
	uint64_t cr0, cr4, cr3;
	__asm__ __volatile__("mov %%cr0, %0" : "=r"(cr0));
	__asm__ __volatile__("mov %%cr4, %0" : "=r"(cr4));
	__asm__ __volatile__("mov %0, %%cr0" : : "r"((cr0 | 0x40000000ull) & ~0x20000000ull));   // CD = 1, NW = 0: no-fill cache mode
	__asm__ __volatile__("wbinvd");
	if (cr4 & 0x80ull) __asm__ __volatile__("mov %0, %%cr4" : : "r"(cr4 & ~0x80ull));          // PGE off: every TLB entry goes, global ones too
	else { __asm__ __volatile__("mov %%cr3, %0" : "=r"(cr3)); __asm__ __volatile__("mov %0, %%cr3" : : "r"(cr3)); }
	wrmsr_(kMsrPat, (pat & ~kPa6Mask) | kPa6Wc);
	__asm__ __volatile__("wbinvd");
	if (!(cr4 & 0x80ull)) { __asm__ __volatile__("mov %%cr3, %0" : "=r"(cr3)); __asm__ __volatile__("mov %0, %%cr3" : : "r"(cr3)); }
	__asm__ __volatile__("mov %0, %%cr0" : : "r"(cr0));
	if (cr4 & 0x80ull) __asm__ __volatile__("mov %0, %%cr4" : : "r"(cr4));
	gPatAfter = rdmsr_(kMsrPat);
	__atomic_fetch_add(&gChanged, 1u, __ATOMIC_RELAXED);
}
static bool wanted() { uint32_t v = 1; (void)PE_parse_boot_argn("navi48-wc", &v, sizeof(v)); return v != 0; }
// CPUs changed this time.
static uint32_t apply() {
	__atomic_store_n(&gChanged, 0u, __ATOMIC_RELAXED); __atomic_store_n(&gAlready, 0u, __ATOMIC_RELAXED); __atomic_store_n(&gRuns, 0u, __ATOMIC_RELAXED);
	mp_rendezvous_no_intrs(action, nullptr);
	return __atomic_load_n(&gChanged, __ATOMIC_RELAXED);
}
// Nanoseconds per 8-byte store into `n` consecutive qwords at p (a BAR0 address this driver owns); the bytes are put back.
static uint64_t store_ns(volatile uint8_t *p, uint32_t n, uint64_t *save) {
	volatile uint64_t *q = reinterpret_cast<volatile uint64_t *>(p);
	for (uint32_t i = 0; i < n; i++) save[i] = q[i];
	uint64_t t0 = 0, t1 = 0, ns = 0;
	clock_get_uptime(&t0);
	for (uint32_t i = 0; i < n; i++) q[i] = 0x4E34385743000000ull | i;
	__asm__ __volatile__("sfence" ::: "memory");
	clock_get_uptime(&t1);
	for (uint32_t i = 0; i < n; i++) q[i] = save[i];
	__asm__ __volatile__("sfence" ::: "memory");
	if (t1 >= t0) absolutetime_to_nanoseconds(t1 - t0, &ns);
	return n ? ns / n : 0;
}
}
