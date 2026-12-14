# Vulkan in a window: RDNA4's own RADV for games

The Metal driver's RADV (inside Navi48Metal.bundle) has no window system. This builds a second, separate
`libvulkan_radeon.dylib` with VK_KHR_surface / VK_EXT_metal_surface / VK_KHR_swapchain, so a Vulkan game can draw
with RADV directly instead of going through MoltenVK and the Metal driver. It is installed to `/usr/local/navi48/vulkan`
and used only by game copies made with **RDNA4 Vulkan Games** (`services/navi48/vulkan/rdna4-vk-game.sh`); nothing else
loads it, and the bundle's own library is not touched.

## Patches (on top of Mesa f5cb8ee + `../radv-darwin.patch` + `../new-files` + `../radv-gfx1200-runtime.patch`)
| patch | what |
|---|---|
| 0003-0005 | from RX4Darwin (AMDRadeonRDNA4.kext v0.4.0, BSD-3-Clause, (c) 2026 Sunneva N. Mariu): headless swapchains, windows through VK_EXT_metal_surface (CPU-image path), no sparse resources |
| 0006 | present: each swapchain buffer imported into the Metal device once; the render wait + blit on a worker thread |
| 0007 | zero copy: drawables >= 16 MiB: the swapchain image is copied on the GPU into the IOSurface's shared VRAM shadow (kernel selectors 48/49, since 0.0.963), the record is marked current for the surface's seed, then presented; smaller drawables: copied straight into the surface's pages, seed bumped |
| 0008 | no compute queue (the kernel runs IBs on the GFX ring only and refuses compute IBs); `MESA_WSI_METAL_FPS=1` prints presents per second; a refused submit is logged |
| 0009 | Euro Truck Simulator 2 allocates 512 MiB blocks in a loop when its 4096×4096 reflection cubemap needs 512 MiB plus 256 KiB on RADV. For this image in `eurotrucks2`, RADV allocates the full backing store at image creation and releases it at destruction. The game reserves one alignment unit in its own block. |

Switches: `MESA_WSI_METAL_ZC=0` (no zero copy), `MESA_WSI_METAL_SYNC=1` (the original per-frame path), `RADV_DARWIN_COMPUTE_QUEUE=1`.

## Build (Command Line Tools are enough; meson >= 1.4 from a Python >= 3.10)
```
meson setup build mesa --cross-file mesa/cross-x86_64.ini -Dvulkan-drivers=amd -Dgallium-drivers= -Dplatforms=macos \
  -Dglx=disabled -Degl=disabled -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dllvm=disabled -Dvideo-codecs= \
  -Dzstd=disabled -Dexpat=disabled -Dxmlconfig=disabled -Dbuild-tests=false -Dbuildtype=debugoptimized
ninja -C build src/amd/vulkan/libvulkan_radeon.dylib
strip -S build/src/amd/vulkan/libvulkan_radeon.dylib
```

## Measured (RX 9070 XT, 2 Dec 2026)
Test window, immediate mode, fps RADV / MoltenVK: 4K light 622 / 555, 4K 400 draws 344 / 52, 1440p 400 draws 407 / 111,
1440p light 575 / 698 (below the 16 MiB shadow size). Euro Truck Simulator 2 (2632x1485, same copy, Metal HUD): RADV 75-102,
MoltenVK 54-69.
