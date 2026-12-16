#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
CXX=${FUZZ_CXX:-clang++};CC=${FUZZ_CC:-clang};RUNS=${FUZZ_RUNS:-10000}
flags=(-g -O1 -fno-omit-frame-pointer -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined)
"$CXX" "${flags[@]}" -std=c++17 -Isrc -Itests/stubs -Ithird_party tests/fuzz/network_fuzz.cpp src/proto.cpp src/http.cpp src/log.cpp -lcurl -lcrypto -o "$T/network"
"$CC" -g -O1 -fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=undefined -Isrc -c src/artwork_decode.c -o "$T/artwork.o"
"$CXX" "${flags[@]}" -Isrc tests/fuzz/artwork_fuzz.cpp "$T/artwork.o" -lpng -ljpeg -lz -o "$T/artwork"
mkdir "$T/net-seeds" "$T/art-seeds"
cp tests/fuzz/seeds/* "$T/art-seeds/"
printf '\200\340\000\001\000\000\000\001\000\000\000\000\145\001' > "$T/net-seeds/rtp"
printf '\010\001\022\003abc' > "$T/net-seeds/proto"
printf 'https://api.amazon.co.uk/auth/token' > "$T/net-seeds/url"
printf '\211PNG\r\n\032\n' > "$T/art-seeds/png"
printf '\377\330\377\340\000\020JFIF\000\001\001\000' > "$T/art-seeds/jpeg"
for target in network artwork; do
 corpus="$T/net-seeds"; [[ "$target" != artwork ]] || corpus="$T/art-seeds"
 "$T/$target" "$corpus" -runs="$RUNS" -seed=42 -max_len=8192 -timeout=5 -rss_limit_mb=1024
 done
