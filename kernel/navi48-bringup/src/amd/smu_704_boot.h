#pragma once
// Startup compatibility is independent of the unverified IF33 metrics layout.
// Only the service's private, pinned start window can create this scope.
class Navi48Bringup;
namespace amdgpu {
struct DeviceContext;
bool smu_704_boot_blocked(); // cached CPU status; never accesses hardware
void smu_resume_rearm();     // 0.1.29 (S3 resume): the SMU start latches back to their boot values (smu_v14_0.cpp)
class Smu704BootScope {
    friend class ::Navi48Bringup;
    bool active{};
    Smu704BootScope(const DeviceContext &,const n48captureboot::Ticket &,bool);
public:
    ~Smu704BootScope();
    Smu704BootScope(const Smu704BootScope &)=delete;
    Smu704BootScope &operator=(const Smu704BootScope &)=delete;
};
}
