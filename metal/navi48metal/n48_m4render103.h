/* M103: shared pure preflight; no legacy draw/lookup/descriptor hooks. */
#ifndef N48_M4RENDER103_H
#define N48_M4RENDER103_H
#include <stdint.h>
#include <math.h>
static inline int n48m103_count(uint64_t count,uint64_t limit,int multi) { return count && count<=16 && count<=limit && (count==1 || multi); }
static inline int n48m103_mode(uint64_t mode,int feature) { return mode<=1 && (!mode || feature); }
static inline int n48m103_bounds(float lo,float hi,int feature) { return isfinite(lo)&&isfinite(hi)&&lo>=0&&hi<=1&&lo<=hi&&((lo==0&&hi==1)||feature); }
static inline int n48m103_visibility(uint64_t mode,uint64_t offset,uint64_t bytes,int precise) { return mode<=2 && (!mode || (!(offset%8)&&offset<=bytes&&bytes-offset>=8&&(mode!=2||precise))); }
#ifdef VK_VERSION_1_0
#ifdef N48_SHARED   /* inside the bundle: one copy for every part, defined in Navi48CoreDevice.m */
N48_SHARED extern VkPhysicalDeviceFeatures n48m103_features;
#else
static VkPhysicalDeviceFeatures n48m103_features;
#endif
#ifdef N48_SHARED   /* inside the bundle: one copy for every part, defined in Navi48CoreDevice.m */
N48_SHARED extern VkBool32 n48m105_multiview;
#else
static VkBool32 n48m105_multiview;
#endif
#ifdef N48_SHARED   /* inside the bundle: one copy for every part, defined in Navi48CoreDevice.m */
N48_SHARED extern uint32_t n48m105_max_views;
#else
static uint32_t n48m105_max_views;
#endif
#endif
#endif
