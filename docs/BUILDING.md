# Building VitaLuna

I've set the build up so it can be repeated exactly: every dependency is pinned to an upstream commit and checked, and the SDK is a digest-pinned Docker image. If you only want the VPK, grab it from the releases page. This is for when you want to build or change it yourself.

## The easy way: Docker

From the repository root, on any machine with Docker:

```sh
bash build-docker.sh
```

This pulls `vitasdk/vitasdk@sha256:84c96c1668e25b4c5ac20412fba049f54afbaf6bb042fa8024b8197f34249b2c` and runs `build.sh` inside it. The output is `VitaLuna.vpk` in the repository root, plus the unstripped ELF and linker map in `build/app/`.

## With your own VitaSDK

```sh
export VITASDK=/usr/local/vitasdk
export PATH=$VITASDK/bin:$PATH
./build.sh
```

You need the `opus` and `libvita2d` packages installed. Everything else is fetched and built by the script. A local SDK should work, but the Docker image is what I test against, so if something behaves differently, try that first.

`build.sh` refuses to start if `build/` already exists. That's deliberate: it stops stale dependencies from sneaking into a build. Move or delete `build/` to start again.

## GitHub Actions

`.github/workflows/build.yml` runs on every push. It:
1. Checks the source hash manifest.
2. Runs the host tests and fuzzers.
3. Checks the CA bundle.
4. Builds in the pinned Docker image.
5. Uploads the VPK, ELF, linker map, SBOM and dependency provenance as one artifact.

Releases are built this way.

## Pinned dependencies

| Upstream | Tag | Commit |
| --- | --- | --- |
| Mbed TLS | v3.6.8 | `82e69999f91126589a28b70dd75b69fbcabe2711` |
| libdatachannel | v0.25.0 | `af4d275e6a61ba3da7ed83dec8d2edb63f51a2bc` |
| curl | curl-8_23_0 | `3163ec065643ba20709f190111f42c3e1fe95273` |
| zlib | v1.4 | `99623ef7097352da7993ba614161fd6a311e046e` |
| libpng | v1.6.59 | `cd952f49f95bb27154ae77dbb103032d95f6e580` |
| libjpeg-turbo | 3.2.1 | `7b4993786d856cbccabfc0ed2f923ba000e326cc` |

- **How the pins are checked.** Each tag has to resolve to the commit above, or the build stops. libdatachannel's submodules (libjuice, usrsctp, libSRTP, plog) have to match the commits recorded in the parent.
- **Image decoders.** I build zlib, libpng and libjpeg-turbo myself because they parse cover art downloaded at runtime, and the SDK packages lagged behind on fixes. After linking, `build.sh` reads the linker map and fails unless every object in `libz.a`, `libpng.a` and `libjpeg.a` came from the pinned builds. The app also logs the linked versions at startup.
- **Records.** `dependency-provenance.txt` records the checked-out revisions, compiler version and output hashes, and `source-hashes.sha256` covers the source tree.

These checks prove what was built. They don't prove the upstream code is free of bugs, so I check advisories for these libraries every few months.

## Vita patches

Everything in `patches/` is applied by `build.sh`:

- **mbedTLS:** Vita entropy and millisecond timing, plus a config with DTLS-SRTP enabled (`mbedtls-config.sh`)
- **libdatachannel:** PIC off, because `vita-elf-create` can't handle `R_ARM_BASE_PREL`; kernel RNG seeding; and an ABI check for usrsctp's `sockaddr_conn`
- **usrsctp:** kernel RNG, and the BSD-style `sockaddr_conn` layout the Vita needs. Without it, SCTP bind fails with errno 106
- **libjuice:** kernel RNG with no `rand()` fallback, and a loopback UDP socket to wake the poll thread, since the Vita has no usable pipe for that

`compat/` supplies the POSIX headers and functions these libraries expect: `getifaddrs` via `sceNetCtl`, `ioctl(FIONBIO)` and the `cmsghdr` macros.

## Debugging a crash

Keep `build/app/VitaLuna` (the unstripped ELF) and `build/app/VitaLuna.map` from the same build as the VPK. With a Vita core dump, `vita-parse-core` can map the crash address back to source. Be careful with dumps: they contain process memory, which can include live Amazon tokens. Sign out (or remove the device from your Amazon account) before sharing one with anybody.

## Updating the CA bundle

The bundled `data/cacert.pem` is checked against a SHA-256 compiled into `src/ca_bundle_hash.h`. To update it:

1. Take the new bundle from a verified Mozilla, curl or certifi release.
2. Regenerate the header with the new length and hash.
3. Regenerate `source-hashes.sha256`.
4. Rerun the host tests and test TLS on a Vita.

`tools/ca_maintenance.py` helps with the comparison.

## Client identity

VitaLuna presents itself to Luna as the web client and to Amazon's sign-in as the Audible iOS app. Those values drift as Amazon ships updates, so they all live in `src/client_identity.h` with the date I last checked them. If Luna starts rejecting requests, look there first. `docs/PROTOCOL.md` has the full picture.
