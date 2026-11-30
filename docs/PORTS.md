# Every port / 2nd and 3rd monitor on any RDNA4 card (started 28 Nov 2026)

## Finding (read-only map of the code, 28 Nov)
- The second/third display paths are pinned to the RX 9070 XT wiring (connector i = PHY i = DIG i = AUX i = HPD i; main DP on PHY B,
  second DP on PHY C / DIG2 / OTG1, HDMI on PHY D / DIG3 / OTG2 / DDC3 / HPD4). Constants live in: dcn/navi48_disp2.h (two instances,
  register lists, guards n48d2_allowed*/forbidden), dcn/navi48_dp2_pure.h (kConnector 2, kOtg 1, kDpConnectors 3), dcn/navi48_dp2_hdmi_pure.h
  (kPhy 3, kHpdSel 4, kDig 3, kPll 0x17, kEncObj 0x20, kConnObj 0x0C), dcn/navi48_dmubcmd.h:209-270 (15 fixed DMUB templates), the hdmi_*
  files (OTG2/DIG3), Navi48DisplayOps.h (aux framebuffer index -> OTG/DDC), native_fb_pure.h ("EDID,DDC3"/"EDID,DDC2" only),
  navi48_dcn.cpp fbEdid (lines 2..3), n48_role_pure.h (HPD_Y bytes 0..2 = DP, byte 3 = HDMI), navi48_hdmiedid_flow.h / dispread (DDC 2..3),
  dp51_policy.h layouts, dp_bootproof (VBIOS identity string of the 9070 XT).
- RX 9060 XT (Sapphire PULSE, tester): connector 0 DP (PHY A, ddc 0, hpd 1), 1 HDMI (PHY B, ddc 1, hpd 2), 2 HDMI (PHY C, ddc 2, hpd 3).
  Today: HDMI monitors there are counted as DP sinks (HPD_Y bytes 1/2), the kernel waits for "EDID,DDC3", DDC line 1 is refused,
  the main display on connector 0 turns the port swap on (instance 1 <-> 0) -> boot has one display.
- Generic parts that exist: RDNA4FB parses the VBIOS DisplayObjectInfo and reads EDID on every connector (AUX for DP, DC_I2C for HDMI);
  DMUB command builders take phy/dig/pll/encoder/crtc/hpd/connobj as parameters (dcn41_dmub.h:220-238); rx4darwin ModeSet::Target is
  a parametric route.

## Plan (each card step = one tester run with a report)
1. Route table: RDNA4FB publishes per connector {type, encoder objid, connector objid, ddc line, hpd pin}; kernel derives
   {PHY letter, link, HPD byte, DDC line, DMUB phyid/hpdsel/connobj/encobj} and logs it (read only). Host test against both tables.
2. Detection: HPD per connector type from the route table (not byte position); EDID keys for any line; registry "Navi48,Ports".
   Tester check: report shows every plugged monitor with its EDID.
3. Picture on a second monitor on any port: the HDMI boot stage and disp2 instance take a route {OTG, DIG, PHY, PLL, HPD, DDC}
   instead of constants; guards built from the route (own OTG/DIG/PHY/SYMCLK only); DMUB templates built from the route.
   First card test: 9060 XT, main DP + one HDMI monitor.
4. Third monitor: a third pipe (OTG3/HUBP3) instance on the same route model.
5. Rates / HiDPI on the extra monitors (existing generic EDID mode list + DTO engine, pipe-parametric since 0.1.5).
Regression after every step on the 9070 XT here (both monitors, 160 Hz, sleep).

## 28 Nov ~10:15 — findings for step 3 (first target: RX 9060 XT, HDMI on its THIRD connector = PHY C)
- The 9060 XT's connector 2 (HDMI-A objid 0x330c, encoder 0x2120 = UNIPHY1 enum 1 = PHY C, ddc 2, hpd 3) is EXACTLY the upstream
  "monitor A / MONA" HDMI path this driver inherited (navi48_disp2.h line 1: "LOCAL HDMI-D adaptation"; MONA = OTG1/DIG2/UNIPHY_C/SYMCLKC,
  "ddc2/hpd3"). Its firmware commands still exist unchanged: DMUB templates 3 pclk-otg1-on (PLL 0x16, enc 0x20, crtc 1, 148.5 MHz),
  5 phyc-enable-dvi (phyid 2, hpdsel 3, connobj 0x0C), 7 digc-setup-dvi (digid 2) (navi48_dmubcmd.h:186-215); disp2 instance 1 has its
  timing (n48d2_mona_dtd 1080p VIC16) / connect / plane / show / crc / fbhold ops (the dp2 boot uses 0x108..0x10e + fbpublish 1);
  aux framebuffer index 2 = OTG1 / DDC2 (Navi48DisplayOps.h) and "EDID,DDC2" are known to native_fb_pure.h / fbEdid.
  => Planned boot sequence "hdmic" (same shape as the HDMI stage at Navi48Bringup.cpp ~9193 for instance 2):
     {95, 0x3_314c5054 pclk-otg1-on} {98, 0x101 timing} {95, 0x5_314c5054 phyc-enable} {95, 0x7_314c5054 digc-setup}
     {98, 0x102 connect} {98, 0x108 plane} {98, 0x109 show} {98, 0x10b crc} {98, 0x10e fbhold} {105, 0x1 fbpublish}
  Decision (new, from the route table): a port with kind HDMI on link C (2) and hpd 3, plugged, "EDID,DDC2" read, main not on C,
  no DP2 sink -> run "hdmic"; beside a FOREIGN main only with a tester switch (NVRAM navi48-hdmic=1, like navi48-foreign2=1:
  1080p60 only, the firmware's display clock). Exclusive with the dp2 path (both use OTG1 / pipe 1).
- To check before writing it: n48role::dp_sinks counts HPD_Y bytes 0..2 as DP (the HDMI on hpd 3 = byte 2 is counted) -> use the route
  table's kinds; whether the 9060 XT GOP lights the HDMI monitor too (mirror) at boot (tester report); the guard / desktop service
  expectations for "2 displays" beside a foreign main; the clock plan masks (dpClockPlanOwners 9/11/15) for pipe 1 used by HDMI.
- HDMI on the 9060 XT's SECOND connector (PHY B) collides with the port swap (main on PHY A swaps logical instance 1 <-> 0): needs new
  templates for logical phyid 0 / hpdsel 2 and a third instance -> later step (3b), as is a third monitor (OTG2/OTG3, step 4).
- Also done 28 Nov: RDNA4FB 0.0.42 (70a9b315…, built, not installed): generated HiDPI drawings only on panels >= 3840 wide (owner:
  "the monitor's own list"; tester's 1080p LG showed 3392x1908..2560x1440). Host test hidpigen_test passes.
