# Android native build for epk2extract.
#
# Builds libepk2extract.so from the upstream C engine (shared build
# definition in epk2extract_core.cmake, also used by the host tests in
# tests/) plus the JNI bridge in jni/. System libraries are limited to
# what the NDK provides publicly (zlib via -lz, liblog); OpenSSL and
# liblzo functionality comes from the compatibility layer in compat/.

cmake_minimum_required(VERSION 3.22.1)
project(epk2extract_jni)

get_filename_component(EPK_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../" ABSOLUTE)
set(EPK_COMPAT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/compat")
set(EPK_ZLIB_TARGET z)
set(EPK_THREAD_TARGET "")

include("${CMAKE_CURRENT_SOURCE_DIR}/epk2extract_core.cmake")

add_library(epk2extract SHARED jni/epk_jni.c)
target_compile_definitions(epk2extract PRIVATE _GNU_SOURCE)
target_include_directories(epk2extract PRIVATE ${EPK_REPO_ROOT}/include)
target_link_libraries(epk2extract PRIVATE epk_core log)

# Android 15+ requires 16 KB page-aligned native libraries.
target_link_options(epk2extract PRIVATE "-Wl,-z,max-page-size=16384")
