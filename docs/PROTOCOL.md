# Luna protocol notes

These are my notes on how VitaLuna talks to Amazon and Luna. I wrote them so that when Amazon changes something, I (or you) can work out what broke without starting from scratch. None of this is documented by Amazon. I pieced it together from the Luna web client, [LunaNX](https://github.com/kazar-root/LunaNX) by kazar-root and [Amazon-luna-PS5](https://github.com/bornicho1982/Amazon-luna-PS5) by bornicho1982, so treat it as observed behaviour, not a spec.

The values that make VitaLuna look like a real client live in `src/client_identity.h`. When requests start failing, check that file first.

Last reviewed: v0.63, December 2026.

## 1. Sign in (src/auth.cpp)

Amazon device code pairing, registered as the Audible iOS app because that profile can return website cookies.

1. **Code pair.** `POST {identityHost}/auth/create/codepair` with `code_data {device_serial, device_type, domain: "Device"}`. The response has a short code and a URL (for the UK, `amazon.co.uk/code`) shown to the player.
2. **Poll.** `POST {identityHost}/auth/register` with the registration profile (device type, app name and version, OS, software version, model), `requested_token_type [bearer, mac_dms, website_cookies]`, the cookie domain for the region and `use_global_authentication`.
   * HTTP 401 with code `Unauthorized` means the player has not entered the code yet: keep polling.
   * Expired, slow down (or 429) and server errors (0 or 5xx) are handled separately; explicit 400/401/403 is a denial and stops polling.
   * A rejection mentioning the app version is reported as needing a newer VitaLuna.
3. **Luna token.** `GET {lunaOrigin}/token` with the Amazon cookies returns the Luna access token.
4. **Renewal.** `POST {www host}/ap/exchangetoken/cookies` (form body) refreshes the cookies from the refresh token. `ensureFresh` renews before expiry; a Luna call that gets 401/403 forces one renewal and retries once.
5. **Sign out.** `/auth/token` then `/auth/deregister`.

The device serial is 40 hex characters generated on first use. Tokens are kept in memory unless saved login is enabled (see [SECURITY.md](../SECURITY.md)).

## 2. Luna API (src/luna_api.cpp)

Every call is `POST {base}/{operation}` with a JSON body sent as `text/plain;charset=UTF-8`.

* **Base:** `https://proxy-prod.tempo.digital.a2z.com` (North America) or `https://proxy-prod.eu-west-1.tempo.digital.a2z.com` (Europe). `getAppConfig` may name one of these two as `endpoints.clientProxy`; anything else is ignored.
* **Headers:** `Origin` and `Referer` are the Luna site, plus the browser user agent and `x-amz-client-version`, `x-amz-country-of-residence`, `x-amz-device-serial-number`, `x-amz-device-type: browser`, `x-amz-locale`, `x-amz-marketplace-id`, `x-amz-platform: web`, `x-amz-react-version`, `x-amz-session-id`, `x-amz-tdi`, `x-amz-timezone` and `x-amzn-requestid` (a new UUID for each request). `x-amz-access-token` is added after sign in, and `x-amz-profile-token` after profile selection.

| Operation | Purpose | Key request fields | Key response fields |
| --- | --- | --- | --- |
| `getAppConfig` | Endpoints and features | `stageOverride: "Prod"` | `endpoints.clientProxy`, `endpoints.horizonte` (site origin), `endpoints.supportedRegions`, `tdi`, `marketplaceId`, `profilePageContext`, `features` (those with `forwardToProtocol`) |
| `player/playerLogin` | Select the player profile | profile page context | profile token |
| `getPage` | Catalogue and game pages | `timeout`, `featureScheme: WEB_V1`, `clientContext`, page `{pageId, pageType}` | Widgets; `landing_library` and `landing_home` for lists, `game_detail` for a game |
| `createGameSessionJob` | Ask for a server | `timeout: 10000`, `gameId`, `playToken`, `productStage`, `signalingRequest` (offer JSON as a string), `regionLatencies`, `regionPreferences`, `clientFeatures {dataUsage: STANDARD, routing: [TURN]}`, `clientContext` | `gameSessionJobId` |
| `getGameSessionJob` | Poll the queue | `gameSessionJobId` | `status`, `retryAfterMs`, `positionInLine`, `gameSession {sessionId, region, signalingResponse}` |
| `terminateGameSession` | End a running session | `timeout: 10000`, `sessionIds: [id]`, `terminationReason` (`OVERLAY_EXIT` when the player quits, otherwise `UNKNOWN`) | `failedIds` |
| `cancelGameSessionJob` | Withdraw a queued job | `gameSessionJobId` | |

**Launching a game:** `getPage` for `game_detail` returns a `GAME_SESSION_ASYNC` action whose payload holds the `playToken` and product stage. An entitlement or subscription failure appears in the job's failure reason.

**Region probes:** before creating a session, each entry in `supportedRegions` is timed with a credential-free request to its `endpointUrl?timestamp=…`. The results are sent as `regionLatencies` and the fastest as `regionPreferences`. Results are cached for a short time.

**Queue:** poll `getGameSessionJob` at the server's `retryAfterMs` (bounded) for up to 30 minutes, showing `positionInLine`. `COMPLETED_SUCCEEDED` with a session means ready. Failure statuses carry `failureReason`, `errorCode` or `message`.

## 3. WebRTC (src/stream.cpp)

* **Offer:** video `mid 0`, H.264 payload 96 (`42e01f`, receive only); audio `mid 1`, Opus 111 (send and receive). It is sent in `signalingRequest` with extras: the forwarded features, browser metadata and `requestedChannels [display, input, audio, control]`.
* **Answer:** the session's signalling response. Media callbacks are registered before the answer is applied.
* **Transport:** ICE with TURN routing as requested, then DTLS and SRTP. libdatachannel, usrsctp and libjuice are patched for the Vita (see `patches/`).
* **Data channels** (created by the client):
  * `inputChannel`: unordered, `maxRetransmits 0`.
  * `clientMessageChannel`: control.

## 4. Control messages (clientMessageChannel)

Protobuf messages. Server to client payloads have a 16-byte header with a little-endian payload length at offset 8.

**Client to server (BrowserClientMessage fields):**

* `30` features: the forwarded feature list.
* `40` display session configuration. Field 1 is 1. Field 3 is display: resolution (1 width, 2 height), 2 FPS and 3 safe area. Field 4 is codec: 1 = 0, 2 H.264 profile, 3 level, 5 = 4. Then 6 min, 7 max and 8 start bitrate, and 9 = 1.
* `42` client context: browser metadata (name, version, OS).
* `20` ping: field 1 is the epoch time in milliseconds. It is echoed back by the server and used for RTT.
* `12` idle reset: sent every 30 s and in reply to an idle warning.
* `13` acknowledge close.

**Server to client:**

* `10` close: field 3 is the reason code. The client acknowledges with `13`; normal reason codes return to the library.
* `11` idle warning: answered with `12`.
* `20` ping echo.

## 5. Input (inputChannel)

Sent on change and at a bounded steady rate. Each packet is `proto.dcv.input.ClientMessage`:

* `36` input ready, sent once when the channel opens.
* `104` GamePadEvent:
  * `2` packet counter;
  * `3` button bitmask;
  * `4` and `5` triggers, scaled 0 to 65534;
  * `6` to `9` stick axes, 0 to 65534 with 32767 as centre;
  * `12` timing: `1` timestamp in ms, `3` = 4, `8` timestamp.

The keyboard sends UTF-16 key events, as covered by the host tests.

## 6. Video specifics

The SPS is rewritten to set `bitstream_restriction` with `max_num_reorder_frames 0`, so the Vita decoder outputs frames immediately. The hardware decoder is created for 4 reference frames at up to 1280x720. A stream asking for more logs a warning.

## 7. When something breaks

1. Read `log.txt`. Luna failures are logged with operation name and HTTP status, and a suspected client version rejection names the values sent.
2. Compare the failing request with the current Luna web client in a desktop browser's network tab.
3. If only the Chrome or Luna web version changed, set `client_browser_version` and `client_react_version` in `config.ini`. Anything else is a code change: update this file and `client_identity.h` with the date checked.
