#import <Cocoa/Cocoa.h>
int main(int argc, char **argv) { @autoreleasepool { [NSApplication sharedApplication];
 const int n = argc > 1 ? atoi(argv[1]) : 40;
 for (int i = 0; i < n; i++) { NSScreen *s = [NSScreen mainScreen];
  printf("%.1f edr now %.3f potential %.3f ref %.3f\n", i * 0.25, s.maximumExtendedDynamicRangeColorComponentValue, s.maximumPotentialExtendedDynamicRangeColorComponentValue, s.maximumReferenceExtendedDynamicRangeColorComponentValue);
  [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.25]]; } } return 0; }
