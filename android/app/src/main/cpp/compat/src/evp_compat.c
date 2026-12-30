/*
 * EVP digest + signature-verification shim for the Android build.
 * Implements exactly the calls epk2extract makes in src/epk.c:
 * SHA-1/SHA-256 hashing, a second hashing pass over the digest, and
 * EVP_VerifyFinal() against a PEM-loaded RSA public key.
 */
#include <stdlib.h>
#include <string.h>

#include <openssl/evp.h>
#include <openssl/err.h>

#include "sha_compat.h"
#include "rsa_compat.h"

struct evp_md_ctx_st {
	const EVP_MD *md;
	epk_sha1_ctx sha1;
	epk_sha256_ctx sha256;
};

static const EVP_MD evp_sha1_md = { EPK_EVP_MD_SHA1_ID, 20 };
static const EVP_MD evp_sha256_md = { EPK_EVP_MD_SHA256_ID, 32 };

const EVP_MD *EVP_sha1(void)
{
	return &evp_sha1_md;
}

const EVP_MD *EVP_sha256(void)
{
	return &evp_sha256_md;
}

EVP_MD_CTX *EVP_MD_CTX_new(void)
{
	return (EVP_MD_CTX *)calloc(1, sizeof(EVP_MD_CTX));
}

void EVP_MD_CTX_free(EVP_MD_CTX *ctx)
{
	free(ctx);
}

int EVP_DigestInit(EVP_MD_CTX *ctx, const EVP_MD *type)
{
	if (ctx == NULL || type == NULL) {
		return 0;
	}
	ctx->md = type;
	if (type->id == EPK_EVP_MD_SHA1_ID) {
		epk_sha1_init(&ctx->sha1);
	} else if (type->id == EPK_EVP_MD_SHA256_ID) {
		epk_sha256_init(&ctx->sha256);
	} else {
		return 0;
	}
	return 1;
}

int EVP_DigestUpdate(EVP_MD_CTX *ctx, const void *d, size_t cnt)
{
	if (ctx == NULL || ctx->md == NULL || (d == NULL && cnt > 0)) {
		return 0;
	}
	if (ctx->md->id == EPK_EVP_MD_SHA1_ID) {
		epk_sha1_update(&ctx->sha1, (const uint8_t *)d, cnt);
	} else if (ctx->md->id == EPK_EVP_MD_SHA256_ID) {
		epk_sha256_update(&ctx->sha256, (const uint8_t *)d, cnt);
	} else {
		return 0;
	}
	return 1;
}

int EVP_DigestFinal(EVP_MD_CTX *ctx, unsigned char *md, unsigned int *size)
{
	if (ctx == NULL || ctx->md == NULL || md == NULL) {
		return 0;
	}
	if (ctx->md->id == EPK_EVP_MD_SHA1_ID) {
		epk_sha1_final(&ctx->sha1, md);
	} else if (ctx->md->id == EPK_EVP_MD_SHA256_ID) {
		epk_sha256_final(&ctx->sha256, md);
	} else {
		return 0;
	}
	if (size != NULL) {
		*size = (unsigned int)ctx->md->size;
	}
	return 1;
}

int EVP_VerifyFinal(EVP_MD_CTX *ctx, const unsigned char *sig, int siglen,
	EVP_PKEY *pkey)
{
	unsigned char digest[32];
	unsigned int digest_len = 0;

	if (ctx == NULL || ctx->md == NULL || sig == NULL || siglen <= 0 ||
		pkey == NULL) {
		return 0;
	}
	if (!EVP_DigestFinal(ctx, digest, &digest_len)) {
		return 0;
	}
	return epk_rsa_verify_pkcs1v15(pkey, ctx->md->id, digest, digest_len,
		sig, (unsigned int)siglen);
}

void OpenSSL_add_all_digests(void)
{
	/* No registration step needed: digests are built in. */
}

/* ------------------------------------------------------------------ */
/* Error-queue stubs (epk2extract clears the queue after PEM loads).   */
/* ------------------------------------------------------------------ */

void ERR_load_CRYPTO_strings(void)
{
}

void ERR_clear_error(void)
{
}

unsigned long ERR_get_error(void)
{
	return 0;
}

void ERR_print_errors_fp(FILE *fp)
{
	(void)fp;
}
