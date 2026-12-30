/*
 * Minimal OpenSSL EVP API (subset) for the Android build.
 *
 * epk2extract uses EVP only for EPK2/EPK3 RSA signature verification:
 * hash the image with SHA-1 or SHA-256, hash the digest again and then
 * EVP_VerifyFinal() against a PEM public key. This header declares that
 * exact surface; sha_compat.c / evp_compat.c / rsa_compat.c implement it
 * without any external crypto library.
 */
#ifndef EPK_COMPAT_OPENSSL_EVP_H
#define EPK_COMPAT_OPENSSL_EVP_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct evp_md_st {
	int id;		/* internal digest identifier (SHA1/SHA256) */
	int size;	/* digest output size in bytes */
} EVP_MD;

typedef struct evp_md_ctx_st EVP_MD_CTX;
typedef struct evp_pkey_st EVP_PKEY;

/* Digest identifiers used internally by the compatibility layer. */
#define EPK_EVP_MD_SHA1_ID 1
#define EPK_EVP_MD_SHA256_ID 2

const EVP_MD *EVP_sha1(void);
const EVP_MD *EVP_sha256(void);

EVP_MD_CTX *EVP_MD_CTX_new(void);
void EVP_MD_CTX_free(EVP_MD_CTX *ctx);

int EVP_DigestInit(EVP_MD_CTX *ctx, const EVP_MD *type);
int EVP_DigestUpdate(EVP_MD_CTX *ctx, const void *d, size_t cnt);
int EVP_DigestFinal(EVP_MD_CTX *ctx, unsigned char *md, unsigned int *size);

/* Finishes the digest in ctx and verifies a PKCS#1 v1.5 RSA signature.
 * Returns 1 if the signature is valid, 0 otherwise (same convention as
 * OpenSSL's EVP_VerifyFinal). */
int EVP_VerifyFinal(EVP_MD_CTX *ctx, const unsigned char *sig, int siglen,
	EVP_PKEY *pkey);

/* No-ops kept for source compatibility with the desktop build. */
void OpenSSL_add_all_digests(void);

#ifdef __cplusplus
}
#endif

#endif /* EPK_COMPAT_OPENSSL_EVP_H */
