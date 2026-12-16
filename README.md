# VitaLuna

VitaLuna is my unofficial Amazon Luna client for the PS Vita. It signs in with a code on your phone, lists your Luna games, and streams them to the Vita over WebRTC with the Vita's hardware H.264 decoder doing the heavy lifting.

This is a **pre-alpha**. Streaming works on my Vita at up to 60 FPS, and I've been playing on it for a while, but it hasn't been tested on many other consoles, networks or accounts yet. Expect rough edges.

> **Please read the [account risk](#your-account-your-risk) section before you sign in.** VitaLuna talks to Amazon, and an Amazon account is a high-value target. I've put a lot of work into protecting it, but using an unofficial client is ultimately your decision and your risk.

## Requirements

- A PS Vita on HENkaku or Ensō
- An Amazon account with Luna access in a supported store: GB, US, CA, DE, FR, IT or ES
- Decent 2.4 GHz Wi-Fi. The Vita doesn't do 5 GHz, so being close to the router makes a real difference

## Install

1. Download the latest `VitaLuna.vpk` from the [releases page](https://github.com/Arterious/VitaLuna/releases) and install it with VitaShell. Please only download it from there. Every release is signed, so you can check it's really mine before installing (see [Verifying downloads](#verifying-downloads)).
2. Launch VitaLuna. After the splash screen you'll get an account notice. Read it, then hold Cross to accept. No sign-in request goes to Amazon until you do.
3. Open the address shown on screen on your phone or computer (`amazon.co.uk/code` for the UK) and type in the code. You approve the sign-in on Amazon's own website, so VitaLuna never sees your password, 2FA code or payment details.
4. Your library loads and you're ready to play.

To upgrade, install the new VPK over the old one. Settings and logs live in `ux0:data/VitaLuna/`.

## Using it

In the library:

- D-pad or a tap selects a game, and Cross launches it
- L and R cycle through All games, Recently played, Library, Home and Favourites
- Triangle favourites a game, and Square opens search
- Tap Select to refresh. Hold Select to sign out, which also asks Amazon to deregister the Vita
- Start opens Settings

While playing, hold Start + Select or tap the top centre of the front screen to open the VitaLuna menu, which has Resume, Keyboard, Mapping and Quit game. Always quit from this menu if you can, so the session ends cleanly on Amazon's side.

### Controls

| Vita | Luna |
| --- | --- |
| Cross / Circle / Square / Triangle | Cross / Circle / Square / Triangle |
| L / R | L1 / R1 |
| Rear touch, top left / top right | L2 / R2 |
| Rear touch, bottom left / bottom right | L3 / R3 |
| Front touch, top left corner | Share / Select |
| Front touch, top right corner | Touchpad click |
| Start / Select | Options / Share |
| Hold Start + Select, or tap top centre | VitaLuna menu |

For shooters there's an optional Shooter mapping that puts the triggers on the physical L and R, and the bumpers on the rear touch. Set it as your default in Settings, or toggle it mid-game from the menu.

### Settings

Most things are in the Settings screen. Everything is also in `ux0:data/VitaLuna/config.ini`, which is written on first launch. Delete it to go back to the defaults. The ones worth knowing:

- `region`: your Amazon store (`GB` by default)
- `stream_fps`: 30 or 60. 60 feels noticeably better, but it's still marked experimental
- `max_bitrate`: lower this if the picture stutters on weaker Wi-Fi
- `show_stats`: puts resolution, frame rate, round trip time and drops on screen
- `remember_login`: 0 by default. See the security section before turning it on
- `debug_log`: extra network diagnostics in the log

## Your account, your risk

I'm going to be straight about this, because it matters more than anything else in this README.

**Amazon accounts are high-risk accounts.** Yours probably has payment cards, addresses, order history and maybe Alexa or Prime Video attached. VitaLuna signs in through Amazon's device-linking flow, registered with an unofficial device profile. The tokens Amazon hands back are controlled entirely by Amazon. I haven't been able to prove they only work for Luna, so assume a stolen token could reach more than your games.

On top of that, a hacked Vita is not a secure device. Plugins, other homebrew, crash dumps and anything with kernel access can read memory, and that includes live tokens. Amazon may also decide it doesn't like unofficial clients and restrict accounts that use them.

So, please:

- **Use a separate Amazon account for Luna if you can,** ideally one with no saved payment methods.
- Don't share your log, account files or crash dumps publicly without checking them first.
- If anything looks off, sign out from VitaLuna and remove the device in your Amazon account settings under your registered devices.

**By using VitaLuna you accept that risk.** I provide it as is, with no warranty. I can't be responsible for anything that happens to your Amazon account.

### What I've done to protect it

That said, I've treated security as the main feature, not an afterthought. Here's what's in place. There's more detail in [SECURITY.md](SECURITY.md).

- **No password ever touches the Vita.** Sign-in happens on Amazon's website with a device code.
- **No sign-in request is sent before you accept the notice.**
- **Login lives in memory by default.** Close the app and it's gone. Saved login is opt-in, needs a hold-to-confirm, and stores only an AES-256-GCM encrypted refresh token. The key is kept in the Vita's Safe Memory, never in a file. If that storage fails, it refuses to save rather than falling back to plaintext.
- **Locked-down networking.** All authenticated traffic is HTTPS, TLS 1.2 or newer, with full certificate and hostname checks. Every request is checked against a compiled list of allowed Amazon hosts, paths and methods. Redirects are blocked, and credentials are only attached to the endpoints that need them. The CA bundle is hash-checked before use.
- **Clean logs.** Tokens, cookies, raw server replies and connection details are redacted or never logged.
- **Sign-out is real sign-out.** It asks Amazon to deregister the device, wipes the local data and the Safe Memory key, and tells you if any of that failed.
- **Pinned dependencies.** Everything that handles network or downloaded data is built from exact upstream commits and checked: mbedTLS, curl, libdatachannel, and the image decoders zlib, libpng and libjpeg-turbo. The build fails if a stale SDK copy sneaks in. The source tree has a SHA-256 manifest, and CI builds produce an SBOM.
- **Signed releases.** Every release is signed with a classic and a post-quantum key, both kept offline. See [Verifying downloads](#verifying-downloads).
- **Tested.** Host tests cover the security paths, the HTTP and protobuf parsers are fuzzed, and there's a callback shutdown test that runs a hundred times.

None of this makes an unofficial client risk-free. It just makes it as safe as I know how to make it.

## Verifying downloads

A tampered VitaLuna could steal Amazon logins, so I sign every release twice: once with Ed25519 and once with ML-DSA-65, the NIST post-quantum signature standard. Both signatures have to pass. The signing keys are kept offline and never go near GitHub.

For a quick check, compare the VPK's SHA-256 with the one in the release notes. For the full check, run this with Python 3 and OpenSSL 3.5 or newer, after downloading the release files into one folder:

```sh
python3 tools/hybrid_release.py verify path/to/folder \
  --ed25519 keys/release-ed25519.pem --mldsa65 keys/release-mldsa65.pem \
  --version v0.63 --repo Arterious/VitaLuna
```

The public keys are in [`keys/`](keys/), and [docs/RELEASING.md](docs/RELEASING.md) walks through it step by step.

Key fingerprints (SHA-256 of each public key in DER form), so you can check the keys you're using are mine:

- Ed25519: `ce5a6dddbc7e8fc2da3ebc08cf72cc3f737faebd25f9a0ef9b0ff994998b6ac1`
- ML-DSA-65: `60407dc40667a05cfaa84e1a65c280ec956e2593515f092216811b538c0084b9`

## Known issues

- This is pre-alpha. I've mostly tested on one Vita, one router and one account, in the UK
- 60 FPS, the in-game keyboard and DualShock metadata are still experimental
- On weak Wi-Fi expect stutter and recovery frames. Lowering `max_bitrate` helps
- If Amazon changes Luna, things can break overnight. When that happens, the log usually says why

If something goes wrong, please open an issue saying which version you're on, what you were doing, your region and whether you were at 30 or 60 FPS. Attach `ux0:data/VitaLuna/log.txt`, but **read it first**. I've tried hard to keep secrets out of it, but it's your account, so check. Never attach account files or crash dumps.

## Build

The supported way to build is the pinned Docker image, which is what CI uses:

```sh
bash build-docker.sh
```

Or with a local VitaSDK:

```sh
export VITASDK=/usr/local/vitasdk
export PATH=$VITASDK/bin:$PATH
./build.sh
```

`build.sh` fetches and verifies mbedTLS, libdatachannel (with libjuice, usrsctp and libSRTP), curl, zlib, libpng and libjpeg-turbo at pinned commits, applies my Vita patches, and builds the VPK. It deliberately refuses to start if a `build/` directory already exists, so you never get stale dependencies. Keep `build/app/VitaLuna` (the unstripped ELF) and `VitaLuna.map` with a release so crash addresses can be traced back to source.

The full details are in [docs/BUILDING.md](docs/BUILDING.md), and how releases are signed is in [docs/RELEASING.md](docs/RELEASING.md). If you want to understand or fix how the client talks to Luna, start with [docs/PROTOCOL.md](docs/PROTOCOL.md).

The Vita-specific work, briefly:

- `compat/` fills in the POSIX bits libjuice and usrsctp expect: `getifaddrs`, `ioctl(FIONBIO)`, `struct cmsghdr` and friends
- `patches/` makes usrsctp, libjuice and libdatachannel use the Vita kernel RNG and fixes usrsctp's `sockaddr_conn` layout for the Vita's BSD-style sockaddr. It also replaces libjuice's pipe wake-up with a loopback socket, turns off PIC, which `vita-elf-create` can't handle, and gives mbedTLS Vita entropy and timing
- `src/video.cpp` rewrites the SPS so the hardware decoder doesn't hold frames back. It also recovers at IDR frames after packet loss, and only ever frees GPU textures on the render thread
- `tests/` runs on any Linux box with `bash tests/run-host-tests.sh`

## Credits

VitaLuna wouldn't exist without the people who worked out Luna before me:

- **[LunaNX](https://github.com/kazar-root/LunaNX) by [kazar-root](https://github.com/kazar-root)**, the Luna client for Nintendo Switch. It showed me which sign-in steps and request details Luna actually cares about, including the cookie-based sign-in, profile selection and the keyboard event layout. LunaNX is GPL-3.0, so I used it purely as a reference: VitaLuna's code is my own and doesn't copy from it.
- **[Amazon-luna-PS5](https://github.com/bornicho1982/Amazon-luna-PS5) by [bornicho1982](https://github.com/bornicho1982)**. Its protocol notes and captured web client bundles saved me a lot of digging, including the session termination format. Third-party code is listed in [THIRD_PARTY.md](THIRD_PARTY.md).

## Support development

If you'd like to support my independent homebrew development, voluntary donations are appreciated but never required. All releases and source code remain freely available.

[![Donate with PayPal](https://img.shields.io/badge/Donate-PayPal-00457C?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/donate/?hosted_button_id=MJ278SX6UTE26)

## Licence

VitaLuna is released under the [MIT licence](LICENSE). You're free to use, change and share it, including in your own projects, as long as you keep my copyright notice and credit me. The VitaLuna logo, banner and icon are covered by the same terms.

The third-party code and patches keep their own licences, listed in [THIRD_PARTY.md](THIRD_PARTY.md).

## Disclaimer

VitaLuna is an unofficial, fan-made client. It is not affiliated with, endorsed by or supported by Amazon. Amazon, Luna and related marks belong to Amazon.com, Inc. or its affiliates. You need your own Amazon account with Luna access, and no game content is included in this repository or its releases.
