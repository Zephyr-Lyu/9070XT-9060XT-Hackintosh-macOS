#pragma once
#include "../amd/smu_display_clock_api.h"
#include "navi48_display_census.h"
#include "navi48_native_admission.h"
#include "../Navi48OwnershipABI.h"
class Navi48Bringup;
namespace n48dcn {
struct SmuObservationAdmission {};
// Internal, synchronous, single-thread-owned reservation. It must outlive every
// use of Capture and all following policy work. The ownership-only diagnostic
// cannot refresh. SmuObservationAdmission allows bounded capability capture;
// neither diagnostic exports a usable lease.
class DisplayClockReservation final:public amdgpu::DisplayClockLease {
    Navi48Bringup&owner;
    amdgpu::DeviceContext*device=nullptr;
    n48dm::Record observed{};n48topology::Census census{};
    uint64_t serial=0,event=0;uintptr_t thread=0;
    uintptr_t mapping=0;uint64_t mappingBytes=0;
    uint32_t token=0,physical=0;bool valid=false,refreshing=false,attempted=false;
    Navi48OwnershipReport*diagnostic=nullptr;uint64_t diagnosticStart=0;
    bool boundedSmu=false;uint64_t clockStart=0,clockBudget=5000;
    void stage(uint32_t s)const{if(diagnostic)diagnostic->stage=s;}
    bool diagnosticCurrent()const;
    bool context()const;
    bool collect(n48topology::Census&,uint32_t&)const;
public:
    explicit DisplayClockReservation(Navi48Bringup&o,Navi48OwnershipReport*r=nullptr,uint64_t started=0)
        :owner(o),diagnostic(r),diagnosticStart(started){}
    DisplayClockReservation(Navi48Bringup&o,SmuObservationAdmission,uint64_t started)
        :owner(o),boundedSmu(true),clockStart(started){}
    ~DisplayClockReservation(){release();}
    bool acquire();
    bool release();
    bool refresh(amdgpu::DeviceContext&,n48refresh::Capture*,n48refresh::Report*,n48refresh::Observation* = nullptr);
    bool snapshot(amdgpu::DisplayClockCoverage&)const override;
    bool hardwareCurrent()const override;
    DisplayClockReservation(const DisplayClockReservation&)=delete;
    DisplayClockReservation&operator=(const DisplayClockReservation&)=delete;
};
}
