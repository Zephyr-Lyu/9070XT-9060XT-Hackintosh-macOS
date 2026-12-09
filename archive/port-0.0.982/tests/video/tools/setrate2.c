// setrate2 <hz>: sets the refresh rate of the NON-main display at its current size (permanent, like System Settings > Displays).
#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
int main(int argc,char**argv){ if(argc<2)return 2; const double want=atof(argv[1]);
  CGDirectDisplayID ds[8]; uint32_t n=0; CGGetActiveDisplayList(8,ds,&n); CGDirectDisplayID d=0;
  for(uint32_t i=0;i<n;i++) if(!CGDisplayIsMain(ds[i])) d=ds[i];
  if(!d){puts("no second display");return 1;}
  CGDisplayModeRef cur=CGDisplayCopyDisplayMode(d),pick=NULL; CFArrayRef a=CGDisplayCopyAllDisplayModes(d,NULL);
  for(CFIndex k=0;k<CFArrayGetCount(a);k++){CGDisplayModeRef m=(CGDisplayModeRef)CFArrayGetValueAtIndex(a,k);
    if(CGDisplayModeGetWidth(m)==CGDisplayModeGetWidth(cur)&&CGDisplayModeGetHeight(m)==CGDisplayModeGetHeight(cur)&&
       CGDisplayModeGetPixelWidth(m)==CGDisplayModeGetPixelWidth(cur)&&fabs(CGDisplayModeGetRefreshRate(m)-want)<0.6) pick=m;}
  if(!pick){puts("no such mode");return 1;}
  CGDisplayConfigRef c; if(CGBeginDisplayConfiguration(&c)) return 1;
  CGConfigureDisplayWithDisplayMode(c,d,pick,NULL);
  const CGError e=CGCompleteDisplayConfiguration(c,kCGConfigurePermanently);
  printf("display %u -> %zux%zu @ %.2f Hz (mode id 0x%x): %s (%d)\n",d,CGDisplayModeGetWidth(pick),CGDisplayModeGetHeight(pick),CGDisplayModeGetRefreshRate(pick),CGDisplayModeGetIODisplayModeID(pick),e?"FAILED":"ok",e);
  return e?1:0; }
