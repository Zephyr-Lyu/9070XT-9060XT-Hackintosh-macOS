// Temperature sources for the six VirtualSMC keys. SMC callbacks only read snapshots.
#pragma once
#include <stdint.h>

namespace n48temp {
enum class Sensor { HotSpot, Memory, Edge, SecondDie };
struct Key {
	char name[5];
	Sensor sensor;
};

// VirtualSMC looks up keys by binary search in this order.
constexpr Key keys[] = {
	{"TG0D", Sensor::HotSpot}, {"TG0M", Sensor::Memory}, {"TG0P", Sensor::Edge},
	{"TG0d", Sensor::HotSpot}, {"TG0p", Sensor::Edge}, {"TG1d", Sensor::SecondDie}
};

inline uint8_t celsius(uint64_t value) {
	return value <= 125 ? static_cast<uint8_t>(value) : 0;
}

struct alignas(8) Sample {
	uint32_t seconds;
	uint8_t hot, memory, edge;
	bool direct;
};
static_assert(sizeof(Sample) == 8, "one atomic x86_64 snapshot");

template<class Read> Sample readStatistics(uint32_t seconds, bool direct, Read read) {
	const auto hot = celsius(read("Hot Spot Temperature(C)"));
	const auto memory = celsius(read("Memory Temperature(C)"));
	const auto edge = celsius(read("Edge Temperature(C)"));
	// A missing temperature in a later sample must not switch TG1d to another sensor.
	return {seconds, hot ? hot : celsius(read("Temperature(C)")), memory, edge,
	        direct || hot || memory || edge};
}

class Cache {
	Sample stats{}, legacy{};
public:
	void publish(Sample value) { __atomic_store(&stats, &value, __ATOMIC_RELEASE); }
	void publishLegacy(Sample value) { __atomic_store(&legacy, &value, __ATOMIC_RELEASE); }
	uint8_t read(Sensor sensor, uint32_t now) const {
		Sample sample{};
		__atomic_load(&stats, &sample, __ATOMIC_ACQUIRE);
		if (sensor == Sensor::HotSpot) return now - sample.seconds < 4 ? sample.hot : 0;
		if (sample.direct) {
			if (now - sample.seconds >= 4) return 0;
			return sensor == Sensor::Edge ? sample.edge : sample.memory;
		}
		// Older RX 9070 XT installations feed edge and memory via local.n48smu.
		__atomic_load(&legacy, &sample, __ATOMIC_ACQUIRE);
		if (now - sample.seconds >= 12) return 0;
		return sensor == Sensor::Memory ? sample.memory : sample.edge;
	}
};
} // namespace n48temp
