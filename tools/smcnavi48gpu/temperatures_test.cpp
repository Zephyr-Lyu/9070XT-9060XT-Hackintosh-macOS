// Test temperature mapping, expiry and the older service-based source.
#include "src/temperatures.hpp"
#include <cassert>
#include <cstring>
#include <map>
#include <string>

int main() {
	using namespace n48temp;
	Cache cache;
	std::map<std::string, uint64_t> values = {
		{"Temperature(C)", 47}, {"Hot Spot Temperature(C)", 48},
		{"Memory Temperature(C)", 42}, {"Edge Temperature(C)", 44}
	};
	auto read = [&](const char *key) { return values[key]; };
	assert(cache.read(Sensor::HotSpot, 1) == 0);
	cache.publishLegacy({1, 0, 56, 51, false});
	assert(cache.read(Sensor::SecondDie, 2) == 51);
	assert(cache.read(Sensor::Memory, 2) == 56);
	assert(cache.read(Sensor::Edge, 13) == 0);
	const auto sample = readStatistics(15, false, read);
	assert(sample.direct);
	cache.publish(sample);
	const std::map<std::string, unsigned> expected = {
		{"TG0D", 48}, {"TG0M", 42}, {"TG0P", 44}, {"TG0d", 48}, {"TG0p", 44}, {"TG1d", 42}
	};
	assert(sizeof(keys) / sizeof(*keys) == expected.size());
	const char *previous = "";
	for (const auto &key : keys) {
		assert(strcmp(previous, key.name) < 0);
		previous = key.name;
		assert(cache.read(key.sensor, 16) == expected.at(key.name));
		assert(cache.read(key.sensor, 19) == 0);
	}
	values["Hot Spot Temperature(C)"] = 65535;
	values["Memory Temperature(C)"] = 0;
	values["Edge Temperature(C)"] = (1ull << 32) + 45;
	cache.publishLegacy({20, 0, 52, 43, false});
	cache.publish(readStatistics(20, sample.direct, read));
	assert(cache.read(Sensor::HotSpot, 20) == 47);
	assert(cache.read(Sensor::SecondDie, 20) == 0);
	assert(cache.read(Sensor::Edge, 20) == 0);
	values.clear();
	cache.publish(readStatistics(21, sample.direct, read));
	assert(cache.read(Sensor::HotSpot, 21) == 0);
	assert(cache.read(Sensor::Memory, 21) == 0);
}
