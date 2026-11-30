// DP51-BEGIN
#pragma once
#include <stdint.h>
namespace n48dp51 {
// Identification is diagnostic only. No skipped row, clock ownership grant or
// synthetic secondary frame count is enabled for this unqualified candidate.
enum Layout : uint32_t { Unknown, OneDisplay, Pipe1Dp, Pipe2Hdmi165, Pipe2HdmiOwn, Pipe2Other };
constexpr Layout layout(bool noHdmi, bool pipe1, uint32_t h, uint32_t v) {
    return noHdmi ? (pipe1 ? Pipe1Dp : OneDisplay) : pipe1 ? Unknown :
           h == 2079u && v == 1135u ? Pipe2Hdmi165 : h == 2199u && v == 1124u ? Pipe2HdmiOwn : Pipe2Other;
}
constexpr const char *name(Layout l) {
    return l == OneDisplay ? "one display" : l == Pipe1Dp ? "pipe-1 DP" : l == Pipe2Hdmi165 ? "pipe-2 HDMI165" :
           l == Pipe2HdmiOwn ? "pipe-2 HDMI-own-timing (unqualified)" : l == Pipe2Other ? "pipe-2 HDMI raster unqualified" : "unknown";
}
// Task 54: the relative watermark sweep passes against the proven pipe-1
// layout. Its live OTG1 PSTATE word is absent from the supplied evidence.
constexpr const char *own_refusal() { return "HDMI-own-timing unqualified: live pipe-1 PSTATE precedent missing"; }
// Invoked under the shared display-operation admission, immediately before the
// rate engine. A cached high rate/failed return or mismatched live raster refuses.
constexpr bool hdmi_rate_change(bool bootOrReturned60, uint32_t h, uint32_t v, uint32_t control) {
    return bootOrReturned60 && h != UINT32_MAX && v != UINT32_MAX && control != UINT32_MAX &&
           (control & 1u) && (h & 0x7fffu) == 3999u && (v & 0x7fffu) == 2221u;
}
} // namespace n48dp51
// DP51-END
