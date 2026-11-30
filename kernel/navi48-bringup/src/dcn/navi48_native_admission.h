#pragma once
#include "navi48_display_census.h"
#include "../Navi48OwnershipABI.h"
namespace n48nativeadmission {
// Classify the same predicate used in 736. The caller supplies one existing
// snapshot and the current CPU lifecycle value; this function performs no I/O.
inline bool inspect(bool captured,const n48dm::Record&r,uintptr_t device,
                    uint64_t boot,uint32_t*detail=nullptr) {
    uint32_t flags=kN48NativeChecked,state=0,reason=kN48NativeSnapshotBusy;
    if(captured) {
        flags|=kN48NativeSnapshot;
        if(r.lost)flags|=kN48NativeRecordLost;
        if(r.scope.device==device)flags|=kN48NativeDeviceMatch;
        if(r.scope.boot==boot)flags|=kN48NativeBootMatch;
        if(!((r.preparedMask|r.activeMask)&~255u))flags|=kN48NativeMasksExact;
        state=((uint32_t)r.life&15u)|(((uint32_t)r.phase&15u)<<4u)|
              (((uint32_t)r.fault&255u)<<8u)|((r.preparedMask&255u)<<16u)|
              ((r.activeMask&255u)<<24u);
        if(r.lost)reason=kN48NativeLost;
        else if(r.life!=n48dm::Life::Online)reason=kN48NativeOffline;
        else if(!r.preparedMask)reason=kN48NativeNoPrepared;
        else if(r.preparedMask!=r.activeMask)reason=kN48NativeAwaitLatch;
        else if(!n48topology::streams(r))reason=kN48NativeInvalidStreams;
        else if(r.scope.device!=device)reason=kN48NativeDeviceMismatch;
        else if(r.scope.boot!=boot)reason=kN48NativeBootMismatch;
        else reason=kN48NativeAccepted;
    }
    if(detail){detail[0]=reason;detail[1]=flags;detail[2]=state;}
    return reason==kN48NativeAccepted;
}
}
