# Changelog

## v0.63 (first public pre-alpha)

- New icon, LiveArea banner and launch splash. The splash stays for at least 5 seconds, and shows what start-up is doing if it takes longer
- Fixed the last known crash path: video textures were freed from a worker thread when a launch failed or was cancelled. They're now only freed on the render thread
- Quitting a game no longer freezes the screen while the session is ended on Amazon's side
- Ending a session now uses the same request as the Luna web client, with the reason included
- Warns in the log if a stream needs more reference frames than the decoder is set up for
- Soak logging: memory, frame rate, drops and audio health are written every 5 minutes, with a leak check at the end of each session
- Split the old `main.cpp` into focused files, and wrote up the protocol in `docs/PROTOCOL.md`
- Releases are now signed with Ed25519 and ML-DSA-65 (post-quantum), with the keys kept offline. See `docs/RELEASING.md`
- The account notice now says plainly that you use VitaLuna at your own risk. Everyone will see it once more after updating

## v0.62

- All the values VitaLuna uses to identify itself to Amazon now live in one place (`src/client_identity.h`)
- If Luna starts rejecting the client version, you get a clear error, and two `config.ini` keys let you update the values without a rebuild

## v0.61

- The cover art decoders (zlib 1.4, libpng 1.6.59, libjpeg-turbo 3.2.1) are now built from pinned sources instead of older SDK packages. The build fails if an SDK copy gets linked

## v0.53 to v0.60: latency work

- Profiled the whole pipeline: input, network, decode, presentation, scheduling and thread affinity
- Inputs are sent the moment a button changes
- Presentation modes that trade smoothness against latency, plus faster queue and clock handling

## v0.45 to v0.52: library and interface

- Graphical cover grid with favourites, recently played, search and filters
- Shooter mapping, an optional floating keyboard and native-size UI text
- Video recovery at IDR frames, frame pacing and adaptive audio buffering

## v0.38 to v0.44: network and supply chain

- Independent controller polling, connection recovery and experimental bitrate adaptation
- Pinned dependencies, a source hash manifest, SBOM generation, CA bundle checks and fuzz testing
- Credential storage format migration and a strict HTTP header allowlist

## v0.31 to v0.37: getting it working

- First native streams on hardware (v0.32 and v0.35)
- Cookie-based sign-in modelled on the Luna website
- Security hardening: memory-only login by default, Safe Memory encrypted saved login, host and path allowlisting, redirect blocking, log redaction and the account notice
- Settings screen, in-game keyboard, 60 FPS and DualShock metadata experiments
