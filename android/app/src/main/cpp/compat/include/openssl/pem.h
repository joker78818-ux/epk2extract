/*
 * Minimal OpenSSL PEM API (subset) for the Android build.
 * Only PEM_read_PUBKEY() is used by epk2extract (to load the LG RSA
 * public keys shipped in the keys/ directory). Implemented in
 * rsa_compat.c with a small DER parser.
 */
#ifndef EPK_COMPAT_OPENSSL_PEM_H
#define EPK_COMPAT_OPENSSL_PEM_H

#include <stdio.h>
#include <openssl/evp.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int pem_password_cb(char *buf, int size, int rwflag, void *userdata);
typedef void pem_password_cb_t(void);

EVP_PKEY *PEM_read_PUBKEY(FILE *fp, EVP_PKEY **x, pem_password_cb *cb, void *u);

#ifdef __cplusplus
}
#endif

#endif /* EPK_COMPAT_OPENSSL_PEM_H */
