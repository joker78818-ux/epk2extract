/*
 * Minimal liblzo 2.x configuration header (subset) for the Android build.
 *
 * The Android NDK does not provide liblzo. epk2extract uses the classic
 * lzo1x API (lzo1x_1_compress, lzo1x_decompress_safe, ...); this header
 * declares the shared types, error codes and workspace sizes, and
 * lzo_compat.c (on top of the Linux kernel's LZO1X implementation)
 * provides the functions. See compat/README.md for attribution.
 */
#ifndef EPK_COMPAT_LZO_LZOCONF_H
#define EPK_COMPAT_LZO_LZOCONF_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Memory helpers liblzo exposes as macros (used via lzo/portab.h). */
#define lzo_memset(s, c, n) memset((s), (c), (n))
#define lzo_memcpy(d, s, n) memcpy((d), (s), (n))
#define lzo_memmove(d, s, n) memmove((d), (s), (n))

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned char lzo_byte;
typedef unsigned char *lzo_bytep;
typedef const unsigned char *lzoc_bytep;

typedef size_t lzo_uint;
typedef size_t *lzo_uintp;

typedef int lzo_bool;
typedef void *lzo_voidp;

/* Fixed-width integer types of liblzo 2.x (used by lzo-lg.c). */
typedef int8_t lzo_int8;
typedef uint8_t lzo_uint8;
typedef int16_t lzo_int16;
typedef uint16_t lzo_uint16;
typedef int32_t lzo_int32;
typedef uint32_t lzo_uint32;
typedef int64_t lzo_int64;
typedef uint64_t lzo_uint64;
typedef lzo_uint32 *lzo_uint32p;
typedef int32_t lzo_xint;

#ifndef __lzo_cdecl_main
#define __lzo_cdecl_main
#endif

#define LZO_BOOL_TRUE 1
#define LZO_BOOL_FALSE 0

/* Return codes (identical numbering to liblzo and the Linux kernel). */
#define LZO_E_OK 0
#define LZO_E_ERROR (-1)
#define LZO_E_OUT_OF_MEMORY (-2)
#define LZO_E_NOT_COMPRESSIBLE (-3)
#define LZO_E_INPUT_OVERRUN (-4)
#define LZO_E_OUTPUT_OVERRUN (-5)
#define LZO_E_LOOKBEHIND_OVERRUN (-6)
#define LZO_E_EOF_NOT_FOUND (-7)
#define LZO_E_INPUT_NOT_CONSUMED (-8)
#define LZO_E_NOT_YET_IMPLEMENTED (-9)
#define LZO_E_INVALID_ARGUMENT (-10)

/* Compressor workspace sizes. The decompression-only variants share the
 * same small dictionary as lzo1x_1 (see lzo_compat.c), so every variant
 * advertises the dictionary size the bundled compressor requires. */
#define LZO1X_1_MEM_COMPRESS (8192 * sizeof(unsigned short))
#define LZO1X_1_11_MEM_COMPRESS LZO1X_1_MEM_COMPRESS
#define LZO1X_1_12_MEM_COMPRESS LZO1X_1_MEM_COMPRESS
#define LZO1X_1_15_MEM_COMPRESS LZO1X_1_MEM_COMPRESS
#define LZO1X_999_MEM_COMPRESS LZO1X_1_MEM_COMPRESS
#define LZO1X_MEM_COMPRESS LZO1X_1_MEM_COMPRESS

#define lzo1x_worst_compress(x) ((x) + ((x) / 16) + 64 + 3 + 2)

/* liblzo initialisation entry point. The bundled implementation needs
 * no runtime state, so this always succeeds and simply validates the
 * ABI assumptions the original check performs. */
int __lzo_init_v2(unsigned v1, unsigned v2, unsigned v3, unsigned v4,
	unsigned v5, unsigned v6, unsigned v7, unsigned v8,
	unsigned v9, unsigned v10);
#define lzo_init() __lzo_init_v2(sizeof(lzo_byte), sizeof(lzo_uint), \
	sizeof(lzo_uintp), sizeof(lzo_bytep), sizeof(lzoc_bytep), \
	sizeof(lzo_bool), sizeof(lzo_voidp), 0, 0, 0)

#ifdef __cplusplus
}
#endif

#endif /* EPK_COMPAT_LZO_LZOCONF_H */
