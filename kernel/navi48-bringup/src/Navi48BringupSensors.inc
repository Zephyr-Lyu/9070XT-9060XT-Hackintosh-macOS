// Publish RX 9060 XT readings on the registered accelerator after native boot.
#include "amd/n44_sensors.h"

void Navi48Bringup::startSensors() {
	if (sensorCall) return;
	if (!clockCaptureGate.pinnedReadCurrent(&dev)) {
		setProperty("Navi48,N44Sensors", "no pinned SMU mapping");
		return;
	}
	sensorCall = thread_call_allocate_with_options(sensorTick, this, THREAD_CALL_PRIORITY_KERNEL, THREAD_CALL_OPTIONS_ONCE);
	if (!sensorCall) {
		setProperty("Navi48,N44Sensors", "timer unavailable");
		return;
	}
	setProperty("Navi48,N44Sensors", "waiting for accelerator");
	uint64_t when = 0;
	clock_interval_to_deadline(3000, kMillisecondScale, &when);
	thread_call_enter_delayed(sensorCall, when);
}

void Navi48Bringup::sensorTick(thread_call_param_t p, thread_call_param_t) {
	auto *self = static_cast<Navi48Bringup *>(p);
	if (self->isInactive() || __atomic_load_n(&self->sensorClosing, __ATOMIC_ACQUIRE)) return;
	OSDictionary *match = IOService::serviceMatching("Navi48Accelerator");
	IOService *accel = match ? IOService::copyMatchingService(match) : nullptr;
	if (match) match->release();
	if (accel) {
		// The PCI device can be the first parent. The Metal nub is also a parent.
		auto *nub = Navi48MetalNub::published();
		if (!accel->isInactive() && nub && accel->isParent(nub, gIOServicePlane)) self->refreshSensors(accel);
		accel->release();
	}
	if (__atomic_load_n(&self->sensorClosing, __ATOMIC_ACQUIRE)) return;
	uint64_t when = 0;
	clock_interval_to_deadline(1100, kMillisecondScale, &when);
	thread_call_enter_delayed(self->sensorCall, when);
}

void Navi48Bringup::refreshSensors(IOService *accel) {
	const n48captureboot::ReadTicket ticket(clockCaptureGate, &dev);
	const auto phase = __atomic_load_n(&s3Phase, __ATOMIC_ACQUIRE);
	const bool ready = (phase == 0 || phase == 3) && ticket.current(&dev) && pciDevice && getProvider() == pciDevice &&
	    rmmioMap && bar0Map && dev.rmmio == rmmio && dev.rmmioSize == rmmioSize && dev.bar0 == bar0 && dev.bar0Size == bar0Size &&
	    bar0WriteCombined() && gBringup.dev == &dev && gBringup.lastResult == kIOReturnSuccess &&
	    gBringup.reached == amdgpu::BringupStage::ComputeDispatch && !amdgpu::n1c_hung();
	if (!ready && !sensorGeneration) {
		setProperty("Navi48,N44Sensors", "paused");
		return;
	}
	const auto generation = ready ? __atomic_load_n(&dev.smuMetrics.generation, __ATOMIC_ACQUIRE) : 0;
	Navi48LiveTelemetry reading{};
	if (ready) n48vcnrt::sampleN44Sensors(dev, ticket, reading);
	if (accel->isInactive()) return;
	amdgpu::SmuMetrics metrics{};
	const bool valid = reading.generation == generation && n44sensors::decode(reading, metrics);
	n44sensors::Vram vram{};
	vram.valid = ready && amdgpu::n1c_vram_stats(dev, vram.used, vram.available);
	const auto now = n48::hw_hook_uptime_us();
	const bool same = ready && generation == sensorGeneration;
	const bool busy = reading.status == N48LiveBusy || reading.status == N48LiveRateLimited;
	const bool keepSensors = n44sensors::keepPrevious(sensorLastUs, now, same && busy);
	const bool keepVram = n44sensors::keepPrevious(vramLastUs, now, same && !vram.valid);

	// Copy after releasing all hardware locks. The accelerator refreshes the
	// thermal controller on setProperty, including when TABLE5 is busy.
	OSDictionary *stats = OSDictionary::withCapacity(80);
	if (!stats) return;
	OSObject *previous = accel->copyProperty("PerformanceStatistics");
	auto *old = previous ? static_cast<OSDictionary *>(OSMetaClassBase::safeMetaCast(previous, stats->getMetaClass())) : nullptr;
	bool ok = !previous || (old && stats->merge(old));
	if (previous) previous->release();
	auto number = [&](const char *key, uint64_t value, bool present, unsigned bits) {
		if (!present) { stats->removeObject(key); return; }
		OSNumber *n = OSNumber::withNumber(value, bits);
		if (!n || !stats->setObject(key, n)) ok = false;
		if (n) n->release();
	};
	if (!keepSensors) n44sensors::statistics(metrics, valid, number);
	if (!keepVram) n44sensors::memoryStatistics(vram, number);
	if (ready) {
		ok = ok && ticket.current(&dev) && generation == __atomic_load_n(&dev.smuMetrics.generation, __ATOMIC_ACQUIRE) &&
		    accel->setProperty("PerformanceStatistics", stats);
	} else {
		// Expire entries without invoking the accelerator's THM reads during sleep.
		const auto *key = OSSymbol::withCString("PerformanceStatistics");
		ok = ok && key && accel->IOService::setProperty(key, stats);
		if (key) key->release();
	}
	stats->release();
	if (ok) {
		sensorGeneration = generation;
		if (!keepSensors) sensorLastUs = valid ? reading.copied_us : 0;
		if (!keepVram) vramLastUs = vram.valid ? now : 0;
	}
	char status[128];
	snprintf(status, sizeof(status), "%s (status %u, reason %u, bytes %u, sample %llu)",
	         !ok ? "publish failed" : valid ? "published" : "partial", reading.status, reading.reason,
	         reading.changed_bytes, (unsigned long long)reading.sequence);
	setProperty("Navi48,N44Sensors", status);
}
