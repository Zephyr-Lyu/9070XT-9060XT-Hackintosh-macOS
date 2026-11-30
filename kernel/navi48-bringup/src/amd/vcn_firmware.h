#pragma once
#include <stddef.h>
#include <stdint.h>

namespace n48vcn {
// common_firmware_header, amdgpu_ucode.h:30. No packed casts or allocation.
struct Firmware {
    uint32_t fileBytes, headerBytes, version, payloadBytes, payloadOffset, crc;
    uint16_t headerMajor, headerMinor, ipMajor, ipMinor;
    uint32_t stagingBytes, cacheBytes;
};
enum class FirmwareError : uint32_t {
    Ok, Missing, Short, FileSize, HeaderSize, HeaderVersion, IPVersion,
    PayloadRange, Alignment, CRC
};
FirmwareError validate(const uint8_t *, size_t, Firmware &);
const char *firmwareError(FirmwareError);
// Only the fetched VCN5 naming family is supported; unknown versions stop.
const char *firmwareName(uint8_t major, uint8_t minor, uint8_t rawRevision);
uint32_t firmwareType(unsigned instance); // 0 -> VCN, 1 -> VCN1; else 0
bool registerAddress(uint32_t base, uint32_t offset, uint64_t apertureBytes,
                     uint32_t &dword);
}
