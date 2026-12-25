#ifndef TREEDALE_ENV1_DIGEST_H
#define TREEDALE_ENV1_DIGEST_H

// Use the system library for the frozen SHA-256 IDs and SHA-512 seed expansion.
// Support Linux hosts with the OpenSSL 3 runtime and no development headers.
#include <stddef.h>
#ifdef __has_include
# if __has_include(<openssl/evp.h>) && __has_include(<openssl/sha.h>)
#  include <openssl/evp.h>
#  include <openssl/sha.h>
#  define ENV1_OPENSSL_HEADERS 1
# endif
#endif
#ifndef ENV1_OPENSSL_HEADERS
typedef struct evp_md_ctx_st EVP_MD_CTX;
typedef struct evp_md_st EVP_MD;
extern EVP_MD_CTX *EVP_MD_CTX_new(void);
extern void EVP_MD_CTX_free(EVP_MD_CTX *);
extern const EVP_MD *EVP_sha256(void);
extern int EVP_DigestInit(EVP_MD_CTX *, const EVP_MD *);
extern int EVP_DigestUpdate(EVP_MD_CTX *, const void *, size_t);
extern int EVP_DigestFinal(EVP_MD_CTX *, unsigned char *, unsigned int *);
extern unsigned char *SHA512(const unsigned char *, size_t, unsigned char *);
#endif

static inline int env1_hash_chunk(void *ctx, const char *bytes, size_t n)
{
    return EVP_DigestUpdate(ctx, bytes, n) == 1;
}

static inline int env1_finish_hash(EVP_MD_CTX *ctx, unsigned char digest[32])
{
    unsigned len = 0;
    return EVP_DigestFinal(ctx, digest, &len) == 1 && len == 32;
}

#endif
