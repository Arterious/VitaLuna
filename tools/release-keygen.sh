#!/usr/bin/env bash
# Generates the two release signing keys, each encrypted with a passphrase.
# Run this on the offline machine that will keep the keys. Needs OpenSSL 3.5+.
#
#   bash tools/release-keygen.sh /path/to/offline/folder
#
# Private keys stay in that folder. Copy only the two .pem public keys into
# keys/ in the repository.
set -euo pipefail
OUT=${1:?usage: release-keygen.sh OUTPUT_DIR}
OPENSSL=${OPENSSL:-openssl}
"$OPENSSL" version
"$OPENSSL" list -signature-algorithms | grep -qi 'ML-DSA-65' || {
	echo "This OpenSSL has no ML-DSA-65. Use OpenSSL 3.5 or newer." >&2; exit 1; }
mkdir -p "$OUT"
umask 077
for pair in "ED25519 release-ed25519" "ML-DSA-65 release-mldsa65"; do
	set -- $pair
	if [ -e "$OUT/$2.key" ]; then echo "$OUT/$2.key already exists, not overwriting" >&2; exit 1; fi
	echo "Creating $2.key. Choose a strong passphrase:"
	"$OPENSSL" genpkey -algorithm "$1" -aes-256-cbc -out "$OUT/$2.key"
	"$OPENSSL" pkey -in "$OUT/$2.key" -pubout -out "$OUT/$2.pem"
	printf '%s public key SHA-256: ' "$1"
	"$OPENSSL" pkey -pubin -in "$OUT/$2.pem" -outform DER | sha256sum | cut -d' ' -f1
done
echo
echo "Done. Back up the .key files to a second offline place, then copy only"
echo "release-ed25519.pem and release-mldsa65.pem into keys/ in the repository."
