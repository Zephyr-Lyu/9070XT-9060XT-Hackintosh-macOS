// host test: the registry read Metal 227 uses (same calls): RDNA4FB's "RDNA4,HDRSwitch" and "RDNA4,HDRWanted" strings on this machine.
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fbs(CFStringRef key, char *out, size_t n) {
    io_service_t fb = IOServiceGetMatchingService(0, IOServiceMatching("RDNA4FB")); if (!fb) return 0;
    int ok = 0; CFTypeRef p = IORegistryEntryCreateCFProperty(fb, key, kCFAllocatorDefault, 0);
    if (p) { if (CFGetTypeID(p) == CFStringGetTypeID()) ok = CFStringGetCString((CFStringRef)p, out, (CFIndex)n, kCFStringEncodingUTF8) ? 1 : 0; CFRelease(p); }
    IOObjectRelease(fb); return ok; }
int main(void) { char a[16] = "", b[8] = ""; int r1 = fbs(CFSTR("RDNA4,HDRSwitch"), a, sizeof a), r2 = fbs(CFSTR("RDNA4,HDRWanted"), b, sizeof b);
 printf("HDRSwitch read %d \"%s\" -> 10-bit %s; HDRWanted read %d \"%s\" -> hdr %d\n", r1, a, (r1 && (atoi(a) & 128)) ? "ON" : "off", r2, b, r2 && !strcmp(b, "on"));
 return !(r1 && r2); }
