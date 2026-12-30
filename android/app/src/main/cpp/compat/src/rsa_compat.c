/*
 * Minimal RSA public-key handling for the Android build:
 *
 *  - PEM_read_PUBKEY(): base64-decodes a PEM file and DER-parses the
 *    SubjectPublicKeyInfo (or raw PKCS#1 RSAPublicKey) it contains.
 *  - PKCS#1 v1.5 verification: s^e mod n with a small bignum, followed
 *    by the standard DigestInfo prefix comparison for SHA-1/SHA-256.
 *
 * This is everything epk2extract needs for EPK2/EPK3 signature checks
 * (-s/-S) without dragging in a full OpenSSL/crypto library. Behaviour
 * is covered by oracle tests against OpenSSL in tests/.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include <openssl/pem.h>

#include "rsa_compat.h"

/* ------------------------------------------------------------------ */
/* Bignum helpers (little-endian limbs, values always < modulus)       */
/* ------------------------------------------------------------------ */

static void bn_zero(epk_bn *a)
{
	memset(a->limb, 0, sizeof(a->limb));
	a->nlimb = 1;
}

static void bn_normalize(epk_bn *a)
{
	while (a->nlimb > 1 && a->limb[a->nlimb - 1] == 0) {
		a->nlimb--;
	}
}

static void bn_from_be(epk_bn *a, const unsigned char *bytes, size_t len)
{
	size_t i;
	bn_zero(a);
	for (i = 0; i < len; ++i) {
		if (i >= sizeof(a->limb)) {
			break;
		}
		a->limb[i / 4] |= (uint32_t)bytes[len - 1 - i] << ((i % 4) * 8);
	}
	/* Every other helper relies on nlimb tracking the highest used
	 * limb; bn_zero() leaves it at 1, so raise it to cover all bytes
	 * read before normalizing. */
	a->nlimb = (int)((len + 3) / 4);
	if (a->nlimb < 1) {
		a->nlimb = 1;
	}
	if (a->nlimb > EPK_BN_MAX_LIMBS) {
		a->nlimb = EPK_BN_MAX_LIMBS;
	}
	bn_normalize(a);
}

/* Full comparison over both operands' significant limbs. */
static int bn_cmp(const epk_bn *a, const epk_bn *b)
{
	int top = (a->nlimb > b->nlimb) ? a->nlimb : b->nlimb;
	int i;
	for (i = top - 1; i >= 0; --i) {
		uint32_t av = (i < a->nlimb) ? a->limb[i] : 0;
		uint32_t bv = (i < b->nlimb) ? b->limb[i] : 0;
		if (av != bv) {
			return (av > bv) ? 1 : -1;
		}
	}
	return 0;
}

static int bn_bit(const epk_bn *a, int bit)
{
	int limb = bit / 32;
	if (limb >= a->nlimb) {
		return 0;
	}
	return (int)((a->limb[limb] >> (bit % 32)) & 1u);
}

static int bn_bitlen(const epk_bn *a)
{
	uint32_t top;
	int bits;
	if (a->nlimb <= 1 && a->limb[0] == 0) {
		return 0;
	}
	top = a->limb[a->nlimb - 1];
	bits = (a->nlimb - 1) * 32;
	while (top) {
		bits++;
		top >>= 1;
	}
	return bits;
}

/* out = (a + b) mod m, requires a, b < m. */
static void bn_modadd(epk_bn *out, const epk_bn *a, const epk_bn *b, const epk_bn *m)
{
	uint64_t carry = 0;
	int i, mlimb = m->nlimb;

	uint32_t sum[EPK_BN_MAX_LIMBS + 1];
	for (i = 0; i <= mlimb; ++i) {
		uint64_t av = (i < a->nlimb) ? a->limb[i] : 0;
		uint64_t bv = (i < b->nlimb) ? b->limb[i] : 0;
		uint64_t s = av + bv + carry;
		sum[i] = (uint32_t)s;
		carry = s >> 32;
	}

	bn_zero(out);
	for (i = 0; i < mlimb; ++i) {
		out->limb[i] = sum[i];
	}
	out->nlimb = mlimb;
	bn_normalize(out);

	/* sum[mlimb] holds the carry out of the top limb (0 or 1, since
	 * a, b < 2^(32*mlimb)); the running carry variable is 0 by now
	 * because the extra limb absorbed it. Either that overflow or a
	 * plain >= m means we must subtract m once. Subtracting from the
	 * low limbs only is still correct when sum[mlimb] == 1: the
	 * discarded 2^(32*mlimb) term cancels out (see below). */
	if (sum[mlimb] != 0 || bn_cmp(out, m) >= 0) {
		/* subtract m once (sum < 2m is guaranteed by a, b < m) */
		uint64_t borrow = 0;
		for (i = 0; i < mlimb; ++i) {
			uint64_t diff = (uint64_t)out->limb[i] - m->limb[i] - borrow;
			out->limb[i] = (uint32_t)diff;
			borrow = (diff >> 63) & 1u;
		}
		/* The normalize above may have collapsed nlimb (e.g. sum
		 * exactly 2^(32*mlimb) has all-zero low limbs); the
		 * subtraction can make the top limb non-zero again, so
		 * restore the full limb count before normalizing. */
		out->nlimb = mlimb;
		bn_normalize(out);
	}
}

/* out = (a * b) mod m via double-and-add. Requires a, b < m. */
static void bn_modmul(epk_bn *out, const epk_bn *a, const epk_bn *b, const epk_bn *m)
{
	epk_bn result, aa;
	int bits = bn_bitlen(b);
	int i;

	bn_zero(&result);
	aa = *a;

	for (i = 0; i < bits; ++i) {
		if (bn_bit(b, i)) {
			epk_bn next;
			bn_modadd(&next, &result, &aa, m);
			result = next;
		}
		if (i + 1 < bits) {
			epk_bn next;
			bn_modadd(&next, &aa, &aa, m);
			aa = next;
		}
	}
	*out = result;
}

/* out = a mod m for arbitrary a. */
static void bn_mod(epk_bn *out, const epk_bn *a, const epk_bn *m)
{
	epk_bn rem;
	int bits = bn_bitlen(a);
	int i;

	bn_zero(&rem);
	for (i = bits - 1; i >= 0; --i) {
		/* rem = rem * 2 + next bit */
		uint32_t carry = (uint32_t)bn_bit(a, i);
		int j, mlimb = m->nlimb;
		for (j = 0; j < rem.nlimb; ++j) {
			uint32_t next_carry = rem.limb[j] >> 31;
			rem.limb[j] = (rem.limb[j] << 1) | carry;
			carry = next_carry;
		}
		if (carry && rem.nlimb < EPK_BN_MAX_LIMBS) {
			rem.limb[rem.nlimb] = carry;
			rem.nlimb++;
		}
		bn_normalize(&rem);
		if (bn_cmp(&rem, m) >= 0) {
			uint64_t borrow = 0;
			int k, top = rem.nlimb;
			for (k = 0; k < top; ++k) {
				uint64_t mv = (k < mlimb) ? m->limb[k] : 0;
				uint64_t diff = (uint64_t)rem.limb[k] - mv - borrow;
				rem.limb[k] = (uint32_t)diff;
				borrow = (diff >> 63) & 1u;
			}
			bn_normalize(&rem);
		}
	}
	*out = rem;
}

/* ------------------------------------------------------------------ */
/* Montgomery modular multiplication                                  */
/*                                                                    */
/* The upstream signature scanner retries verification for every     */
/* candidate signed size (wrap_SWU_VerifyImage decrements byte by    */
/* byte), so a single verify must be fast: plain double-and-add at   */
/* 2048 bits takes ~20 ms, Montgomery takes well under 0.1 ms.       */
/* ------------------------------------------------------------------ */

/* Computes -m0^-1 mod 2^32 (requires m0 odd) by Newton iteration. */
static uint32_t bn_mont_prime(const epk_bn *m)
{
	uint32_t n0 = m->limb[0];
	uint32_t inv = 1;
	int i;

	for (i = 0; i < 5; ++i) {
		inv *= 2u - n0 * inv;
	}
	return 0u - inv;
}

/* out = a * b * R^-1 mod m, where R = 2^(32*mlimb), mlimb = m->nlimb.
 * Requires a, b < m and m odd. `out` may alias `a` or `b`: the full
 * product is built in a workspace before `out` is written. */
static void bn_mont_mul(epk_bn *out, const epk_bn *a, const epk_bn *b,
	const epk_bn *m, uint32_t mprime)
{
	uint32_t t[EPK_BN_MAX_LIMBS * 2 + 2];
	int mlimb = m->nlimb;
	int i, j;

	memset(t, 0, sizeof(uint32_t) * (size_t)(2 * mlimb + 2));

	/* T = a * b (schoolbook). */
	for (i = 0; i < a->nlimb; ++i) {
		uint64_t carry = 0;
		for (j = 0; j < b->nlimb; ++j) {
			uint64_t cur = (uint64_t)t[i + j] +
				(uint64_t)a->limb[i] * b->limb[j] + carry;
			t[i + j] = (uint32_t)cur;
			carry = cur >> 32;
		}
		t[i + b->nlimb] = (uint32_t)((uint64_t)t[i + b->nlimb] + carry);
	}

	/* Montgomery reduction: T = T / R mod m. */
	for (i = 0; i < mlimb; ++i) {
		uint32_t u = t[i] * mprime;
		uint64_t carry = 0;
		for (j = 0; j < mlimb; ++j) {
			uint64_t cur = (uint64_t)t[i + j] +
				(uint64_t)u * m->limb[j] + carry;
			t[i + j] = (uint32_t)cur;
			carry = cur >> 32;
		}
		for (j = i + mlimb; carry != 0 && j < 2 * mlimb + 2; ++j) {
			uint64_t cur = (uint64_t)t[j] + carry;
			t[j] = (uint32_t)cur;
			carry = cur >> 32;
		}
	}

	bn_zero(out);
	for (i = 0; i <= mlimb && i < EPK_BN_MAX_LIMBS; ++i) {
		out->limb[i] = t[mlimb + i];
	}
	out->nlimb = mlimb + 1;
	if (out->nlimb > EPK_BN_MAX_LIMBS) {
		out->nlimb = EPK_BN_MAX_LIMBS;
	}
	bn_normalize(out);

	/* The result is < 2m; subtract m until it is < m. */
	while (bn_cmp(out, m) >= 0) {
		uint64_t borrow = 0;
		for (i = 0; i < out->nlimb; ++i) {
			uint64_t mv = (i < m->nlimb) ? m->limb[i] : 0;
			uint64_t diff = (uint64_t)out->limb[i] - mv - borrow;
			out->limb[i] = (uint32_t)diff;
			borrow = (diff >> 63) & 1u;
		}
		bn_normalize(out);
	}
}

/* out = base^exp mod mod via Montgomery multiplication.
 * Requires mod odd and > 1. */
static void bn_modpow_mont(epk_bn *out, const epk_bn *base,
	const epk_bn *exp, const epk_bn *mod)
{
	epk_bn result, bmod, rmod, r2, one;
	uint32_t mprime = bn_mont_prime(mod);
	int bits = bn_bitlen(exp);
	int i;

	bn_zero(&one);
	one.limb[0] = 1;

	/* rmod = R mod mod, R = 2^(32*mlimb), by repeated doubling. */
	bn_zero(&rmod);
	rmod.limb[0] = 1;
	for (i = 0; i < 32 * mod->nlimb; ++i) {
		epk_bn next;
		bn_modadd(&next, &rmod, &rmod, mod);
		rmod = next;
	}

	/* r2 = R^2 mod mod (double-and-add is fine once per call). */
	bn_modmul(&r2, &rmod, &rmod, mod);

	/* Montgomery forms: result = 1 (i.e. R mod mod),
	 * bmod = base * R mod mod. */
	result = rmod;
	{
		epk_bn bred;
		bn_mod(&bred, base, mod);
		bn_mont_mul(&bmod, &bred, &r2, mod, mprime);
	}

	for (i = bits - 1; i >= 0; --i) {
		epk_bn next;
		bn_mont_mul(&next, &result, &result, mod, mprime);
		result = next;
		if (bn_bit(exp, i)) {
			bn_mont_mul(&next, &result, &bmod, mod, mprime);
			result = next;
		}
	}

	/* Convert out of Montgomery form. */
	bn_mont_mul(out, &result, &one, mod, mprime);
}

/* out = base^exp mod mod. */
static void bn_modpow(epk_bn *out, const epk_bn *base, const epk_bn *exp,
	const epk_bn *mod)
{
	epk_bn result, bmod;
	int bits = bn_bitlen(exp);
	int i;

	/* Fast path: Montgomery (needs an odd modulus > 1, which every
	 * RSA modulus is). Falls back to double-and-add otherwise. */
	if ((mod->limb[0] & 1u) != 0 &&
		!(mod->nlimb == 1 && mod->limb[0] <= 1u)) {
		bn_modpow_mont(out, base, exp, mod);
		return;
	}

	bn_mod(&bmod, base, mod);

	bn_zero(&result);
	result.limb[0] = 1;

	for (i = bits - 1; i >= 0; --i) {
		epk_bn next;
		bn_modmul(&next, &result, &result, mod);
		result = next;
		if (bn_bit(exp, i)) {
			bn_modmul(&next, &result, &bmod, mod);
			result = next;
		}
	}
	*out = result;
}

static void bn_to_be(unsigned char *out, int outlen, const epk_bn *a)
{
	int i;
	memset(out, 0, (size_t)outlen);
	for (i = 0; i < outlen; ++i) {
		int src_byte = outlen - 1 - i;	/* byte index from the right */
		int limb = src_byte / 4;
		if (limb < a->nlimb) {
			out[i] = (unsigned char)(a->limb[limb] >> ((src_byte % 4) * 8));
		}
	}
}

/* ------------------------------------------------------------------ */
/* PKCS#1 v1.5 verification                                            */
/* ------------------------------------------------------------------ */

/* DigestInfo prefixes (RFC 8017 section 9.2 notes). */
static const unsigned char sha1_digestinfo_prefix[] = {
	0x30, 0x21, 0x30, 0x09, 0x06, 0x05, 0x2b, 0x0e,
	0x03, 0x02, 0x1a, 0x05, 0x00, 0x04, 0x14
};
static const unsigned char sha256_digestinfo_prefix[] = {
	0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86,
	0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05,
	0x00, 0x04, 0x20
};

/* Memoized s^e mod n encoded messages.
 *
 * wrap_SWU_VerifyImage() retries verification with every candidate
 * signed size (decrementing by one byte), recomputing the digest each
 * time but always with the same signature and key, so the modular
 * exponentiation would otherwise be recomputed identically up to
 * ~10^5 times per key scan. The encoded message depends only on
 * (n, e, sig), so cache the most recent one under an exact
 * byte-for-byte key match. Pure memoization: results are identical
 * to recomputing from scratch. */
static pthread_mutex_t em_cache_lock = PTHREAD_MUTEX_INITIALIZER;
static epk_bn em_cache_n;
static epk_bn em_cache_e;
static unsigned char em_cache_sig[EPK_BN_MAX_LIMBS * 4];
static unsigned int em_cache_sig_len;
static unsigned char em_cache_em[EPK_BN_MAX_LIMBS * 4];
static int em_cache_k;
static int em_cache_valid;

/* Fills em_out (k bytes) with s^e mod n encoded big-endian. */
static void rsa_encoded_message(unsigned char *em_out, int k,
	const epk_bn *n, const epk_bn *e,
	const unsigned char *sig, unsigned int sig_len)
{
	epk_bn s, m;

	pthread_mutex_lock(&em_cache_lock);
	if (em_cache_valid && em_cache_k == k &&
		em_cache_sig_len == sig_len &&
		em_cache_n.nlimb == n->nlimb &&
		em_cache_e.nlimb == e->nlimb &&
		memcmp(em_cache_n.limb, n->limb,
			sizeof(uint32_t) * (size_t)n->nlimb) == 0 &&
		memcmp(em_cache_e.limb, e->limb,
			sizeof(uint32_t) * (size_t)e->nlimb) == 0 &&
		memcmp(em_cache_sig, sig, sig_len) == 0) {
		memcpy(em_out, em_cache_em, (size_t)k);
		pthread_mutex_unlock(&em_cache_lock);
		return;
	}
	pthread_mutex_unlock(&em_cache_lock);

	bn_from_be(&s, sig, sig_len);
	bn_modpow(&m, &s, e, n);
	bn_to_be(em_out, k, &m);

	pthread_mutex_lock(&em_cache_lock);
	em_cache_n = *n;
	em_cache_e = *e;
	memcpy(em_cache_sig, sig, sig_len);
	em_cache_sig_len = sig_len;
	memcpy(em_cache_em, em_out, (size_t)k);
	em_cache_k = k;
	em_cache_valid = 1;
	pthread_mutex_unlock(&em_cache_lock);
}

int epk_rsa_verify_pkcs1v15(EVP_PKEY *pkey, int md_id,
	const unsigned char *digest, unsigned int digest_len,
	const unsigned char *sig, unsigned int sig_len)
{
	const unsigned char *prefix;
	unsigned int prefix_len, expected_digest_len;
	unsigned char em[EPK_BN_MAX_LIMBS * 4];
	int k, i, valid = 0;

	if (pkey == NULL || pkey->bytes <= 0 || digest == NULL || sig == NULL) {
		return 0;
	}
	if (sig_len == 0 || sig_len > (unsigned int)pkey->bytes) {
		return 0;
	}

	if (md_id == EPK_EVP_MD_SHA1_ID) {
		prefix = sha1_digestinfo_prefix;
		prefix_len = (unsigned int)sizeof(sha1_digestinfo_prefix);
		expected_digest_len = 20;
	} else if (md_id == EPK_EVP_MD_SHA256_ID) {
		prefix = sha256_digestinfo_prefix;
		prefix_len = (unsigned int)sizeof(sha256_digestinfo_prefix);
		expected_digest_len = 32;
	} else {
		return 0;
	}
	if (digest_len != expected_digest_len) {
		return 0;
	}

	k = pkey->bytes;
	if (k < (int)(prefix_len + digest_len) + 11) {
		return 0;	/* 00 01 || PS (>= 8 bytes) || 00 || T */
	}

	if (k > (int)sizeof(em)) {
		return 0;	/* modulus larger than the bignum supports */
	}
	rsa_encoded_message(em, k, &pkey->n, &pkey->e, sig, sig_len);

	if (em[0] == 0x00 && em[1] == 0x01) {
		i = 2;
		while (i < k && em[i] == 0xFF) {
			i++;
		}
		if (i >= 10 && i < k && em[i] == 0x00) {
			int tail_len = k - (i + 1);
			if (tail_len == (int)(prefix_len + digest_len) &&
				memcmp(em + i + 1, prefix, prefix_len) == 0 &&
				memcmp(em + i + 1 + prefix_len, digest, digest_len) == 0) {
				valid = 1;
			}
		}
	}

	memset(em, 0, (size_t)k);
	return valid;
}

/* ------------------------------------------------------------------ */
/* DER parsing                                                         */
/* ------------------------------------------------------------------ */

typedef struct {
	const unsigned char *p;
	const unsigned char *end;
} der_cursor;

/* Reads tag+length; on success cursor points at content, *content_len
 * holds the content length and the cursor is advanced past the TLV. */
static int der_read_tlv(der_cursor *cur, unsigned int expected_tag,
	const unsigned char **content, size_t *content_len)
{
	unsigned int tag, len;
	size_t avail;

	if (cur->p >= cur->end) {
		return 0;
	}
	tag = *cur->p++;
	if (expected_tag != 0 && tag != expected_tag) {
		return 0;
	}
	if (cur->p >= cur->end) {
		return 0;
	}
	len = *cur->p++;
	if (len & 0x80u) {
		unsigned int nbytes = len & 0x7Fu;
		unsigned int i;
		if (nbytes == 0 || nbytes > 4) {
			return 0;
		}
		if ((size_t)(cur->end - cur->p) < nbytes) {
			return 0;
		}
		len = 0;
		for (i = 0; i < nbytes; ++i) {
			len = (len << 8) | *cur->p++;
		}
	}
	avail = (size_t)(cur->end - cur->p);
	if (len > avail) {
		return 0;
	}
	*content = cur->p;
	*content_len = len;
	cur->p += len;
	return 1;
}

static int der_parse_rsa_public_key(const unsigned char *der, size_t der_len,
	EVP_PKEY *pkey)
{
	der_cursor cur, inner;
	const unsigned char *seq, *content;
	size_t seq_len, content_len;
	const unsigned char *n_bytes, *e_bytes;
	size_t n_len, e_len;

	cur.p = der;
	cur.end = der + der_len;
	if (!der_read_tlv(&cur, 0x30, &seq, &seq_len)) {
		return 0;
	}

	/* SubjectPublicKeyInfo: SEQ { alg SEQ, BIT STRING { RSAPublicKey } } */
	inner.p = seq;
	inner.end = seq + seq_len;
	{
		const unsigned char *alg;
		size_t alg_len;
		if (der_read_tlv(&inner, 0x30, &alg, &alg_len) &&
			der_read_tlv(&inner, 0x03, &content, &content_len)) {
			/* BIT STRING contents: 0 unused-bits byte, then the key. */
			if (content_len >= 1 && content[0] == 0x00) {
				der_cursor key_cur, key_seq_cur;
				const unsigned char *key_seq;
				size_t key_seq_len;
				key_cur.p = content + 1;
				key_cur.end = content + content_len;
				if (der_read_tlv(&key_cur, 0x30, &key_seq, &key_seq_len)) {
					key_seq_cur.p = key_seq;
					key_seq_cur.end = key_seq + key_seq_len;
					if (der_read_tlv(&key_seq_cur, 0x02, &n_bytes, &n_len) &&
						der_read_tlv(&key_seq_cur, 0x02, &e_bytes, &e_len)) {
						while (n_len > 0 && n_bytes[0] == 0x00) {
							n_bytes++;
							n_len--;
						}
						while (e_len > 0 && e_bytes[0] == 0x00) {
							e_bytes++;
							e_len--;
						}
						if (n_len == 0 || e_len == 0 ||
							n_len > (size_t)EPK_BN_MAX_LIMBS * 4 ||
							e_len > (size_t)EPK_BN_MAX_LIMBS * 4) {
							return 0;
						}
						memset(pkey, 0, sizeof(*pkey));
						bn_from_be(&pkey->n, n_bytes, n_len);
						bn_from_be(&pkey->e, e_bytes, e_len);
						pkey->bytes = (int)n_len;
						/* Leading zero stripped above; modulus byte
						 * length is the INTEGER content length here. */
						return 1;
					}
				}
			}
			return 0;
		}
	}

	/* Fall back to a bare PKCS#1 RSAPublicKey: SEQ { INTEGER n, INTEGER e }. */
	inner.p = seq;
	inner.end = seq + seq_len;
	if (der_read_tlv(&inner, 0x02, &n_bytes, &n_len) &&
		der_read_tlv(&inner, 0x02, &e_bytes, &e_len)) {
		while (n_len > 0 && n_bytes[0] == 0x00) {
			n_bytes++;
			n_len--;
		}
		while (e_len > 0 && e_bytes[0] == 0x00) {
			e_bytes++;
			e_len--;
		}
		if (n_len == 0 || e_len == 0 ||
			n_len > (size_t)EPK_BN_MAX_LIMBS * 4 ||
			e_len > (size_t)EPK_BN_MAX_LIMBS * 4) {
			return 0;
		}
		memset(pkey, 0, sizeof(*pkey));
		bn_from_be(&pkey->n, n_bytes, n_len);
		bn_from_be(&pkey->e, e_bytes, e_len);
		pkey->bytes = (int)n_len;
		return 1;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* PEM decoding                                                        */
/* ------------------------------------------------------------------ */

static int base64_value(int c)
{
	if (c >= 'A' && c <= 'Z') {
		return c - 'A';
	}
	if (c >= 'a' && c <= 'z') {
		return c - 'a' + 26;
	}
	if (c >= '0' && c <= '9') {
		return c - '0' + 52;
	}
	if (c == '+') {
		return 62;
	}
	if (c == '/') {
		return 63;
	}
	return -1;
}

/* Extracts and decodes the first PEM block in text[0..len). Returns a
 * malloc'd DER buffer and its length, or NULL when no block is found. */
static unsigned char *pem_decode(const char *text, size_t len, size_t *out_len)
{
	static const char begin_marker[] = "-----BEGIN ";
	static const char end_marker[] = "-----END ";
	unsigned char *der = NULL;
	size_t der_cap = 0, der_len = 0;
	size_t i = 0;
	int in_block = 0, seen_newline_after_begin = 0;
	uint32_t accumulator = 0;
	int accumulator_bits = 0;

	(void)begin_marker;
	while (i < len) {
		if (!in_block) {
			if (i + sizeof(begin_marker) - 1 <= len &&
				memcmp(text + i, begin_marker, sizeof(begin_marker) - 1) == 0) {
				in_block = 1;
				seen_newline_after_begin = 0;
				i += sizeof(begin_marker) - 1;
				continue;
			}
			i++;
			continue;
		}

		if (i + sizeof(end_marker) - 1 <= len &&
			memcmp(text + i, end_marker, sizeof(end_marker) - 1) == 0) {
			break;
		}

		{
			char c = text[i++];
			int v;
			if (!seen_newline_after_begin) {
				if (c == '\n') {
					seen_newline_after_begin = 1;
				}
				continue;
			}
			if (c == '\r' || c == '\n' || c == ' ' || c == '\t') {
				continue;
			}
			v = base64_value((unsigned char)c);
			if (v < 0) {
				if (c == '=') {
					/* Padding: the < 8 leftover bits are zero
					 * filler and must be discarded, not
					 * emitted as an extra byte. */
					continue;
				}
				/* Skip PEM header lines (they contain ':' and ','). */
				continue;
			}
			accumulator = (accumulator << 6) | (uint32_t)v;
			accumulator_bits += 6;
			if (accumulator_bits >= 8) {
				accumulator_bits -= 8;
				if (der_len >= der_cap) {
					size_t new_cap = der_cap ? der_cap * 2 : 512;
					unsigned char *grown = (unsigned char *)realloc(der, new_cap);
					if (grown == NULL) {
						free(der);
						return NULL;
					}
					der = grown;
					der_cap = new_cap;
				}
				der[der_len++] = (unsigned char)((accumulator >> accumulator_bits) & 0xFF);
			}
		}
	}

	if (!in_block || der == NULL || der_len == 0) {
		free(der);
		return NULL;
	}
	*out_len = der_len;
	return der;
}

EVP_PKEY *PEM_read_PUBKEY(FILE *fp, EVP_PKEY **x, pem_password_cb *cb, void *u)
{
	char *text = NULL;
	size_t text_len = 0, text_cap = 0;
	unsigned char *der = NULL;
	size_t der_len = 0;
	EVP_PKEY *pkey = NULL;

	(void)cb;
	(void)u;
	if (fp == NULL) {
		return NULL;
	}

	for (;;) {
		size_t chunk;
		if (text_len + 4096 > text_cap) {
			size_t new_cap = text_cap ? text_cap * 2 : 8192;
			char *grown = (char *)realloc(text, new_cap);
			if (grown == NULL) {
				free(text);
				return NULL;
			}
			text = grown;
			text_cap = new_cap;
		}
		chunk = fread(text + text_len, 1, 4096, fp);
		text_len += chunk;
		if (chunk < 4096) {
			break;
		}
	}
	if (text_len == 0) {
		free(text);
		return NULL;
	}

	der = pem_decode(text, text_len, &der_len);
	free(text);
	if (der == NULL) {
		return NULL;
	}

	pkey = (EVP_PKEY *)calloc(1, sizeof(EVP_PKEY));
	if (pkey == NULL) {
		free(der);
		return NULL;
	}
	if (!der_parse_rsa_public_key(der, der_len, pkey)) {
		free(der);
		free(pkey);
		return NULL;
	}
	free(der);

	if (x != NULL) {
		if (*x != NULL) {
			free(*x);
		}
		*x = pkey;
	}
	return pkey;
}
