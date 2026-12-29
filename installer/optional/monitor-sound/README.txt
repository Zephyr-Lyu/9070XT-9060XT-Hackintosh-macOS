MONITOR SOUND (optional, off by default)

What it does
  Each audio-capable monitor appears directly as its own sound output in macOS Sound settings and Control Center (48 kHz, stereo): its speakers, or headphones plugged into it.

What it needs
  - RX 9070 or RX 9070 XT with RDNA4 0.10.7 or later installed (Navi48Bringup 0.1.219+ for main/single DP and dual HDMI audio)
  - any of these monitors that reports sound support (EDID):
      main / single DisplayPort monitor
      second DisplayPort monitor
      single, dual, or triple HDMI monitor (HDMI mode required; navi48-hdmi3audio=1 enables HDMI mode for second/third HDMI)
  One active audio stream at a time; switching monitors in macOS routes audio lazily on demand (simultaneous playback to two monitors is refused as busy). Duplicate monitor names are disambiguated with their port and encoder number. Automatic initial priority: 3rd HDMI -> 2nd HDMI -> 2nd DP -> Main DP / Main HDMI.

Choosing a monitor
  Pick any detected monitor directly in macOS System Settings > Sound or Control Center. RDNA4 Control also lets you pin the default boot/auto encoder (saved in NVRAM navi48-audio-target and applied live without restarting).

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
