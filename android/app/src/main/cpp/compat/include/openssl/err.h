/*
 * Minimal OpenSSL error-queue API (subset) for the Android build.
 * epk2extract calls ERR_load_CRYPTO_strings()/ERR_clear_error() as
 * no-ops; the compatibility layer keeps no global error queue.
 */
#ifndef EPK_COMPAT_OPENSSL_ERR_H
#define EPK_COMPAT_OPENSSL_ERR_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

void ERR_load_CRYPTO_strings(void);
void ERR_clear_error(void);
unsigned long ERR_get_error(void);
void ERR_print_errors_fp(FILE *fp);

#ifdef __cplusplus
}
#endif

#endif /* EPK_COMPAT_OPENSSL_ERR_H */
