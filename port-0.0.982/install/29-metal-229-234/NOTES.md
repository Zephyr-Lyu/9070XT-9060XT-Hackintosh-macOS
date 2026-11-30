# Navi48Metal 229 - 234 (28 Nov 2026)

Each folder holds the install / rollback script of one step and its source patch against the step before.
Every install script goes through `r982d/install-metal.sh` (signs the bundle with this Mac's key, updates the
desktop manifest; restart afterwards). `metal/navi48metal/Navi48Device.m` + `n48_xlate.h` in this commit are 234;
rebuilt from them, the code section is byte for byte the installed 234. The bundled libvulkan_radeon and
libn48xlate are unchanged since 228.

| Step | What it fixes |
|---|---|
| 229 | False colours for a moment at the login screen and on the second monitor with the 10-bit desktop (`rdna4-hdr=255`): an `l10r` display surface is now copied into its scanout slot as ARGB8888 (one converting blit), except the main DisplayPort monitor's frame in HDR mode. Cause: the kernel scans the DP plane as format 8 during every rate operation (the boot's 160 Hz round), and the other instances have no 10-bit plane format. Kill file `/private/tmp/n48m-noconv10`. |
| 230 | OpenGL apps showed their neighbours' images (LoL client icons): `-isComplete` answered YES before the GPU was done, so Apple's GL layer reused staging buffers too early. |
| 231 | Google Maps in Edge stayed black: views of 3D textures were refused for non-GL clients (nil view -> WebGL context lost). 3D views now follow the GL view rules for every client. |
| 232 | Maps without land / water: ANGLE's 3D mipmap kernel declares writable textures it does not bind; the whole command buffer was refused. An unbound writable texture now gets another bound storage texture of the same dispatch as a stand-in (never written). |
| 233 | Maps fills: integer vertex formats feeding float shader inputs are read as SSCALED / USCALED; depth / stencil texture views can be attachments. |
| 234 | MSAA WebGL on 1x monitors: the varying reader gets the pipeline's raster sample count (`air.get_num_samples`). |

`webgl-tests/` are the small WebGL pages used to find 232 - 234 (open in Edge; each prints its result).
Verified by the owner on 28 / 29 Nov: no false colours at login or on monitor 2 (229), Maps complete in Edge (234).
