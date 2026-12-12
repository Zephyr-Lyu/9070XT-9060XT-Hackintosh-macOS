#pragma once
#include <stdint.h>

// Capability data acquired from PPSMC during this device's SMU setup. It is
// neither a current-frequency measurement nor a DP policy/health receipt.
// The kernel adapter owns the snapshot and its invalidation epoch; callers
// cannot manufacture a fresh qualification by supplying these values alone.
namespace n48dpmem {
constexpr uint32_t MaxLevels = 16;
constexpr uint32_t BootRequiredFeatures = (1u << 3) | (1u << 4) | (1u << 7);
struct Table { uint32_t descriptor=0,count=0,mhz[MaxLevels]{}; };
struct BootTables {
 uint64_t epoch=0,serial=0,capturedUs=0;
 uint32_t firmware=0,driverIf=0,featuresLo=0,featuresHi=0;
 Table u{},f{},dcf{},disp{},dpp{},soc{};
};
// Immutable receipt of the actual early0x1b ACK, published after optional OD
// policy import. A capability table or an old registry value is not this.
struct BootFloor {
 uint64_t epoch=0,generation=0,serial=0,completedUs=0;
 uint32_t mhz=0;
};

inline bool boot_descriptor_count(uint32_t raw,uint32_t&count){
 count=0;
 // Reject forced/sweep/reserved flags rather than reinterpret their tables.
 // Bit31 is the Linux fine-grained indication: only two endpoints are used.
 if(raw&~0x800000ffu)return false;
 const uint32_t n=(raw&0x80000000u)?2u:(raw&255u);
 if(!n||n>MaxLevels)return false;
 count=n;return true;
}
inline bool boot_level_mhz(uint32_t raw,uint32_t&mhz){
 mhz=0;
 // PPSMC swsmu strips bit31, unlike DAL's low16 mask. Never silently turn
 // unexpected high bits into a plausible frequency for a 16-bit policy arg.
 const uint32_t value=raw&0x7fffffffu;
 if(!value||value>=65535u)return false;
 mhz=value;return true;
}
inline bool boot_table_valid(const Table&t){
 uint32_t count=0;
 if(!boot_descriptor_count(t.descriptor,count)||t.count!=count)return false;
 for(uint32_t n=0;n<count;++n){
  if(!t.mhz[n]||t.mhz[n]>=65535u||(n&&t.mhz[n]<t.mhz[n-1]))return false;
 }
 return true;
}
inline bool boot_tables_complete(const BootTables&t){
 if(!t.epoch||!t.serial||!t.capturedUs||t.firmware!=0x00685000u||t.driverIf!=0x33u||
    (t.featuresLo&BootRequiredFeatures)!=BootRequiredFeatures)return false;
 return boot_table_valid(t.u)&&boot_table_valid(t.f)&&boot_table_valid(t.dcf)&&
        boot_table_valid(t.disp)&&boot_table_valid(t.dpp)&&boot_table_valid(t.soc);
}
inline bool valid_boot_tables(const BootTables&t){
 if(!boot_tables_complete(t))return false;
 // The current fixed dual4K120/1080p165 policy has no single-level or
 // insufficient-bandwidth fallback. These are capabilities, not live clocks.
 return t.u.count>=2u&&t.f.count>=2u&&t.u.mhz[t.u.count-1]>=1187u&&
        t.f.mhz[t.f.count-1]>=313u&&t.disp.mhz[t.disp.count-1]>=621u&&
        t.dpp.mhz[t.dpp.count-1]>=600u;
}
// 688: macOS answers a new priority sleep/wake client with an ON->ON
// SystemCapabilityChange (logged as PowerChangeOverride ON_STATE->ON_STATE at
// every GO). A notice whose before AND after both keep CPU and graphics is not
// a sleep, dark wake or display power transition, so the boot tables stay
// valid. The old initial-snapshot shape (flags 0, from 0) is still ignored.
// cpu/graphics/known are passed in so this stays free of IOKit headers.
// Dark state (NOT run on a card yet): a notice whose before AND after both keep the CPU capability is ignorable as well, whatever
// happens to graphics / audio. That is macOS dropping to the dark state while the machine stays on (0xf -> 0x9, "PMRD: ...
// ON_STATE->ON_STATE, f->9") and coming back (0x9 -> 0xf): the card keeps its power, so the boot tables describe it as before.
// Until now both directions invalidated the tables for the rest of the boot (nothing clears the flag), every later
// "capabilities current" check failed, and the 160 Hz pair of the main display faulted on its next poll (24 and 25 Nov 2026:
// no picture on the main display after the dark state, reset). A real sleep (the CPU capability goes away) and the wake from
// it (the CPU capability was away before) still invalidate. `graphics` stays in the signature for the two callers.
inline bool capability_notice_ignorable(uint32_t flags,uint32_t from,uint32_t to,
                                        uint32_t cpu,uint32_t graphics,uint32_t known){
 (void)graphics;
 if(!cpu||!(to&cpu)||(to&~known))return false;
 if(flags==0u&&from==0u)return true;
 return (from&cpu)!=0u&&!(from&~known);
}
// When S3 resume is armed, s3Save() runs dpS3Return60() during kIOMessageSystemWillSleep
// before closing the session door. On foreign / navi48-dp4k boots, foreignClockRun() registers
// gBootDpmPowerNotifier before s3ResumeArm() registers s3SleepNotifier, so PMRD invokes the
// boot-DPM power notice first. Invalidating gBootDpmPowerChanged / gBootDpmEpoch there faults
// dal_dp_clock_held() and breaks dpS3Return60() (rc 4). Defer WillSleep / CanSleep invalidation
// to s3Save() while S3 resume is armed; every other power transition still invalidates immediately.
inline bool sleep_notice_deferred_to_s3(bool s3Armed,uint32_t message,
                                        uint32_t canSleepMsg,uint32_t willSleepMsg){
 return s3Armed&&(message==canSleepMsg||message==willSleepMsg);
}
} // namespace n48dpmem
