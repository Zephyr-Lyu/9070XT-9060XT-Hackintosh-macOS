#!/bin/sh
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SCRIPT="$ROOT/installer/n48-install-root.sh"
AUDIT=$(mktemp -d /tmp/n48-uninstall-test.XXXXXX)
TESTS=0

cleanup() {
  status=$?
  if [ "$status" -eq 0 ] && [ "${KEEP_UNINSTALL_AUDIT:-0}" != 1 ]; then
    rm -rf "$AUDIT"
  else
    echo "uninstall test artifacts: $AUDIT" >&2
  fi
  exit "$status"
}
trap cleanup EXIT

fail() {
  echo "FAIL: $*" >&2
  exit 1
}

expect_eq() {
  [ "$1" = "$2" ] || fail "expected '$2', got '$1': $3"
}

expect_file() {
  [ -f "$1" ] || fail "missing file: $1"
}

expect_absent() {
  [ ! -e "$1" ] || fail "unexpected path: $1"
}

sha() {
  openssl dgst -sha256 "$1" | awk '{print $NF}'
}

fixture() {
  name=$1
  recorded_mount=$2
  actual_mount=$3
  case_dir="$AUDIT/$name"
  root="$case_dir/root"
  state="$root/Library/Application Support/RDNA4"
  receipt="$state/receipt.txt"
  cfg="$actual_mount/EFI/OC/config.plist"
  backup="$actual_mount/EFI/OC/config.plist.rdna4-backup-test"
  backup_sha="$case_dir/backup.sha"
  mkdir -p "$state" "$root/usr/local/navi48" "$actual_mount/EFI/OC/Kexts"

  printf '<plist><dict><key>before-install</key><true/></dict></plist>\n' > "$backup"
  printf '<plist><dict><key>current-config</key><true/></dict></plist>\n' > "$cfg"
  printf 'installed-driver\n' > "$actual_mount/EFI/OC/Kexts/Navi48Bringup.kext"
  printf 'previous-driver\n' > "$actual_mount/EFI/OC/Kexts/Navi48Bringup.kext.rdna4-old-test"
  printf 'installed-service\n' > "$root/usr/local/navi48/service"
  sha "$backup" > "$backup_sha"

  {
    printf 'efi\t%s\n' "$recorded_mount"
    printf 'efi-device\tfake-disk9s1\n'
    printf 'efi-uuid\t11111111-2222-3333-4444-555555555555\n'
    printf 'config-backup\t%s\n' "$recorded_mount/EFI/OC/config.plist.rdna4-backup-test"
    printf 'config-backup-sha256\t%s\n' "$(cat "$backup_sha")"
    printf 'efi-file\t%s\n' "$recorded_mount/EFI/OC/Kexts/Navi48Bringup.kext"
    printf 'efi-moved-aside\t%s\n' "$recorded_mount/EFI/OC/Kexts/Navi48Bringup.kext.rdna4-old-test"
    printf 'file\t%s\n' "$root/usr/local/navi48"
  } > "$receipt"
}

run_uninstall() {
  N48_ROOT="$root" N48_FAKE=1 \
    N48_EFI="${N48_TEST_EFI:-}" N48_EFI_DEVICE="${N48_TEST_DEVICE:-fake-disk9s1}" \
    N48_EFI2="${N48_TEST_EFI2:-}" N48_EFI2_DEVICE="${N48_TEST_DEVICE2:-fake-disk9s2}" \
    /bin/sh "$SCRIPT" uninstall > "$case_dir/output" 2>&1
}

assert_success_restore() {
  expect_file "$root/Library/Application Support/RDNA4/receipt.txt.uninstalled-test"
  expect_eq "$(cat "$actual_mount/EFI/OC/Kexts/Navi48Bringup.kext")" \
    'previous-driver' 'old EFI kext was not restored'
  expect_eq "$(cat "$cfg")" '<plist><dict><key>before-install</key><true/></dict></plist>' \
    'pre-install config was not restored'
  expect_absent "$root/usr/local/navi48"
  # the config the user had at the moment of the uninstall is kept beside the restored one, exactly once
  kept=$(ls "$actual_mount/EFI/OC/" | grep -c '^config\.plist\.rdna4-before-uninstall-' || true)
  expect_eq "$kept" 1 'the current config was not kept before the restore'
  expect_eq "$(cat "$actual_mount/EFI/OC/"config.plist.rdna4-before-uninstall-*)" '<plist><dict><key>current-config</key><true/></dict></plist>' \
    'the kept copy is not the config the user had'
  TESTS=$((TESTS + 1))
}

assert_blocked() {
  expect_file "$receipt"
  expect_file "$actual_mount/EFI/OC/Kexts/Navi48Bringup.kext"
  expect_eq "$(cat "$cfg")" '<plist><dict><key>current-config</key><true/></dict></plist>' \
    'current config changed after a failed uninstall'
  expect_file "$root/usr/local/navi48/service"
  [ -z "$(ls "$actual_mount/EFI/OC/" | grep '^config\.plist\.rdna4-before-uninstall-' || true)" ] || fail 'a refused uninstall left a config copy behind'
  TESTS=$((TESTS + 1))
}

assert_added_driver_removed() {
  archived=$(find "$root/Library/Application Support/RDNA4" -name 'receipt.txt.uninstalled-*' -type f | head -1)
  [ -n "$archived" ] || fail "receipt was not archived"
  mv "$archived" "$root/Library/Application Support/RDNA4/receipt.txt.uninstalled-test"
  expect_absent "$actual_mount/EFI/OC/Kexts/Navi48Bringup.kext"
  expect_eq "$(cat "$cfg")" '<plist><dict><key>before-install</key><true/></dict></plist>' \
    'pre-install config was not restored'
  expect_absent "$root/usr/local/navi48"
  TESTS=$((TESTS + 1))
}

# The normal path must keep working.
fixture normal "$AUDIT/normal/efi" "$AUDIT/normal/efi"
run_uninstall
# The archive's name carries the second the uninstall ran in: find it, do not guess it (a guess made here was a second late
# whenever the clock ticked in between, and the test failed for no reason).
archived=$(ls "$root/Library/Application Support/RDNA4/" | grep '^receipt\.txt\.uninstalled-[0-9]' || true)
[ "$(printf '%s\n' "$archived" | grep -c .)" = 1 ] || fail "normal uninstall did not archive its receipt exactly once"
mv "$root/Library/Application Support/RDNA4/$archived" "$root/Library/Application Support/RDNA4/receipt.txt.uninstalled-test"
assert_success_restore

# rc6c: a Vulkan game switched by RDNA4 Vulkan Games gets its original .app back before /usr/local/navi48 goes.
fixture vulkan "$AUDIT/vulkan/efi" "$AUDIT/vulkan/efi"
mkdir -p "$root/usr/local/navi48/vulkan"
cp "$ROOT/services/navi48/vulkan/rdna4-vk-game.sh" "$root/usr/local/navi48/vulkan/"
game="$root/Users/tester/Library/Application Support/Steam/steamapps/common/Fake Game/Fake Game.app"
bk="$root/Users/tester/Applications/RDNA4 Vulkan/Original apps (backup)"
mkdir -p "$game/Contents/MacOS" "$game/Contents/Resources" "$bk/Fake Game.app/Contents/MacOS"
printf 'radv\n' > "$game/Contents/Resources/rdna4-vulkan.txt"; printf 'switched\n' > "$game/Contents/MacOS/game"
printf 'original\n' > "$bk/Fake Game.app/Contents/MacOS/game"
/usr/libexec/PlistBuddy -c "Add :CFBundleExecutable string game" "$game/Contents/Info.plist" >/dev/null
/usr/libexec/PlistBuddy -c "Add :CFBundleExecutable string game" "$bk/Fake Game.app/Contents/Info.plist" >/dev/null
printf '%s\n' "/Users/tester/Library/Application Support/Steam/steamapps/common/Fake Game/Fake Game.app" > "$bk/Fake Game.path"
run_uninstall
expect_eq "$(cat "$game/Contents/MacOS/game")" 'original' 'switched Vulkan game was not put back'
expect_absent "$game/Contents/Resources/rdna4-vulkan.txt"
expect_absent "$bk/Fake Game.app"
expect_absent "$root/usr/local/navi48"
TESTS=$((TESTS + 1))

# If the EFI had no previous driver, the installer-added driver must disappear.
fixture added_only "$AUDIT/added_only/efi" "$AUDIT/added_only/efi"
rm "$actual_mount/EFI/OC/Kexts/Navi48Bringup.kext.rdna4-old-test"
sed -i '' '/^efi-moved-aside\t/d' "$receipt"
run_uninstall
assert_added_driver_removed

# Receipts made by the shipped installer record /Volumes/EFI. After a restart
# that mount is usually absent, while the EFI partition still exists.
fixture unmounted "$AUDIT/unmounted/old-mount" "$AUDIT/unmounted/actual-efi"
N48_TEST_EFI="$AUDIT/unmounted/actual-efi"
N48_TEST_DEVICE=fake-disk9s1
run_uninstall
archived=$(find "$root/Library/Application Support/RDNA4" -name 'receipt.txt.uninstalled-*' -type f | head -1)
[ -n "$archived" ] || fail "unmounted EFI: receipt was not archived"
mv "$archived" "$root/Library/Application Support/RDNA4/receipt.txt.uninstalled-test"
assert_success_restore
N48_TEST_EFI= N48_TEST_DEVICE=

# Receipts from the current public installer have no device/UUID/hash fields.
# They must still find the one EFI that contains their exact backup.
fixture legacy_unmounted "$AUDIT/legacy_unmounted/old-mount" "$AUDIT/legacy_unmounted/actual-efi"
sed -i '' '/^efi-device\t/d; /^efi-uuid\t/d; /^config-backup-sha256\t/d' "$receipt"
N48_TEST_EFI="$AUDIT/legacy_unmounted/actual-efi"
N48_TEST_DEVICE=fake-disk9s1
run_uninstall
archived=$(find "$root/Library/Application Support/RDNA4" -name 'receipt.txt.uninstalled-*' -type f | head -1)
[ -n "$archived" ] || fail "legacy receipt: receipt was not archived"
mv "$archived" "$root/Library/Application Support/RDNA4/receipt.txt.uninstalled-test"
assert_success_restore
N48_TEST_EFI= N48_TEST_DEVICE=

# The recorded device wins over another EFI that has the same backup name.
fixture device_priority "$AUDIT/device_priority/old-mount" "$AUDIT/device_priority/correct-efi"
wrong="$AUDIT/device_priority/wrong-efi"
mkdir -p "$wrong/EFI/OC"
cp "$backup" "$wrong/EFI/OC/config.plist.rdna4-backup-test"
printf '<plist><dict><key>wrong-efi</key><true/></dict></plist>\n' > "$wrong/EFI/OC/config.plist"
N48_TEST_EFI="$wrong" N48_TEST_DEVICE=wrong-disk
N48_TEST_EFI2="$AUDIT/device_priority/correct-efi" N48_TEST_DEVICE2=fake-disk9s1
run_uninstall
archived=$(find "$root/Library/Application Support/RDNA4" -name 'receipt.txt.uninstalled-*' -type f | head -1)
[ -n "$archived" ] || fail "device priority: receipt was not archived"
mv "$archived" "$root/Library/Application Support/RDNA4/receipt.txt.uninstalled-test"
assert_success_restore
N48_TEST_EFI= N48_TEST_DEVICE= N48_TEST_EFI2= N48_TEST_DEVICE2=

# A legacy receipt with two exact matches is ambiguous and must remain untouched.
fixture ambiguous "$AUDIT/ambiguous/old-mount" "$AUDIT/ambiguous/efi-one"
mkdir -p "$AUDIT/ambiguous"
cp -R "$actual_mount" "$AUDIT/ambiguous/efi-two"
sed -i '' '/^efi-device\t/d; /^efi-uuid\t/d; /^config-backup-sha256\t/d' "$receipt"
N48_TEST_EFI="$actual_mount" N48_TEST_DEVICE=fake-one
N48_TEST_EFI2="$AUDIT/ambiguous/efi-two" N48_TEST_DEVICE2=fake-two
if run_uninstall; then fail "ambiguous legacy receipt was accepted"; fi
assert_blocked
N48_TEST_EFI= N48_TEST_DEVICE= N48_TEST_EFI2= N48_TEST_DEVICE2=

# Missing or corrupt backups must block every destructive write.
fixture missing_backup "$AUDIT/missing_backup/efi" "$AUDIT/missing_backup/efi"
rm "$backup"
if run_uninstall; then fail "missing backup was reported as success"; fi
assert_blocked

fixture bad_backup "$AUDIT/bad_backup/efi" "$AUDIT/bad_backup/efi"
printf 'not a plist\n' > "$backup"
sha "$backup" > "$backup_sha"
sed -i '' "s/^config-backup-sha256\t.*/config-backup-sha256\t$(cat "$backup_sha")/" "$receipt"
if run_uninstall; then fail "invalid backup was reported as success"; fi
assert_blocked

fixture bad_hash "$AUDIT/bad_hash/efi" "$AUDIT/bad_hash/efi"
sed -i '' 's/^config-backup-sha256\t.*/config-backup-sha256\t0000000000000000000000000000000000000000000000000000000000000000/' "$receipt"
if run_uninstall; then fail "hash mismatch was reported as success"; fi
assert_blocked

fixture missing_old_kext "$AUDIT/missing_old_kext/efi" "$AUDIT/missing_old_kext/efi"
rm "$actual_mount/EFI/OC/Kexts/Navi48Bringup.kext.rdna4-old-test"
if run_uninstall; then fail "missing restore source was reported as success"; fi
assert_blocked

echo "uninstall tests: $TESTS passed"
