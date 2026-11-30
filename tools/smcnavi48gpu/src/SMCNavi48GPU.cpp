// SMCNavi48GPU: a VirtualSMC plugin that publishes the RX 9070 XT's temperature as the SMC keys TG0d and TG0D (sp78).
// iStat Menus' Sensors module (and other SMC readers) take the GPU temperature of a MacPro7,1 from TG0d; this Hackintosh has no such key.
// The value is NOT read from the card: every 2 s the plugin reads "Temperature(C)" from the Navi48 accelerator's PerformanceStatistics
// (written by Navi48Accel 0.0.16 from the thermal controller). SMC reads return the last value without waiting for anything.
// 1.1.0: also the EDGE temperature (TG0p, TG0P: iStat "GPU Proximity") and the MEMORY temperature (TG0M: "GPU Memory"). Those come from
// the driver's full SMU reading, which only a root service can request (local.n48smu: IORegistryEntrySetCFProperties on this service
// with N48EdgeC / N48MemC). A value older than 12 s reads as 0 (no stale value while the driver refuses, e.g. during video).
// Boot-arg n48smcgpu=0 keeps the plugin from starting. Built against Lilu 1.7.3 / VirtualSMC 1.3.9 headers (acidanthera, master).
#include <IOKit/IOService.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOUserClient.h>
#include <kern/clock.h>
#include <Headers/kern_util.hpp>
#include <VirtualSMCSDK/kern_vsmcapi.hpp>
#include <VirtualSMCSDK/AppleSmc.h>

bool ADDPR(debugEnabled) = false;
uint32_t ADDPR(debugPrintDelay) = 0;

static volatile SInt32 gGpuTempC = 0;   // the last reading in degrees C (0 = none yet)
static volatile SInt32 gEdgeC = 0, gMemC = 0;   // 1.1.0: from the root service
static volatile uint64_t gSmuStampNs = 0;       // when they arrived
static uint64_t n48NowNs() { uint64_t t = 0; absolutetime_to_nanoseconds(mach_absolute_time(), &t); return t; }
static int16_t n48Fresh(SInt32 v) {
	const uint64_t s = gSmuStampNs, now = n48NowNs();
	return (s && now >= s && now - s <= 12000000000ULL && v > 0 && v < 125) ? (int16_t)v : 0;
}

class N48GpuTempValue : public VirtualSMCValue {
protected:
	SMC_RESULT readAccess() override {
		*reinterpret_cast<uint16_t *>(data) = VirtualSMCAPI::encodeIntSp(type, (int16_t)gGpuTempC);
		return SmcSuccess;
	}
};

class N48GpuEdgeValue : public VirtualSMCValue {
protected:
	SMC_RESULT readAccess() override {
		*reinterpret_cast<uint16_t *>(data) = VirtualSMCAPI::encodeIntSp(type, n48Fresh(gEdgeC));
		return SmcSuccess;
	}
};
class N48GpuMemValue : public VirtualSMCValue {
protected:
	SMC_RESULT readAccess() override {
		*reinterpret_cast<uint16_t *>(data) = VirtualSMCAPI::encodeIntSp(type, n48Fresh(gMemC));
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
	static bool vsmcNotificationHandler(void *sensors, void *refCon, IOService *vsmc, IONotifier *notifier);
	void refresh(IOTimerEventSource *sender);
public:
	bool start(IOService *provider) override;
	void stop(IOService *provider) override;
	IOReturn setProperties(OSObject *properties) override;
};
OSDefineMetaClassAndStructors(SMCNavi48GPU, IOService)

void SMCNavi48GPU::refresh(IOTimerEventSource *) {
	OSDictionary *match = IOService::serviceMatching("Navi48Accelerator");
	if (match) {
		OSIterator *it = IOService::getMatchingServices(match);
		IOService *accel = it ? OSDynamicCast(IOService, it->getNextObject()) : nullptr;
		if (accel) {
			OSObject *ps = accel->copyProperty("PerformanceStatistics");
			OSDictionary *d = OSDynamicCast(OSDictionary, ps);
			OSNumber *n = d ? OSDynamicCast(OSNumber, d->getObject("Temperature(C)")) : nullptr;
			if (n) { const uint32_t t = n->unsigned32BitValue(); if (t > 0 && t < 125) gGpuTempC = (SInt32)t; }
			if (ps) ps->release();
		}
		if (it) it->release();
		match->release();
	}
	if (timer) timer->setTimeoutMS(2000);
}

bool SMCNavi48GPU::start(IOService *provider) {
	uint32_t on = 1;
	if (PE_parse_boot_argn("n48smcgpu", &on, sizeof(on)) && on == 0) return false;
	if (!IOService::start(provider)) return false;
	// 1.1.1: keys in ascending order (VirtualSMC finds a plugin's keys by binary search; 1.1.0 added them unsorted and TG0d / TG0D
	// could not be read by name). Order: TG0D < TG0M < TG0P < TG0d < TG0p.
	VirtualSMCAPI::addKey(SMC_MAKE_IDENTIFIER('T', 'G', '0', 'D'), vsmcPlugin.data, VirtualSMCAPI::valueWithSp(0, SmcKeyTypeSp78, new N48GpuTempValue));
	VirtualSMCAPI::addKey(SMC_MAKE_IDENTIFIER('T', 'G', '0', 'M'), vsmcPlugin.data, VirtualSMCAPI::valueWithSp(0, SmcKeyTypeSp78, new N48GpuMemValue));
	VirtualSMCAPI::addKey(SMC_MAKE_IDENTIFIER('T', 'G', '0', 'P'), vsmcPlugin.data, VirtualSMCAPI::valueWithSp(0, SmcKeyTypeSp78, new N48GpuEdgeValue));
	VirtualSMCAPI::addKey(SMC_MAKE_IDENTIFIER('T', 'G', '0', 'd'), vsmcPlugin.data, VirtualSMCAPI::valueWithSp(0, SmcKeyTypeSp78, new N48GpuTempValue));
	VirtualSMCAPI::addKey(SMC_MAKE_IDENTIFIER('T', 'G', '0', 'p'), vsmcPlugin.data, VirtualSMCAPI::valueWithSp(0, SmcKeyTypeSp78, new N48GpuEdgeValue));
	// 1.1.2: iStat's MacPro7,1 table offers only TC0P / TG0d / TG1d ("GPU 2 - Die"); the edge goes to TG1d too so iStat can show it
	// (labelled "GPU 2 - Die" there). TG1d sorts after every TG0 key.
	VirtualSMCAPI::addKey(SMC_MAKE_IDENTIFIER('T', 'G', '1', 'd'), vsmcPlugin.data, VirtualSMCAPI::valueWithSp(0, SmcKeyTypeSp78, new N48GpuEdgeValue));
	registerService();   // 1.1.0: visible to the root service (setProperties)
	workLoop = IOWorkLoop::workLoop();
	timer = IOTimerEventSource::timerEventSource(this, OSMemberFunctionCast(IOTimerEventSource::Action, this, &SMCNavi48GPU::refresh));
	if (!workLoop || !timer || workLoop->addEventSource(timer) != kIOReturnSuccess) {
		SYSLOG("n48smc", "no timer: the GPU keys stay at 0");
	} else {
		timer->setTimeoutMS(3000);
	}
	vsmcNotifier = VirtualSMCAPI::registerHandler(vsmcNotificationHandler, this);
	return vsmcNotifier != nullptr;
}

bool SMCNavi48GPU::vsmcNotificationHandler(void *sensors, void *refCon, IOService *vsmc, IONotifier *notifier) {
	(void)refCon; (void)notifier;
	if (!sensors || !vsmc) return false;
	auto &plugin = static_cast<SMCNavi48GPU *>(sensors)->vsmcPlugin;
	return vsmc->callPlatformFunction(VirtualSMCAPI::SubmitPlugin, true, sensors, &plugin, nullptr, nullptr) == kIOReturnSuccess;
}

// 1.1.0: the root service hands over the driver's reading. Only an administrator task; only the two numbers; 0 = no reading.
IOReturn SMCNavi48GPU::setProperties(OSObject *properties) {
	if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess) return kIOReturnNotPrivileged;
	OSDictionary *d = OSDynamicCast(OSDictionary, properties);
	if (!d) return kIOReturnBadArgument;
	OSNumber *e = OSDynamicCast(OSNumber, d->getObject("N48EdgeC")), *m = OSDynamicCast(OSNumber, d->getObject("N48MemC"));
	if (!e || !m) return kIOReturnBadArgument;
	const uint32_t ev = e->unsigned32BitValue(), mv = m->unsigned32BitValue();
	if (ev >= 125 || mv >= 125) return kIOReturnBadArgument;
	gEdgeC = (SInt32)ev; gMemC = (SInt32)mv;
	gSmuStampNs = (ev || mv) ? n48NowNs() : 0;
	return kIOReturnSuccess;
}

void SMCNavi48GPU::stop(IOService *) {
	// VirtualSMC plugins are never unloaded (VirtualSMC keeps pointers to their values).
}

EXPORT extern "C" kern_return_t ADDPR(kern_start)(kmod_info_t *, void *) { return KERN_SUCCESS; }
EXPORT extern "C" kern_return_t ADDPR(kern_stop)(kmod_info_t *, void *) { return KERN_FAILURE; }
