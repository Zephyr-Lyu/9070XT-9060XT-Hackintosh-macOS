#ifndef N48_MAC1_H
#define N48_MAC1_H
// Metal 192: MTLGPUFamilyMac1 (2001) for applications.
// -[_MTLDevice supportsFeatureSet:] asks -deviceSupportsFeatureSet: (NO here) and then -supportsFamily: with
// MTLGetGPUFamilyFromFeatureSet(fs): macOS_GPUFamily1_v1..v4 (10000, 10001, 10003, 10004) -> Mac1 (2001), macOS_GPUFamily2_v1 (10005) -> Mac2
// (2002), macOS_ReadWriteTextureTier2 (10002) -> 0. Measured on Metal 191: 10000..10004 NO, 10005 YES (Mac1 was NO, Mac2 YES).
// Adobe Premiere Pro 2026 (GF::MetalDevice::Create) skips every device that answers NO to supportsFeatureSet:10000, so it found no GPU and
// rendered on the CPU ("No graphics processor suitable for GPU-accelerated rendering"). Mac1 is a subset of Mac2 (which this device already
// claims) and asks for BC texture compression, so it is YES exactly when BC is available. WindowServer keeps its answer (Mac1 NO).
// Kill files (either one, read once per process): /Library/GPUBundles/Navi48Metal.nomac1, /private/tmp/n48m-nomac1.
#define N48_NOMAC1_FILE     "/Library/GPUBundles/Navi48Metal.nomac1"
#define N48_NOMAC1_TMP_FILE "/private/tmp/n48m-nomac1"
static inline int n48mac1_answer(long family, int isWs, int bc, int killed) {
    return family == 2001 && !isWs && bc && !killed;
}
#endif
