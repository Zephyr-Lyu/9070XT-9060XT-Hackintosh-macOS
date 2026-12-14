// Mirror the accelerator's temperatures into VirtualSMC. The timer performs
// all registry access. SMC callbacks only read cached temperatures.
// Boot-arg n48smcgpu=0 disables this plugin.
#include <IOKit/IOService.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOUserClient.h>
#include <kern/clock.h>
#include <Headers/kern_util.hpp>
#include <VirtualSMCSDK/kern_vsmcapi.hpp>
#include <VirtualSMCSDK/AppleSmc.h>
#include "temperatures.hpp"

bool ADDPR(debugEnabled) = false;
uint32_t ADDPR(debugPrintDelay) = 0;

static n48temp::Cache temperatures;
static uint32_t uptimeSeconds() {
	uint64_t ns = 0;
	absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
	return static_cast<uint32_t>(ns / 1000000000ULL);
}

class N48GpuTempValue : public VirtualSMCValue {
	n48temp::Sensor sensor;
public:
	explicit N48GpuTempValue(n48temp::Sensor source) : sensor(source) {}
protected:
	SMC_RESULT readAccess() override {
		const auto value = VirtualSMCAPI::encodeIntSp(type, temperatures.read(sensor, uptimeSeconds()));
		__builtin_memcpy(data, &value, sizeof(value));
		return SmcSuccess;
	}
};

class SMCNavi48GPU : public IOService {
	OSDeclareDefaultStructors(SMCNavi48GPU)
	VirtualSMCAPI::Plugin vsmcPlugin {
		xStringify(PRODUCT_NAME),
		parseModuleVersion(xStringify(MODULE_VERSION)),
		VirtualSMCAPI::Version,
	};
	IOWorkLoop *workLoop {nullptr};
	IOTimerEventSource *timer {nullptr};
	IONotifier *vsmcNotifier {nullptr};
	bool direct {false};
	static bool vsmcNotificationHandler(void *sensors, void *refCon, IOService *vsmc, IONotifier *notifier);
	void refresh(IOTimerEventSource *sender);
public:
	bool start(IOService *provider) override;
	void stop(IOService *provider) override;
	IOReturn setProperties(OSObject *properties) override;
};
OSDefineMetaClassAndStructors(SMCNavi48GPU, IOService)

void SMCNavi48GPU::refresh(IOTimerEventSource *sender) {
	OSDictionary *match = IOService::serviceMatching("Navi48Accelerator");
	OSIterator *it = match ? IOService::getMatchingServices(match) : nullptr;
	if (match) match->release();
	IOService *accel = it ? OSDynamicCast(IOService, it->getNextObject()) : nullptr;
	OSObject *ps = accel && !accel->isInactive() ? accel->copyProperty("PerformanceStatistics") : nullptr;
	auto *stats = OSDynamicCast(OSDictionary, ps);
	const auto sample = n48temp::readStatistics(uptimeSeconds(), direct, [&](const char *key) -> uint64_t {
		auto *n = stats ? OSDynamicCast(OSNumber, stats->getObject(key)) : nullptr;
		return n ? n->unsigned64BitValue() : 0;
	});
	if (ps) ps->release();
	if (it) it->release();
	direct = sample.direct;
	temperatures.publish(sample);
	setProperty("TG0d", static_cast<uint64_t>(sample.hot), 32);
	setProperty("TG1d", static_cast<uint64_t>(temperatures.read(n48temp::Sensor::SecondDie, sample.seconds)), 32);
	sender->setTimeoutMS(1000);
}

bool SMCNavi48GPU::start(IOService *provider) {
	uint32_t on = 1;
	if (PE_parse_boot_argn("n48smcgpu", &on, sizeof(on)) && on == 0) return false;
	if (!IOService::start(provider)) return false;
	for (const auto &key : n48temp::keys) {
		const auto *name = key.name;
		const auto id = SMC_MAKE_IDENTIFIER(name[0], name[1], name[2], name[3]);
		auto *value = new N48GpuTempValue(key.sensor);
		if (!value || !VirtualSMCAPI::addKey(id, vsmcPlugin.data, VirtualSMCAPI::valueWithSp(0, SmcKeyTypeSp78, value)))
			return false;
	}
	workLoop = IOWorkLoop::workLoop();
	timer = IOTimerEventSource::timerEventSource(this, OSMemberFunctionCast(IOTimerEventSource::Action, this, &SMCNavi48GPU::refresh));
	if (!workLoop || !timer || workLoop->addEventSource(timer) != kIOReturnSuccess) {
		if (timer) timer->release();
		if (workLoop) workLoop->release();
		return false;
	}
	vsmcNotifier = VirtualSMCAPI::registerHandler(vsmcNotificationHandler, this);
	if (!vsmcNotifier) {
		workLoop->removeEventSource(timer);
		timer->release();
		workLoop->release();
		return false;
	}
	registerService();
	timer->setTimeoutMS(1000);
	return true;
}

bool SMCNavi48GPU::vsmcNotificationHandler(void *sensors, void *refCon, IOService *vsmc, IONotifier *notifier) {
	(void)refCon; (void)notifier;
	if (!sensors || !vsmc) return false;
	auto *self = static_cast<SMCNavi48GPU *>(sensors);
	const auto result = vsmc->callPlatformFunction(VirtualSMCAPI::SubmitPlugin, true, sensors, &self->vsmcPlugin, nullptr, nullptr);
	self->setProperty("SMCRegistered", result == kIOReturnSuccess);
	return result == kIOReturnSuccess;
}

// 1.1.0: the root service hands over the driver's reading. Only an administrator task; only the two numbers; 0 = no reading.
IOReturn SMCNavi48GPU::setProperties(OSObject *properties) {
	if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess) return kIOReturnNotPrivileged;
	OSDictionary *d = OSDynamicCast(OSDictionary, properties);
	if (!d) return kIOReturnBadArgument;
	OSNumber *e = OSDynamicCast(OSNumber, d->getObject("N48EdgeC")), *m = OSDynamicCast(OSNumber, d->getObject("N48MemC"));
	if (!e || !m) return kIOReturnBadArgument;
	const uint64_t ev = e->unsigned64BitValue(), mv = m->unsigned64BitValue();
	if (ev >= 125 || mv >= 125) return kIOReturnBadArgument;
	temperatures.publishLegacy({uptimeSeconds(), 0, n48temp::celsius(mv), n48temp::celsius(ev), false});
	return kIOReturnSuccess;
}

void SMCNavi48GPU::stop(IOService *) {
	// VirtualSMC plugins are never unloaded (VirtualSMC keeps pointers to their values).
}

EXPORT extern "C" kern_return_t ADDPR(kern_start)(kmod_info_t *, void *) { return KERN_SUCCESS; }
EXPORT extern "C" kern_return_t ADDPR(kern_stop)(kmod_info_t *, void *) { return KERN_FAILURE; }
