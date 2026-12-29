// The card's HD Audio function (1002:ab40, PCI function 1) as a macOS sound device: "sound over the monitor's cable".
#pragma once
#include <IOKit/audio/IOAudioDevice.h>
#include <IOKit/audio/IOAudioEngine.h>
#include <IOKit/audio/IOAudioLevelControl.h>
#include <IOKit/audio/IOAudioStream.h>
#include <IOKit/audio/IOAudioToggleControl.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODMACommand.h>
#include <IOKit/IOMapper.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/pci/IOPCIDevice.h>
#include "n48_audio_multi.h"
#include "n48_hda.h"
#include "n48_pcm.h"
#include "Navi48AudioABI.h"

struct N48AudioIo {
	volatile uint8_t *m;
	uint8_t r8(uint32_t o) { return m[o]; }
	uint16_t r16(uint32_t o) { return *reinterpret_cast<volatile uint16_t *>(m + o); }
	uint32_t r32(uint32_t o) { return *reinterpret_cast<volatile uint32_t *>(m + o); }
	void w8(uint32_t o, uint8_t v) { m[o] = v; }
	void w16(uint32_t o, uint16_t v) { *reinterpret_cast<volatile uint16_t *>(m + o) = v; }
	void w32(uint32_t o, uint32_t v) { *reinterpret_cast<volatile uint32_t *>(m + o) = v; }
	void us(uint32_t n);
};
class Navi48AudioEngine;

class Navi48Audio : public IOAudioDevice {
	OSDeclareDefaultStructors(Navi48Audio)
	using super = IOAudioDevice;
public:
	IOService *probe(IOService *provider, SInt32 *score) override;
	bool initHardware(IOService *provider) override;
	void stop(IOService *provider) override;
	void free() override;
	IOReturn performPowerStateChange(IOAudioDevicePowerState from, IOAudioDevicePowerState to, UInt32 *us) override;
	void systemWillShutdown(IOOptionBits specifier) override;
	IOReturn setProperties(OSObject *properties) override;
	// for the engines; all on the device's work loop
	IOReturn play(uint32_t enc);
	void silence(uint32_t enc);
	uint32_t frame(uint32_t enc);
	bool ownsBuffer(uint32_t enc) const { return route.owns_buffer(enc); }
	int16_t *pcm() { return cpu ? reinterpret_cast<int16_t *>(cpu + 2048) : nullptr; }
private:
	void look();                          // timer: discover audio-capable monitors, attach default, rescan late-lit displays
	bool controller();                    // map, DMA page, reset, codec
	bool pinConverter(uint32_t enc, uint8_t &outPin, uint8_t &outConv) const;
	bool attachEncoder(uint32_t enc);     // open display side for `enc` and route codec (no quiet on transient kBusy)
	void detachActive();                  // unroute codec and detach currently attached encoder
	void quiet(const char *why);          // the reverse, from any state
	uint32_t display(uint32_t op, uint32_t dig, n48audabi::Message &m, uint32_t ask = 0);
	static IOReturn chooseGated(OSObject *me, void *to, void *, void *, void *);
	void publishActive(int32_t enc);
	void publishSaved();
	void refreshTargets();
	void say(const char *fmt, ...) __printflike(2, 3);
	static IOReturn quietGated(OSObject *me, void *why, void *, void *, void *);

	IOPCIDevice *pci { nullptr };
	IOTimerEventSource *timer { nullptr };
	Navi48AudioEngine *engines[n48audmulti::kEncoders] {};
	bool enginePaused[n48audmulti::kEncoders] {};
	bool engineDp[n48audmulti::kEncoders] {};
	char engineNames[n48audmulti::kEncoders][32] {};
	IOMemoryMap *bar { nullptr };
	IOBufferMemoryDescriptor *buf { nullptr }; IODMACommand *dma { nullptr }; IOMapper *mapper { nullptr };
	uint32_t *cpu { nullptr }; uint64_t bus { 0 };
	N48AudioIo io { nullptr }; n48hda::Link<N48AudioIo> link { io }; n48hda::Codec codec {};
	n48audmulti::RouteState route {};
	uint32_t stream { 0 }, dig { 0 }, looks { 0 }, rescanTicks { 0 }, forced { 0 };      // forced: 1 + the encoder chosen, 0 = automatic
	uint32_t deviceTransport { 'hdmi' };
	uint8_t pin { 0 }, converter { 0 };
	bool opened { false }, ready { false }, attached { false }, asleep { false }, closing { false };
	bool stuck { false };                 // the controller did not stop: its buffer is kept and nothing more runs this boot
	char deviceLabel[32] {}, text[200] {};
};

class Navi48AudioEngine : public IOAudioEngine {
	OSDeclareDefaultStructors(Navi48AudioEngine)
	using super = IOAudioEngine;
public:
	bool init(Navi48Audio *device, uint32_t enc, bool isDp, const char *description);
	bool initHardware(IOService *provider) override;
	void stop(IOService *provider) override;
	void free() override;
	OSString *getGlobalUniqueID() override;
	IOReturn performAudioEngineStart() override;
	IOReturn performAudioEngineStop() override;
	UInt32 getCurrentSampleFrame() override;
	IOReturn performFormatChange(IOAudioStream *stream, const IOAudioStreamFormat *format, const IOAudioSampleRate *rate) override;
	IOReturn clipOutputSamples(const void *mix, void *out, UInt32 first, UInt32 frames, const IOAudioStreamFormat *format, IOAudioStream *stream) override;
	IOReturn eraseOutputSamples(const void *mix, void *out, UInt32 first, UInt32 frames, const IOAudioStreamFormat *format, IOAudioStream *stream) override;
	void updateDescription(const char *description);
private:
	void tick();
	static IOReturn volumeChanged(OSObject *me, IOAudioControl *, SInt32, SInt32 to);
	static IOReturn muteChanged(OSObject *me, IOAudioControl *, SInt32, SInt32 to);
	Navi48Audio *device { nullptr };
	IOTimerEventSource *timer { nullptr };
	n48pcm::Loop loop {};
	uint32_t enc { 0 };
	bool isDp { false };
	bool running { false };
	char desc[32] {};
	volatile uint32_t volume { 76 }, muted { 0 };      // -12 dB until macOS restores the user's own level
};
