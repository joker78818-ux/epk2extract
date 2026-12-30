/*
 * Userspace prelude for the adapted Linux-kernel LZO1X sources
 * (lzo1x_compress.c / lzo1x_decompress_safe.c in this directory).
 * Provides the small subset of kernel types/macros those files use:
 * likely/unlikely, unaligned accessors, min_t and BUILD_BUG_ON.
 * See compat/README.md for full attribution of the kernel files.
 */
#ifndef EPK_COMPAT_KERNEL_LZO_PRELUDE_H
#define EPK_COMPAT_KERNEL_LZO_PRELUDE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#ifndef likely
#define likely(x) __builtin_expect(!!(x), 1)
#endif
#ifndef unlikely
#define unlikely(x) __builtin_expect(!!(x), 0)
#endif

#ifndef noinline
#define noinline __attribute__((noinline))
#endif

#define min_t(type, x, y) ({ \
	type __x = (type)(x); \
	type __y = (type)(y); \
	__x < __y ? __x : __y; \
})

#define min(x, y) ({ \
	__typeof__(x) __x = (x); \
	__typeof__(y) __y = (y); \
	__x < __y ? __x : __y; \
})

#define ALIGN(x, a) (((x) + ((__typeof__(x))(a) - 1)) & \
	~((__typeof__(x))(a) - 1))
#define IS_ALIGNED(x, a) (((x) & ((__typeof__(x))(a) - 1)) == 0)

/* Endianness markers the kernel sources test with defined(). */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#	ifndef __LITTLE_ENDIAN
#		define __LITTLE_ENDIAN 1
#	endif
#elif defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#	ifndef __BIG_ENDIAN
#		define __BIG_ENDIAN 1
#	endif
#endif

/* Error codes from include/linux/lzo.h (same numbering as liblzo). */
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

/* The BUILD_BUG_ON() in the kernel compressor only asserts that the
 * workspace macro is large enough; it always is for this build. */
#define BUILD_BUG_ON(x) ((void)0)

/* Dictionary workspace required by the bundled compressor
 * (mirrors include/linux/lzo.h in the kernel). */
#define LZO1X_1_MEM_COMPRESS (8192 * sizeof(unsigned short))

/* Type-generic unaligned accessors, implemented with memcpy so they
 * are safe on strict-alignment targets (ARM32) as well. Statement
 * expressions are a GCC/clang extension available in both the host
 * and NDK compilers. */
#define get_unaligned(ptr) ({ \
	__typeof__(*(ptr)) __v; \
	memcpy(&__v, (ptr), sizeof(__v)); \
	__v; \
})

#define put_unaligned(v, ptr) ({ \
	__typeof__(*(ptr)) __v = (__typeof__(*(ptr)))(v); \
	memcpy((ptr), &__v, sizeof(__v)); \
})

static inline u16 get_unaligned_le16(const void *p)
{
	const uint8_t *b = (const uint8_t *)p;
	return (u16)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
}

static inline u32 get_unaligned_le32(const void *p)
{
	const uint8_t *b = (const uint8_t *)p;
	return (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
}

static inline void put_unaligned_le32(u32 v, void *p)
{
	uint8_t *b = (uint8_t *)p;
	b[0] = (uint8_t)v;
	b[1] = (uint8_t)(v >> 8);
	b[2] = (uint8_t)(v >> 16);
	b[3] = (uint8_t)(v >> 24);
}

#endif
