// modes            : list every display's modes (* = current)
// modes <i> <hex>  : set display i to IODisplayModeID hex, permanently
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
	CGDirectDisplayID d[8]; uint32_t n = 0; CGGetOnlineDisplayList(8, d, &n);
	const void *k[] = { kCGDisplayShowDuplicateLowResolutionModes }; const void *v[] = { kCFBooleanTrue };
	CFDictionaryRef o = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	int want = argc > 2 ? atoi(argv[1]) : -1; int32_t id = argc > 2 ? (int32_t)strtol(argv[2], NULL, 16) : 0;
	for (uint32_t i = 0; i < n; i++) {
		if (want >= 0 && (int)i != want) continue;
		CGDisplayModeRef cur = CGDisplayCopyDisplayMode(d[i]); int32_t cid = CGDisplayModeGetIODisplayModeID(cur);
		CFArrayRef a = CGDisplayCopyAllDisplayModes(d[i], o);
		if (want < 0) printf("display %u (vendor %04x model %04x) current 0x%x\n", i, CGDisplayVendorNumber(d[i]), CGDisplayModelNumber(d[i]), cid);
		for (CFIndex j = 0; j < CFArrayGetCount(a); j++) {
			CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(a, j); int32_t mid = CGDisplayModeGetIODisplayModeID(m);
			if (want < 0) { printf(" %c0x%x %zux%zu (%zux%zu px) %.0f Hz\n", mid == cid ? '*' : ' ', mid, CGDisplayModeGetWidth(m), CGDisplayModeGetHeight(m),
				CGDisplayModeGetPixelWidth(m), CGDisplayModeGetPixelHeight(m), CGDisplayModeGetRefreshRate(m)); continue; }
			if (mid != id) continue;
			CGDisplayConfigRef c; CGBeginDisplayConfiguration(&c); CGConfigureDisplayWithDisplayMode(c, d[i], m, NULL);
			CGError e = CGCompleteDisplayConfiguration(c, kCGConfigurePermanently); printf("set display %u -> 0x%x: %d\n", i, id, e); return e;
		}
		if (want >= 0) { printf("mode 0x%x not found on display %u\n", id, i); return 1; }
	}
	return 0;
}
