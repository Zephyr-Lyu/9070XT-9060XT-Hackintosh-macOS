MONITOR SOUND (optional, off by default)

What it does
  A monitor becomes a sound output in macOS (48 kHz, stereo): its speakers, or headphones plugged into it.

What it needs
  - RX 9070 or RX 9070 XT with RDNA4 0.10.7 or later installed (Navi48Bringup 0.1.219+ for main/single DP and dual HDMI audio)
  - any of these monitors that reports sound support (EDID):
      main / single DisplayPort monitor
      second DisplayPort monitor
      single, dual, or triple HDMI monitor (HDMI mode required; navi48-hdmi3audio=1 enables HDMI mode for second/third HDMI)
  One monitor at a time. Automatic priority: 3rd HDMI -> 2nd HDMI -> 2nd DP -> Main DP / Main HDMI.

Choosing a monitor
  RDNA4 Control lets you pick Automatic or any detected DP/HDMI encoder (saved in NVRAM navi48-audio-target and applied live without restarting).

Tested on one Mac: RX 9070 XT, headphones on a DisplayPort monitor, and a Samsung HDMI monitor.
RX 9060 XT: experimental, not tried yet.
Not supported: surround sound, HDMI links running in DVI-only mode.

Turn it on (copy this folder to your Desktop first)
  zsh ~/Desktop/"Monitor Sound (optional)"/monitor-sound.sh on
  If macOS asks: System Settings > Privacy & Security > Allow. Then restart.
  Choose the monitor in System Settings > Sound.
  "HDMI Sound" from 0.10.6 already on: run this once more to update it.

Turn it off
  zsh ~/Desktop/"Monitor Sound (optional)"/monitor-sound.sh off
  This removes Navi48Audio.kext and clears navi48-hdmi3audio and navi48-audio-target.
  Then restart. RDNA4 Uninstall does not remove this part, so turn it off first.
