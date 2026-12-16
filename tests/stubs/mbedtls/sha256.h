#pragma once
#include <openssl/evp.h>
struct mbedtls_sha256_context { EVP_MD_CTX *ctx; };
inline void mbedtls_sha256_init(mbedtls_sha256_context *s) { s->ctx=EVP_MD_CTX_new(); }
inline void mbedtls_sha256_free(mbedtls_sha256_context *s) { EVP_MD_CTX_free(s->ctx); }
inline int mbedtls_sha256_starts(mbedtls_sha256_context *s,int is224) { return s->ctx && EVP_DigestInit_ex(s->ctx,is224?EVP_sha224():EVP_sha256(),nullptr)==1?0:-1; }
inline int mbedtls_sha256_update(mbedtls_sha256_context *s,const unsigned char *p,size_t n) { return EVP_DigestUpdate(s->ctx,p,n)==1?0:-1; }
inline int mbedtls_sha256_finish(mbedtls_sha256_context *s,unsigned char *p) { unsigned n=0; return EVP_DigestFinal_ex(s->ctx,p,&n)==1?0:-1; }
