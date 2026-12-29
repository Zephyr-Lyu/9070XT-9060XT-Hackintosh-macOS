#!/bin/zsh
# Sound through a monitor: main/single or second DisplayPort, or single/dual/triple HDMI (optional, off by default). RX 9070 / 9070 XT, RDNA4 0.10.7 or newer.
#   zsh monitor-sound.sh on       installs Navi48Audio.kext; enables HDMI mode for second/third HDMI from the next start
#   zsh monitor-sound.sh off      removes Navi48Audio.kext and clears navi48-hdmi3audio and navi48-audio-target
#   zsh monitor-sound.sh status   shows the state, changes nothing
set -eu
here=${0:A:h}; new=$here/Navi48Audio.kext; k=/Library/Extensions/Navi48Audio.kext
case ${1:-status} in
on)
  [[ -d $new ]] || { echo "Navi48Audio.kext is not next to this script. Nothing was changed."; exit 1 }
  codesign --verify --strict "$new" || { echo "Navi48Audio.kext is damaged. Nothing was changed."; exit 1 }
  echo "Administrator password:"; sudo -v
  sudo rm -rf $k; sudo ditto --noextattr --noqtn "$new" $k; sudo chown -R root:wheel $k; sudo chmod -R a+rX,go-w $k
  sudo kmutil load -p $k 2>/dev/null || echo "macOS asks for permission: System Settings > Privacy & Security > Allow."
  sudo nvram navi48-hdmi3audio=1
  echo "ON. Restart, then choose the monitor in System Settings > Sound." ;;
off)
  echo "Administrator password:"; sudo -v
  sudo rm -rf $k
  sudo nvram -d navi48-hdmi3audio 2>/dev/null || true
  sudo nvram -d navi48-audio-target 2>/dev/null || true
  echo "OFF. Restart to finish." ;;
status)
  if [[ -d $k ]]; then echo "Navi48Audio.kext: $(plutil -extract CFBundleVersion raw $k/Contents/Info.plist)"; else echo "Navi48Audio.kext: not installed"; fi
  nvram navi48-hdmi3audio 2>/dev/null || echo "navi48-hdmi3audio: not set"
  nvram navi48-audio-target 2>/dev/null || echo "navi48-audio-target: not set"
  ioreg -r -c Navi48Audio -d 1 | grep -m1 '"Navi48AudioState"' || echo "Navi48AudioState: not loaded" ;;
*) echo "usage: zsh monitor-sound.sh on | off | status"; exit 2 ;;
esac
