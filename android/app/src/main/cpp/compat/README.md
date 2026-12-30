# Compatibility layer for the Android build

The Android NDK does not ship linkable OpenSSL or liblzo libraries, so
this directory carries small, self-contained replacements for exactly
the API surface epk2extract uses. The upstream C sources are compiled
**unmodified** against these headers (only `src/main.c`, `include/config.h`,
`src/mediatek_pkg.c`, `src/philips.c` and `src/symfile.c` have small,
guarded patches — see the Android README).

| File | Provides |
| --- | --- |
| `include/openssl/aes.h`, `src/aes_compat.c` | AES key schedules, ECB/CBC encrypt/decrypt, RFC 3394 key wrap/unwrap. S-boxes are generated programmatically at first use. |
| `src/sha_compat.c` | SHA-1 and SHA-256 (FIPS 180-4). |
| `include/openssl/evp.h`, `src/evp_compat.c` | The EVP digest calls used for EPK signature verification plus no-op error-queue stubs. |
| `include/openssl/pem.h`, `src/rsa_compat.c` | `PEM_read_PUBKEY` (base64 + minimal DER parser for SubjectPublicKeyInfo / PKCS#1 keys) and PKCS#1 v1.5 signature verification with a small bignum (up to 4096-bit moduli). Modular exponentiation uses Montgomery multiplication, and encoded messages are memoized per (key, signature): upstream retries verification for every candidate signed size × every key, which otherwise makes a full key scan orders of magnitude slower than with OpenSSL. |
| `include/lzo/lzoconf.h`, `include/lzo/lzo1x.h`, `src/lzo_compat.c` | liblzo 2.x API signatures and wrappers. |
| `src/lzo1x_compress.c`, `src/lzo1x_decompress_safe.c`, `src/lzodefs.h` | The Linux kernel's LZO1X compressor/decompressor, adapted to userspace (`src/kernel_lzo_prelude.h` supplies the kernel macros they use). The decompressor entry point is renamed to `epk_kernel_lzo1x_decompress_safe()` because the kernel signature has no `wrkmem` argument; `lzo_compat.c` presents the liblzo signature. No algorithm changes were made. |
| `src/kernel_lzo_prelude.h` | Userspace prelude (likely/unlikely, unaligned accessors, `min`/`ALIGN`, error codes) for the adapted kernel files. |

## Attribution

* `lzo1x_compress.c`, `lzo1x_decompress_safe.c`, `lzodefs.h`:
  Linux kernel `lib/lzo` (GPL-2.0-only), originally the LZO package by
  Markus F. X. J. Oberhumer <markus@oberhumer.com>, changed for kernel
  use by Nitin Gupta and Richard Purdie. Original copyright notices are
  preserved in the files. epk2extract itself is GPL-2.0 (see `COPYING`).
* SHA-256 round constants in `sha_compat.c` were generated from the
  fractional parts of the cube roots of the first 64 primes (and the
  initial values from square roots of the first 8 primes); they are
  verified against FIPS 180-4 vectors in `tests/unit_test.c`.

## Verification

Everything here is covered by oracle-based tests that run on the host
(no SDK needed):

```
cmake -S tests -B build_tests && cmake --build build_tests
build_tests/unit_test                      # AES/SHA/RSA/LZO vectors
python3 tests/integration_test.py build_tests   # end-to-end extraction
```

The alternate liblzo compressor entry points (`lzo1x_1_11_compress`,
`lzo1x_1_12_compress`, `lzo1x_1_15_compress`, `lzo1x_999_compress(_level)`)
alias `lzo1x_1_compress`: epk2extract only decompresses during
extraction, and the aliases emit valid LZO1X streams if ever called.
