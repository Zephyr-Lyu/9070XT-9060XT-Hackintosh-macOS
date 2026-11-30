#pragma once
#include "../ipdiscovery.hpp"
namespace n48vcn {
enum class Harvest : uint8_t { Unknown, Active, Harvested };
struct Instance {
    IpDiscovery::IpEntry ip;
    Harvest harvest;
};
struct Discovery {
    Instance instance[2];
    uint32_t count;
    uint16_t tableVersion;
    // Reviewer (909): HARVEST_INFO table of the binary header (Linux v6.19 include/discovery.h:36-44, 355-369).
    uint8_t harvestTable;   // 0 = table offset is zero (Linux logs it and harvests nothing), 1 = present and verified
    uint32_t harvestVersion;
};
// Parses the already captured buffer only; never reads device registers.
// No shared parser behavior is changed for the rest of the driver.
const char *discover(const uint8_t *, size_t, Discovery &);
const char *loadEligibility(const Discovery &);
}
