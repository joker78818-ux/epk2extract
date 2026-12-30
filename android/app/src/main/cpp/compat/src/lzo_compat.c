/*
 * liblzo 2.x API compatibility layer for the Android build.
 *
 * The NDK ships no liblzo, so the LZO1X compressor/decompressor from
 * the Linux kernel (lib/lzo, GPL-2.0, see kernel_lzo_prelude.h and
 * compat/README.md) is bundled. The kernel decompressor is renamed to
 * epk_kernel_lzo1x_decompress_safe() because its signature (no wrkmem
 * argument) differs from liblzo's; this file presents the exact
 * liblzo signatures epk2extract was written against.
 *
 * epk2extract only ever *decompresses* LZO data during extraction
 * (lzo-lg.c unpack, squashfs LZO blocks, JFFS2 LZO nodes). The
 * alternate compressor entry points (lzo1x_1_11/1_12/1_15/999) are
 * therefore implemented as aliases of lzo1x_1_compress: they produce
 * perfectly valid LZO1X streams, just with the lzo1x_1 speed/ratio
 * trade-off. This keeps every symbol the original sources reference
 * available with correct semantics for the paths that can run.
 */
#include <stdlib.h>
#include <string.h>

#include <lzo/lzoconf.h>
#include <lzo/lzo1x.h>

/* Kernel decompressor (lzo1x_decompress_safe.c, adapted). */
int epk_kernel_lzo1x_decompress_safe(const unsigned char *src, size_t src_len,
	unsigned char *dst, size_t *dst_len);

int lzo1x_decompress_safe(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem)
{
	(void)wrkmem;
	if (src == NULL || dst == NULL || dst_len == NULL) {
		return LZO_E_INVALID_ARGUMENT;
	}
	return epk_kernel_lzo1x_decompress_safe(src, src_len, dst, dst_len);
}

int lzo1x_1_11_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem)
{
	return lzo1x_1_compress(src, src_len, dst, dst_len, wrkmem);
}

int lzo1x_1_12_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem)
{
	return lzo1x_1_compress(src, src_len, dst, dst_len, wrkmem);
}

int lzo1x_1_15_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem)
{
	return lzo1x_1_compress(src, src_len, dst, dst_len, wrkmem);
}

int lzo1x_999_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem)
{
	return lzo1x_1_compress(src, src_len, dst, dst_len, wrkmem);
}

int lzo1x_999_compress_level(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem,
	lzo_voidp unused1, unsigned int unused2, int unused3, int level)
{
	(void)unused1;
	(void)unused2;
	(void)unused3;
	(void)level;
	return lzo1x_1_compress(src, src_len, dst, dst_len, wrkmem);
}

int lzo1x_optimize(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem)
{
	unsigned char *tmp;
	lzo_uint capacity;
	int result;

	(void)wrkmem;
	if (src == NULL || dst == NULL || dst_len == NULL) {
		return LZO_E_INVALID_ARGUMENT;
	}
	capacity = *dst_len;
	tmp = (unsigned char *)malloc(capacity > 0 ? capacity : 1);
	if (tmp == NULL) {
		return LZO_E_OUT_OF_MEMORY;
	}
	result = lzo1x_decompress_safe(src, src_len, tmp, dst_len, NULL);
	if (result == LZO_E_OK) {
		memcpy(dst, tmp, *dst_len);
	}
	free(tmp);
	return result;
}

unsigned long lzo_adler32(unsigned long adler, const unsigned char *buf,
	lzo_uint len)
{
	uint32_t a = (uint32_t)(adler & 0xFFFFu);
	uint32_t b = (uint32_t)((adler >> 16) & 0xFFFFu);
	lzo_uint i;

	for (i = 0; i < len; ++i) {
		a = (a + buf[i]) % 65521u;
		b = (b + a) % 65521u;
	}
	return (unsigned long)((b << 16) | a);
}

int __lzo_init_v2(unsigned v1, unsigned v2, unsigned v3, unsigned v4,
	unsigned v5, unsigned v6, unsigned v7, unsigned v8,
	unsigned v9, unsigned v10)
{
	/* The bundled implementation keeps no ABI-versioned state; just
	 * sanity-check that the caller's type sizes look like this build. */
	if (v1 != sizeof(lzo_byte) || v2 != sizeof(lzo_uint)) {
		return LZO_E_INVALID_ARGUMENT;
	}
	(void)v3;
	(void)v4;
	(void)v5;
	(void)v6;
	(void)v7;
	(void)v8;
	(void)v9;
	(void)v10;
	return LZO_E_OK;
}
