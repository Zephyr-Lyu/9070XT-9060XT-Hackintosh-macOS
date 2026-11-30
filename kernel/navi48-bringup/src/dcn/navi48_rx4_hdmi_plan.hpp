#pragma once
#include "../vendor/rx4darwin/modeset.hpp"
#include "navi48_hdmi_registers.h"
// Plan generation; navi48_rx4_executor.hpp executes via a supplied IO owner.
// Neither is registered with live hardware or a complete recovery owner.
// The registered worker must still supply captured baseline, owner, SCDC and
// firmware transport, complete snapshot restore and measured verification.
namespace n48rx4 {
struct Step { ModeSet::Step op; uint32_t write_zero; };
struct Plan {
 Step steps[192];unsigned count;
 Dmub::Cmd commands[4];unsigned commands_count;uint32_t mode;
};
// Caller-owned scratch avoids putting the upstream plan on a kernel stack.
bool build(uint32_t mode,const Edid::DetailedTiming &from, bool sink_scdc, bool from_hdmi,
           ModeSet::Plan &scratch,Plan &out);
}
