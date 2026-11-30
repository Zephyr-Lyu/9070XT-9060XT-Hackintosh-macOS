# Hardware video: two follow-ups from 24 Nov 2026 (maps made by two read-only agents; verify before relying on a line number)

## B. VP9 profile 2 (10-bit, YouTube HDR) - checklist
va-bridge = ~/rdna4-build/repo/video/va-bridge (NO tests/ and NO ref/ folder in any copy: `make` targets test/bundle need them; real ABI
header = kernel amd/vcn_service_abi.h). Kernel = hdr/k997/kernel/navi48-bringup/src/amd.
AppleGVA error today: "matchFunctionOutputFormat no match 2016686640: (x420)".
Bridge:
- src/n48avd.c:217-219 `fn_vp9 = fn_h264; subtype 0x1000` -> NV12 only. Give it fn_hevc's four outputs (output_count 4: NV12, x420
  0x78343230, 420f, xf20) (fn_hevc at 208-213). :412 `n48_bridge_start_vp9(c->bridge, w, h)` always profile 0 -> pass `ten`
  (HEVC: `ten = f->output.fourcc == 'x420' || 'xf20'` at :423, probe profile `ten ? 2 : 1` :426). decode_vp9 808-874 (target IOSurface at
  payload+0x1250, n48_surface_lock_view already handles x420: surface_iokit.c:7-31 sample=2, width in BYTES).
- src/vp9_stream.c:93 `if (profile != 0) return N48_VP9_BAD;` key frame 98-100, intra-only 106-110. Spec for profile 2: key frame
  color_config = ten_or_twelve_bit(1) [0 = 10-bit] + color_space(3) + (if != RGB) color_range(1), no subsampling bits; RGB invalid;
  intra-only with profile > 0 reads color_config before refresh_frame_flags. Store bit depth, reject 12-bit.
- src/validate.c:7-9 VP9 needs `!c->profile`; bridge.c:286 and :429 configs `{N48V_VERSION, N48V_CODEC_VP9, w, h, 0, 0, N48V_VP9_SLOTS, 0}`;
  bridge.c:285 `info.width != dst->width` (view width is BYTES -> x2 for P010), :306-307 source view width x2, :158 pitch check x2 only for
  HEVC profile 2; :360 `sample = config.profile==2 ? 2 : 1` (HEVC).
- struct n48v_vp9 (abi:99-108) has no bit depth: the channel is CREATE.profile.
Kernel:
- vcn_service_pure.h:48-49 createValid VP9 `!c.profile`; :42-43 hevc10()/rowBytes() HEVC only; layout VP9 :61-66 (pitch align(w,256),
  dpb align(dpbPitch*dpbH*3/2,4096)*max_dpb, hw = Vp9Context "8 bit"); HEVC10 :73-80 (pitch 2*align(w,128), dpb x2); outputValid :147.
- vcn_service_message.cpp:40-83 messageVp9 (8-bit pitches, dpbLumaAlignedSize = dpbPitch*dpbH, chroma_format 1, no bit depth fields);
  HEVC10 :111-116: dt_pitch=l.pitch/2, dt_uv_pitch=l.pitch/4, dpbLumaAlignedSize=dpbPitch*dpbH*2, chroma = dpbPitch*dpbH,
  bit_depth_luma/chroma_minus8=2, p010_mode=1, msb_mode=1.
- vcn_service_backend.inc:147-151 first byte check `(b0&0xf8)!=0x80` rejects profile 2 (0x90); output copy uses rowBytes (:224-225).
GVA: /usr/local/navi48/gva/vp9.plist (profile 0 only), hevc10.plist as the model; gva-boot.py vp9() :29-34 `codec('vp9', (0,0,939))`,
version-gated choice like hevc/hevc10 (kernel() >= (0,0,942)).

## A. Second monitor at any mode (VCN bracket at 160 Hz) - map
- Bracket: SMU PowerUpVcn/PowerDownVcn; only DCFCLK may move (DID reg 0x16e72; steady DID 24 = 750000 kHz for Pipe1Dp165, 25 = 720000 for
  Hdmi165; window 0x0a..0x16). DISPCLK/DPPCLK, DPREF, DTB, enable mask 11 and the four DPPCLK DTOs must stay. Pipe 1 shares DPPCLK/DCF.
- 165 Hz assumptions: vcn55_pure.h:7 (raster 2080x1136), :23-26 pipe1Dto words (computed: phase = ceil(255*base/ref), base 600000 or
  620689, ref 720000/750000 -> MODE-INDEPENDENT, keep), vcn55_dcn.inc:19/:35 (gRateMode != 4 parked bit), :54 :64 :132 :194 and
  vcn60_dcn.inc:131 (gRateMode == 4), vcn55_dcn.inc:158-160 :171-175 and vcn60_dcn.inc:146-148 (DP_DTO1 phase 389880000, modulo
  720000000, DET1 0x303, OTG1 VSTARTUP 55), vcn55_dcn.inc:114 :165-169 and vcn60_dcn.inc:102-104 (plane 1920x1080 pitch 1920, viewport
  0x04380780), vcn50_dcn.inc:128 frames(delta, us, 165).
- dp2 engine knows the current mode: dp2e::gRateMode (id in EDID order, NOT a rate), dp2e::gModes (Mode.t: pixelClockKHz, totals),
  timing(gModes, gRateMode, t), n48dp2r::milli_hz, dp2PixHzForRaster; phase it writes = pixelClockKHz*1000; modulo read live; VSTARTUP =
  image field 19 (gBoot60 for mode 1); size gD1Geom.surf. DET 192 KiB for every mode (0x303 stays).
- Minimal change: layout() accepts any pipe-1 raster equal to gModes[gRateMode]'s totals (dp2 up, no HDMI row); gRateMode == 4 ->
  != 0; snapshot expected phase / modulo / VSTARTUP / Hz / geometry at capture and compare against the snapshot. Keep strict: pipe1Dto,
  DET, main-pipe checks, enable mask, DCF/DPPCLK rules, mutation lease.
- Risks: the DCF excursion is only proven with pipe 1 at 165 Hz (other modes: different prefetch -> possible underflow on pipe 1 while
  DCF is low); model-image modes have no hardware evidence; mode 1 has no stored image unless gBoot60; several modes share totals
  (compare the pixel clock too). No tests cover vcn55 / vcn60.

## Progress 24 Nov 06:30
- B built, NOT installed: kernel tree hdr/k998 (0.0.998: vcn_service_pure.h vp9_10 / Vp9Context10 / layout / outputValid,
  vcn_service_message.cpp 10-bit fields, vcn_service_backend.inc first byte 0x90, abi comment) -> build-998 compiles.
  Bridge working copy video10/va-bridge (0.5.7 / 507: n48avd.c fn_vp9 four outputs + ten at creation, vp9_stream.c profile 2,
  validate.c, bridge.c sample factor + start_vp9(ten)); release build video10/out/Navi48VADriver.bundle (ad-hoc signed).
  Build recipe = Makefile rule n48rel: clang -arch x86_64 -std=c11 -Wall -Wextra -Werror -Wno-misleading-indentation -Iinclude
  -I<kernel amd> -O2 -g -fvisibility=hidden -DN48_DEFAULT_ON -bundle <14 sources, no creation_probe / avd_gate> -framework IOSurface
  -framework CoreFoundation -framework IOKit -lobjc (reproduces the installed 506 text section byte for byte from repo source).
  Test video10/tests/vp9_profile2_test.c PASS. Mesa reference checked (VirtualBox mirror of mesa 24.0.2 radeon_vcn_dec.c):
  profile 2 = p010_mode 1 + msb_mode 1 for a P010 target, bit_depth_minus8 = 2, ctx += 8*2*4096, tier-2 dpb sizes x3/2 (kernel uses
  x2 as its HEVC Main10 does).
  Still to do for B: GVA plist with profile 2 (/usr/local/navi48/gva + gva-boot.py version gate), install script, hardware test.
- A (second monitor any mode): not started in code.

## Progress 24 Nov 06:40 (both parts built, NOT installed; independent review running)
- A written in hdr/k998: vcn55_pure.h layout(..., pix1) + pipe1Mode + kPipe1ProvenHz 389880000; vcn55_dcn.inc: gRateMode != 0,
  vcn55CurrentLayout asks n48dp2r::pix_hz_for_raster, captured gV55P1Phase / gV55P1Vstartup / gV55P1Hz (capture step 8), RegistersHeld
  compares against them; vcn50_dcn.inc frames() with vcn55Pipe1Hz(); vcn60_dcn.inc SecondaryRateMode != 0 and PixelPhase == captured.
  Scope: any dp2 mode with pixel clock <= the proven 165 Hz one, plane still 1920x1080 (other sizes need navi48-dp2sizes: not covered).
- Tests: video10/tests/layout_test.cpp, vp9_profile2_test.c (both PASS).
- Stage: video10/stage = Navi48Bringup.kext 0.0.998, Navi48VADriver.bundle 507 (unsigned input), vp9_10.plist, gva-boot.py (gate
  kernel >= 0.0.998), install-k998.sh.in (@NEWK@ to fill after the last build), rollback-k998.sh, install-v10.sh, rollback-v10.sh,
  patches kernel-0.0.997-to-0.0.998.patch, vadriver-506-to-507.patch. Backups will be backup/preV10 (+ preV10-va).
- After install: test 1 = HDR YouTube (VP9.2) in Edge with HDR on: log "VP9 Info ... bitDepth 10" without "no match (x420)", VT decoder
  busy, renderer CPU low, picture right (risk: AppleGVA's VP9 payload offset +0x1250 for the target surface may differ for 10-bit).
  Test 2 = second monitor at 60 Hz (hdr/tools/setrate2 60), reload a video: Navi48,VCNServiceLastReply must say OK, monitor 2 must not
  flicker when the video starts / stops; then back to 165.

## 24 Nov 06:55 review done (nothing serious), package final, NOT installed
- Review notes worth a card test: an idle second slot (mode 1) is now admitted (was refused at layout); parked variant with a non-1080p
  base timing rests on the clock checks only; bound is on pixel clock, not active-pixel rate. Bridge: session bit depth comes from the
  output fourcc at creation, decode uses the stream's profile (a mismatch fails each frame with N48_ARGUMENT).
- Final kernel 0.0.998 sha256 933a9985...aa4588; stage/install-k998.sh filled. Roadmap item written: repo/docs/ROADMAP.md.
- Waiting for the user's yes to run video10/stage/install-v10.sh (admin dialog), then restart, then tests 1 and 2 above.

## 24 Nov 07:00 INSTALLED on the user's yes
Kernel 0.0.998 (UUID D1B27C29-4C89-3A45-9CE7-DADFD167D24B) on the WD EFI, manifest line updated; Navi48VADriver 507 signed and in
/Library/GPUBundles; vp9_10.plist + gva-boot.py in /usr/local/navi48/gva. Backups backup/preV10, backup/preV10-va. Undo
video10/stage/rollback-v10.sh. Waiting for the restart, then tests 1 (HDR VP9 in Edge) and 2 (second monitor at 60 Hz).

## 24 Nov 06:45 first boot on 0.0.998 / VADriver 507
- Guard verified 06:41:50, live160, gva log: vp9_10_published, hevc10_published. Edge plays the "HDR" YouTube video on the hardware decoder
  (VTDecoderXPCService busy, renderer ~7-30 %), user: "render sorunu kalktı". BUT the stream YouTube sent this time is 8-bit
  ("VP9 Info: bitDepth 8"), plane 8 bpc: the 10-bit VP9 path has NOT been exercised yet (no bitDepth 10 line since the boot).
- Kernel log: "vcn55: pipe 1 scans 389880000 Hz pixel clock, 165 Hz refresh (VSTARTUP 55): held through the bracket" (new capture works at 165).
- 60 Hz test: `setrate2 60` returned ok but the display was at 165 Hz again 12 s later and the kernel logged no 4 -> 1 rate change: while
  the VCN is powered the bracket holds the pipe-1 mutation lease, so a rate change of the second monitor is refused during video
  (design, not new). To test 60 Hz: stop every video, wait for the idle power-down (120 s), set 60 Hz, start a video.

## C. Video decode without the CPU copies (user, 24 Nov ~06:55: "üçünü yapalım") - started
Measured: VTDecoderXPCService ~47 % of a core on a 4K stream; `sample` shows only `__n48_nv12_copy_block_invoke` on the CPU (884 of
~2600 samples); the rest is the kernel's VRAM -> view copy inside the decode call. Plan in repo/docs/ROADMAP.md:
1 one copy (kernel writes into the locked IOSurface memory), 2 SDMA copy into imported IOSurface pages, 3 no copy (shadow binding).
Two Explore agents are mapping (a) the kernel output path / SDMA / host import / GART and (b) the Metal bundle's IOSurface texture
paths and the shadow mechanism. Nothing coded yet. Still untested from 0.0.998: a real 10-bit VP9 stream, monitor 2 at 60 Hz.

### C map (b): Metal bundle, IOSurface textures (agent report 24 Nov; line numbers in metal-build/src/Navi48Device.m, Metal 227)
- newTextureWithDescriptor:iosurface:plane: 12646 -> init 4785. Planes of 2/3-plane surfaces accepted (n48_plane.h n48pl_geom: plane
  bytesPerElement == format bpp -> R8/RG8 for NV12, R16/RG16 for P010; n48pl_bound). Whole allocation host-imported once per IOSurface
  (import cache n48_imp_get 1443, key id + base + size; RADV -> kernel selector 21).
- Path (a) 4987: LINEAR VkImage bound into the import at the plane offset when rowPitch == bpr, offset 0 and n48pl_bind_ok (plane
  offset multiple of the image alignment): no copy, GPU samples system pages over PCIe, no seed check.
  Path (b) 4992-5022: optimal image + upload (vkCmdCopyBufferToImage, n48_ios_touch 8334 / n48_ios_upload 8165) at first touch in EVERY
  command buffer that needs the contents (no IOSurfaceGetSeed check).
- Shadow path only when _shWhy == 0 (4966): import >= 16 MiB, 4/8 bpp, plane offset 0 and planeCount <= 1, not a display surface.
  BIND 48 {bo, sid, w|h<<32, bpr, pf, alloc, flags} (1596) -> 0 attached / 1 created / 2 none / 3 refused; apps may create only after
  WindowServer announced (SEED op 2, n48sh_latch 1508). SEED: 0 get (n48sh_current 1627: valid and record seed == IOSurfaceGetSeed),
  1 set (n48SHComplete 8642), 3 invalidate (replaceRegion 5212). Write-back to pages at the end of a writing command buffer (9143-9156)
  or n48SHFlush (8619). Opt-out after 3 page changes in 10 s (1535). Single plane only (n48sh_eligible_size 1662/1682).
- Biplanar video surfaces today: no shadow (pc > 1 -> _shWhy 5); plane textures take (a) or (b) per plane.
- No C exports in the bundle (995 ObjC symbols); a decoder plug-in can only dlsym RADV's radv_darwin_n48n_call / _bo_handle.
- Step 3 idea: per-plane shadows (plane offset/bpr/height in the key and the kernel record), no 16 MiB minimum for YUV, decoder binds
  the shadow and SEED-sets the surface seed after the decode fence; consumers bind the linear image to the shadow BO. Risks: CPU readers of
  the pages see stale pixels (thumbnails, screenshots, encoders) unless written back on demand; seed races; VRAM per pool surface; the
  3-in-10 s opt-out would trip with a seed bump per frame.

## C step 1+2 merged (24 Nov 07:10): the decoder writes the picture straight into the caller's surface - BUILT, not installed
Correction to the earlier picture: there was only ONE CPU copy (plug-in n48_nv12_copy view -> IOSurface); the VCN already wrote the
view through GART, and the kernel's fence wait is not a busy spin (4K30 VP9 measured: VTDecoderXPCService user 6.1 %, system 1.2 %;
tools hdr/tools/rus.c = proc_pid_rusage user/system split). The user's ~40 % was a 4K120 stream (120 x 12 MB copies a second).
Design (kernel 0.0.999 = hdr/k999, plug-in 0.5.8 = video10/va-bridge, out video10/out58): DECODE reserved bit 4 N48V_OUT_SURFACE (with
bit 1): output_offset = page-aligned user VA of the locked surface, output_pitch = its row bytes (multiple of 256, >= row bytes),
output_chroma_offset = plane 1 offset (multiple of 256, >= pitch * align(h,16)); native() wires the range on the caller's thread
(withAddressRange + prepare + collect_pages + BAR/above-DRAM refusal), job() points the slot's 32 MiB GART window at the pages
(gartWindow: PTEs through BAR0, HDP flush, MMHUB VMID-0 TLB flush), patches dt_pitch / dt_uv_pitch / dt_chroma_top_offset / dt_size
(messageSurface: decode struct at +56 H.264, +72 VP9/HEVC), RAII Window restores the view PTEs when job() returns. Reply/CREATE flag 2048
N48V_FLAG_SURFACE. Plug-in: surface_target() eligibility, skips n48_nv12_copy when the reply has 2048; off switch
/private/tmp/n48va-nosurface. Expected eligible: 4K (pitch 3840 = 15 x 256, packed chroma at 3840*2160); 1080p probably NOT (1920 not
a multiple of 256, and 1080 < 1088 rows) -> keeps the copy (1/4 of the 4K cost).
Tests video10/tests/surface_rules_test.cpp PASS. Stage video10/stage999 (install-v999.sh, rollback-v999.sh, install-k999.sh.in needs
@NEWK@). Review agent running. Step 3 (consumer side) not started.
- 07:20 first review of 0.0.999: 2 HIGH (unwiring pages the VCN may still reach after a failed restore / fence timeout -> kernel memory
  corruption; overrun past the wired range and past the 32 MiB window for streams coding more rows/cols), 2 MEDIUM (failed pointing still
  submitted; bit 4 without a view skipped outputValid and could stop all VCN sessions), 1 MEDIUM/LOW (MMHUB invalidate without the engine
  semaphore). All fixed (SurfaceOut.unsafe + Window submitted/fenced + sysBroken[idx] + wired.leak; surfaceMargin 96 rows; restore before
  submit; request() refuses bit 4 without sysOut; mmhubFlush0 with semaphore). Plug-in check mirrors the margin. Re-review running.
- 07:30 re-review: all five closed; NEW HIGH fixed: "rc != success" leak rule leaked ~25 MiB of wired pages on routine refusals
  (Busy/PspBusy retries, Argument) -> leak only on so.unsafe. Residual fixed: sysOpen skips sysBroken slots (no view advertised).
  Final kernel 0.0.999 sha256 5d6516b6...466b1b; package video10/stage999 complete (install-v999.sh). NOT installed.
  Test plan after install: 4K VP9 in Edge (and the built-in browser with av01 hidden): kernel log "surface output: the decoder writes
  the picture straight into the caller's surface (pitch ..., second plane at ...)", VTDecoderXPCService user CPU (hdr/tools/rus.c) vs
  6.1 % at 4K30 on 508's predecessor, picture correct (no green/garbled top rows), 1080p falls back (copy) cleanly.
- 07:35 INSTALLED on the user's yes: kernel 0.0.999 (UUID C9144849-E152-3E13-AB6F-A1910303B1F0) + Navi48VADriver 508. Backups
  backup/preV999, backup/preV999-va; undo video10/stage999/rollback-v999.sh. Waiting for the restart, then the test plan above.
- 07:25 first boot on 0.0.999 / 508 (guard verified 07:20:46): 10-bit VP9 hardware decode WORKS (log "VP9 Info ... bitDepth 10", no
  "no match (x420)"; 4K HDR: VTDecoderXPCService user 18.7 % + system 3.8 %, Edge renderer ~55 %, was > 400 %). Surface output did NOT
  engage: no kernel "surface output" line, sample still shows n48_nv12_copy -> the plug-in's surface_target refused the surface (reason
  unknown: likely the luma plane after a CoreVideo header, y_offset != 0). Built Navi48VADriver 0.5.9 (video10/va-bridge, out59,
  stage509/install-va509.sh = plug-in only + killall VTDecoderXPCService, no reboot): luma address = base + y_offset (must be
  page-aligned), chroma relative to it, and os_log lines (subsystem com.navi48.va category bridge): "surface output not used (why): base
  ... y_off ... uv_off ... pitch ... alloc ..." (first 6) / "surface output asked: ...". Waiting for the user's yes.

## 24 Nov 07:40 why copy-free decode never engaged, and kernel 0.1.0 / VADriver 0.5.10 (BUILT, not installed)
- VADriver 0.5.9 installed 07:26 (plug-in only, backup backup/preVA509). Its log: "surface output not used (luma not page-aligned): base
  0x111000000 y_off 32 uv_off 7372832 pitch 5120/5120 width 5120 height 1440". REAL surface layout (AppleGVA / VideoToolbox two-plane
  IOSurfaces, measured with video10/tools/vtdec): a 32-byte header, luma at base+32, pitch = exact row bytes (1920 for 1080p 8-bit,
  1088 for a 1080-wide VP9, 3840 for 1080p 10-bit and 4K 8-bit, 5120 for 1440p 10-bit), second plane at 32 + pitch * align(h,16)
  (1080 -> 1088 rows, 720 / 1440 / 2160 are multiples of 16), alloc a little larger. So 0.0.999's rule (page-aligned luma) can never
  hold: a GART window maps whole pages, the decoder must be told "page + 32".
- Kernel 0.1.0 = hdr/k100 (copy of k999 + kernel-0.0.999-to-0.1.0.patch in video10/stage100; build `make BUILD=build-100 -j8 all`, the
  WHOLE k999/kernel folder is needed: RDNA4FB, dcn41, dml, shadercache, xlat12 are siblings). Version 0.1.0 (not 0.0.1000: certain to
  parse everywhere; gva-boot.py compares tuples). output_offset = LUMA address, any multiple of 16, wired range starts at its page;
  pitch / plane distance multiples of 16; in-page part given in the target address (default) or with reserved bit 8
  N48V_SURFACE_PLANES as dt_luma_top_offset / dt_chroma_top_offset; safety = surfaceReach() (pitch rounded to 256, rows to 64, +96 rows,
  +1 page) inside the 32 MiB window; CREATE flag N48V_FLAG_SURFACE_ANY 4096. Test video10/tests/surface_rules_100_test.cpp PASS.
- VADriver 0.5.10 = video10/va-bridge (509 snapshot va-bridge-509): relaxations OFF by default (N48_SURF_PROVEN 0) and switched per
  session by letters in /private/tmp/n48va-surf: a (luma in page by address), o (by plane offsets), p (pitch multiples of 16);
  /private/tmp/n48va-hash = log a hash of the first 24 pictures of each session. A decode that FAILS in the kernel quarantines the
  decoder for the boot (uncertain) -> test one relaxation at a time, least risky first.
- Test rig (no window on screen): video10/tools/vtdec.m (VTDecompressionSession, hardware REQUIRED; prints a hash per picture);
  the binary must run under an allow-listed process name -> video10/tools/run/Resolve = hardware, video10/tools/vtdec = software
  (declined client). Hardware == software bit for bit today (H.264 720p/1080p/4K, HEVC 8-bit 1440p, HEVC 10-bit 1080p). VP9 has no
  software decoder here: reference = hardware with the plug-in's copy. video10/tools/surftest.sh <mode|copy|-> <file> [n] does it all.
  Clips used (local files, not in the repo): H.264 720p, H.264 1080p (pitch 1920), H.264 4K60, HEVC 8-bit 1440p, HEVC 10-bit 1080p,
  VP9 1080x1920 in an mp4 (pitch 1088).
- After the restart: surftest a on 720p H.264 first; then HEVC 1440p, HEVC10, 4K; then ap on 1080p H.264 and the VP9 clip; o only if a
  fails. Then 0.5.11 with the proven set built in (plug-in only, no restart) and CPU numbers with hdr/tools/rus.
- 07:50 review of 0.1.0 / 510: no HIGH, memory envelope holds. Fixed: L1 reach rounds the pitch to 512 (10-bit pitches count samples),
  L2 dt_size from the target address, L3 bottom offsets = top in plane-offset mode, L5 switch files ADD to the built-in set
  (/private/tmp/n48va-surf-a / -o / -p, names only via access(): the decoder service can see /private/tmp files (n48va-off works) but
  maybe not read them; -0 = forget the built-in set), M1 re-staged. Final kernel 0.1.0 sha256 2e7b7dbf...7b2596; package
  video10/stage100 (install-v100.sh = kernel on the WD EFI + manifest + VADriver 510; rollback-v100.sh). NOT installed, waiting for a yes.
- Baseline before 0.1.0 (copy path): user's 1440p HDR VP9 in Edge: VTDecoderXPCService user 18.6 % + system 4.1 %; vtdec with hashing,
  400 pictures: H.264 4K 44 fps, HEVC 1440p 87 fps, H.264 1080p 104 fps.
- 07:55 INSTALLED on the user's yes: kernel 0.1.0 (UUID D1EF9033-4149-35D3-9C83-7EDF8855DB92) + Navi48VADriver 510; backups backup/preV100, backup/preV100-va; undo video10/stage100/rollback-v100.sh. Waiting for the restart, then surftest (a first).

## 24 Nov 08:00-08:15 first boot on kernel 0.1.0 / VADriver 510 (guard verified 08:01:42): RESULTS
- (The 07:47 boot was verified at 07:48:38 but nobody logged in; the user restarted again at 08:00, shutdown cause 5 = clean.)
- Surface output WORKS and is bit-exact (surftest.sh, every picture against the software decoder): luma 32 bytes into its page given in
  the TARGET ADDRESS (mode a) for H.264 720p / 1080p / 4K, HEVC 8-bit 1440p, HEVC 10-bit 1080p; VP9 8-bit 1440p and 1080p60 (pitch
  1920) checked in the built-in browser with /private/tmp/n48va-hash against the copy path (24 pictures each; a first mismatch was
  YouTube serving another itag: compare only runs with the same itag in getStatsForNerds). Plane-offset mode (o) never needed.
- PITCH RULE from the card: 1280, 1920, 2560, 3840 right; 960 (H.264 960x1280) and 1088 (VP9 1080x1920) WRONG pictures -> the pitch
  must be a multiple of 128 samples (64 is not enough). No decode failed, no quarantine.
- BUT it is not a win on 0.1.0: decode-only speed (vtdec -nohash, 1500 pictures) surface vs copy: H.264 4K 171 vs 195 fps, HEVC
  1440p 390 vs 443, H.264 1080p 548 vs 581. Edge-like playback 4K60 VP9 (VTDecoderXPCService): copy user 10.3 % + system 2.1 %,
  surface user 0.8 % + system 9.3 %. The kernel wires ~3000 pages and walks them twice per 4K picture (0.4 us per page) = more than
  the parallel copy. No wired-page leak (vm_stat). Switch files removed: this boot runs the copy path as before.
- Kernel 0.1.1 = hdr/k101 (BUILT, not installed, review running): wired-surface cache in vcn_service_native.inc (64 entries, 1 GiB,
  keyed by client + session + task + address + bytes, validated by re-asking the first and last page, idle 4 s, dropped at DESTROY
  and in n1c_close; condemned when the decoder may still reach the pages), sysView[] = the view's page list kept per slot for the
  restore, CREATE flag N48V_FLAG_SURFACE_CACHE 8192. VADriver 0.5.11 = video10/va-bridge (510 snapshot va-bridge-510): pitch rule
  128 samples, address mode on by itself ONLY when the kernel has the cache flag. Patches in video10/stage101.
- After installing 0.1.1 + 511: repeat the three vtdec -nohash speed runs and the rus measurement; expect surface > copy. If not:
  touch /private/tmp/n48va-nosurface for the boot and ship a plug-in with the default off.
- Follow-up seen in passing (not mine): /var/log/navi48-apps.log says {"status": "disabled"} at every boot since at least 05:48
  (allow-list service off again; the early NVRAM list still admits the 87 known apps). Fix = r983/apps-reenable.sh (admin dialog).
- 08:35 review of 0.1.1: no HIGH. MEDIUM fixed: entries were released only at the owner's next decode (a paused player kept freed
  surfaces wired; XNU's object reaper waits on such a wiring) -> own thread_call timer (surfTick, 2 s idle) + lock-free claim protocol
  (surfTryRelease: CAS owner -> kSurfClaimed, then inUse / condemned; surfFind sets inUse then re-reads owner; InUse RAII in native()),
  surfaceStop() from the service teardown. LOW fixed in the plug-in: 256 rule again without SURFACE_ANY, chroma rule per sample size.
  Round-1 file kept in the scratchpad as vcn_service_native.inc.r1. Re-review of the protocol running. Stage scripts written in
  video10/stage101 (install-k101.sh.in needs @NEWK@ after the last build; kext + bundle not staged yet).
- GPU side, found 08:30 (WindowServer log): video planes take Metal path (b) = GPU upload per command buffer, because the luma plane's
  offset 32 is not a multiple of the linear image alignment 256 ("plane offset 32: LINEAR bind at that offset not possible"). So after
  0.1.1 the remaining copy is the GPU's own (system pages -> VRAM over PCIe). Removing it = step 3 (decoder target in VRAM / shadow).
- 08:50 re-review: no HIGH; MEDIUM fixed (inUse is a counter: a stray lookup can no longer clear another client's mark), L1 (inUse read before condemned), L2 (tick after teardown returns). Final kernel 0.1.1 sha256 f783afc07a65eb00c37a3537c73f1cfa4644f6aa0112c530e7f1a135451cc6ed; package video10/stage101 complete (install-v101.sh). NOT installed.
- 08:55 INSTALLED on the user's yes: kernel 0.1.1 (UUID 7856EC51-73F4-32F3-9A8E-925588D6E191) + Navi48VADriver 511; backups backup/preV101, backup/preV101-va; undo video10/stage101/rollback-v101.sh. After restart: vtdec -nohash speed runs (surface vs copy) + rus on a 4K60 VP9 in the built-in browser.

## 24 Nov 08:35-08:50 first boot on kernel 0.1.1 / VADriver 511 (guard verified 08:35:40): RESULTS
- Surface output ON by default, bit-exact (surftest.sh -) for H.264 720p/1080p/4K, HEVC 8-bit 1440p, HEVC 10-bit 1080p; 960-wide H.264
  correctly refused ("pitch") and copied. Cache works: 12 surfaces kept, 1252 hits, 0 stale; paused video: 225 MiB unwired within 5 s.
- Decode-only throughput (vtdec -nohash) still ~5-9 % below the copy path on 4K (181 vs 192-199 fps), equal-ish elsewhere (noisy).
- PLAYBACK CPU, VTDecoderXPCService, YouTube 4K60 VP9 8-bit (itag 315), same stream: copy user 10.4 + system 2.1 = 12.5 %;
  surface user 0.8 + system 7.0 = 7.8 % (0.1.0 was 10.1 %). 4K60 HDR VP9.2 (itag 337) with surface: 0.8 + 12.5 = 13.3 %.
- What is left in "system": per decode the GART window is re-pointed at the surface (3038 PTE writes through BAR0 for 4K), HDP flush
  + MMHUB TLB invalidate, then restored (same again), plus two 1-page probes. Next step: give each cached surface its OWN GART range
  (PTEs written once at keep, cleared + TLB flush at release) so a decode only names the address = no per-frame page-table work.

## 24 Nov 09:00-09:40 what is left after 0.1.1, and kernel 0.1.2 (BUILT, in review, not installed)
- Measured (built-in browser, same itags, VTDecoderXPCService): 1080p60 VP9: surface 0.6 + 2.8 = 3.4 %, copy 1.6 + 1.5 = 3.1 %;
  4K60: surface 7.8 %, copy 12.5 %. Extra kernel time of the surface path = 0.22 ms (766 pages) / 0.82 ms (3038 pages) per picture
  = 0.27 us per page: it is the PTE writes through BAR0 (window pointed + restored, 2 x n stores of 8 bytes at ~130 ns each: BAR0 is
  mapped "write-combining" but behaves like uncached MMIO for these stores). Probes / TLB flushes are negligible. Decode-only
  throughput therefore still loses to the copy (181 vs ~195 fps at 4K, 565 vs ~600 at 1080p): matters for Premiere exports.
- GART was 256 MiB, bump-only: 4 slots x (32 MiB view + 8 MiB bitstream) + imports -> no room for per-surface ranges.
- Kernel 0.1.2 = hdr/k102: (1) GART 512 MiB (upstream amdgpu default): kGARTInitialSize, kGMCGartPTBytes 1 MiB (page table at
  vramBase+0x700000..0x800000), PDB0 page moved to +0x800000 (default off); (2) surface arena in vcn_service_backend.inc: one
  reservation (256 MiB if the slots keep their share), 1 MiB granules, a cached surface gets its own range at its first decode
  (pages + dummy-page tail to the granule end = surfaceReach, acked TLB invalidate), later decodes write no PTE; (3) release of a
  mapped entry goes through the service context: surfTryRelease marks `retire`, surfaceWake() arms the service timer, serviceDrain ->
  surfaceRetire -> surfaceUnmap (dummy PTEs + invalidate, skipped when the VCN is powered down) -> surfFree. Plug-in unchanged (511).
  Expected: 4K60 ~3 %, decode-only above the copy path. Two reviews running (GART growth boot path; arena logic).
  Stage video10/stage102 (kernel only: install-k102.sh.in needs @NEWK@; rollback-k102.sh).
- 09:55 reviews of 0.1.2: GART growth = safe to boot (no HIGH/MEDIUM; static_assert added); arena = no HIGH, MEDIUM fixed (quarantined-but-powered still needs the acked invalidate), LOWs fixed (no range taken without a dummy page; arenaBroken after an unacked map+withdraw; six retire attempts before condemning; counters in the drop log). Final kernel 0.1.2 sha256 4e45730073d407707691c3f69c04102b2b29c5c8130a9ae033033eac7463249e; video10/stage102/install-k102.sh (kernel only, plug-in stays 511). NOT installed. Card check after install: log 'unmapped and unwired by the service so far N, condemned M' after closing a video (M must stay 0).
- 10:00 INSTALLED on the user's yes: kernel 0.1.2 (UUID 4FEBD590-A9CD-3BEA-B041-5834B98F8888), plug-in stays 511; backup backup/preV102; undo video10/stage102/rollback-k102.sh. After restart: boot log 'GART 512' / 'surface arena', surftest, speed runs, rus at 1080p60 + 4K60, retire/condemned counters.

## 24 Nov 09:10-09:25 first boot on kernel 0.1.2 / VADriver 511 (guard verified 09:09:47): RESULTS
- GART 512 MiB live ("gart aperture ... size=536870912, 131072 PTEs", page table 1048576 B at vram+0x2700000); live160, IdleX applied;
  arena "256 MiB of GART at +0x2910000 (136 MiB kept for the slots)".
- Bit-exact (surftest -, 200 pictures): H.264 720p/1080p/4K, HEVC 8-bit 1440p, HEVC 10-bit 1080p; 960-wide H.264 and 1088-pitch VP9
  refused by the pitch rule and copied (same pictures). Retire path works: "unmapped and unwired by the service so far 39, condemned 0";
  no "could not be unmapped" / "did not end cleanly" line.
- Decode-only (vtdec -nohash, alone on the decoder): surface vs copy: H.264 4K 208 vs 192 fps, HEVC 1440p 488 vs 425, H.264 1080p
  645 vs 590. (A first batch showed 111 / 393 fps: another client was decoding at the same time and the log said "surface arena: full":
  that client's pool was larger than the arena holds.)
- Playback CPU, VTDecoderXPCService, YouTube VP9 8-bit 60 fps: 4K 0.8 + 2.1 = 2.9 % (0.1.1 7.8 %, copy 12.5 %); 1080p 0.6 + 1.5 = 2.1 %
  (0.1.1 3.4 %, copy 3.1 %). 4K HDR (VP9.2, 26 granules a surface = 9 surfaces in the arena) NOT measured on 0.1.2 (YouTube did not
  serve itag 337 to the built-in browser this time).
- Open: arena size vs big pools (4K 10-bit: 9 surfaces; the rest fall back to the window path = 0.1.1 cost for those pictures).
  vtdec prints "distinct surfaces" now.
