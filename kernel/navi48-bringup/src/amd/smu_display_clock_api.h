#pragma once
#include "smu_display_clock_refresh.h"
namespace amdgpu {
struct DeviceContext;
// Kernel-only contract. The DCN provider is DisplayClockReservation; no call is
// installed in the current boot/WindowServer paths. A provider must retain the
// complete topology reservation for the call, including unowned GOP streams,
// and pin DeviceContext plus its BAR mapping until the call returns (including
// a bounded in-flight reply wait after cancellation). Generation checks alone
// cannot make an already-freed MMIO mapping safe.
// snapshot must be nonblocking CPU-only, with no display-lock acquisition or
// MMIO, and fail after release/cancellation. A native observer alone is NOT a
// provider. leaseSerial must never be reused, even when an owner token is reused.
struct DisplayClockCoverage {
    n48dm::Scope scope{};
    uintptr_t mapping=0;uint64_t mappingBytes=0,generation=0,leaseSerial=0,deadlineUs=0;
    uint32_t owner=0,physical=0,pipes[3]{};
    bool allPhysical=false;
};
class DisplayClockLease {
public:
    virtual bool snapshot(DisplayClockCoverage&)const=0;
    // Separate read-only census check. Called outside engine locks before and
    // after each firmware message. snapshot itself remains strictly CPU-only.
    virtual bool hardwareCurrent()const=0;
protected:
    ~DisplayClockLease()=default;
};
bool dal_display_clock_refresh(DeviceContext&,uint32_t,const DisplayClockLease&,
                               n48refresh::Capture*,n48refresh::Report*,n48refresh::Observation* = nullptr);
// Internal adapter: only the DAL operation owner may enter under SmuSeq.
bool dal_display_clock_owned(uint32_t);
bool smu_display_clock_refresh_locked(const DeviceContext&,uint32_t,const DisplayClockLease&,
                                      n48refresh::Capture*,n48refresh::Report*,n48refresh::Observation* = nullptr);
}
