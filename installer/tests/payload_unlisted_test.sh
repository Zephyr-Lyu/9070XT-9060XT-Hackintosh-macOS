#!/bin/sh
# Regression: the release check (verify_payload, run by "plan" / "install") refuses a payload file that SHA256SUMS does not name,
# accepts a fully listed payload, ignores Finder's .DS_Store, and still refuses a changed listed file.
# Runs the real script's "plan" (changes nothing) under N48_ROOT (temp dir) + N48_FAKE=1 + N48_CARD=navi48 on a small fake release.
# Usage: sh installer/tests/payload-unlisted-file.sh [path to n48-install-root.sh]
S=${1:-$(cd "$(dirname "$0")/.." && pwd)/n48-install-root.sh}
rc=0
run() {   # $1 case name, $2 change: none | extra-daemon | extra-kext-link | dsstore | changed | extra-app | listed-app | no-list ; $3 expect: ok | refuse ; $4 = 1: a missing file list counts as in a real install
  T=$(mktemp -d); REL=$T/rel; P=$REL/payload; EFI=$T/efi
  mkdir -p "$P/defaults" "$P/Extensions/RDNA4FB.kext/Contents" "$P/LaunchDaemons" "$EFI/EFI/OC/Kexts"
  printf '# test\nnavi48bringup=1\n' > "$P/defaults/navi48.bootargs"
  echo '<plist/>' > "$P/Extensions/RDNA4FB.kext/Contents/Info.plist"
  echo '<plist/>' > "$P/LaunchDaemons/com.navi48.desktop-startup.plist"
  cat > "$EFI/EFI/OC/config.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Kernel</key><dict><key>Add</key><array/></dict>
<key>Misc</key><dict><key>Security</key><dict><key>Vault</key><string>Optional</string></dict></dict>
<key>NVRAM</key><dict><key>Add</key><dict/><key>Delete</key><dict/></dict>
</dict></plist>
EOF
  ( cd "$REL" && find payload -type f | sort | while IFS= read -r f; do printf '%s  %s\n' "$(openssl dgst -sha256 "$f" | awk '{print $NF}')" "$f"; done > SHA256SUMS )
  case $2 in
    extra-daemon) echo '<plist/>' > "$P/LaunchDaemons/com.example.unlisted.plist" ;;
    extra-kext-link) ln -s /tmp "$P/Extensions/Unlisted.kext" ;;
    dsstore) : > "$P/.DS_Store"; : > "$P/Extensions/.DS_Store" ;;
    changed) echo changed >> "$P/LaunchDaemons/com.navi48.desktop-startup.plist" ;;
    extra-app) mkdir -p "$REL/apps/Unlisted.app/Contents/MacOS"; echo '#!/bin/sh' > "$REL/apps/Unlisted.app/Contents/MacOS/Unlisted" ;;
    listed-app) mkdir -p "$REL/apps/RDNA4 Settings.app/Contents"; echo '<plist/>' > "$REL/apps/RDNA4 Settings.app/Contents/Info.plist"
                ( cd "$REL" && f="apps/RDNA4 Settings.app/Contents/Info.plist" && printf '%s  %s\n' "$(openssl dgst -sha256 "$f" | awk '{print $NF}')" "$f" >> SHA256SUMS ) ;;
    no-list) rm -f "$REL/SHA256SUMS" ;;
  esac
  out=$(N48_ROOT="$T/root" N48_FAKE=1 N48_FAKE_REQUIRE_LIST=${4:-0} N48_CARD=navi48 /bin/sh "$S" plan "$EFI" "$REL" 2>&1); e=$?; fail=""
  if [ "$3" = ok ]; then
    [ $e -eq 0 ] || fail="$fail exit=$e: $(printf '%s' "$out" | tail -1);"
    printf '%s' "$out" | grep -q '^Card: navi48' || fail="$fail no plan printed;"
  else
    [ $e -ne 0 ] || fail="$fail accepted;"
    printf '%s' "$out" | grep -q 'refusing' || fail="$fail no refusal message: $(printf '%s' "$out" | tail -1);"
  fi
  rm -rf "$T"
  if [ -z "$fail" ]; then echo "PASS $1"; else echo "FAIL $1:$fail"; rc=1; fi
}
run "fully listed payload: accepted" none ok
run "Finder .DS_Store in payload: accepted" dsstore ok
run "unlisted LaunchDaemon: refused" extra-daemon refuse
run "unlisted kext (symbolic link): refused" extra-kext-link refuse
run "changed listed file: still refused" changed refuse
run "listed application: accepted" listed-app ok
run "unlisted application: refused" extra-app refuse
run "no file list at all, as a real install sees it: refused" no-list refuse 1
run "no file list in the fake-mode tests: accepted" no-list ok
exit $rc
