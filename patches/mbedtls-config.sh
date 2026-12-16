#!/usr/bin/env bash
# Adjusts mbedTLS's build configuration for VitaLuna. Run from the mbedTLS source root.
set -euo pipefail
python3 scripts/config.py set MBEDTLS_SSL_DTLS_SRTP
python3 scripts/config.py set MBEDTLS_THREADING_C
python3 scripts/config.py set MBEDTLS_THREADING_PTHREAD
python3 scripts/config.py unset MBEDTLS_NET_C
python3 scripts/config.py unset MBEDTLS_TIMING_C
