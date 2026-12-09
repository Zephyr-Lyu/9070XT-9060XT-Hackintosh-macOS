// Read-only: every active display's current mode and the refresh rates it offers at that size.
#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
int main(void){ CGDirectDisplayID ds[8]; uint32_t n=0; CGGetActiveDisplayList(8,ds,&n);
  for(uint32_t i=0;i<n;i++){ CGDirectDisplayID d=ds[i]; CGDisplayModeRef cur=CGDisplayCopyDisplayMode(d);
    printf("display %u model %u%s: now %zux%zu @ %.2f Hz (mode id 0x%x)\n",d,CGDisplayModelNumber(d),CGDisplayIsMain(d)?" (main)":"",CGDisplayModeGetWidth(cur),CGDisplayModeGetHeight(cur),CGDisplayModeGetRefreshRate(cur),CGDisplayModeGetIODisplayModeID(cur));
    CFArrayRef a=CGDisplayCopyAllDisplayModes(d,NULL); printf("  rates at this size:");
    for(CFIndex k=0;k<CFArrayGetCount(a);k++){CGDisplayModeRef m=(CGDisplayModeRef)CFArrayGetValueAtIndex(a,k);
      if(CGDisplayModeGetWidth(m)==CGDisplayModeGetWidth(cur)&&CGDisplayModeGetHeight(m)==CGDisplayModeGetHeight(cur)) printf(" %.2f(id 0x%x)",CGDisplayModeGetRefreshRate(m),CGDisplayModeGetIODisplayModeID(m));}
    printf("\n"); }
  return 0; }
