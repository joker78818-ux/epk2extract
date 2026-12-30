/*
 * AES (FIPS-197) implementation providing the OpenSSL-compatible API
 * surface used by epk2extract. Written for the Android build where no
 * linkable libcrypto is available; correctness is verified against
 * FIPS-197/NIST vectors and OpenSSL/pyca-cryptography in tests/.
 *
 * The S-boxes are generated programmatically at first use (GF(2^8)
 * inverse plus the affine transform) instead of embedding lookup
 * tables, which removes any table-transcription risk.
 */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/aes.h>

static uint8_t aes_sbox[256];
static uint8_t aes_inv_sbox[256];
static pthread_once_t aes_sbox_once = PTHREAD_ONCE_INIT;

static uint8_t gf_mul(uint8_t a, uint8_t b)
{
	uint8_t result = 0;
	while (b) {
		if (b & 1u) {
			result ^= a;
		}
		if (a & 0x80u) {
			a = (uint8_t)((a << 1) ^ 0x1bu);
		} else {
			a = (uint8_t)(a << 1);
		}
		b = (uint8_t)(b >> 1);
	}
	return result;
}

static uint8_t gf_pow(uint8_t a, unsigned int e)
{
	uint8_t result = 1;
	while (e) {
		if (e & 1u) {
			result = gf_mul(result, a);
		}
		a = gf_mul(a, a);
		e >>= 1;
	}
	return result;
}

static uint8_t rotl8(uint8_t x, unsigned int n)
{
	return (uint8_t)((x << n) | (x >> (8 - n)));
}

static void aes_init_tables(void)
{
	unsigned int i;
	for (i = 0; i < 256; ++i) {
		uint8_t inv = (i == 0) ? 0 : gf_pow((uint8_t)i, 254);
		uint8_t s = (uint8_t)(inv ^ rotl8(inv, 1) ^ rotl8(inv, 2) ^
			rotl8(inv, 3) ^ rotl8(inv, 4) ^ 0x63u);
		aes_sbox[i] = s;
		aes_inv_sbox[s] = (uint8_t)i;
	}
}

static void aes_ensure_tables(void)
{
	pthread_once(&aes_sbox_once, aes_init_tables);
}

/* Key expansion. Writes 4*(rounds+1) words into key->rd_key. */
static int aes_expand_key(const unsigned char *userKey, const int bits, AES_KEY *key)
{
	unsigned int nk, nr, i;
	uint8_t rcon = 1;
	uint8_t w[240];

	if (bits != 128 && bits != 192 && bits != 256) {
		return -1;
	}
	aes_ensure_tables();

	nk = (unsigned int)bits / 32u;	/* key length in 32-bit words */
	nr = nk + 6u;
	key->rounds = (int)nr;

	memcpy(w, userKey, 4u * nk);

	for (i = nk; i < 4u * (nr + 1u); ++i) {
		uint8_t t[4];
		memcpy(t, &w[(i - 1u) * 4u], 4);
		if (i % nk == 0) {
			uint8_t first = t[0];
			t[0] = (uint8_t)(aes_sbox[t[1]] ^ rcon);
			t[1] = aes_sbox[t[2]];
			t[2] = aes_sbox[t[3]];
			t[3] = aes_sbox[first];
			/* advance rcon: multiply by x in GF(2^8) */
			rcon = (uint8_t)((rcon << 1) ^ ((rcon & 0x80u) ? 0x1bu : 0x00u));
		} else if (nk > 6u && (i % nk) == 4u) {
			t[0] = aes_sbox[t[0]];
			t[1] = aes_sbox[t[1]];
			t[2] = aes_sbox[t[2]];
			t[3] = aes_sbox[t[3]];
		}
		w[i * 4u + 0u] = (uint8_t)(w[(i - nk) * 4u + 0u] ^ t[0]);
		w[i * 4u + 1u] = (uint8_t)(w[(i - nk) * 4u + 1u] ^ t[1]);
		w[i * 4u + 2u] = (uint8_t)(w[(i - nk) * 4u + 2u] ^ t[2]);
		w[i * 4u + 3u] = (uint8_t)(w[(i - nk) * 4u + 3u] ^ t[3]);
	}

	for (i = 0; i < 4u * (nr + 1u); ++i) {
		key->rd_key[i] = ((uint32_t)w[i * 4u] << 24) |
			((uint32_t)w[i * 4u + 1u] << 16) |
			((uint32_t)w[i * 4u + 2u] << 8) |
			((uint32_t)w[i * 4u + 3u]);
	}
	return 0;
}

int AES_set_encrypt_key(const unsigned char *userKey, const int bits, AES_KEY *key)
{
	if (userKey == NULL || key == NULL) {
		return -1;
	}
	return aes_expand_key(userKey, bits, key);
}

int AES_set_decrypt_key(const unsigned char *userKey, const int bits, AES_KEY *key)
{
	if (userKey == NULL || key == NULL) {
		return -1;
	}
	return aes_expand_key(userKey, bits, key);
}

/* State layout: state[row + 4*column], column-major as in FIPS-197. */

static void add_round_key(uint8_t state[16], const AES_KEY *key, unsigned int round)
{
	unsigned int c;
	for (c = 0; c < 4; ++c) {
		uint32_t word = key->rd_key[round * 4u + c];
		state[4u * c + 0u] ^= (uint8_t)(word >> 24);
		state[4u * c + 1u] ^= (uint8_t)(word >> 16);
		state[4u * c + 2u] ^= (uint8_t)(word >> 8);
		state[4u * c + 3u] ^= (uint8_t)(word);
	}
}

static void sub_bytes(uint8_t state[16])
{
	unsigned int i;
	for (i = 0; i < 16; ++i) {
		state[i] = aes_sbox[state[i]];
	}
}

static void inv_sub_bytes(uint8_t state[16])
{
	unsigned int i;
	for (i = 0; i < 16; ++i) {
		state[i] = aes_inv_sbox[state[i]];
	}
}

static void shift_rows(uint8_t state[16])
{
	uint8_t tmp[16];
	unsigned int r, c;
	for (r = 0; r < 4; ++r) {
		for (c = 0; c < 4; ++c) {
			tmp[r + 4u * c] = state[r + 4u * ((c + r) & 3u)];
		}
	}
	memcpy(state, tmp, 16);
}

static void inv_shift_rows(uint8_t state[16])
{
	uint8_t tmp[16];
	unsigned int r, c;
	for (r = 0; r < 4; ++r) {
		for (c = 0; c < 4; ++c) {
			tmp[r + 4u * c] = state[r + 4u * ((c + 4u - r) & 3u)];
		}
	}
	memcpy(state, tmp, 16);
}

static void mix_columns(uint8_t state[16])
{
	unsigned int c;
	for (c = 0; c < 4; ++c) {
		uint8_t *s = &state[4u * c];
		uint8_t a0 = s[0], a1 = s[1], a2 = s[2], a3 = s[3];
		s[0] = (uint8_t)(gf_mul(a0, 2) ^ gf_mul(a1, 3) ^ a2 ^ a3);
		s[1] = (uint8_t)(a0 ^ gf_mul(a1, 2) ^ gf_mul(a2, 3) ^ a3);
		s[2] = (uint8_t)(a0 ^ a1 ^ gf_mul(a2, 2) ^ gf_mul(a3, 3));
		s[3] = (uint8_t)(gf_mul(a0, 3) ^ a1 ^ a2 ^ gf_mul(a3, 2));
	}
}

static void inv_mix_columns(uint8_t state[16])
{
	unsigned int c;
	for (c = 0; c < 4; ++c) {
		uint8_t *s = &state[4u * c];
		uint8_t a0 = s[0], a1 = s[1], a2 = s[2], a3 = s[3];
		s[0] = (uint8_t)(gf_mul(a0, 14) ^ gf_mul(a1, 11) ^ gf_mul(a2, 13) ^ gf_mul(a3, 9));
		s[1] = (uint8_t)(gf_mul(a0, 9) ^ gf_mul(a1, 14) ^ gf_mul(a2, 11) ^ gf_mul(a3, 13));
		s[2] = (uint8_t)(gf_mul(a0, 13) ^ gf_mul(a1, 9) ^ gf_mul(a2, 14) ^ gf_mul(a3, 11));
		s[3] = (uint8_t)(gf_mul(a0, 11) ^ gf_mul(a1, 13) ^ gf_mul(a2, 9) ^ gf_mul(a3, 14));
	}
}

void AES_encrypt(const unsigned char *in, unsigned char *out, const AES_KEY *key)
{
	uint8_t state[16];
	unsigned int round;
	int nr;

	if (in == NULL || out == NULL || key == NULL) {
		return;
	}
	nr = key->rounds;

	aes_ensure_tables();
	memcpy(state, in, 16);

	add_round_key(state, key, 0);
	for (round = 1; round < (unsigned int)nr; ++round) {
		sub_bytes(state);
		shift_rows(state);
		mix_columns(state);
		add_round_key(state, key, round);
	}
	sub_bytes(state);
	shift_rows(state);
	add_round_key(state, key, (unsigned int)nr);

	memcpy(out, state, 16);
}

void AES_decrypt(const unsigned char *in, unsigned char *out, const AES_KEY *key)
{
	uint8_t state[16];
	int round;
	int nr;

	if (in == NULL || out == NULL || key == NULL) {
		return;
	}
	nr = key->rounds;

	aes_ensure_tables();
	memcpy(state, in, 16);

	add_round_key(state, key, (unsigned int)nr);
	for (round = nr - 1; round >= 1; --round) {
		inv_shift_rows(state);
		inv_sub_bytes(state);
		add_round_key(state, key, (unsigned int)round);
		inv_mix_columns(state);
	}
	inv_shift_rows(state);
	inv_sub_bytes(state);
	add_round_key(state, key, 0);

	memcpy(out, state, 16);
}

void AES_ecb_encrypt(const unsigned char *in, unsigned char *out,
	const AES_KEY *key, const int enc)
{
	if (enc == AES_ENCRYPT) {
		AES_encrypt(in, out, key);
	} else {
		AES_decrypt(in, out, key);
	}
}

void AES_cbc_encrypt(const unsigned char *in, unsigned char *out,
	const size_t length, const AES_KEY *key, unsigned char *ivec, const int enc)
{
	size_t offset;
	uint8_t block[AES_BLOCK_SIZE];
	uint8_t saved[AES_BLOCK_SIZE];

	if (in == NULL || out == NULL || key == NULL || ivec == NULL) {
		return;
	}

	for (offset = 0; offset + AES_BLOCK_SIZE <= length; offset += AES_BLOCK_SIZE) {
		if (enc == AES_ENCRYPT) {
			unsigned int i;
			for (i = 0; i < AES_BLOCK_SIZE; ++i) {
				block[i] = (uint8_t)(in[offset + i] ^ ivec[i]);
			}
			AES_encrypt(block, out + offset, key);
			memcpy(ivec, out + offset, AES_BLOCK_SIZE);
		} else {
			memcpy(saved, in + offset, AES_BLOCK_SIZE);
			AES_decrypt(in + offset, block, key);
			{
				unsigned int i;
				for (i = 0; i < AES_BLOCK_SIZE; ++i) {
					out[offset + i] = (uint8_t)(block[i] ^ ivec[i]);
				}
			}
			memcpy(ivec, saved, AES_BLOCK_SIZE);
		}
	}
}

/* ------------------------------------------------------------------ */
/* RFC 3394 AES Key Wrap                                               */
/* ------------------------------------------------------------------ */

static uint64_t load64be(const unsigned char *p)
{
	uint64_t v = 0;
	unsigned int i;
	for (i = 0; i < 8; ++i) {
		v = (v << 8) | (uint64_t)p[i];
	}
	return v;
}

static void store64be(unsigned char *p, uint64_t v)
{
	int i;
	for (i = 7; i >= 0; --i) {
		p[i] = (uint8_t)(v & 0xFFu);
		v >>= 8;
	}
}

static const unsigned char unwrap_default_iv[8] = {
	0xA6, 0xA6, 0xA6, 0xA6, 0xA6, 0xA6, 0xA6, 0xA6
};

int AES_unwrap_key(const AES_KEY *key, const unsigned char *iv,
	unsigned char *out, const unsigned char *in, int inlen)
{
	int n, i, j;
	uint64_t a;
	unsigned char *r;	/* semiblocks R[1..n] */

	if (key == NULL || out == NULL || in == NULL) {
		return 0;
	}
	if (inlen < 16 || (inlen % 8) != 0) {
		return 0;
	}
	n = inlen / 8 - 1;

	r = (unsigned char *)malloc((size_t)n * 8u);
	if (r == NULL) {
		return 0;
	}
	memcpy(r, in + 8, (size_t)n * 8u);
	a = load64be(in);

	for (j = 5; j >= 0; --j) {
		for (i = n; i >= 1; --i) {
			uint64_t t = (uint64_t)(n * j + i);
			unsigned char block[16];
			unsigned char decrypted[16];
			/* Inverse of the wrap step below: the ciphertext high
			 * half was XORed with t after encryption, so undo
			 * that XOR before decrypting. */
			store64be(block, a ^ t);
			memcpy(block + 8, &r[(i - 1) * 8], 8);
			AES_decrypt(block, decrypted, key);
			a = load64be(decrypted);
			memcpy(&r[(i - 1) * 8], decrypted + 8, 8);
		}
	}

	{
		const unsigned char *expected = (iv != NULL) ? iv : unwrap_default_iv;
		unsigned char a_bytes[8];
		store64be(a_bytes, a);
		if (memcmp(a_bytes, expected, 8) != 0) {
			memset(r, 0, (size_t)n * 8u);
			free(r);
			return 0;
		}
	}

	memcpy(out, r, (size_t)n * 8u);
	memset(r, 0, (size_t)n * 8u);
	free(r);
	return n * 8;
}

int AES_wrap_key(const AES_KEY *key, const unsigned char *iv,
	unsigned char *out, const unsigned char *in, int inlen)
{
	int n, i, j;
	uint64_t a;
	unsigned char *r;

	if (key == NULL || out == NULL || in == NULL) {
		return 0;
	}
	if (inlen < 8 || (inlen % 8) != 0) {
		return 0;
	}
	n = inlen / 8;

	r = (unsigned char *)malloc((size_t)n * 8u);
	if (r == NULL) {
		return 0;
	}
	memcpy(r, in, (size_t)n * 8u);
	a = load64be((iv != NULL) ? iv : unwrap_default_iv);

	for (j = 0; j <= 5; ++j) {
		for (i = 1; i <= n; ++i) {
			uint64_t t = (uint64_t)(n * j + i);
			unsigned char block[16];
			unsigned char encrypted[16];
			/* RFC 3394 wrap step: encrypt (A || R[i]), then XOR
			 * t into the high half of the result. */
			store64be(block, a);
			memcpy(block + 8, &r[(i - 1) * 8], 8);
			AES_encrypt(block, encrypted, key);
			a = load64be(encrypted) ^ t;
			memcpy(&r[(i - 1) * 8], encrypted + 8, 8);
		}
	}

	store64be(out, a);
	memcpy(out + 8, r, (size_t)n * 8u);
	memset(r, 0, (size_t)n * 8u);
	free(r);
	return (n + 1) * 8;
}
