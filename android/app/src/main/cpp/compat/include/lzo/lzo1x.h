/*
 * Minimal liblzo lzo1x API declarations for the Android build.
 * Signatures match liblzo 2.x exactly as used by epk2extract
 * (lzo-lg.c, squashfs lzo_wrapper.c, jffs2extract.cpp).
 * Implemented by lzo_compat.c on top of the Linux kernel LZO1X code.
 */
#ifndef EPK_COMPAT_LZO_LZO1X_H
#define EPK_COMPAT_LZO_LZO1X_H

#include <lzo/lzoconf.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Decompression (safe variant: bounds-checked against dst_len). */
int lzo1x_decompress_safe(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem);

/* Compression. dst must have room for lzo1x_worst_compress(src_len)
 * bytes (liblzo semantics, preserved by the bundled compressor). */
int lzo1x_1_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem);
int lzo1x_1_11_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem);
int lzo1x_1_12_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem);
int lzo1x_1_15_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem);
int lzo1x_999_compress(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem);
int lzo1x_999_compress_level(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem,
	lzo_voidp unused1, unsigned int unused2, int unused3, int level);

/* Verifies a compressed stream by decompressing it into dst and
 * checking the result length. Only used on the squashfs compress path
 * (never during extraction); implemented faithfully regardless. */
int lzo1x_optimize(const lzo_bytep src, lzo_uint src_len,
	lzo_bytep dst, lzo_uintp dst_len, lzo_voidp wrkmem);

/* Standard Adler-32 checksum, as exposed by liblzo. */
unsigned long lzo_adler32(unsigned long adler, const unsigned char *buf,
	lzo_uint len);

#ifdef __cplusplus
}
#endif

#endif /* EPK_COMPAT_LZO_LZO1X_H */
