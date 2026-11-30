#include <cstdint>
#include <cstddef>
#include <cstdio>
#include "../k996/kernel/navi48-bringup/src/apple/display_pipe_guard.h"
int main(){ static uint8_t a[N48_AGDC_PIPELINE_CAPS_LEN], b[N48_AGDC_PIPELINE_CAPS_LEN]; int f=0;
 n48_le32(a,4,0x10); n48_le32(b,4,0x10);
 f|=n48_agdc_fill_pipeline_caps(a,sizeof a,3840,2160); f|=n48_agdc_fill_pipeline_caps_fmt(b,sizeof b,3840,2160,N48_AGDC_FMT_10BPC);
 unsigned diff=0; for(size_t i=0;i<sizeof a;i++) if(a[i]!=b[i]) diff++;
 const uint32_t a40=a[0x40]|a[0x41]<<8|a[0x42]<<16|a[0x43]<<24, b40=b[0x40]|b[0x41]<<8|b[0x42]<<16|b[0x43]<<24, b1c8=b[0x1c8]|b[0x1c9]<<8|b[0x1ca]<<16|b[0x1cb]<<24;
 std::printf("rc %d, differing bytes %u, 8bpc 0x%08x, 10bpc 0x%08x / 0x%08x\n",f,diff,a40,b40,b1c8);
 return !(f==0&&diff==4&&a40==0x00050005u&&b40==0x00070007u&&b1c8==0x00070007u); }
