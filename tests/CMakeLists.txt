# Host build of the epk2extract engine + tests.
#
# This compiles the exact same sources the Android app ships (via
# android/app/src/main/cpp/epk2extract_core.cmake) against the bundled
# OpenSSL/LZO compatibility layer, so the crypto/format code can be
# regression-tested on a desktop without an Android SDK or NDK.
#
#   cmake -S tests -B build_tests && cmake --build build_tests
#   (cd build_tests && ctest --output-on-failure)
#   python3 tests/integration_test.py build_tests   (after fixtures)

cmake_minimum_required(VERSION 3.16)
project(epk2extract_host_tests C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_CXX_STANDARD 11)

if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Debug)
endif()

find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

get_filename_component(EPK_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(EPK_COMPAT_DIR "${EPK_REPO_ROOT}/android/app/src/main/cpp/compat")
set(EPK_ZLIB_TARGET ZLIB::ZLIB)
set(EPK_THREAD_TARGET Threads::Threads)

include("${EPK_REPO_ROOT}/android/app/src/main/cpp/epk2extract_core.cmake")

# --- crypto/format unit tests -------------------------------------------------
add_executable(unit_test unit_test.c)
target_include_directories(unit_test PRIVATE
	${EPK_COMPAT_DIR}/include
	${EPK_COMPAT_DIR}/src
	${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(unit_test PRIVATE epk_utils epk_lzo ${EPK_THREAD_TARGET})

# --- end-to-end harness (mirrors the Android JNI runner) -----------------------
add_executable(host_harness host_harness.c)
target_include_directories(host_harness PRIVATE ${EPK_REPO_ROOT}/include)
target_link_libraries(host_harness PRIVATE epk_core)

# --- JNI bridge smoke test (mock JNIEnv; compiles the real bridge) --
add_executable(jni_smoke_test
	jni_smoke_test.c
	jni_mock/jni_mock.c
	${EPK_REPO_ROOT}/android/app/src/main/cpp/jni/epk_jni.c)
target_include_directories(jni_smoke_test PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/jni_mock
	${EPK_REPO_ROOT}/include)
target_compile_definitions(jni_smoke_test PRIVATE _GNU_SOURCE)
target_link_libraries(jni_smoke_test PRIVATE epk_core)

enable_testing()
add_test(NAME unit_test COMMAND unit_test)
add_test(NAME jni_smoke_test
	COMMAND jni_smoke_test ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${EPK_REPO_ROOT}/keys)
