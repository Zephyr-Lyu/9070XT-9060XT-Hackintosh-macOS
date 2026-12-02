# Third-party components in this release

| Component | Where in the release | Licence | Text |
|---|---|---|---|
| AMD GPU firmware (gc_12_0_x, psp_14_0_x, smu_14_0_x, sdma_7_0_x, dcn_4_0_1, vcn_5_0_0) from linux-firmware 7f7e8052 | `kernel/navi48-bringup/firmware/` (embedded in Navi48Bringup.kext) | AMD redistributable firmware licence | AMD-firmware-LICENSE.amdgpu.txt, AMD-VCN-firmware-LICENSE.txt |
| Lilu 1.7.2 (acidanthera), unmodified release | EFI/OC/Kexts/Lilu.kext | BSD-3-Clause | Lilu-LICENSE.txt |
| AMFIAnchor 0.1.2 (b00t0x), unmodified release; its signing-ca.cnf + make_injector.py | EFI/OC/Kexts/AMFIAnchor.kext; installer | BSD-3-Clause | AMFIAnchor-LICENSE.txt |
| OpenShell.efi from OpenCore 1.0.7 (acidanthera), unmodified | EFI/OC/Tools/RDNA4/RDNA4Remove.efi | BSD-3-Clause (OpenCorePkg) | OpenCore-LICENSE.txt |
| Python 3.12.16 (python-build-standalone 20261110), slimmed | /usr/local/navi48/python | PSF License + bundled libraries' licences | Python-PSF-LICENSE.txt |
| rcodesign / apple-codesign 0.29.0, unmodified release binary | installer (signs on the user's Mac) | MPL-2.0 | rcodesign-MPL-2.0-COPYING.txt |
| Mesa RADV (Vulkan driver) with the project's Darwin patches | Navi48Metal.bundle/Contents/Resources/libvulkan_radeon.dylib | MIT (+ per-file licences listed by Mesa) | Mesa-license.rst, Mesa-licenses/ |
| metal2vulkan (Anees Iqbal) fork, with NullMoth Systems' and this project's modifications (all LGPL) | libn48xlate.dylib (Metal bundle and /usr/local/navi48) | LGPL-3.0-or-later | metal2vulkan-LGPL-3.0-LICENSE.txt, GPL-3.0-text.txt; complete source in `translator/metal2vulkan/` |
| SPIRV-Tools spirv-val (Khronos) | /usr/local/navi48/spirv-val | Apache-2.0 | SPIRV-Tools-Apache-2.0-LICENSE.txt |
| Mesa RADV with VK_EXT_metal_surface windows: RX4Darwin's Mesa patches 0008-0010 (Sunneva N. Mariu, AMDRadeonRDNA4.kext v0.4.0) and this project's changes (`mesa/vulkan-window/`) | /usr/local/navi48/vulkan/libvulkan_radeon.dylib | MIT (Mesa) / BSD-3-Clause (RX4Darwin patches) | Mesa-license.rst, RDNA4FB-BSD-3-LICENSE.txt (same author and licence) |
| RDNA4FB (Sunneva N. Mariu), with this project's changes | /Library/Extensions/RDNA4FB.kext | BSD-3-Clause | RDNA4FB-BSD-3-LICENSE.txt |
| Navi48 bring-up kext base (the Navi48 project / Cobalt64) and Navi48-MacOS user-space base | Navi48Bringup.kext, Navi48Accel.kext, Navi48Metal.bundle, tools | BSD-3-Clause / MIT | Navi48-bringup-BSD-3-LICENSE.txt, Navi48-MacOS-MIT-LICENSE.txt |
| Linux amdgpu-derived register headers and code | Navi48Bringup.kext | MIT (per file; GPL-2.0 alternatives where noted in the source) | in the source files |
| vcn-video-decoders (DrogaBox and Izzy, github.com/wh0ami7/vcn-video-decoders), ported and changed | AV1 OBU / frame-header parser: `video/va-bridge/src/av1_stream.c`, `video/va-bridge/include/av1_stream.h` (from `vcnav1/av1parse.c`); VideoToolbox plug-in structure (plug-in object, private CoreMedia / VideoToolbox SPI declarations, decode-queue threading): `video/vtav1/Navi48AV1Decoder.c` (from `vtav1/AV1VCNDecoder.c`); structure of the VP9 decoder class in the same file (vpcC refusal rules, hidden-frame samples, VTRating against AppleGVAVPXDecoder; from `vtvp9/VP9VCNDecoder.c`); YouTube userscript: `tools/youtube-av1/youtube-prefer-av1.user.js` (+ the AV1 setting) | MIT | vcn-video-decoders-MIT-LICENSE.txt |
| Mesa AMD VCN decode code (`src/amd/common/ac_vcn_dec.h`, `ac_vcn_dec.c`, `ac_vcn_av1_default.h`, `ac_vcn_vp9_default.h`; Advanced Micro Devices, Inc.), copied or ported | Navi48Bringup.kext: `kernel/navi48-bringup/src/amd/vcn_decode_wire.h`, `vcn_vp9_default.h`, `vcn_av1_default.h` (unchanged), `vcn_service_av1.cpp` (AV1 default frame contexts); Navi48AV1Decoder.bundle / Navi48VADriver: `video/va-bridge/include/av1_wire.h`, `video/va-bridge/src/av1_grain.c`, the AV1 message build in `video/va-bridge/src/av1_stream.c`. The AV1 host tests extract Mesa's own functions from a local Mesa tree at test time (nothing of it is committed) | MIT | in the source files; Mesa-license.rst |

Not included on purpose: Apple software of any kind, the reference machine's signing keys or certificates.
This project's own code: MIT (see LICENSE).
