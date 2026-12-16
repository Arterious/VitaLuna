#pragma once
#include <openssl/evp.h>
#include <openssl/crypto.h>
#include <cstring>
#define MBEDTLS_CIPHER_ID_AES 2
#define MBEDTLS_GCM_ENCRYPT 1
struct mbedtls_gcm_context { unsigned char key[32]; };
inline void mbedtls_gcm_init(mbedtls_gcm_context *s){memset(s,0,sizeof(*s));}
inline void mbedtls_gcm_free(mbedtls_gcm_context *s){OPENSSL_cleanse(s,sizeof(*s));}
inline int mbedtls_gcm_setkey(mbedtls_gcm_context *s,int cipher,const unsigned char *k,unsigned bits){if(cipher!=2||bits!=256)return -1;memcpy(s->key,k,32);return 0;}
inline int mbedtls_gcm_crypt_and_tag(mbedtls_gcm_context *s,int mode,size_t n,const unsigned char *iv,size_t ivn,const unsigned char *aad,size_t an,const unsigned char *in,unsigned char *out,size_t tn,unsigned char *tag){
 if(mode!=1)return -1;
 EVP_CIPHER_CTX *c=EVP_CIPHER_CTX_new(); if(!c)return -1; int l=0,k=0;
 bool ok=EVP_EncryptInit_ex(c,EVP_aes_256_gcm(),nullptr,nullptr,nullptr)==1&&EVP_CIPHER_CTX_ctrl(c,EVP_CTRL_GCM_SET_IVLEN,int(ivn),nullptr)==1&&EVP_EncryptInit_ex(c,nullptr,nullptr,s->key,iv)==1&&EVP_EncryptUpdate(c,nullptr,&l,aad,int(an))==1&&EVP_EncryptUpdate(c,out,&l,in,int(n))==1&&EVP_EncryptFinal_ex(c,out+l,&k)==1&&EVP_CIPHER_CTX_ctrl(c,EVP_CTRL_GCM_GET_TAG,int(tn),tag)==1; EVP_CIPHER_CTX_free(c);return ok?0:-1;
}
inline int mbedtls_gcm_auth_decrypt(mbedtls_gcm_context *s,size_t n,const unsigned char *iv,size_t ivn,const unsigned char *aad,size_t an,const unsigned char *tag,size_t tn,const unsigned char *in,unsigned char *out){
 EVP_CIPHER_CTX *c=EVP_CIPHER_CTX_new(); if(!c)return -1; int l=0,k=0;
 bool ok=EVP_DecryptInit_ex(c,EVP_aes_256_gcm(),nullptr,nullptr,nullptr)==1&&EVP_CIPHER_CTX_ctrl(c,EVP_CTRL_GCM_SET_IVLEN,int(ivn),nullptr)==1&&EVP_DecryptInit_ex(c,nullptr,nullptr,s->key,iv)==1&&EVP_DecryptUpdate(c,nullptr,&l,aad,int(an))==1&&EVP_DecryptUpdate(c,out,&l,in,int(n))==1&&EVP_CIPHER_CTX_ctrl(c,EVP_CTRL_GCM_SET_TAG,int(tn),const_cast<unsigned char *>(tag))==1&&EVP_DecryptFinal_ex(c,out+l,&k)==1; EVP_CIPHER_CTX_free(c);return ok?0:-1;
}
