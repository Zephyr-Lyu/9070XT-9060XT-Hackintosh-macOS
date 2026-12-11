#pragma once
#include "smu_dp_thermal.h"
#include "smu_dp_fixed_policy.h"
#include "n48_thermal_monitor_pure.h"   // roadmap-4k160 885
#include "../Navi48PostEngineABI.h"
namespace amdgpu {
struct DeviceContext;
// Kernel-private only. Owns a bounded whole sequence; no public selector.
bool dal_dp_thermal_observe(DeviceContext&,uint32_t token,n48thermal::State*,uint64_t deadline);
bool dal_dp_thermal_owned(const DeviceContext&,uint32_t token);
uint32_t dal_dp_thermal_token(const DeviceContext&);
// Shared mailbox sequence must be held. Current is CPU-only.
bool smu_dp_thermal_capture(const DeviceContext&,uint32_t,n48thermal::State*,uint64_t);
bool smu_dp_thermal_current(const DeviceContext&,uint32_t);
bool smu_dp_thermal_channel_query_owned(const DeviceContext&,uint32_t);
bool dal_dp_thermal_channels(const DeviceContext&,uint32_t,uint32_t*,uint64_t);
bool smu_dp_thermal_copy(const DeviceContext&,uint32_t,n48thermal::State*);
bool dal_dp_fixed_policy_acquire(DeviceContext&,uint32_t,n48fixed::State*,uint64_t);
bool dal_dp_fixed_policy_held(const DeviceContext&,uint32_t);
void dal_dp_fixed_policy_explain(const DeviceContext&,uint32_t);   // roadmap-4k160 E14: log only
bool dal_dp_dcf750_armed();   // roadmap-4k160 E2: boot-arg navi48-dp160-dcf750=1 (CPU-only)
bool dal_dp4k_tier2_armed();
void dal_dp4k_set_tier2(bool on);  // generic 4K Tier 2: boot-arg navi48-dp4k=2 (CPU-only, off in safe boot)
bool dal_dp_fixed_policy_sending();
// roadmap-4k160 E8: retain the completed boot post-engine record (two TABLE5
// exports) once; opt-in boot-arg navi48-dp160-bootthermal=<1..120 s>. CPU-only.
void smu_dp_thermal_boot_record(const Navi48PostEngineReport&);
uint64_t smu_dp_thermal_boot_seed_age_us();
// roadmap-4k160 885: a temperature / fan reading under the DisplayPort memory owner kept for the boot (n48_thermal_monitor_pure.h).
// dal_dp_thermal_monitor is the entry (takes the clock operation and the mailbox sequence); *serial / *receipt report what it compared.
bool dal_dp_thermal_monitor(DeviceContext&,n48tmon::Reading*,uint64_t deadline,uint64_t*serial,uint64_t*receipt);
bool smu_dp_thermal_monitor(const DeviceContext&,uint32_t token,n48tmon::Reading*,uint64_t deadline);
uint32_t dal_dp_thermal_monitor_epoch();   // 886: odd while a reading runs (n48tmon::reading_overlaps)
}
