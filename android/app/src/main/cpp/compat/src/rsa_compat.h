/*
 * Internal RSA public-key representation shared between the PEM parser,
 * the EVP shim and the PKCS#1 v1.5 verifier (all in compat/src).
 */
#ifndef EPK_COMPAT_RSA_H
#define EPK_COMPAT_RSA_H

#include <stdint.h>
#include <openssl/evp.h>

/* Little-endian base-2^32 limbs; 128 limbs cover RSA keys up to 4096 bits. */
#define EPK_BN_MAX_LIMBS 128

typedef struct {
	uint32_t limb[EPK_BN_MAX_LIMBS];
	int nlimb;	/* significant limbs (>= 1) */
} epk_bn;

struct evp_pkey_st {
	epk_bn n;	/* modulus */
	epk_bn e;	/* public exponent */
	int bytes;	/* modulus size in bytes */
};

/* Verify a PKCS#1 v1.5 signature over an already-computed digest.
 * md_id is EPK_EVP_MD_SHA1_ID or EPK_EVP_MD_SHA256_ID.
 * Returns 1 when the signature is valid, 0 otherwise. */
int epk_rsa_verify_pkcs1v15(EVP_PKEY *pkey, int md_id,
	const unsigned char *digest, unsigned int digest_len,
	const unsigned char *sig, unsigned int sig_len);

#endif
