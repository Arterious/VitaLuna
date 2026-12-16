#pragma once
#include <openssl/crypto.h>
inline void mbedtls_platform_zeroize(void *p, size_t n) { if(n) OPENSSL_cleanse(p,n); }
