#!/usr/bin/env bash
# Builds zlib, libpng, libjpeg-turbo, mbedTLS, libdatachannel and curl for the Vita, then VitaLuna.vpk.
# Needs VITASDK set, plus the opus and libvita2d packages. The SDK's zlib, libpng and
# libjpeg-turbo packages may be present but are not linked: the pinned builds in
# build/deps take precedence and the linked versions are checked after the build.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
: "${VITASDK:?set VITASDK}"
export PATH="$VITASDK/bin:$PATH"

MBEDTLS_REV=v3.6.8
MBEDTLS_COMMIT=82e69999f91126589a28b70dd75b69fbcabe2711
LDC_REV=v0.25.0
LDC_COMMIT=af4d275e6a61ba3da7ed83dec8d2edb63f51a2bc
CURL_REV=curl-8_23_0
CURL_COMMIT=3163ec065643ba20709f190111f42c3e1fe95273
# Cover art decoders parse data downloaded at runtime, so they are pinned like the TLS stack.
ZLIB_REV=v1.4
ZLIB_COMMIT=99623ef7097352da7993ba614161fd6a311e046e
LIBPNG_REV=v1.6.59
LIBPNG_COMMIT=cd952f49f95bb27154ae77dbb103032d95f6e580
LIBJPEG_REV=3.2.1
LIBJPEG_COMMIT=7b4993786d856cbccabfc0ed2f923ba000e326cc

BUILD="$ROOT/build"
DEPS="$BUILD/deps"
TOOLCHAIN="$VITASDK/share/vita.toolchain.cmake"
JOBS="$(nproc)"
COMPAT="-isystem $ROOT/compat -include $ROOT/compat/vita_force.h -D_GNU_SOURCE -D__BSD_VISIBLE=1"
# Do not reuse an unverified build cache or previously patched dependency tree.
if [ -e "$BUILD" ]; then
    echo "Existing build directory; move or remove it before a verified clean build." >&2
    exit 1
fi
(cd "$ROOT" && sha256sum -c source-hashes.sha256)
mkdir -p "$DEPS"
: > "$ROOT/dependency-provenance.txt"

fetch() {
    local url=$1 rev=$2 dir=$3 expected=$4 actual submodules
    if [ -e "$dir" ]; then
        echo "Unexpected dependency directory: $dir" >&2; exit 1
    fi
    # Guard against local-path interpretation of a remote clone URL.
    if [ -n "$(find . -maxdepth 1 -name '*:*' -print -quit)" ]; then
        echo "Unexpected colon-containing path in build working directory" >&2; exit 1
    fi
    git -c protocol.file.allow=never clone --recursive --depth 1 --shallow-submodules -b "$rev" "$url" "$dir" || exit 1
    actual=$(git -C "$dir" rev-parse HEAD) || exit 1
    [ "$actual" = "$expected" ] || { echo "Dependency commit mismatch: $url" >&2; exit 1; }
    submodules=$(git -C "$dir" submodule status --recursive) || exit 1
    if printf '%s\n' "$submodules" | grep -q '^[+U-]'; then
        echo "Unverified submodule checkout: $url" >&2; exit 1
    fi
    { printf '%s %s %s\n' "$url" "$rev" "$actual"; printf '%s\n' "$submodules"; } >> "$ROOT/dependency-provenance.txt"
    return 0
}

# Image decoding stack: zlib, then libpng against it, then libjpeg-turbo (libjpeg API only).
IMG_ARGS=(
	-DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEPS"
	-DCMAKE_POSITION_INDEPENDENT_CODE=OFF -DBUILD_SHARED_LIBS=OFF
	-DCMAKE_FIND_ROOT_PATH="$DEPS;$VITASDK/arm-vita-eabi"
)
if [ ! -f "$DEPS/lib/libz.a" ]; then
	SRC="$BUILD/zlib"
	fetch https://github.com/madler/zlib "$ZLIB_REV" "$SRC" "$ZLIB_COMMIT"
	cmake -S "$SRC" -B "$SRC/build-vita" "${IMG_ARGS[@]}" -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_STATIC=ON \
		-DZLIB_BUILD_TESTING=OFF -DZLIB_BUILD_MINIZIP=OFF -DZLIB_INSTALL_COMPAT_DLL=OFF
	cmake --build "$SRC/build-vita" -j"$JOBS"
	cmake --install "$SRC/build-vita"
	# Some zlib CMake versions name the static archive libzs.a
	[ -f "$DEPS/lib/libz.a" ] || cp "$DEPS/lib/libzs.a" "$DEPS/lib/libz.a"
fi
if [ ! -f "$DEPS/lib/libpng.a" ]; then
	SRC="$BUILD/libpng"
	fetch https://github.com/pnggroup/libpng "$LIBPNG_REV" "$SRC" "$LIBPNG_COMMIT"
	cmake -S "$SRC" -B "$SRC/build-vita" "${IMG_ARGS[@]}" -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_TESTS=OFF \
		-DPNG_TOOLS=OFF -DPNG_FRAMEWORK=OFF -DPNG_HARDWARE_OPTIMIZATIONS=OFF \
		-DZLIB_ROOT="$DEPS" -DZLIB_INCLUDE_DIR="$DEPS/include" -DZLIB_LIBRARY="$DEPS/lib/libz.a"
	cmake --build "$SRC/build-vita" -j"$JOBS"
	cmake --install "$SRC/build-vita"
	[ -f "$DEPS/lib/libpng.a" ] || cp "$DEPS/lib/libpng16.a" "$DEPS/lib/libpng.a"
fi
if [ ! -f "$DEPS/lib/libjpeg.a" ]; then
	SRC="$BUILD/libjpeg-turbo"
	fetch https://github.com/libjpeg-turbo/libjpeg-turbo "$LIBJPEG_REV" "$SRC" "$LIBJPEG_COMMIT"
	cmake -S "$SRC" -B "$SRC/build-vita" "${IMG_ARGS[@]}" -DENABLE_SHARED=OFF -DENABLE_STATIC=ON \
		-DWITH_TURBOJPEG=OFF -DWITH_SIMD=OFF -DWITH_TOOLS=OFF -DWITH_TESTS=OFF -DWITH_JAVA=OFF \
		-DCMAKE_INSTALL_LIBDIR=lib
	cmake --build "$SRC/build-vita" -j"$JOBS"
	cmake --install "$SRC/build-vita"
fi

if [ ! -f "$DEPS/lib/libmbedtls.a" ]; then
	SRC="$BUILD/mbedtls"
	fetch https://github.com/Mbed-TLS/mbedtls "$MBEDTLS_REV" "$SRC" "$MBEDTLS_COMMIT"
	git -C "$SRC" apply "$ROOT/patches/mbedtls-vita.patch"
	(cd "$SRC" && bash "$ROOT/patches/mbedtls-config.sh")
	cmake -S "$SRC" -B "$SRC/build-vita" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="$DEPS" -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DMBEDTLS_FATAL_WARNINGS=OFF \
		-DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=OFF
	cmake --build "$SRC/build-vita" -j"$JOBS"
	cmake --install "$SRC/build-vita"
fi

MBED_ARGS=(
	-DCMAKE_FIND_ROOT_PATH="$VITASDK/arm-vita-eabi;$DEPS"
	-DMbedTLS_INCLUDE_DIR="$DEPS/include"
	-DMbedTLS_LIBRARY="$DEPS/lib/libmbedtls.a"
	-DMbedX509_LIBRARY="$DEPS/lib/libmbedx509.a"
	-DMbedCrypto_LIBRARY="$DEPS/lib/libmbedcrypto.a"
)

# A new ABI patch must rebuild all WebRTC dependencies, even with a cached v0.30 build.
apply_once() {
    local repo=$1 patch=$2
    if git -C "$repo" apply --recount --check "$patch"; then
        git -C "$repo" apply --recount "$patch"
    elif ! git -C "$repo" apply --recount --reverse --check "$patch"; then
        echo "Patch neither applied nor applicable: $patch" >&2
        return 1
    fi
}
RTC_STAMP="$DEPS/.vitaluna-rtc-031"
if [ ! -f "$DEPS/lib/libdatachannel-static.a" ] || [ ! -f "$RTC_STAMP" ]; then
	SRC="$BUILD/libdatachannel"
	fetch https://github.com/paullouisageneau/libdatachannel "$LDC_REV" "$SRC" "$LDC_COMMIT"
	git -C "$SRC" apply "$ROOT/patches/libdatachannel-vita.patch"
	git -C "$SRC/deps/libjuice" apply "$ROOT/patches/libjuice-vita.patch"
	git -C "$SRC/deps/usrsctp" apply "$ROOT/patches/usrsctp-vita.patch"
	apply_once "$SRC/deps/usrsctp" "$ROOT/patches/usrsctp-sockaddr-vita.patch"
    apply_once "$SRC" "$ROOT/patches/libdatachannel-sctp-vita.patch"
    apply_once "$SRC/deps/libjuice" "$ROOT/patches/libjuice-rng-vita.patch"
    # Drop cached struct-member probes and all objects compiled with the old ABI.
    rm -rf "$SRC/build-vita"
    cmake -S "$SRC" -B "$SRC/build-vita" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DCMAKE_BUILD_TYPE=Release \
		-DBUILD_SHARED_LIBS=OFF -DNO_WEBSOCKET=ON -DNO_EXAMPLES=ON -DNO_TESTS=ON -DUSE_MBEDTLS=ON \
		-DCMAKE_POSITION_INDEPENDENT_CODE=OFF -DCMAKE_C_FLAGS="$COMPAT" -DCMAKE_CXX_FLAGS="$COMPAT" "${MBED_ARGS[@]}"
	cmake --build "$SRC/build-vita" --target datachannel-static -j"$JOBS"
	mkdir -p "$DEPS/lib" "$DEPS/include"
	cp "$SRC/build-vita/libdatachannel-static.a" \
	   "$SRC/build-vita/deps/libjuice/libjuice-static.a" \
	   "$SRC/build-vita/deps/libsrtp/libsrtp2.a" \
	   "$SRC/build-vita/deps/usrsctp/usrsctplib/libusrsctp.a" "$DEPS/lib/"
	cp -r "$SRC/include/rtc" "$DEPS/include/"
	cp -r "$SRC/deps/plog/include/plog" "$DEPS/include/"
	touch "$RTC_STAMP"
fi

if [ ! -f "$DEPS/lib/libcurl.a" ]; then
	SRC="$BUILD/curl"
	fetch https://github.com/curl/curl "$CURL_REV" "$SRC" "$CURL_COMMIT"
	cmake -S "$SRC" -B "$SRC/build-vita" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="$DEPS" -DBUILD_CURL_EXE=OFF -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON \
		-DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF \
		-DENABLE_IPV6=OFF -DCURL_DISABLE_SOCKETPAIR=ON -DHAVE_FCNTL_O_NONBLOCK=OFF -DENABLE_THREADED_RESOLVER=OFF \
		-DHTTP_ONLY=ON -DCURL_DISABLE_COOKIES=ON -DCURL_DISABLE_NTLM=ON -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_LDAPS=ON \
		-DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DCURL_USE_LIBSSH=OFF -DUSE_NGHTTP2=OFF -DUSE_LIBIDN2=OFF \
		-DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DCURL_USE_OPENSSL=OFF -DCURL_USE_MBEDTLS=ON \
		-DMBEDTLS_INCLUDE_DIR="$DEPS/include" -DMBEDTLS_LIBRARY="$DEPS/lib/libmbedtls.a" \
		-DMBEDX509_LIBRARY="$DEPS/lib/libmbedx509.a" -DMBEDCRYPTO_LIBRARY="$DEPS/lib/libmbedcrypto.a" \
		-DCMAKE_FIND_ROOT_PATH="$VITASDK/arm-vita-eabi;$DEPS" -DCMAKE_REQUIRED_FLAGS=-pthread \
		-DCMAKE_POSITION_INDEPENDENT_CODE=OFF
	sed -i '/HAVE_PIPE2/d' "$SRC/build-vita/lib/curl_config.h"
	cmake --build "$SRC/build-vita" -j"$JOBS"
	cmake --install "$SRC/build-vita"
fi

cmake -S "$ROOT" -B "$BUILD/app" -DCMAKE_BUILD_TYPE=Release -DDEPS_PREFIX="$DEPS"
cmake --build "$BUILD/app" -j"$JOBS"
# The SDK also ships these libraries; prove from the linker map that every object came
# from the pinned archives in build/deps and none from the SDK sysroot.
check_linked() {
	local lib=$1 map="$BUILD/app/VitaLuna.map"
	if ! grep -qF "$DEPS/lib/$lib(" "$map"; then
		echo "Pinned $lib was not linked" >&2; exit 1
	fi
	if grep -qE "arm-vita-eabi/lib/${lib%.a}[0-9]*\.a\(" "$map"; then
		echo "SDK copy of $lib was linked" >&2; exit 1
	fi
	printf 'Linked %s from %s\n' "$lib" "$DEPS/lib" >> "$ROOT/dependency-provenance.txt"
}
check_linked libz.a
check_linked libpng.a
check_linked libjpeg.a
cp "$BUILD/app/VitaLuna.vpk" "$ROOT/VitaLuna.vpk"
python3 "$ROOT/tools/verify_vpk.py" "$ROOT" --report "$ROOT/vpk-verification.json"
(cd "$ROOT" && { arm-vita-eabi-gcc --version; printf '\nSource manifest SHA-256:\n'; sha256sum source-hashes.sha256; printf '\nBuild output SHA-256:\n'; sha256sum VitaLuna.vpk build/app/VitaLuna build/app/VitaLuna.map; }) >> "$ROOT/dependency-provenance.txt"
echo "Built $ROOT/VitaLuna.vpk"
