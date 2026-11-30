// Read-only: list the main display's modes as CoreGraphics sees them.
#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
int main(void){
  CGDirectDisplayID d=CGMainDisplayID();
  const void *k[]={kCGDisplayShowDuplicateLowResolutionModes}; const void *v[]={kCFBooleanTrue};
  CFDictionaryRef o=CFDictionaryCreate(NULL,k,v,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFArrayRef a=CGDisplayCopyAllDisplayModes(d,o); CGDisplayModeRef cur=CGDisplayCopyDisplayMode(d);
  printf("current: id 0x%x %zux%zu (pixels %zux%zu) %.2f Hz\n",CGDisplayModeGetIODisplayModeID(cur),CGDisplayModeGetWidth(cur),CGDisplayModeGetHeight(cur),CGDisplayModeGetPixelWidth(cur),CGDisplayModeGetPixelHeight(cur),CGDisplayModeGetRefreshRate(cur));
  for(CFIndex i=0;i<CFArrayGetCount(a);i++){CGDisplayModeRef m=(CGDisplayModeRef)CFArrayGetValueAtIndex(a,i);
    printf("id 0x%03x looks %4zux%-4zu pixels %4zux%-4zu %6.2f Hz usable %d\n",CGDisplayModeGetIODisplayModeID(m),CGDisplayModeGetWidth(m),CGDisplayModeGetHeight(m),CGDisplayModeGetPixelWidth(m),CGDisplayModeGetPixelHeight(m),CGDisplayModeGetRefreshRate(m),CGDisplayModeIsUsableForDesktopGUI(m));}
  return 0;}
