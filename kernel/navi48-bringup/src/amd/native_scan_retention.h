#pragma once
// Session-lock protected, zero-initialized and sticky for the entire session.
// A BO may lose its software record before close, so BO-local pinLeak is not
// sufficient to preserve the VM tree and prevent VMID reuse at close.
namespace n48native { namespace scanretention {
struct State {
 bool unresolved;
 void note_unverified() { unresolved = true; }
 bool retain_context(bool gpu_unretired) const { return unresolved || gpu_unretired; }
};
} }
