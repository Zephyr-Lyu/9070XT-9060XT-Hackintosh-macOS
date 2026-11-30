#include "vcn_discovery.h"
#include "vcn_firmware.h"
namespace n48vcn {
static uint16_t u16(const uint8_t *p) { return uint16_t(uint16_t(p[0]) | uint16_t(p[1])<<8); }
static uint32_t u32(const uint8_t *p) { return uint32_t(u16(p)) | uint32_t(u16(p+2))<<16; }
// Reviewer (909), from the pinned Linux v6.19 sources:
//  include/discovery.h:36-44   table index HARVEST_INFO = 2; :48-54 table_info { u16 offset, checksum, size, padding } (8 bytes);
//  :56-65 binary_header: table_list starts at byte 12 (version_major 1) -> HARVEST_INFO entry at byte 28;
//  :31 signature 0x56524148; :355-369 harvest_table = { u32 signature, u32 version, { u16 hw_id, u8 number_instance, u8 reserved } list[32] }
//  = 136 bytes; amdgpu_discovery.c:573-592 checks signature and the 16-bit byte sum over sizeof(struct harvest_table);
//  :746-770 offset 0 -> "invalid harvest table offset", nothing harvested; the list ends at the first hw_id 0; VCN_HWID entries mark
//  number_instance as harvested.
static const char *harvest(const uint8_t *p, size_t n, Discovery &d) {
    constexpr size_t kTable=136;
    const size_t off=u16(p+28);
    for (unsigned k=0;k<d.count;++k) d.instance[k].harvest=Harvest::Active;
    d.harvestTable=0; d.harvestVersion=0;
    if (!off) return nullptr;
    if (off>n || kTable>n-off) return "harvest-table-range";
    if (u32(p+off)!=0x56524148u) return "harvest-table-signature";
    uint16_t sum=0;
    for (size_t j=off;j<off+kTable;++j) sum=uint16_t(sum+p[j]);
    if (sum!=u16(p+30)) return "harvest-table-checksum";
    d.harvestTable=1; d.harvestVersion=u32(p+off+4);
    for (unsigned i=0;i<32;++i) {
        const uint8_t *e=p+off+8+4*i;
        const uint16_t hw=u16(e);
        if (!hw) break;
        if (hw!=12) continue;
        for (unsigned k=0;k<d.count;++k)
            if (d.instance[k].ip.instance==e[2]) d.instance[k].harvest=Harvest::Harvested;
    }
    return nullptr;
}
const char *discover(const uint8_t *data, size_t size, Discovery &out) {
    out={};
    IpDiscovery disc;
    if (!disc.init(data,size)) return "invalid-discovery-binary";
    const uint8_t *p=data+disc.binaryOffset();
    size_t n=u16(p+10);
    // This board's supplied log shows binary 1.3. Do not guess layouts
    // beyond the 32-bit ip_v3 records handled by the existing parser.
    if (u16(p+4)!=1) return "unsupported-binary-version";
    const size_t table=u16(p+12), tableBytes=u16(p+16);
    if (table>n || tableBytes>n-table || tableBytes<80) return "ip-table-range";
    uint16_t sum=0;
    for (size_t j=table;j<table+tableBytes;++j) sum=uint16_t(sum+p[j]);
    if (sum!=u16(p+14)) return "ip-table-checksum";
    out.tableVersion=u16(p+table+4);
    if (out.tableVersion!=3) return "unsupported-ip-table-version";
    if (u16(p+table+12)!=1) return "unsupported-die-count";
    const size_t die=u16(p+table+16), end=table+tableBytes;
    if (die<table+80 || die>end || end-die<4 || u16(p+die)!=0) return "die-range";
    const uint16_t ips=u16(p+die+2);
    size_t at=die+4;
    Discovery d={}; d.tableVersion=out.tableVersion;
    for (uint16_t j=0;j<ips;++j) {
        if (at>end || end-at<8) return "ip-record-range";
        size_t bytes=8u+4u*p[at+3];
        if (bytes>end-at) return "base-array-range";
        if (u16(p+at)==12) { // soc15_hw_ip.h:33-34, UVD_HWID == VCN_HWID
            if (d.count==2) return "more-than-two-vcn-instances";
            if (p[at+3]>IpDiscovery::MaxBases) return "too-many-base-segments";
            auto &v=d.instance[d.count];
            if (!disc.ipAt(j,v.ip)) return "ip-parser-disagreement";
            for (unsigned k=0;k<d.count;++k)
                if (d.instance[k].ip.instance==v.ip.instance) return "duplicate-instance";
            // amdgpu_discovery.c:1579-1598 uses the separate HARVEST_INFO
            // table on GC12, NOT ip_v1.harvest or revision capability bits:
            // filled in by harvest() below once every record is collected.
            v.harvest=Harvest::Unknown;
            ++d.count;
        }
        at+=bytes;
    }
    if (!d.count) return "vcn-entry-absent";
    if (const char *e=harvest(p,n,d)) return e;
    out=d;
    return nullptr;
}
const char *loadEligibility(const Discovery &d) {
    if (!d.count || d.count>2) return "instance-count";
    bool active=false;
    for (unsigned i=0;i<d.count;++i) {
        const auto &v=d.instance[i];
        if (v.ip.major!=5 || v.ip.minor!=0 || (v.ip.revision&0x3f)!=0)
            return "embedded-blob-does-not-match-measured-ip";
        if (!firmwareType(v.ip.instance)) return "unsupported-instance-number";
        if (v.harvest==Harvest::Unknown) return "harvest-unknown";
        if (v.harvest==Harvest::Active) active=true;
    }
    return active ? nullptr : "all-instances-harvested";
}
}
