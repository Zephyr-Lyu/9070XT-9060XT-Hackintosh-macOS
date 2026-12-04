#ifndef N48_HDMIEDID_FLOW_H
#define N48_HDMIEDID_FLOW_H
#include "navi48_hdmiedid_pure.h"
#include "navi48_dispread_flow.h"
namespace n48he {
struct Capture {
    uint8_t raw[256];
    uint32_t readBytes, status[2];
    bool released[2];
};
// Caller holds the existing DDC single-flight flag for BOTH blocks. At most
// two transactions of 40 ms each, never a retry, no E-DDC segment write.
template<class E> inline void acquire(E &e, Capture &c, uint32_t line = 3u) {      // 0.1.110: line = the HDMI route's DDC line (2 on an RX 9060 XT)
    c = {}; c.status[0]=c.status[1]=N48DR_NO_DATA;
    for (uint32_t block=0; block<2u; ++block) {
        const n48dr::DdcResult r = n48dr::ddc_read(e,line,block);
        c.status[block]=r.status; c.released[block]=r.released;
        if (r.status != N48DR_OK || !r.released || n48dr_arb_entry(r.arbAfter) != N48DR_OK) break;
        for (unsigned i=0; i<128u; ++i) c.raw[block*128u+i]=r.data[i];
        c.readBytes+=128u;
        if (block == 0u && (!Edid::baseBlockValid(c.raw,128u) || c.raw[18] != 1u || !c.raw[126])) break;
    }
}
}
#endif
