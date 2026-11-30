// hdrset <0|1>: turns macOS HDR mode on the main display on/off (SkyLight private call, the one System Settings uses). For experiments.
#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
#include <stdlib.h>
extern int SLSDisplaySetHDRModeEnabled(CGDirectDisplayID, bool);
extern bool SLSDisplayIsHDRModeEnabled(CGDirectDisplayID);
int main(int argc, char **argv) { if (argc < 2) return 2; CGDirectDisplayID d = CGMainDisplayID();
 int rc = SLSDisplaySetHDRModeEnabled(d, atoi(argv[1]) != 0); printf("display %u set %s rc %d -> enabled now %d\n", d, argv[1], rc, SLSDisplayIsHDRModeEnabled(d)); return 0; }
