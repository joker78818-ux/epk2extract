/*
 * Internal SHA-1/SHA-256 API for the OpenSSL compatibility layer.
 * Not installed; only used by evp_compat.c.
 */
#ifndef EPK_COMPAT_SHA_H
#define EPK_COMPAT_SHA_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
	uint32_t state[5];
	uint64_t bitlen;
	uint8_t data[64];
	uint32_t datalen;
} epk_sha1_ctx;

void epk_sha1_init(epk_sha1_ctx *ctx);
void epk_sha1_update(epk_sha1_ctx *ctx, const uint8_t *data, size_t len);
void epk_sha1_final(epk_sha1_ctx *ctx, uint8_t hash[20]);

typedef struct {
	uint32_t state[8];
	uint64_t bitlen;
	uint8_t data[64];
	uint32_t datalen;
} epk_sha256_ctx;

void epk_sha256_init(epk_sha256_ctx *ctx);
void epk_sha256_update(epk_sha256_ctx *ctx, const uint8_t *data, size_t len);
void epk_sha256_final(epk_sha256_ctx *ctx, uint8_t hash[32]);

#endif
