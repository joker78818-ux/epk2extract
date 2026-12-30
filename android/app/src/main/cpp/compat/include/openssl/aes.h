/*
 * Minimal OpenSSL-compatible AES API (subset) for the Android build.
 *
 * epk2extract only uses a handful of OpenSSL AES entry points. Android's
 * NDK does not ship libcrypto headers/libraries that applications may link
 * against, so this compatibility header together with aes_compat.c
 * provides exactly the used API surface (AES key schedules, ECB/CBC
 * encrypt/decrypt and RFC 3394 key unwrap, as used by the PVR/STR code).
 *
 * The AES_KEY layout is private to this build: every translation unit of
 * the app is compiled against this header, so no ABI compatibility with
 * a system OpenSSL is required.
 */
#ifndef EPK_COMPAT_OPENSSL_AES_H
#define EPK_COMPAT_OPENSSL_AES_H

#include <stddef.h>
#include <stdint.h>

/* util_crypto.h keys the deprecated EVP_MD_CTX_create/destroy names off
 * this macro; reporting 1.1.1 keeps the modern names in effect. */
#ifndef OPENSSL_VERSION_NUMBER
#define OPENSSL_VERSION_NUMBER 0x10101000L
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define AES_BLOCK_SIZE 16

#define AES_ENCRYPT 1
#define AES_DECRYPT 0

/* Holds the expanded key schedule. Largest supported key is AES-256
 * (60 round-key words), matching OpenSSL's AES_KEY capacity. */
typedef struct {
	uint32_t rd_key[60];
	int rounds;
} AES_KEY;

int AES_set_encrypt_key(const unsigned char *userKey, const int bits, AES_KEY *key);
int AES_set_decrypt_key(const unsigned char *userKey, const int bits, AES_KEY *key);

void AES_encrypt(const unsigned char *in, unsigned char *out, const AES_KEY *key);
void AES_decrypt(const unsigned char *in, unsigned char *out, const AES_KEY *key);

void AES_ecb_encrypt(const unsigned char *in, unsigned char *out,
	const AES_KEY *key, const int enc);
void AES_cbc_encrypt(const unsigned char *in, unsigned char *out,
	const size_t length, const AES_KEY *key, unsigned char *ivec, const int enc);

/* RFC 3394 AES Key Wrap. If iv is NULL the default IV (A6A6A6A6A6A6A6A6)
 * is used. Return value is the unwrapped key length in bytes, or 0 on
 * integrity check failure (same convention as OpenSSL). */
int AES_unwrap_key(const AES_KEY *key, const unsigned char *iv,
	unsigned char *out, const unsigned char *in, int inlen);
int AES_wrap_key(const AES_KEY *key, const unsigned char *iv,
	unsigned char *out, const unsigned char *in, int inlen);

#ifdef __cplusplus
}
#endif

#endif /* EPK_COMPAT_OPENSSL_AES_H */
