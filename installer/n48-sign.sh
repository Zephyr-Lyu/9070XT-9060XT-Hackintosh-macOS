#!/bin/sh
# n48-sign.sh - this Mac's own signing for the RDNA4 driver's GPU bundles (AMFI stays ON). Shell port of n48_local_signing.py:
# needs only what every macOS has (openssl = LibreSSL, PlistBuddy, plutil, xxd, base64) + rcodesign 0.29.0 shipped in the release.
# Follows AMFIAnchor's documented "sign your own modules" flow (third_party/amfianchor, BSD-3-Clause).
#
#   n48-sign.sh init                      private chain in $N48_KEYS (default /Library/Application Support/RDNA4/Signing, 0700)
#   n48-sign.sh anchor OUT.kext           codeless AMFIAnchor anchor kext from the PUBLIC root certificate only
#   n48-sign.sh sign IN.bundle OUT.bundle sign a COPY (IN is never changed), repair rcodesign 0.29's legacy SHA-1 seal, verify
#   n48-sign.sh status
#
# The anchor gives PLATFORM trust to anything signed under this Mac's root. Only this Mac holds the key.
set -eu
PATH=/usr/bin:/bin:/usr/sbin:/sbin
HERE=$(cd "$(dirname "$0")" && pwd)
PROFILE="$HERE/third_party/amfianchor/signing-ca.cnf"
KEYS=${N48_KEYS:-"/Library/Application Support/RDNA4/Signing"}
RCS=${N48_RCODESIGN:-}
[ -n "$RCS" ] || for c in "$HERE/payload/tools/rcodesign" "$HERE/tools/rcodesign"; do [ -x "$c" ] && { RCS=$c; break; }; done   # release layout first
PB=/usr/libexec/PlistBuddy
die() { echo "n48-sign: $*" >&2; exit 1; }

check_rcs() {
  [ -x "$RCS" ] || die "rcodesign not found at $RCS"
  v=$("$RCS" --version 2>/dev/null || true)
  [ "$v" = "apple-codesign 0.29.0" ] || die "rcodesign says '$v', only apple-codesign 0.29.0 is supported"
}

cmd_init() {
  [ -e "$KEYS" ] && die "$KEYS already exists: refusing to overwrite signing material"
  umask 077
  mkdir -p "$(dirname "$KEYS")"
  tmp="$(dirname "$KEYS")/.signing.partial.$$"
  rm -rf "$tmp"; mkdir -m 700 "$tmp"
  trap 'rm -rf "$tmp"' EXIT
  tag=$(openssl rand -hex 4)
  for n in root intermediate leaf; do
    case $n in root) cn="Navi48 Local Root CA $tag" ;; intermediate) cn="Navi48 Local Code Signing CA $tag" ;; leaf) cn="Navi48 Local Software Signing $tag" ;; esac
    # macOS's LibreSSL wants the subject inside the profile, not in -subj
    sed "s/^\[subject\]\$/[subject]\\
CN = $cn/" "$PROFILE" > "$tmp/$n.cnf"
  done
  openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:4096 -out "$tmp/root.key.pem" 2>/dev/null
  openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:4096 -out "$tmp/intermediate.key.pem" 2>/dev/null
  openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out "$tmp/leaf.key.pem" 2>/dev/null
  openssl req -new -x509 -sha256 -days 3650 -key "$tmp/root.key.pem" -config "$tmp/root.cnf" -extensions root_ca -out "$tmp/root.cert.pem"
  openssl req -new -sha256 -key "$tmp/intermediate.key.pem" -config "$tmp/intermediate.cnf" -out "$tmp/intermediate.csr.pem"
  openssl x509 -req -sha256 -days 1825 -in "$tmp/intermediate.csr.pem" -CA "$tmp/root.cert.pem" -CAkey "$tmp/root.key.pem" \
    -CAcreateserial -CAserial "$tmp/serial.srl" -extfile "$PROFILE" -extensions intermediate_ca -out "$tmp/intermediate.cert.pem" 2>/dev/null
  openssl req -new -sha256 -key "$tmp/leaf.key.pem" -config "$tmp/leaf.cnf" -out "$tmp/leaf.csr.pem"
  openssl x509 -req -sha256 -days 365 -in "$tmp/leaf.csr.pem" -CA "$tmp/intermediate.cert.pem" -CAkey "$tmp/intermediate.key.pem" \
    -CAcreateserial -CAserial "$tmp/serial.srl" -extfile "$PROFILE" -extensions code_signing -out "$tmp/leaf.cert.pem" 2>/dev/null
  openssl verify -CAfile "$tmp/root.cert.pem" -untrusted "$tmp/intermediate.cert.pem" "$tmp/leaf.cert.pem" >/dev/null || die "chain does not verify"
  chmod 600 "$tmp"/*
  mv "$tmp" "$KEYS"
  trap - EXIT
  echo "signing chain ready: $KEYS (tag $tag); private keys never leave this Mac"
}

cmd_anchor() {
  out=$1; root="$KEYS/root.cert.pem"
  [ -f "$root" ] || die "no signing chain yet: run init first"
  [ -e "$out" ] && die "$out exists"
  grep -q "PRIVATE KEY" "$root" && die "refusing: the root file holds private key material"
  tag=$(openssl x509 -in "$root" -noout -subject | awk '{print $NF}' | tr -cd '0-9a-fA-F' | cut -c1-16)
  [ -n "$tag" ] || tag=local
  skid=$(openssl x509 -in "$root" -noout -text | awk '/Subject Key Identifier/ {getline; gsub(/[ :]/, ""); print; exit}')
  [ ${#skid} -eq 40 ] || die "root certificate has no 20-byte subject key identifier"
  openssl x509 -in "$root" -noout -text | grep -q "CA:TRUE" || die "root certificate is not a CA"
  work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
  printf '%s' "$skid" | xxd -r -p > "$work/skid.bin"
  openssl x509 -in "$root" -pubkey -noout | openssl pkey -pubin -outform DER -out "$work/spki.der"
  n=$(wc -c < "$work/spki.der" | tr -d ' '); [ "$n" -ge 64 ] && [ "$n" -le 1024 ] || die "unsupported public key size $n"
  bid="com.navi48.localanchor.$tag"; aid="com.navi48.local-signing.$tag"
  mkdir -p "$out/Contents"; p="$out/Contents/Info.plist"
  plutil -create xml1 "$p"
  # same structure as AMFIAnchor's tools/make_injector.py. PlistBuddy: its ':' separator keeps the dotted bundle ids intact.
  # One command per call: with many -c in one call PlistBuddy aborts (seen on macOS 26.7.2) after writing.
  pb() { $PB -c "$1" "$p" >/dev/null 2>&1 || die "plist edit failed: $1"; }
  k=":IOKitPersonalities:$bid"; a="$k:AMFIAnchorConfig:Anchors:$aid"
  pb "Add :CFBundleIdentifier string $bid"; pb "Add :CFBundleName string $(basename "$out" .kext)"
  pb "Add :CFBundleVersion string 1.0.0"; pb "Add :CFBundleShortVersionString string 1.0.0"
  pb "Add :CFBundlePackageType string KEXT"; pb "Add :OSBundleRequired string Root"
  pb "Add :OSBundleLibraries dict"; pb "Add :OSBundleLibraries:org.b00t0x.AMFIAnchor string 0.1.0"
  pb "Add :IOKitPersonalities dict"; pb "Add $k dict"
  pb "Add $k:CFBundleIdentifier string org.b00t0x.AMFIAnchor"; pb "Add $k:IOClass string AMFIAnchorProvider"
  pb "Add $k:IOProviderClass string IOResources"; pb "Add $k:IOResourceMatch string IOKit"
  pb "Add $k:IOMatchCategory string $bid"; pb "Add $k:AMFIAnchorProviderID string $bid"
  pb "Add $k:AMFIAnchorConfig dict"; pb "Add $k:AMFIAnchorConfig:SchemaVersion integer 1"
  pb "Add $k:AMFIAnchorConfig:Anchors dict"; pb "Add $a dict"; pb "Add $a:Enabled bool true"
  pb "Import $a:SPKI $work/spki.der"; pb "Import $a:SKID $work/skid.bin"
  plutil -lint "$p" >/dev/null || die "anchor Info.plist is not valid"
  grep -q PRIVATE "$p" && die "anchor contains private material"
  echo "anchor kext: $out ($bid)"
}

# rcodesign 0.29 takes the legacy SHA-1 'files' hashes of nested code from the UNSIGNED input: rewrite them from the final bytes.
repair_seal() {
  b=$1; seal="$b/Contents/_CodeSignature/CodeResources"; fixed=0
  [ -f "$seal" ] || { echo 0; return; }
  keys=$(plutil -p "$seal" | awk '/^  "files" => \{/ {f=1; next} f && /^  \}/ {f=0} f && /^    "/ {sub(/^    "/, ""); sub(/" => .*/, ""); print}')
  for k in $keys; do
    file="$b/Contents/$k"; [ -f "$file" ] || continue
    want=$(openssl dgst -sha1 -binary "$file" | xxd -p | tr -d '\n')
    if $PB -c "Print :files:$k:hash" "$seal" >/dev/null 2>&1; then path=":files:$k:hash"; else path=":files:$k"; fi
    have=$($PB -c "Print $path" "$seal" 2>/dev/null | xxd -p | tr -d '\n' | sed 's/0a$//')
    [ "$have" = "$want" ] && continue
    openssl dgst -sha1 -binary "$file" > "$b.sha1.tmp"
    $PB -c "Delete $path" "$seal" >/dev/null 2>&1 || die "seal edit failed: $k"
    $PB -c "Import $path $b.sha1.tmp" "$seal" >/dev/null 2>&1 || die "seal edit failed: $k"
    rm -f "$b.sha1.tmp"; fixed=$((fixed + 1))
  done
  echo $fixed
}

cmd_sign() {
  in=$1; out=$2; check_rcs
  for f in root.cert.pem intermediate.cert.pem leaf.cert.pem leaf.key.pem; do [ -f "$KEYS/$f" ] || die "no signing chain yet: run init first"; done
  [ -f "$in/Contents/Info.plist" ] || die "$in is not a bundle"
  [ -e "$out" ] && die "$out exists (inputs are never changed; give a new output path)"
  set -- --pem-file "$KEYS/leaf.key.pem" --pem-file "$KEYS/leaf.cert.pem" --pem-file "$KEYS/intermediate.cert.pem" --pem-file "$KEYS/root.cert.pem"
  "$RCS" sign -C /dev/null --timestamp-url none "$@" "$in" "$out" >/dev/null 2>&1 || die "rcodesign could not sign $in"
  exe=$($PB -c "Print :CFBundleExecutable" "$out/Contents/Info.plist"); id=$($PB -c "Print :CFBundleIdentifier" "$out/Contents/Info.plist")
  fixed=$(repair_seal "$out")
  if [ "$fixed" -gt 0 ]; then   # the main executable's signature binds the seal: sign it again over the repaired one
    "$RCS" sign -C /dev/null --timestamp-url none "$@" --code-resources-file "$out/Contents/_CodeSignature/CodeResources" \
      --info-plist-file "$out/Contents/Info.plist" --binary-identifier "$id" "$out/Contents/MacOS/$exe" >/dev/null 2>&1 || die "re-sign of $exe failed"
  fi
  n=0
  for f in $(find "$out" -type f); do
    m=$(xxd -l 4 -p "$f" 2>/dev/null)
    case "$m" in cffaedfe|cafebabe|bebafeca) "$RCS" verify "$f" >/dev/null 2>&1 || die "verify failed: $f"; n=$((n + 1)) ;; esac
  done
  echo "signed $out ($id): $n Mach-O verified, $fixed legacy seal entries repaired"
}

cmd_status() {
  echo "keys: $KEYS"
  [ -d "$KEYS" ] || { echo "  (none yet)"; return; }
  for n in root intermediate leaf; do [ -f "$KEYS/$n.cert.pem" ] && echo "  $n: $(openssl x509 -in "$KEYS/$n.cert.pem" -noout -subject -enddate | tr '\n' ' ')"; done
}

case "${1:-}" in
  init) cmd_init ;;
  anchor) [ $# -eq 2 ] || die "usage: anchor OUT.kext"; cmd_anchor "$2" ;;
  sign) [ $# -eq 3 ] || die "usage: sign IN.bundle OUT.bundle"; cmd_sign "$2" "$3" ;;
  status) cmd_status ;;
  *) die "usage: n48-sign.sh init | anchor OUT.kext | sign IN.bundle OUT.bundle | status" ;;
esac
