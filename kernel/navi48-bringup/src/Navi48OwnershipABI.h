#pragma once
#include <stdint.h>
// Additive diagnostic ABI. No addresses, leases or clock authority leave kernel.
#define NAVI48_OWNERSHIP_VERSION 2u
#define NAVI48_OWNERSHIP_MAGIC UINT64_C(0x4e34384f574e5231)
#define NAVI48_OWNERSHIP_BUDGET_US 5000u
#define NAVI48_OWNERSHIP_ROWS 50u
#define NAVI48_OWNERSHIP_MAX_READS 150u
enum Navi48OwnershipStatus { kN48OwnIdle=0, kN48OwnRunning=1, kN48OwnRefused=2, kN48OwnVerified=3 };
enum Navi48OwnershipStage {
    kN48OwnNone=0, kN48OwnResources=1, kN48OwnNative=2, kN48OwnTopology=3,
    kN48OwnHdmi=4, kN48OwnEngines=5, kN48OwnFirst=6, kN48OwnSecond=7,
    kN48OwnEqual=8, kN48OwnProof=9, kN48OwnFinal=10, kN48OwnRelease=11,
    kN48OwnComplete=12
};
enum Navi48OwnershipReason { kN48OwnCondition=0, kN48OwnDeadline=1, kN48OwnReadLimit=2 };
// Version 2 gives the three former reserved words a CPU-evidence meaning.
// No pointer, usable lease, new MMIO read or clock permission is exported.
enum Navi48NativeReason {
    kN48NativeAccepted=0, kN48NativeSnapshotBusy=1, kN48NativeLost=2,
    kN48NativeOffline=3, kN48NativeNoPrepared=4, kN48NativeAwaitLatch=5,
    kN48NativeInvalidStreams=6, kN48NativeDeviceMismatch=7, kN48NativeBootMismatch=8
};
enum Navi48NativeFlags {
    kN48NativeChecked=1u, kN48NativeSnapshot=2u, kN48NativeRecordLost=4u,
    kN48NativeDeviceMatch=8u, kN48NativeBootMatch=16u, kN48NativeMasksExact=32u
};
struct Navi48OwnershipRow { uint32_t segment, offset, value, mask; };
struct Navi48OwnershipReport {
    uint32_t version, size, status, stage, reason, attempted, released, budget_us;
    uint32_t elapsed_us, reads, sample, rows, active_mask, physical_mask, pipes[3];
    // v1: all zero. v2: [reason, flags, life:4|phase:4|fault:8|prepared:8|active:8].
    // Masks are the low eight bits; kN48NativeMasksExact says no bits were lost.
    // Zero words mean the native check was never reached, not an empty display.
    uint32_t reserved[3];
    uint64_t display_generation, lease_serial;
    // Last complete or failed sample; rows says which entries are initialized.
    struct Navi48OwnershipRow values[NAVI48_OWNERSHIP_ROWS];
};
#ifdef __cplusplus
static_assert(sizeof(Navi48OwnershipReport)==896,"ownership diagnostic ABI");
#endif
