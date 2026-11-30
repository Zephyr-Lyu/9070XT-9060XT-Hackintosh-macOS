#include "vcn_firmware.h"
namespace n48vcn {
static uint16_t u16(const uint8_t *p) { return uint16_t(uint16_t(p[0]) | uint16_t(p[1]) << 8); }
static uint32_t u32(const uint8_t *p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
FirmwareError validate(const uint8_t *p, size_t n, Firmware &out) {
    out = {};
    if (!p || !n) return FirmwareError::Missing;
    if (n < 32) return FirmwareError::Short;
    Firmware f = {};
    f.fileBytes=u32(p); f.headerBytes=u32(p+4);
    f.headerMajor=u16(p+8); f.headerMinor=u16(p+10);
    f.ipMajor=u16(p+12); f.ipMinor=u16(p+14);
    f.version=u32(p+16); f.payloadBytes=u32(p+20);
    f.payloadOffset=u32(p+24); f.crc=u32(p+28);
    if (n != f.fileBytes) return FirmwareError::FileSize;
    if (f.headerBytes != 32) return FirmwareError::HeaderSize;
    if (f.headerMajor != 1 || f.headerMinor != 0) return FirmwareError::HeaderVersion;
    if (f.ipMajor != 5 || f.ipMinor != 0) return FirmwareError::IPVersion;
    // Stricter than Linux's file-size-only validator. Require the single
    // payload to end at EOF, without overflow in either page alignment.
    if (f.payloadOffset < f.headerBytes || f.payloadOffset > n ||
        !f.payloadBytes || f.payloadBytes != n-f.payloadOffset ||
        f.payloadBytes > UINT32_MAX-4103u) return FirmwareError::PayloadRange;
    if ((f.payloadOffset | f.payloadBytes) & 3) return FirmwareError::Alignment;
    uint32_t crc=~0u;
    for (size_t i=f.payloadOffset; i<n; ++i) {
        crc ^= p[i];
        for (unsigned b=0; b<8; ++b) crc=(crc>>1) ^ (0xedb88320u & (0u-(crc&1u)));
    }
    if (~crc != f.crc) return FirmwareError::CRC;
    f.stagingBytes=(f.payloadBytes+4095u)&~4095u;
    // vcn_v5_0_0_mc_resume: ALIGN(ucode_size_bytes + 8, 4096).
    f.cacheBytes=(f.payloadBytes+8u+4095u)&~4095u;
    out=f;
    return FirmwareError::Ok;
}
const char *firmwareError(FirmwareError e) {
    switch (e) {
    case FirmwareError::Ok: return "ok";
    case FirmwareError::Missing: return "optional-blob-absent";
    case FirmwareError::Short: return "short-header";
    case FirmwareError::FileSize: return "file-size";
    case FirmwareError::HeaderSize: return "header-size";
    case FirmwareError::HeaderVersion: return "header-version";
    case FirmwareError::IPVersion: return "header-ip-version";
    case FirmwareError::PayloadRange: return "payload-range";
    case FirmwareError::Alignment: return "payload-alignment";
    case FirmwareError::CRC: return "payload-crc";
    }
    return "unknown";
}
const char *firmwareName(uint8_t major, uint8_t minor, uint8_t rawRevision) {
    // amdgpu_discovery.c:1434-1459 removes capability bits before naming.
    if (major!=5 || minor!=0) return nullptr;
    switch (rawRevision & 0x3f) {
    case 0: return "amdgpu/vcn_5_0_0.bin";
    case 1: return "amdgpu/vcn_5_0_1.bin";
    default: return nullptr;
    }
}
uint32_t firmwareType(unsigned instance) { return instance==0 ? 13u : instance==1 ? 58u : 0u; }
bool registerAddress(uint32_t base, uint32_t offset, uint64_t bytes, uint32_t &dw) {
    dw=0;
    uint64_t sum=uint64_t(base)+offset;
    if (!base || sum>UINT32_MAX || (sum+1)*4>bytes) return false;
    dw=uint32_t(sum); return true;
}
}
