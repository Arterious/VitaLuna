# Releasing and verifying

Every VitaLuna release is signed twice: once with Ed25519 and once with ML-DSA-65, the NIST post-quantum signature standard (FIPS 204). Verification needs both to pass, so forging a release would mean breaking a classic and a post-quantum algorithm at the same time. The private keys never touch GitHub or an internet-connected machine.

## What gets signed

`tools/hybrid_release.py` writes a `release-manifest.json` containing the following, and signs it with both keys:

- the SHA-512 of `VitaLuna.vpk`, `sbom.cdx.json`, `ca-report.json` and `vpk-verification.json`;
- the version, repository, commit and CI run;
- the fingerprints of both public keys.

The signatures cover the manifest, so changing a single byte of the VPK, the manifest or either signature fails verification.

## Verifying a release (for anyone)

You need Python 3 and OpenSSL 3.5 or newer (`openssl version`).

1. From the release page, download `VitaLuna.vpk`, `sbom.cdx.json`, `ca-report.json`, `vpk-verification.json`, `release-manifest.json`, `release-ed25519.sig` and `release-mldsa65.sig` into one folder.
2. Clone or download this repository. Use the public keys from `keys/` in the repository, not copies from the release, because the repository is the trusted source.
3. Run:

```sh
python3 tools/hybrid_release.py verify path/to/folder \
  --ed25519 keys/release-ed25519.pem --mldsa65 keys/release-mldsa65.pem \
  --version v0.63 --repo Arterious/VitaLuna
```

You should see `Both signatures and all release hashes verified.` Anything else means don't install it.

If OpenSSL 3.5 isn't on your PATH, point the tool at it with `OPENSSL=/path/to/openssl`.

## One-time setup (maintainer)

Do this on an offline machine, or at least one you trust and can disconnect, with OpenSSL 3.5 or newer.

1. Generate the keys:

```sh
bash tools/release-keygen.sh /path/to/offline/vitaluna-keys
```

It asks for a passphrase for each key and encrypts the private keys with it. It also prints the SHA-256 fingerprint of each public key.

2. Back up the folder to a second offline place, such as two USB sticks kept apart. Losing the keys means you can't sign future releases with the same identity. Leaking them is worse.
3. Copy only `release-ed25519.pem` and `release-mldsa65.pem` into `keys/` in the repository, then regenerate `source-hashes.sha256` and commit.
4. Put the two fingerprints in the README's "Verifying downloads" section, so people can cross-check the keys.

## Each release (maintainer)

1. Push the release commit. GitHub Actions builds it and uploads the `VitaLuna-v0.xx` artifact.
2. Download the artifact zip and copy it to the signing machine with a USB stick, then unzip it into a folder.
3. With the keys available (for example, plug in the key USB), sign:

```sh
python3 tools/hybrid_release.py sign path/to/artifact \
  --ed25519 /path/to/offline/vitaluna-keys/release-ed25519.key \
  --mldsa65 /path/to/offline/vitaluna-keys/release-mldsa65.key \
  --version v0.63 --repo Arterious/VitaLuna \
  --commit FULL_40_CHARACTER_COMMIT --run-id ACTIONS_RUN_NUMBER
```

OpenSSL asks for each key's passphrase twice: once to export the public key, and once to sign. The commit and run ID are on the Actions run page. Signing finishes by verifying the result, so a bad signature never leaves the machine.

4. Copy the folder back and create the GitHub release. Upload the VPK, the three JSON reports, `release-manifest.json` and both `.sig` files. Put the VPK's SHA-256 in the release notes too, for people who only want a quick check.
5. Unplug the keys.

## If a key is lost or exposed

Generate a new pair, replace `keys/`, and say clearly in the README and the next release notes that the keys changed and why. If a key was exposed, also mark the releases signed after the exposure as untrusted.

## What this does and doesn't cover

Signing proves a release came from me and wasn't altered. It doesn't make the code itself safe, and the Vita doesn't check signatures when installing. Verification is something you do on a computer before copying the VPK over.
