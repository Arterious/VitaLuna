#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
CXX=${CXX:-g++}
"$CXX" -std=c++17 -pthread -Wall -Wextra -Isrc tests/latency_metrics_test.cpp -o "$TMP/latency"
"$TMP/latency"
echo "PASS: latency histogram and concurrent drain"
"$CXX" -std=c++17 -pthread -Wall -Wextra -Isrc tests/thread_profile_test.cpp -o "$TMP/profile"
"$TMP/profile" "$TMP/affinity-profile.txt"
echo "PASS: affinity profiles and safe mask"
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/queue_policy_test.cpp -o "$TMP/queue"
"$TMP/queue"
echo "PASS: queue deadline, retry interval and elapsed display"
"$CXX" -std=c++17 -pthread -Wall -Wextra -Isrc tests/callback_gate_test.cpp -o "$TMP/callback"
"$TMP/callback"
echo 'PASS: callback shutdown (100 cycles)'
"$CXX" -std=c++17 -pthread -Wall -Wextra -Isrc -Itests/stubs tests/audio_test.cpp src/audio.cpp -o "$TMP/audio"
"$TMP/audio"
echo 'PASS: mocked audio grain, failure cleanup and repeated concurrent push/stop'
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/rtp_test.cpp -o "$TMP/rtp"
"$TMP/rtp"
echo 'PASS: strict H264 RTP (wrap, reordering, loss, malformed STAP/FU, missing marker)'
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/bitrate_test.cpp -o "$TMP/bitrate"
"$TMP/bitrate"
echo 'PASS: adaptive bitrate bounds and backoff'
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/soak_monitor_test.cpp -o "$TMP/soak"
"$TMP/soak"
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/client_identity_test.cpp -o "$TMP/identity"
"$TMP/identity"
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/config_test.cpp src/config.cpp -o "$TMP/config"
"$TMP/config" "$TMP/config.ini"
echo 'PASS: conservative defaults, configuration bounds and roundtrip'
# The host-only crypto adapter uses real OpenSSL; the Vita binary uses mbedTLS.
mkdir -p "$TMP/security"
"$CXX" -std=c++17 -Wall -Wextra -Isrc -Itests/stubs -Ithird_party tests/security_test.cpp src/auth.cpp src/secure_store.cpp src/config.cpp -lcrypto -o "$TMP/security-test"
"$TMP/security-test" "$TMP/security"
"$CXX" -std=c++17 -pthread -Wall -Wextra -Isrc -Itests/stubs -Ithird_party tests/security_http_log_test.cpp src/http.cpp src/log.cpp -lcurl -lcrypto -o "$TMP/security-http"
"$TMP/security-http" "$TMP/security.log" "$PWD/data/cacert.pem"
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/interaction_test.cpp src/proto.cpp -o "$TMP/interaction"
"$TMP/interaction"
echo 'PASS: 30/60 FPS H264 level, clean server exit classification, UTF-16 keyboard conversion and key event wire format'

"$CXX" -std=c++17 -Wall -Wextra -Isrc -Ithird_party tests/controller_profile_test.cpp -o "$TMP/controller-profile"
"$TMP/controller-profile"
echo 'PASS: opt-in controller metadata and rejection policy'
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/network_policy_test.cpp -o "$TMP/network-policy"
"$TMP/network-policy"
echo 'PASS: network rate policy, bounded one-time relaunch eligibility and controller send scheduling'
"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/conservative_test.cpp src/proto.cpp -o "$TMP/conservative"
"$TMP/conservative"
"$CXX" -std=c++17 -Wall -Wextra -Isrc -Itests tests/rtp_equivalence_test.cpp -o "$TMP/rtp-equivalence"
"$TMP/rtp-equivalence"
echo 'PASS: cached axes, byte-identical reusable input encoder, bounded poll cadence, 90000 RTP differential cases' 

${CC:-cc} -std=c11 -Wall -Wextra -Isrc -c src/artwork_decode.c -o "$TMP/artwork.o"
"$CXX" -std=c++17 -Wall -Wextra -Isrc -Ithird_party tests/catalogue_test.cpp "$TMP/artwork.o" -lpng -ljpeg -lz -o "$TMP/catalogue"
"$TMP/catalogue" "$TMP/recent.txt"

"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/keyboard_bubble_test.cpp -o "$TMP/keyboard-bubble"
"$TMP/keyboard-bubble"
echo 'PASS: keyboard bubble placement, touch gating, single activation and disabled state'

"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/playback_policy_test.cpp -o "$TMP/playback-policy"
"$TMP/playback-policy"
echo 'PASS: frame backlog age bounds, adaptive audio target, drift and overflow policy'

"$CXX" -std=c++17 -Wall -Wextra -Isrc -Ithird_party tests/library_grid_test.cpp -o "$TMP/library-grid"
"$TMP/library-grid" "$TMP/favourites.txt"
echo 'PASS: grid navigation, touch hit tests, bounded thumbnail scaling and favourite persistence'

PYTHONDONTWRITEBYTECODE=1 python3 tests/vpk_test.py

"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/text_policy_test.cpp -o "$TMP/text-policy"
"$TMP/text-policy"
echo 'PASS: native text sizes, pixel snapping, UTF-8 replacement and padded glyph packing'

"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/image_quality_test.cpp -o "$TMP/image-quality"
"$TMP/image-quality"
echo 'PASS: optional RGB range expansion, alpha/padding preservation, surface bounds, quality presets and processing budget'

"$CXX" -std=c++17 -pthread -Wall -Wextra -Isrc -Itests/stubs tests/async_log_test.cpp src/log.cpp -o "$TMP/async-log"
"$TMP/async-log" "$TMP/async.log"
echo 'PASS: bounded background log worker, concurrent producers, drain and reinitialization'

"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/shoulder_mapping_test.cpp -o "$TMP/shoulder-mapping"
"$TMP/shoulder-mapping"
echo 'PASS: all 16 shoulder/trigger combinations, unchanged axes and unrelated buttons, neutral state'

"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/presentation_policy_test.cpp -o "$TMP/presentation"
"$TMP/presentation"
echo 'PASS: bounded fresh predecessor, reservation safety, burst presentation and 30 FPS/recovery bypass'
"$CXX" -std=c++17 -pthread -Wall -Wextra -Isrc tests/region_probe_test.cpp -o "$TMP/regions"
"$TMP/regions"
echo 'PASS: concurrent regional probes, bounded worker count, best-of-two, cancellation, failure and cache expiry'

"$CXX" -std=c++17 -Wall -Wextra -Isrc tests/atlas_test.cpp -o "$TMP/atlas"
"$TMP/atlas" data/ui-atlas.bin
