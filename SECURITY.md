# Security

VitaLuna handles Amazon credentials on a modded console, so I take security seriously. This page covers what I protect against, what I can't protect against, and how to report a problem.

**The short version:** I've done everything I reasonably can, but an unofficial client on a hacked Vita can never be fully safe. Use a separate Amazon account with no saved payment methods if you can. Using VitaLuna is at your own risk.

## What's at stake

To get a Luna token, VitaLuna registers the Vita with Amazon using an unofficial device profile. Amazon returns a refresh token and website cookies. Their scope is decided by Amazon, and I haven't been able to verify that they're limited to Luna. Treat them like a password: if someone gets them, assume they can reach more than your games.

## What I protect against

**Credentials sitting on disk**
- By default nothing is saved. Tokens live in memory and are gone when the app closes.
- Saved login is opt-in. It stores only an AES-256-GCM encrypted refresh token, plus its region and format version, in `account-v2.bin`. No cookies are stored. The key is random and lives in the Vita's Safe Memory, never in a file. If Safe Memory isn't available, saving fails instead of falling back to plaintext.
- The stored format is versioned. Older formats are migrated only after authenticated decryption and validation. Known legacy credential files from early builds are removed, not imported.

**Credentials leaking over the network**
- Authenticated requests use HTTPS only, TLS 1.2 or newer, with certificate and hostname verification.
- Every authenticated request has to match a compiled policy of host, path and HTTP method. Credentials are attached only to the endpoint types that need them. Unknown or duplicate headers are rejected.
- All redirects on authenticated requests are blocked, same-origin ones included. System proxies are ignored.
- The configurable API base only accepts the two known Luna production proxies. A config file can't point your token at another server.
- The CA bundle is checked against a compiled SHA-256 before curl gets it.
- Region probes and cover art downloads carry no credentials. Cover art comes only from an allowlist of Amazon image hosts, capped at 2 MiB and 1024x1024, with no redirects.

**Credentials leaking through logs**
- Raw authentication replies, cookies, tokens, SDP and data channel text are never logged. Anything else that might carry a secret goes through redaction first.
- Sensitive strings are wiped from memory when I'm done with them, where practical.

**Sign-in and sign-out**
- Sign-in uses Amazon's own device code page, so VitaLuna never handles your password, 2FA codes or payment details.
- No sign-in request is sent until you've accepted the account notice.
- An explicit rejection from Amazon stops the sign-in polling straight away, instead of retrying.
- Sign-out asks Amazon to deregister the device, wipes the local files and Safe Memory slots, reads them back to confirm, and tells you if any step failed.

**The supply chain**
- Everything that parses network or downloaded data is built from pinned upstream commits: mbedTLS, curl, libdatachannel (with libjuice, usrsctp and libSRTP), zlib, libpng and libjpeg-turbo. The build checks each commit and fails if a stale SDK copy of an image library gets linked.
- The source tree has a SHA-256 manifest. CI runs in a digest-pinned Docker image with pinned Actions, and produces an SBOM and dependency provenance with each build.
- Host tests cover the storage, HTTP policy and logging paths, and the HTTP and protobuf parsers are fuzzed.

**Release integrity**
- Every release is signed with Ed25519 and ML-DSA-65 (post-quantum, FIPS 204), and both signatures must verify. The private keys are generated and kept offline; only the public keys are in `keys/`. See [docs/RELEASING.md](docs/RELEASING.md).

## Quantum resistance, honestly

- **Release signatures** are post-quantum: forging one needs ML-DSA-65 broken as well as Ed25519.
- **Saved login** uses AES-256-GCM. Quantum attacks on symmetric ciphers only halve the effective key strength, which still leaves about 128 bits. That's considered safe.
- **The connection to Amazon** is not post-quantum. A quantum-safe TLS handshake needs both ends to support a post-quantum key exchange such as ML-KEM. mbedTLS 3.6, the TLS library that fits on the Vita, doesn't offer one yet, and Amazon's servers decide what they accept. Someone recording traffic today could, in theory, decrypt it once large quantum computers exist. Tokens expire long before that, but it's a limit I can't remove from the client side. I'll revisit it when mbedTLS gains post-quantum key exchange.

## What I can't protect against

- **A compromised Vita.** Plugins, other homebrew with kernel access, memory dumps and crash dumps can all read live tokens. Safe Memory keeps the key out of ordinary files, but it isn't a hardware security module.
- **Memory wiping limits.** Wiping is best effort. Copies can remain inside libraries, OS buffers or a crash dump.
- **Amazon's decisions.** Amazon controls what the tokens can do and how long they last. It may also restrict accounts that use unofficial clients.
- **Forced exits.** If the app crashes or you kill it, the device stays registered until you sign out or remove it in your Amazon account settings.

## Staying safe

1. Use a separate Amazon account for Luna if you can, with no saved payment methods.
2. Only install VPKs from the [releases page](https://github.com/Arterious/VitaLuna/releases), and verify the signatures before installing (see [docs/RELEASING.md](docs/RELEASING.md)).
3. Leave saved login off unless you really need it, especially on a Vita other people use.
4. Sign out from VitaLuna (hold Select in the library) before uninstalling or handing the Vita to someone else.
5. Check your registered devices in your Amazon account now and then, and remove anything you don't recognise.
6. Never post account files, Safe Memory backups, crash dumps or photos of login codes. Read your log before sharing it.

## Reporting a vulnerability

Please don't open a public issue for security problems. Use GitHub's private vulnerability reporting on this repository ("Report a vulnerability" under the Security tab). Include the version, steps to reproduce on a test account, and sanitised logs. Never send me real credentials or unredacted dumps.

## Status

This is a pre-alpha. The security design has been through my own review and testing on hardware, but no independent audit. If you find something, I'd genuinely like to hear about it.
