// ---- 0.0.990 / 0.1.169: generic PCI class 0x0C0330 xHCI S5 quiesce at power off ------------------------------------------------
OSDefineMetaClassAndStructors(N48ShutdownTail, IOService)
IOReturn N48ShutdownTail::setPowerState(unsigned long, IOService *) { return kIOPMAckImplied; }
void N48ShutdownTail::systemWillShutdown(IOOptionBits specifier) {
	if (specifier == kIOMessageSystemWillPowerOff || specifier == kIOMessageSystemWillRestart)
		amdgpu::n1c_note_system_shutdown();
	Navi48Bringup *o = __atomic_load_n(&owner, __ATOMIC_ACQUIRE);
	if (specifier == kIOMessageSystemWillPowerOff && o) o->usbQuiesce(0u);
	IOService::systemWillShutdown(specifier);      // acknowledges
}
static bool n48_is_xhci(IOPCIDevice *d) {
	if (!d) return false;
	// Match any PCI xHCI host controller (Class 0x0C, Subclass 0x03, Prog IF 0x30) across AMD AM5
	// (1022:15b6/15b7/15b8/43ef), Intel chipsets / Thunderbolt xHCI (e.g. Z890 8086:7F6E / 8086:7EC0),
	// and discrete xHCI add-in controllers. When system sleep is armed, AppleUSBXHCIPCI leaves
	// PORTSC.WCE/WDE/WOE and PCI PMCSR.PME_En armed across S5 Shut Down, causing boards with ErP off
	// to power straight back on.
	return n48xhci::is_xhci_pci(d->configRead32(kIOPCIConfigVendorID),
	                            d->configRead32(kIOPCIConfigRevisionID));
}
static unsigned n48_pme_clear_one(IOPCIDevice *d) {
	UInt8 off = 0;
	if (!d || !d->findPCICapability(kIOPCIPowerManagementCapability, &off) || !n48xhci::pm_cap_off_valid(off)) return 0;
	const UInt16 cs = d->configRead16(static_cast<UInt8>(off + 4));
	if (!n48xhci::pmcsr_needs_clear(cs)) return 0;
	d->configWrite16(d->space, static_cast<UInt8>(off + 4), n48xhci::pmcsr_clear_pme(cs));
	return 1;
}
void Navi48Bringup::armUsbQuiesce() {
	uint32_t on = 1u; PE_parse_boot_argn("navi48-usbquiesce", &on, sizeof on);
	if (!on) { setProperty("Navi48,UsbQuiesce", "off (navi48-usbquiesce=0)"); return; }
	if (OSIterator *it = IOService::getMatchingServices(IOService::serviceMatching("IOPCIDevice"))) {
		while (OSObject *o = it->getNextObject()) {
			IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o);
			if (!d || !n48_is_xhci(d)) continue;
			if (usbCount >= kMaxUsbHc) {
				const uint32_t extra = d->configRead32(kIOPCIConfigVendorID);
				N48LOG("usb-quiesce: xHCI table full (%u), skipping %s %04x:%04x", kMaxUsbHc, d->getName(), extra & 0xFFFFu, extra >> 16);
				continue;
			}
			d->retain(); usbHc[usbCount] = d;
			usbMap[usbCount] = d->mapDeviceMemoryWithIndex(0);      // BAR0: the xHCI registers (nullptr: only PME is handled)
			usbCount++;
		}
		it->release();
	}
	char text[512]; size_t used = 0; text[0] = 0;
	for (unsigned i = 0; i < usbCount && used + 1u < sizeof text; i++) {
		UInt8 off = 0; unsigned cs = 0xFFFFu;
		if (usbHc[i]->findPCICapability(kIOPCIPowerManagementCapability, &off) && n48xhci::pm_cap_off_valid(off)) cs = usbHc[i]->configRead16(static_cast<UInt8>(off + 4));
		const uint32_t vidDid = usbHc[i]->configRead32(kIOPCIConfigVendorID);
		const int n = snprintf(text + used, sizeof text - used, "%s%s %04x:%04x PMCSR %#06x%s", i ? "; " : "", usbHc[i]->getName(),
		                       vidDid & 0xFFFFu, vidDid >> 16, cs, usbMap[i] ? "" : " (no BAR map)");
		if (n > 0) used += (static_cast<size_t>(n) < sizeof text - used) ? static_cast<size_t>(n) : (sizeof text - used - 1u);
	}
	// IOPMrootDomain::handlePlatformHaltRestart runs finalResetPowerNotice BEFORE PMHaltWorker starts
	// systemWillShutdown() on AppleUSBHostController. Attach N48ShutdownTail directly under IOPMrootDomain
	// (shallowest depth = notified last) so usbQuiesce(0u) runs after AppleUSBXHCIPCI finishes its D3hot
	// transition, then clears PORTSC wake/change bits and disarms PMCSR.PME_En.
	if (usbCount) {
		if (IOPMrootDomain *root = getPMRootDomain()) {
			N48ShutdownTail *t = OSTypeAlloc(N48ShutdownTail);
			if (t && t->init()) {
				t->owner = this;
				if (t->attach(this)) {
					t->PMinit();
					root->joinPMtree(t);
					static IOPMPowerState states[2] = {
						{ kIOPMPowerStateVersion1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
						{ kIOPMPowerStateVersion1, kIOPMPowerOn, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 } };
					t->registerPowerDriver(t, states, 2);
					usbTail = t;
				} else t->release();
			} else if (t) t->release();
		}
	}
	const bool armed = usbTail != nullptr || finalResetNotifier != nullptr;
	setProperty("Navi48,UsbQuiesce", usbCount ? text : "no xHCI controller found");
	N48LOG("usb-quiesce: armed for %u xHCI controller(s)%s: %s", usbCount,
	       !armed ? " - NO power-off hook" : usbTail ? "" : " (priority fallback)",
	       usbCount ? text : "-");
	if (usbCount && !armed) setProperty("Navi48,UsbQuiesce", "NOT armed: neither power-off notifier nor shutdown tail available");
}
void Navi48Bringup::disarmUsbQuiesce() {
	if (usbTail) {
		if (auto *t = OSDynamicCast(N48ShutdownTail, usbTail)) {
			__atomic_store_n(&t->owner, static_cast<Navi48Bringup *>(nullptr), __ATOMIC_RELEASE);
			t->PMstop();
			t->detach(this);
		}
		usbTail->release();
		usbTail = nullptr;
	}
	for (unsigned i = 0; i < usbCount; i++) {
		if (usbMap[i]) { usbMap[i]->release(); usbMap[i] = nullptr; }
		if (usbHc[i]) { usbHc[i]->release(); usbHc[i] = nullptr; }
	}
	usbCount = 0;
}
void Navi48Bringup::usbQuiesce(uint32_t peType) {
	if (peType != 0u && peType != 3u) return;      // kPEHaltCPU / kPEUPSDelayHaltCPU only: a restart is left as it was
	uint32_t expected = 0u;
	if (!__atomic_compare_exchange_n(&usbQuiesceDone, &expected, 1u, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;
	if (!usbCount) return;
	// PMHaltWorker invokes N48ShutdownTail::systemWillShutdown after deeper PCI nodes, while
	// AppleUSBHostController::systemWillShutdown queues an asynchronous changePowerStateToPriv(0).
	// Wait at least 150 ms and up to 600 ms for driver-attached PM-capable xHCI controllers to leave D0
	// (plus 100 ms for AppleUSBXHCIPCI::setPowerState(0)'s epilogue) before waking briefly to D0 to clear
	// PORTSC wake/change bits and returning to D3hot with PME_En=0.
	unsigned settleMs = 0u;
	bool settledOutOfD0 = false;
	for (; settleMs < 600u; settleMs += 10u) {
		bool anyInD0 = false;
		for (unsigned i = 0; i < usbCount; i++) {
			IOPCIDevice *d = usbHc[i];
			if (!d || !d->getClient()) continue;
			const uint32_t vidDid = d->configRead32(kIOPCIConfigVendorID);
			if (vidDid == 0xFFFFFFFFu || (vidDid & 0xFFFFu) == 0xFFFFu) continue;
			UInt8 pmOff = 0;
			if (d->findPCICapability(kIOPCIPowerManagementCapability, &pmOff) && n48xhci::pm_cap_off_valid(pmOff)) {
				const uint16_t cs = d->configRead16(static_cast<UInt8>(pmOff + 4));
				if (n48xhci::pmcsr_is_d0(cs)) { anyInD0 = true; break; }
			}
		}
		if (!anyInD0 && settleMs >= 150u) { settledOutOfD0 = true; break; }
		IOSleep(10);
	}
	if (settledOutOfD0) { IOSleep(100); settleMs += 100u; }
	unsigned ports = 0, halted = 0, pme = 0, wokenD0 = 0, skippedMmio = 0, restoredBar = 0;
	for (unsigned i = 0; i < usbCount; i++) {
		IOPCIDevice *d = usbHc[i];
		if (!d) continue;
		const uint32_t vidDid = d->configRead32(kIOPCIConfigVendorID);
		if (vidDid == 0xFFFFFFFFu || (vidDid & 0xFFFFu) == 0xFFFFu) continue;
		volatile uint8_t *base = usbMap[i] ? reinterpret_cast<volatile uint8_t *>(usbMap[i]->getVirtualAddress()) : nullptr;
		const IOByteCount len = usbMap[i] ? usbMap[i]->getLength() : 0;
		IOMemoryDescriptor *barMd = usbMap[i] ? usbMap[i]->getMemoryDescriptor() : nullptr;
		IOByteCount segLen = 0;
		const uint64_t mapPhys = barMd ? static_cast<uint64_t>(barMd->getPhysicalSegment(0, &segLen, kIOMemoryMapperNone)) : 0ull;
		UInt8 pmOff = 0;
		const bool hasPm = d->findPCICapability(kIOPCIPowerManagementCapability, &pmOff) && n48xhci::pm_cap_off_valid(pmOff);
		uint16_t cmdReg = d->configRead16(kIOPCIConfigCommand);
		const uint16_t origCmd = cmdReg;
		if (base && len >= 0x100 && segLen >= 0x100 && mapPhys != 0ull && cmdReg != 0xFFFFu) {
			const uint32_t preBar0 = d->configRead32(kIOPCIConfigBaseAddress0);
			const uint32_t preBar1 = d->configRead32(kIOPCIConfigBaseAddress1);
			const uint16_t pmcsrBefore = hasPm ? d->configRead16(static_cast<UInt8>(pmOff + 4)) : 0xFFFFu;
			uint16_t pmcsr = pmcsrBefore;
			bool mmioOk = false;
			if (hasPm && pmcsrBefore != 0xFFFFu && !n48xhci::pmcsr_is_d0(pmcsrBefore)) {
				// If No_Soft_Reset == 0, clear MSE/BME BEFORE waking D3hot -> D0 so an internal
				// soft-reset that zeroes BAR0 never decodes MMIO at physical address 0x0.
				if (!n48xhci::pmcsr_has_no_soft_reset(pmcsrBefore) && (cmdReg & (n48xhci::kPciCmdMem | n48xhci::kPciCmdBme))) {
					cmdReg = static_cast<uint16_t>(cmdReg & ~(n48xhci::kPciCmdMem | n48xhci::kPciCmdBme));
					d->configWrite16(d->space, kIOPCIConfigCommand, cmdReg);
				}
				// Wake briefly to D0 (PCI PM 1.2: 10 ms recovery) to quiesce PORTSC wake bits when No_Soft_Reset == 1.
				d->configWrite16(d->space, static_cast<UInt8>(pmOff + 4), n48xhci::pmcsr_to_d0_clear_pme(pmcsrBefore));
				IODelay(10000);
				pmcsr = d->configRead16(static_cast<UInt8>(pmOff + 4));
				const uint32_t postBar0 = d->configRead32(kIOPCIConfigBaseAddress0);
				const uint32_t postBar1 = d->configRead32(kIOPCIConfigBaseAddress1);
				cmdReg = d->configRead16(kIOPCIConfigCommand);
				wokenD0++;
				mmioOk = n48xhci::d0_wake_mmio_ok(pmcsrBefore, pmcsr, preBar0, preBar1, postBar0, postBar1, mapPhys);
				if (!mmioOk) {
					skippedMmio++;
					if (cmdReg != 0xFFFFu && (cmdReg & (n48xhci::kPciCmdMem | n48xhci::kPciCmdBme))) {
						cmdReg = static_cast<uint16_t>(cmdReg & ~(n48xhci::kPciCmdMem | n48xhci::kPciCmdBme));
						d->configWrite16(d->space, kIOPCIConfigCommand, cmdReg);
					}
					if (n48xhci::bar0_needs_restore(preBar0, preBar1, postBar0, postBar1, mapPhys)) {
						d->configWrite32(d->space, kIOPCIConfigBaseAddress0, preBar0);
						if (n48xhci::bar0_is_64bit(preBar0))
							d->configWrite32(d->space, kIOPCIConfigBaseAddress1, preBar1);
						restoredBar++;
					}
				}
			} else {
				mmioOk = n48xhci::d0_direct_mmio_ok(hasPm, pmcsrBefore, preBar0, preBar1, mapPhys);
				if (!mmioOk) skippedMmio++;
			}
			if (mmioOk && cmdReg != 0xFFFFu && !(cmdReg & n48xhci::kPciCmdMem)) {
				d->configWrite16(d->space, kIOPCIConfigCommand, static_cast<UInt16>(cmdReg | n48xhci::kPciCmdMem));
				IODelay(100);
				cmdReg = d->configRead16(kIOPCIConfigCommand);
			}
			if (mmioOk && cmdReg != 0xFFFFu && (cmdReg & n48xhci::kPciCmdMem)) {
				const uint32_t cap0 = *reinterpret_cast<volatile uint32_t *>(base), hcs1 = *reinterpret_cast<volatile uint32_t *>(base + 4);
				const uint32_t capLen = cap0 & 0xFFu, maxPorts = hcs1 >> 24;
				if (cap0 != 0xFFFFFFFFu && hcs1 != 0xFFFFFFFFu && capLen >= 0x20u && (capLen & 3u) == 0u && capLen + 0x400u + 0x10u * maxPorts <= len) {
					volatile uint32_t *op = reinterpret_cast<volatile uint32_t *>(base + capLen);
					auto clearPorts = [&]() {
						for (uint32_t p = 0; p < maxPorts; p++) {
							volatile uint32_t *portsc = op + (0x400u + 0x10u * p) / 4u;
							const uint32_t v = *portsc;
							if (n48xhci::portsc_needs_quiesce(v)) {
								*portsc = n48xhci::portsc_quiesce_value(v);
								(void)*portsc;
								ports++;
							}
						}
					};
					clearPorts();
					const uint32_t cmd = op[0];
					if (cmd != 0xFFFFFFFFu) {
						if (cmd & 0x1u) {      // USBCMD.RS: stop the controller, wait for USBSTS.HCH (<= 32 ms)
							op[0] = cmd & ~0x1u;
							for (unsigned t = 0; t < 320u && !(op[1] & 0x1u); t++) IODelay(100);
							halted++;
						}
						const uint32_t cmd2 = op[0];
						if (cmd2 != 0xFFFFFFFFu && (cmd2 & n48xhci::kUsbcmdIntMask)) op[0] = cmd2 & ~n48xhci::kUsbcmdIntMask;
					}
					const uint32_t sts = op[1];
					if (sts != 0xFFFFFFFFu && (sts & n48xhci::kUsbstsClearMask)) op[1] = sts & n48xhci::kUsbstsClearMask;
					clearPorts();
				}
			}
			const uint16_t finalCmd = n48xhci::cmd_quiesced_for_d3(origCmd, hasPm);
			if (cmdReg != finalCmd) d->configWrite16(d->space, kIOPCIConfigCommand, finalCmd);
		} else if (cmdReg != 0xFFFFu) {
			const uint16_t finalCmd = n48xhci::cmd_quiesced_for_d3(origCmd, hasPm);
			if (cmdReg != finalCmd) d->configWrite16(d->space, kIOPCIConfigCommand, finalCmd);
		}
		if (hasPm) {
			const uint16_t cs = d->configRead16(static_cast<UInt8>(pmOff + 4));
			if (n48xhci::pmcsr_needs_d3hot_or_clear(cs)) {
				d->configWrite16(d->space, static_cast<UInt8>(pmOff + 4), n48xhci::pmcsr_to_d3hot_clear_pme(cs));
				pme++;
			}
		}
		for (IORegistryEntry *e = d->getParentEntry(gIOServicePlane); e; e = e->getParentEntry(gIOServicePlane))
			if (IOPCIDevice *rp = OSDynamicCast(IOPCIDevice, e)) { pme += n48_pme_clear_one(rp); break; }      // immediate parent root port / bridge
	}
	N48LOG("usb-quiesce: power off (settled %u ms): %u controller(s), %u woken from D3, %u MMIO skipped, %u BAR restored, %u port write(s), %u halted, %u PMCSR/PME updated",
	       settleMs, usbCount, wokenD0, skippedMmio, restoredBar, ports, halted, pme);
}
