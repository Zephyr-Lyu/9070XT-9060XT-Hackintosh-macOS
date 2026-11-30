// Runs DaVinci Resolve's own GPU detection (libgpudetect Detect) once and prints whether it succeeded.
// The executable is named "Resolve" so the RDNA4 driver's allow-list treats it like the application.
#include <dlfcn.h>
#include <stdio.h>
#include <stdint.h>
int main(void) {
    void *h = dlopen("@rpath/libgpudetect.dylib", RTLD_NOW);
    if (!h) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
    void *(*gi)(void) = (void *(*)(void))dlsym(h, "GetInstance");
    if (!gi) { fprintf(stderr, "no GetInstance\n"); return 1; }
    uint8_t *base = (uint8_t *)gi - 0x49d0;                   // GetInstance is at 0x49d0 in the x86_64 slice (Resolve 21.1)
    void *impl = *(void **)((uint8_t *)gi() + 8);
    int (*detect)(void *) = (int (*)(void *))(base + 0x5160); // bool GPUDetect::Detector::Impl::Detect()
    printf("Detect() = %d\n", detect(impl) & 1);
    return 0;
}
