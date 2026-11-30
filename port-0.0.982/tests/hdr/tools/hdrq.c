#include <CoreGraphics/CoreGraphics.h>
#include <dlfcn.h>
#include <stdio.h>
typedef bool (*B1)(CGDirectDisplayID);
int main(int argc,char**argv){
    void *sl=dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight",RTLD_LAZY);
    const char *names[]={"SLSDisplaySupportsHDRMode","SLSDisplayIsHDRModeEnabled","SLSDisplayGetPreferHDR10"};
    CGDirectDisplayID ids[8]; uint32_t n=0; CGGetOnlineDisplayList(8,ids,&n);
    for(uint32_t i=0;i<n;i++){
        printf("display %u model %04x %zux%zu main=%d:",ids[i],CGDisplayModelNumber(ids[i]),CGDisplayPixelsWide(ids[i]),CGDisplayPixelsHigh(ids[i]),CGDisplayIsMain(ids[i])); fflush(stdout);
        for(int k=0;k<3;k++){ B1 f=(B1)dlsym(sl,names[k]); printf(" %s=%d",names[k],f?(int)f(ids[i]):-1); fflush(stdout);}
        printf("\n");
    }
}
