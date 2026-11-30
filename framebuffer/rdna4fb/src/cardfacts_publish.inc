// Invoked once from start(), before super::start() publishes the framebuffer.
// The existing ROM copy is reused; no additional ROM BAR operation is made.
void RDNA4FB::publishBootCardFacts() {
    uint32_t enabled = 0;
    if (!PE_parse_boot_argn("rdna4-card-facts", &enabled, sizeof(enabled)) || enabled != 1)
        return;
    auto *provider = pciDevice;
    if (!provider || isInactive() || provider->isInactive() || getProvider() != provider) {
        setProperty("RDNA4,CardFactsStatus", "board-refused");
        return;
    }
    const auto property32 = [&](const char *name, uint32_t &out) {
        OSObject *object = provider->copyProperty(name);
        auto *data = OSDynamicCast(OSData, object);
        bool ok = data && data->getLength() == 4;
        if (ok) {
            auto *p = static_cast<const uint8_t *>(data->getBytesNoCopy());
            out = uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
                  (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
        }
        if (object) object->release();
        return ok;
    };
    uint32_t vendor = 0, device = 0, revision = 0, subVendor = 0, subDevice = 0;
    if (!property32("vendor-id", vendor) || !property32("device-id", device) ||
        !property32("revision-id", revision) || !property32("subsystem-vendor-id", subVendor) ||
        !property32("subsystem-id", subDevice) ||
        !n48facts::board(vendor, device, revision, subVendor, subDevice)) {
        setProperty("RDNA4,CardFactsStatus", "board-refused");
        return;
    }
    if (!atomBios.isValid() || !vbiosData ||
        !n48facts::romRange(vbiosSize, atomBios.imageOffset(), atomBios.imageLength())) {
        setProperty("RDNA4,CardFactsStatus", "no-cached-valid-ATOM-image");
        return;
    }
    auto *packet = OSDictionary::withCapacity(20);
    auto *rom = OSData::withBytes(vbiosData + atomBios.imageOffset(), atomBios.imageLength());
    OSObject *sourceObject = copyProperty("AtomBIOS,AcquisitionSource");
    auto *source = OSDynamicCast(OSString, sourceObject);
    bool ok = packet && rom && source;
    const auto number = [&](const char *key, uint64_t value) {
        if (!ok) return;
        auto *n = OSNumber::withNumber(value, 64);
        ok = n && packet->setObject(key, n);
        if (n) n->release();
    };
    number("Version", 1);
    number("ProviderEntryID", provider->getRegistryEntryID());
    number("VendorID", vendor); number("DeviceID", device); number("RevisionID", revision);
    number("SubsystemVendorID", subVendor); number("SubsystemID", subDevice);
    number("ROMContainerBytes", vbiosSize);
    number("ROMImageOffset", atomBios.imageOffset());
    number("ROMImageBytes", atomBios.imageLength());
    if (ok) ok = packet->setObject("ROM", rom) && packet->setObject("ROMSource", source);
    IpDiscovery::IpEntry gc {}, dmu {};
    const bool gcFound = ipDiscovery.findIp(IpDiscovery::HwGc, 0, gc);
    const bool dmuFound = ipDiscovery.findIp(IpDiscovery::HwDmu, 0, dmu);
    const auto version = [](const IpDiscovery::IpEntry &ip) {
        return (uint32_t(ip.major) << 16) | (uint32_t(ip.minor) << 8) | ip.revision;
    };
    number("GCVersion", gcFound ? version(gc) : 0);
    number("DMUVersion", dmuFound ? version(dmu) : 0);
    number("DMUBase1", dmuFound && dmu.numBases >= 3 ? dmu.bases[1] : 0);
    number("DMUBase2", dmuFound && dmu.numBases >= 3 ? dmu.bases[2] : 0);
    const bool ipOK = gcFound && dmuFound && version(gc) == 0x0c0001 &&
        version(dmu) == 0x040100 && dmu.numBases >= 3 &&
        dmu.bases[1] == 0xc0 && dmu.bases[2] == 0x34c0;
    const bool romBoardOK = atomBios.subsystemVendorId() == subVendor &&
        atomBios.subsystemId() == subDevice;
    auto *map = rmmioMap;
    volatile uint32_t *regs = rmmio;
    const size_t aperture = rmmioSize;
    provider->retain();
    if (map) map->retain();
    // Absolute *byte* offsets, checked against the discovered Navi48/DCN4.1
    // identity above. No indirect register windows or read-to-clear registers.
    const uint32_t offsets[n48facts::Count] = {
        0x16e37 * 4, 0x16e69 * 4, 0x16e6c * 4, 0x16e6f * 4,
        0x16e72 * 4, 0x16e75 * 4, (0x34c0 + 0x527) * 4, (0xc0 + 0x64) * 4
    };
    const auto ready = [&]() {
        return ok && ipOK && romBoardOK && !isInactive() && !provider->isInactive() &&
            getProvider() == provider && map && map == rmmioMap && regs &&
            regs == rmmio && aperture == rmmioSize;
    };
    const auto now = []() -> uint64_t {
        uint64_t ticks = 0, ns = 0;
        clock_get_uptime(&ticks);
        absolutetime_to_nanoseconds(ticks, &ns);
        return ns / 1000;
    };
    const auto read = [&](uint32_t byteOffset) { return regs[byteOffset / 4]; };
    const auto snapshot = n48facts::capture(true, offsets, aperture, ready, now, read);
    if (map) map->release();
    provider->release();
    auto *raw = ok ? OSData::withBytes(&snapshot, sizeof(snapshot)) : nullptr;
    if (ok) ok = raw && packet->setObject("ClockSnapshot", raw);
    if (ok) ok = setProperty("RDNA4,CardFacts", packet);
    if (raw) raw->release();
    if (sourceObject) sourceObject->release();
    if (rom) rom->release();
    if (packet) packet->release();
    setProperty("RDNA4,CardFactsStatus", !ok ? "publication-failed" :
        snapshot.status == n48facts::Status::Captured ?
        "ROM-and-reference-registers-cached" : "ROM-cached-clock-read-refused");
}
