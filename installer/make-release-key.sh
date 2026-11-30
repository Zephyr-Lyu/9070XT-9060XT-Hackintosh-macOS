#!/bin/sh
# make-release-key.sh <out-dir> - the maintainer's release signing key (EC P-256). Run ONCE, on an offline machine if possible.
# Keep <out-dir>/release-key.pem private and backed up (losing it = no more signed updates); never commit it, never put it in a release.
# Only the public half (release-key.pub, written by build-release.sh) travels inside each installer.
set -eu
[ $# -eq 1 ] || { echo "usage: make-release-key.sh <out-dir>"; exit 2; }
[ -e "$1/release-key.pem" ] && { echo "$1/release-key.pem exists: refusing to overwrite"; exit 1; }
umask 077; mkdir -p "$1"
/usr/bin/openssl ecparam -genkey -name prime256v1 -noout -out "$1/release-key.pem"
/usr/bin/openssl pkey -in "$1/release-key.pem" -pubout -out "$1/release-key.pub"
echo "private key: $1/release-key.pem (keep it offline)   public key: $1/release-key.pub"
