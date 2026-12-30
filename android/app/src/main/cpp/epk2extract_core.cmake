# epk2extract_core.cmake — canonical build of the extraction engine.
#
# Included by both the Android NDK build (cpp/CMakeLists.txt) and the
# host test build (tests/CMakeLists.txt) so the two can never drift
# apart. It mirrors the library layout of the desktop src/CMakeLists.txt.
#
# Required variables (set by the including project):
#   EPK_REPO_ROOT     repository root (contains include/ and src/)
#   EPK_COMPAT_DIR    android/.../cpp/compat (OpenSSL/LZO shims)
#   EPK_ZLIB_TARGET   target or -l flag providing zlib (ZLIB::ZLIB or z)
#   EPK_THREAD_TARGET target providing threads (Threads::Threads or "")

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Mirror the desktop build (upstream CMakeLists.txt): the sources use
# pre-C++17 idioms (e.g. `register` in jffs2extract.cpp) that newer
# NDK default standards reject.
set(CMAKE_C_STANDARD 99)
set(CMAKE_CXX_STANDARD 11)

set(INC ${EPK_REPO_ROOT}/include)
set(SRC ${EPK_REPO_ROOT}/src)
set(COMPAT_INC ${EPK_COMPAT_DIR}/include)
set(COMPAT_SRC ${EPK_COMPAT_DIR}/src)

add_compile_definitions(_GNU_SOURCE)

# --- mfile -----------------------------------------------------------------
add_library(epk_mfile STATIC ${SRC}/mfile.c)
target_include_directories(epk_mfile PUBLIC ${INC})

# --- utils (+ OpenSSL compatibility layer) ---------------------------------
add_library(epk_utils STATIC
	${SRC}/util.c
	${SRC}/util_crypto.c
	${SRC}/thpool.c
	${COMPAT_SRC}/aes_compat.c
	${COMPAT_SRC}/sha_compat.c
	${COMPAT_SRC}/evp_compat.c
	${COMPAT_SRC}/rsa_compat.c
)
target_include_directories(epk_utils PUBLIC
	${INC}
	${INC}/u-boot
	${COMPAT_INC}
)
target_include_directories(epk_utils PRIVATE ${COMPAT_SRC})
target_link_libraries(epk_utils PUBLIC epk_mfile ${EPK_ZLIB_TARGET})
if(EPK_THREAD_TARGET)
	target_link_libraries(epk_utils PUBLIC ${EPK_THREAD_TARGET})
endif()

# --- cramfs ------------------------------------------------------------------
add_library(epk_cramfs STATIC
	${SRC}/cramfs/cramfsswap.c
	${SRC}/cramfs/uncramfs.c
)
target_include_directories(epk_cramfs PUBLIC ${INC} ${INC}/cramfs)
target_link_libraries(epk_cramfs PUBLIC ${EPK_ZLIB_TARGET})

# --- squashfs (unsquashfs side, identical to the desktop build) --------------
add_library(epk_squashfs STATIC
	${SRC}/squashfs/compressor.c
	${SRC}/squashfs/gzip_wrapper.c
	${SRC}/squashfs/lzo_wrapper.c
	${SRC}/squashfs/swap.c
	${SRC}/squashfs/read_xattrs.c
	${SRC}/squashfs/unsquash-1.c
	${SRC}/squashfs/unsquash-2.c
	${SRC}/squashfs/unsquash-3.c
	${SRC}/squashfs/unsquash-4.c
	${SRC}/squashfs/unsquashfs.c
	${SRC}/squashfs/unsquashfs_info.c
	${SRC}/squashfs/unsquashfs_xattr.c
)
target_include_directories(epk_squashfs PUBLIC ${INC}/squashfs ${INC} ${COMPAT_INC})
target_compile_definitions(epk_squashfs PRIVATE
	GZIP_SUPPORT
	LZO_SUPPORT
	COMP_DEFAULT="gzip"
	XATTR_SUPPORT
	XATTR_DEFAULT
)
target_link_libraries(epk_squashfs PUBLIC ${EPK_ZLIB_TARGET})
if(EPK_THREAD_TARGET)
	target_link_libraries(epk_squashfs PUBLIC ${EPK_THREAD_TARGET})
endif()

# --- lz4 ---------------------------------------------------------------------
add_library(epk_lz4 STATIC
	${SRC}/lz4/lz4.c
	${SRC}/lz4/lz4hc.c
	${SRC}/lz4/lz4demo.c
)
target_include_directories(epk_lz4 PUBLIC ${INC}/lz4)

# --- lzma (for jffs2) ---------------------------------------------------------
add_library(epk_lzma STATIC
	${SRC}/lzma/LzFind.c
	${SRC}/lzma/LzmaDec.c
	${SRC}/lzma/LzmaEnc.c
)
target_include_directories(epk_lzma PUBLIC ${INC})

# --- lzo compatibility (kernel LZO1X + liblzo API wrappers) -------------------
add_library(epk_lzo STATIC
	${COMPAT_SRC}/lzo_compat.c
	${COMPAT_SRC}/lzo1x_compress.c
	${COMPAT_SRC}/lzo1x_decompress_safe.c
)
target_include_directories(epk_lzo PUBLIC ${COMPAT_INC})

# --- jffs2 ---------------------------------------------------------------------
add_library(epk_jffs2 STATIC
	${SRC}/jffs2/crc32.cpp
	${SRC}/jffs2/jffs2extract.cpp
	${SRC}/jffs2/mini_inflate.cpp
)
target_include_directories(epk_jffs2 PUBLIC ${INC} ${INC}/jffs2 ${COMPAT_INC})
target_link_libraries(epk_jffs2 PUBLIC epk_utils epk_mfile epk_lzma epk_lzo)

# --- lzhs ----------------------------------------------------------------------
add_library(epk_lzhs STATIC
	${SRC}/lzhs/lzhs.c
	${SRC}/lzhs/lzhs_lib.c
)
target_include_directories(epk_lzhs PUBLIC ${INC})
target_link_libraries(epk_lzhs PUBLIC epk_utils)

# --- stream (STR/PIF) ------------------------------------------------------------
add_library(epk_stream STATIC
	${SRC}/stream/crc32.c
	${SRC}/stream/tsfile.c
)
target_include_directories(epk_stream PUBLIC ${INC}/stream ${INC} ${COMPAT_INC})
target_link_libraries(epk_stream PUBLIC epk_utils)

# --- core extraction engine -------------------------------------------------------
add_library(epk_core STATIC
	${SRC}/main.c
	${SRC}/crc32.c
	${SRC}/epk.c
	${SRC}/epk1.c
	${SRC}/epk2.c
	${SRC}/epk3.c
	${SRC}/mediatek_pkg.c
	${SRC}/mediatek.c
	${SRC}/philips.c
	${SRC}/symfile.c
	${SRC}/partinfo.c
	${SRC}/minigzip.c
	${SRC}/lzo-lg.c
	${SRC}/realtek.c
)
target_include_directories(epk_core PUBLIC ${INC} ${COMPAT_INC})
target_compile_definitions(epk_core PRIVATE
	EPK2EXTRACT_LIBRARY
	USE_MMAP
)
target_link_libraries(epk_core PUBLIC
	epk_mfile epk_utils epk_cramfs epk_squashfs epk_lz4 epk_jffs2
	epk_lzhs epk_stream epk_lzo ${EPK_ZLIB_TARGET}
)
if(EPK_THREAD_TARGET)
	target_link_libraries(epk_core PUBLIC ${EPK_THREAD_TARGET})
endif()
