// RX 9060 XT TABLE5 to IOAccelerator keys, using independent byte offsets.
#include "n44_sensors.h"
#include "smu_live_telemetry.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

constexpr n48live::Binding n44{3, 0, 0x664700, 0x33, 0x40000000, 10};
constexpr n48live::Binding n48{3, 2, 0x685000, 0x33, 0x40000000};

struct Firmware {
    uint64_t time = 100, traffic = 12;
    bool available = true, success = true, fault = false;
    unsigned writes = 0, length = 412;
    uint8_t fill = 0, data[412]{};
    Firmware() {
        put(0, 3080); put(8, 1258);
        put(46, 2995); put(48, 200); put(54, 2516); put(56, 96);
        put(104, 42); put(108, 962); put(124, 85); put(126, 6); put(128, 20);
        put(136, 110); put(138, 144); put(140, 54); put(142, 71); put(148, 66);
        data[166] = 4; data[167] = 16; data[168] = 40; put(170, 1450);
        data[172 + 14] = 6;
    }
    void put(unsigned offset, uint16_t value) {
        data[offset] = value & 255;
        data[offset + 1] = value >> 8;
    }
    uint64_t now() { return time++; }
    uint64_t serial() { return traffic; }
    bool owns(const n48live::Binding &) { return true; }
    bool idle(Navi48LiveTelemetry &) { return available; }
    bool prepare(uint8_t poison) { ++writes; fill = poison; return true; }
    bool transfer(uint64_t, Navi48LiveTelemetry &sample) {
        ++traffic;
        sample.response = success ? 1 : 0;
        return success;
    }
    bool copy(uint8_t *out, uint32_t bytes) {
        assert(bytes == 4096 && length <= sizeof(data));
        memset(out, fill, bytes);
        memcpy(out, data, length);
        return true;
    }
    void quarantine() { fault = true; }
};

static void readings() {
    Firmware io;
    n48live::State state{};
    Navi48LiveTelemetry sample{};
    amdgpu::SmuMetrics metrics{};
    n48live::capture(io, state, n44, sample);
    assert(n44sensors::decode(sample, metrics) && sample.counter == 42 && sample.sequence == 1);
    std::map<std::string, uint64_t> stats{{"other", 19}};
    auto publish = [&](const char *key, uint64_t value, bool present, unsigned bits) {
        if (present) stats[key] = value;
        else stats.erase(key);
        assert(bits == (std::string(key).find("Bytes") == std::string::npos ? 32 : 64));
    };
    n44sensors::statistics(metrics, true, publish);
    assert(stats.at("Core Clock(MHz)") == 2995 && stats.at("Memory Clock(MHz)") == 2516);
    assert(stats.at("UCLK(MHz)") == 1258 && stats.at("GFXCLK(MHz)") == 3080);
    assert(stats.at("Temperature(C)") == 71 && stats.at("Memory Temperature(C)") == 66);
    assert(stats.at("Fan Speed(RPM)") == 1450 && stats.at("Fan Speed(%)") == 40);
    assert(stats.at("Total Power(W)") == 144 && stats.at("Core Voltage(mV)") == 962);
    assert(stats.at("Device Utilization %") == 85 && stats.at("GPU Activity(%)") == 85);
    assert(stats.at("PCIe Link Width") == 16 && stats.at("PCIe Generation") == 4);
    assert(stats.at("PPT0 Throttling(%)") == 6 && stats.at("Throttle Status") == (1u << 14));
    assert(!stats.count("Liquid 0 Temperature(C)"));
    n44sensors::memoryStatistics({6ull << 30, 9ull << 30, true}, publish);
    assert(stats.at("vramFreeBytes") == 9ull << 30 && stats.at("vramUsedBytes") == 6ull << 30);
    assert(stats.at("inUseVidMemoryBytes") == stats.at("vramUsedBytes"));

    n48live::capture(io, state, n44, sample);
    assert(sample.status == N48LiveRateLimited && io.writes == 1 && !n44sensors::decode(sample, metrics));
    io.time = state.nextUs;
    io.available = false;
    n48live::capture(io, state, n44, sample);
    assert(sample.status == N48LiveBusy && io.writes == 1);
    io.available = true;
    io.put(124, 5); io.put(126, 65535); io.put(138, 0); io.put(148, 0);
    io.put(170, 0); io.data[168] = 0; io.data[172 + 14] = 0;
    n48live::capture(io, state, n44, sample);
    assert(n44sensors::decode(sample, metrics) && sample.sequence == 2);
    n44sensors::statistics(metrics, true, publish);
    assert(stats.at("Fan Speed(RPM)") == 0 && stats.at("Fan Speed(%)") == 0);
    assert(stats.at("Core Clock(MHz)") == 200 && stats.at("Memory Clock(MHz)") == 96);
    assert(stats.at("Total Power(W)") == 110 && !stats.count("Board Power(W)"));
    assert(!stats.count("Memory Temperature(C)") && !stats.count("Memory Activity(%)"));
    assert(!stats.count("PPT0 Throttling(%)") && stats.at("Throttle Status") == 0);
    metrics.AverageMemclkFrequencyPostDs = 0;
    n44sensors::statistics(metrics, true, publish);
    assert(stats.at("Memory Clock(MHz)") == 2516);
    metrics.AverageMemclkFrequencyPreDs = 65535;
    n44sensors::statistics(metrics, true, publish);
    assert(!stats.count("Memory Clock(MHz)"));
    assert(n44sensors::keepPrevious(100, 2200100, true));
    assert(!n44sensors::keepPrevious(100, 2500101, true));
    assert(!n44sensors::keepPrevious(100, 101, false));
    n44sensors::statistics(metrics, false, publish);
    assert(stats.size() == 4);
    n44sensors::memoryStatistics({}, publish);
    assert(stats.size() == 1 && stats.at("other") == 19);

    auto rebound = n44;
    ++rebound.n44TableSerial;
    n48live::capture(io, state, rebound, sample);
    assert(sample.reason == N48LiveOwner && state.stopped && io.writes == 2);
}

static void profilesAndErrors() {
    Firmware io;
    n48live::State state{};
    Navi48LiveTelemetry sample{};
    amdgpu::SmuMetrics m{};
    auto bad = n44;
    bad.n44TableSerial = 0;
    n48live::capture(io, state, bad, sample);
    assert(sample.reason == N48LiveProfile && !io.writes);
    bad = n44;
    bad.firmware = n48.firmware;
    assert(!n48live::validProfile(bad));
    bad = n44;
    bad.driverIf = 0x2e;
    assert(!n48live::validProfile(bad));
    n48live::capture(io, state, n48, sample);
    assert(sample.status == N48LiveObserved && !n44sensors::decode(sample, m));
    for (const auto reason : {N48LiveTransport, N48LiveLength, N48LiveValues}) {
        Firmware invalid;
        n48live::State stopped{};
        if (reason == N48LiveTransport) invalid.success = false;
        if (reason == N48LiveLength) invalid.length = 260;
        if (reason == N48LiveValues) invalid.put(142, 65535);
        n48live::capture(invalid, stopped, n44, sample);
        assert(sample.status == N48LiveStopped && sample.reason == reason);
        assert(!n44sensors::decode(sample, m) && invalid.fault == (reason == N48LiveTransport));
        for (auto byte : sample.raw) assert(!byte);
        n48live::capture(invalid, stopped, n44, sample);
        assert(invalid.writes == 1 && sample.reason == reason);
    }
}

int main() {
    readings();
    profilesAndErrors();
    puts("RX 9060 XT TABLE5, PerformanceStatistics and expiry checks passed");
}
