#pragma once
#include "../Navi48LiveTelemetryABI.h"
#include "../Navi48BootCaptureGate.h"
#include "../Navi48PostEngineABI.h"
namespace amdgpu {
struct DeviceContext;
void smu_live_telemetry(const DeviceContext&,const n48captureboot::ReadTicket&,Navi48LiveTelemetry&);
void dal_n44_sensors(const DeviceContext&,const n48captureboot::ReadTicket&,Navi48LiveTelemetry&);
void smu_n44_sensors_locked(const DeviceContext&,const n48captureboot::ReadTicket&,Navi48LiveTelemetry&);
void smu_observe_mailboxes(const DeviceContext&,const n48captureboot::ReadTicket&,Navi48MailboxObservation&);
}
namespace n48vcnrt {
void sampleN44Sensors(const amdgpu::DeviceContext&,const n48captureboot::ReadTicket&,Navi48LiveTelemetry&);
}
