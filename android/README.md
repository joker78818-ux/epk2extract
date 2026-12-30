# EPK2Extract for Android

A complete Android port of [epk2extract](https://github.com/openlgtv/epk2extract)
(LG / MediaTek / Philips TV firmware extractor) with a Material 3 UI.

The native engine is the upstream C/C++ code — firmware detection,
AES decryption, signature verification, and recursive extraction of
nested archives — driven through a small JNI bridge. Extraction runs
in a forked child process so engine crashes or `exit()` calls on
malformed files can never take the app down, and the UI shows the
engine's log live while it works.

## Features

- **All upstream formats**: LG EPK v1/v2/v3, MTK pkg/upg (incl.
  Philips fusion1), Realtek bspfw, SquashFS (auto-unsquash), Cramfs,
  JFFS2, uImage, gzip, LZ4/LZO/LZHS, PVR recordings, SYM→IDC
  conversion, partition-info text dumps, and more. Archives nested
  inside firmware packages are extracted recursively.
- **Bundled key database**: all 78 upstream PEM keys plus `AES.key` /
  `MTK.key` ship in the app and are installed to app-private storage
  on first launch. EPK2/EPK3 models whose AES key is not bundled
  still cannot be decrypted (keys must be dumped from the TV — see
  the upstream README).
- **Options mirroring the CLI**: `-s` signature verification,
  `-S` signature-only mode, `-n` don't auto-unsquash SquashFS.
- **Live log console** with copy-to-clipboard, cancellation, and a
  result banner (success / failure / cancelled / crash-contained).
- **Extracted-files browser**: browse everything under the output
  folder inside the app and export/share individual files via the
  system picker — no dependence on external file managers being
  able to list the app's `Android/data` directory (which newer
  Android versions often deny to other apps/Shizuku helpers).
- **"Open with" support**: firmware files handed over by a file
  manager (`.epk`, `.pkg`, `.upg`, `.bin`, `.gz`, `.squashfs`, `.sym`)
  open directly in the app.
- Output goes to the app-specific external folder
  (`Android/data/org.openlgtv.epk2extract/files/EPK2Extract/`), no
  storage permissions needed. ABI builds: arm64-v8a, armeabi-v7a,
  x86_64 (plus a universal APK).

## Building

Requirements: JDK 17, Android SDK platform 35, build-tools 35.0.0,
NDK 27.2.x, CMake 3.22.1 (all available via `sdkmanager`).

```bash
cd android
./gradlew assembleDebug    # app/build/outputs/apk/debug/
./gradlew assembleRelease  # minified release APKs (unsigned)
```

No network access is needed for the native build beyond the usual
Gradle dependency downloads: zlib comes from the NDK sysroot, and
OpenSSL/LZO functionality is provided by the bundled compatibility
layer (see `app/src/main/cpp/compat/README.md`).

## Architecture

```
MainActivity (Compose UI)
  └─ NativeBridge (JNI) ── libepk2extract.so (jni/epk_jni.c)
                              ├─ fork() child: handle_file() engine
                              ├─ pipe: stdout/stderr → LogSink.onLog
                              └─ cancel = SIGKILL to child
Engine (shared with host tests):
  epk2extract_core.cmake ── upstream src/ + compat/ (OpenSSL/LZO shims)
```

Key design points:

- The engine sources are compiled **unmodified** apart from two tiny
  guards (`EPK2EXTRACT_LIBRARY` around desktop `main()` in
  `src/main.c`, `<limits.h>` for Bionic in `include/config.h`) and a
  handful of crash/memory fixes found by ASan testing of empty and
  truncated inputs (`src/mediatek_pkg.c`, `src/philips.c`,
  `src/symfile.c`, `src/minigzip.c`, `src/epk1.c` — the last two fix
  real heap/stack overflows that desktop builds only tolerated by
  luck of the memory layout). These fixes are upstream-quality and
  do not change behaviour on valid files.
- The same engine build (`epk2extract_core.cmake`) is used by the
  host test suite in `../tests/`, so the exact code shipped in the
  APK is regression-tested on desktop CI.
- Signature scanning is performance-critical (upstream retries every
  candidate signed size for every key); the compat RSA layer uses
  Montgomery multiplication plus an exact-match memo of
  `s^e mod n` encodings, bringing a full 78-key scan from ~40 min
  (naive) to under a second.

## Testing without an SDK

```bash
cmake -S tests -B build_tests && cmake --build build_tests
build_tests/unit_test                       # crypto/format unit tests
(cd build_tests && ctest --output-on-failure)  # + JNI bridge smoke test
python3 tests/make_fixtures.py              # generate fixture firmware files
python3 tests/integration_test.py build_tests
```

CI (`.github/workflows/android.yml`) runs the host tests and builds
debug+release APKs on every push.

## Notes on the compatibility layer

The NDK ships no OpenSSL or liblzo, so `app/src/main/cpp/compat/`
contains compact replacements for exactly the APIs used: AES
(FIPS-197 + RFC 3394 unwrap), SHA-1/SHA-256, EVP digest + PKCS#1
v1.5 RSA verify (DER/PEM parsing, Montgomery bignum), and the Linux
kernel's LZO1X codec adapted to userspace. Everything is covered by
oracle-based unit tests in `../tests/unit_test.c`.
