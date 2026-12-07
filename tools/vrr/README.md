# VRR helpers (rc7n)

- `vrrrestore.c`: runs after login (LaunchAgent `com.navi48.vrrrestore`, installed to `/usr/local/navi48/vrr/vrrrestore`).
  macOS saves a second display's Variable (Adaptive-Sync) mode but brings it back on the fixed mode after a restart;
  this puts the saved Variable mode back. Log `/private/tmp/rdna4-vrrrestore.log`, off: `touch /private/tmp/n48-novrrrestore`.
- `modes.c`: `modes` lists every display's modes (Variable rows marked), `modes <display> <hex id>` sets one.

Build: `clang -O2 -framework ApplicationServices -o vrrrestore vrrrestore.c` (same for `modes`).
