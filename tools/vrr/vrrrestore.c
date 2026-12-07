// vrrrestore: after login, put back a Variable (Adaptive-Sync) mode of the second DisplayPort display that WindowServer saved but did not
// restore at boot (it falls back to the fixed sibling: the nub's Variable rows are id | 0x1000 of the fixed row). Reads WindowServer's own
// saved display sets (/Library/Preferences/com.apple.windowserver.plist, DisplayAnyUserSets): the first set whose displays are the online
// ones is the user's last choice. Touches a display only when the saved id is a Variable row, the current one is its fixed sibling and the
// Variable row is in the list. Tries for 90 s (the boot rate round), then exits. Kill switch: /private/tmp/n48-novrrrestore.
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
#include <unistd.h>
#define ROWBIT 0x1000
static int num(CFDictionaryRef d, CFStringRef k, long long *out) {
	CFNumberRef n = d ? CFDictionaryGetValue(d, k) : NULL;
	return n && CFGetTypeID(n) == CFNumberGetTypeID() && CFNumberGetValue(n, kCFNumberLongLongType, out);
}
static CFArrayRef saved_sets(void) {
	CFURLRef u = CFURLCreateWithFileSystemPath(NULL, CFSTR("/Library/Preferences/com.apple.windowserver.plist"), kCFURLPOSIXPathStyle, false);
	CFReadStreamRef s = CFReadStreamCreateWithFile(NULL, u); CFRelease(u);
	if (!s || !CFReadStreamOpen(s)) { if (s) CFRelease(s); return NULL; }
	CFPropertyListRef p = CFPropertyListCreateWithStream(NULL, s, 0, kCFPropertyListImmutable, NULL, NULL);
	CFReadStreamClose(s); CFRelease(s);
	if (!p || CFGetTypeID(p) != CFDictionaryGetTypeID()) { if (p) CFRelease(p); return NULL; }
	CFArrayRef a = CFDictionaryGetValue(p, CFSTR("DisplayAnyUserSets"));
	if (a && CFGetTypeID(a) == CFArrayGetTypeID()) CFRetain(a); else a = NULL;
	CFRelease(p); return a;
}
// The saved entry of display d in a set, or NULL
static CFDictionaryRef entry_for(CFArrayRef set, CGDirectDisplayID d) {
	for (CFIndex i = 0; i < CFArrayGetCount(set); i++) {
		CFDictionaryRef e = CFArrayGetValueAtIndex(set, i); long long v, p, s;
		if (CFGetTypeID(e) != CFDictionaryGetTypeID()) continue;
		if (num(e, CFSTR("DisplayVendorID"), &v) && num(e, CFSTR("DisplayProductID"), &p) && num(e, CFSTR("DisplaySerialNumber"), &s) &&
		    v == CGDisplayVendorNumber(d) && p == CGDisplayModelNumber(d) && s == CGDisplaySerialNumber(d)) return e;
	}
	return NULL;
}
// 1 = done (nothing to do or applied), 0 = try again
static int pass(int *applied) {
	CGDirectDisplayID d[8]; uint32_t n = 0;
	if (CGGetOnlineDisplayList(8, d, &n) != kCGErrorSuccess || n == 0) return 0;
	CFArrayRef sets = saved_sets(); if (!sets) return 1;
	CFArrayRef mine = NULL;
	for (CFIndex i = 0; i < CFArrayGetCount(sets) && !mine; i++) {
		CFArrayRef s = CFArrayGetValueAtIndex(sets, i);
		if (CFGetTypeID(s) != CFArrayGetTypeID() || (uint32_t)CFArrayGetCount(s) != n) continue;
		uint32_t ok = 0; for (uint32_t k = 0; k < n; k++) if (entry_for(s, d[k])) ok++;
		if (ok == n) mine = s;
	}
	int done = 1;
	const void *ks[] = { kCGDisplayShowDuplicateLowResolutionModes }; const void *vs[] = { kCFBooleanTrue };
	CFDictionaryRef o = CFDictionaryCreate(NULL, ks, vs, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	for (uint32_t k = 0; mine && k < n; k++) {
		long long want = 0; CFDictionaryRef e = entry_for(mine, d[k]);
		if (!num(e ? CFDictionaryGetValue(e, CFSTR("Mode")) : NULL, CFSTR("IODisplayModeID"), &want) || want <= 0 || !(want & ROWBIT)) continue;
		CGDisplayModeRef cur = CGDisplayCopyDisplayMode(d[k]); if (!cur) { done = 0; continue; }
		const int32_t now = CGDisplayModeGetIODisplayModeID(cur); CGDisplayModeRelease(cur);
		if (now == want) continue;
		if (now != (int32_t)(want & ~ROWBIT)) continue;     // the user's display runs something else: not ours to change
		CFArrayRef a = CGDisplayCopyAllDisplayModes(d[k], o); CGDisplayModeRef m = NULL;
		for (CFIndex j = 0; a && j < CFArrayGetCount(a); j++) {
			CGDisplayModeRef x = (CGDisplayModeRef)CFArrayGetValueAtIndex(a, j);
			if (CGDisplayModeGetIODisplayModeID(x) == (int32_t)want) { m = x; break; }
		}
		if (!m) { done = 0; if (a) CFRelease(a); continue; }  // the Variable row is not listed yet
		CGDisplayConfigRef c; CGError err = CGBeginDisplayConfiguration(&c);
		if (err == kCGErrorSuccess) { CGConfigureDisplayWithDisplayMode(c, d[k], m, NULL); err = CGCompleteDisplayConfiguration(c, kCGConfigureForSession); }
		printf("vrrrestore: display %u (%04x:%04x) 0x%x -> saved Variable mode 0x%llx: %s\n", d[k], CGDisplayVendorNumber(d[k]), CGDisplayModelNumber(d[k]), now, want, err ? "FAILED" : "ok");
		if (err) done = 0; else (*applied)++;
		CFRelease(a);
	}
	CFRelease(o); CFRelease(sets);
	return done;
}
int main(void) {
	if (access("/private/tmp/n48-novrrrestore", F_OK) == 0) { printf("vrrrestore: kill switch present, nothing done\n"); return 0; }
	int applied = 0;
	sleep(8);   // the boot rate round and WindowServer's own restore first
	for (int t = 0; t < 17; t++) { if (pass(&applied) && t >= 1) break; sleep(5); }
	printf("vrrrestore: finished (%d display(s) put back on their Variable mode)\n", applied);
	return 0;
}
