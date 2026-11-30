// libn48resolve.dylib - loaded ONLY into DaVinci Resolve (DYLD_INSERT_LIBRARIES by the launcher). Nothing on the system changes.
//
// Resolve's GPU detection (Contents/Libraries/libgpudetect.dylib) lists a GPU only when the IOKit registry looks like Apple's own
// AMD drivers: the IOAccelerator is a direct child of the GPU's IOPCIDevice, and the accelerator's first parent is that IOPCIDevice.
// The RDNA4 driver's accelerator sits under its own nub (IOPCIDevice -> Navi48Bringup -> Navi48MetalNub -> Navi48Accelerator), and the
// kernel driver requires that order (changing it in the registry broke the display adopt, 20 Nov 2026). So the two registry questions
// are answered differently here, and ONLY when libgpudetect asks (the caller's image is checked): the Metal driver inside the same
// process, and every other library, still get the real answers.
//   1. IORegistryEntryGetParentEntry(Navi48Accelerator)     -> the IOPCIDevice above it (instead of the nub)
//   2. IORegistryEntryGetChildIterator(that IOPCIDevice)    -> an iterator that yields the Navi48Accelerator
// Read-only. Log lines on stderr when N48RESOLVE_LOG=1.
#include <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int from_gpudetect(void *ret) {
    Dl_info di;
    if (!ret || !dladdr(ret, &di) || !di.dli_fname) return 0;
    const char *b = strrchr(di.dli_fname, '/');
    return strcmp(b ? b + 1 : di.dli_fname, "libgpudetect.dylib") == 0;
}
static int logging(void) { static int v = -1; if (v < 0) { const char *e = getenv("N48RESOLVE_LOG"); v = e && e[0] == '1'; } return v; }
static int is_class(io_registry_entry_t e, const char *cls) { io_name_t c = {0}; return e && IOObjectGetClass(e, c) == KERN_SUCCESS && strcmp(c, cls) == 0; }

// The IOPCIDevice above `e` in the IOService plane (+1 reference) or 0. At most 8 levels.
static io_registry_entry_t pci_above(io_registry_entry_t e) {
    io_registry_entry_t cur = e; IOObjectRetain(cur);
    for (int i = 0; i < 8; i++) {
        io_registry_entry_t p = 0;
        const kern_return_t kr = IORegistryEntryGetParentEntry(cur, kIOServicePlane, &p);
        IOObjectRelease(cur);
        if (kr != KERN_SUCCESS || !p) return 0;
        if (IOObjectConformsTo(p, "IOPCIDevice")) return p;
        cur = p;
    }
    IOObjectRelease(cur);
    return 0;
}

static kern_return_t n48_parent(io_registry_entry_t e, const io_name_t plane, io_registry_entry_t *out) {
    if (out && plane && !strcmp(plane, kIOServicePlane) && from_gpudetect(__builtin_return_address(0)) && is_class(e, "Navi48Accelerator")) {
        io_registry_entry_t pci = pci_above(e);
        if (pci) { if (logging()) fprintf(stderr, "[n48resolve] parent of the accelerator -> its IOPCIDevice\n"); *out = pci; return KERN_SUCCESS; }
    }
    return IORegistryEntryGetParentEntry(e, plane, out);
}

static kern_return_t n48_children(io_registry_entry_t e, const io_name_t plane, io_iterator_t *out) {
    if (out && plane && !strcmp(plane, kIOServicePlane) && from_gpudetect(__builtin_return_address(0)) && IOObjectConformsTo(e, "IOPCIDevice")) {
        io_service_t acc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Accelerator"));
        if (acc) {
            io_registry_entry_t pci = pci_above(acc);
            const int ours = pci && IOObjectIsEqualTo(pci, e);
            if (pci) IOObjectRelease(pci);
            IOObjectRelease(acc);
            if (ours && IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("Navi48Accelerator"), out) == KERN_SUCCESS && *out) {
                if (logging()) fprintf(stderr, "[n48resolve] children of the GPU's IOPCIDevice -> the accelerator\n");
                return KERN_SUCCESS;
            }
        }
    }
    return IORegistryEntryGetChildIterator(e, plane, out);
}

__attribute__((used)) static struct { const void *n, *o; } n48_interposers[] __attribute__((section("__DATA,__interpose"))) = {
    { (const void *)n48_parent, (const void *)IORegistryEntryGetParentEntry },
    { (const void *)n48_children, (const void *)IORegistryEntryGetChildIterator },
};
