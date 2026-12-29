// No PC as contas são as do OpenSSL.
#ifndef PORTE_SHA256_H
#define PORTE_SHA256_H
#include "resumo.h"
typedef PorteResumo mbedtls_sha256_context;
static inline void mbedtls_sha256_init(mbedtls_sha256_context *c) { resumo_abre(c); }
static inline int mbedtls_sha256_starts(mbedtls_sha256_context *c, int is224) { (void)is224; return resumo_comeca(c, EVP_sha256()); }
static inline int mbedtls_sha256_update(mbedtls_sha256_context *c, const unsigned char *data, size_t size) { return resumo_soma(c, data, size); }
static inline int mbedtls_sha256_finish(mbedtls_sha256_context *c, unsigned char out[32]) { return resumo_fecha(c, out); }
static inline void mbedtls_sha256_free(mbedtls_sha256_context *c) { resumo_solta(c); }
static inline int mbedtls_sha256(const unsigned char *data, size_t size, unsigned char out[32], int is224)
{
	(void)is224;
	return EVP_Digest(data, size, out, NULL, EVP_sha256(), NULL) == 1 ? 0 : -1;
}
#endif
