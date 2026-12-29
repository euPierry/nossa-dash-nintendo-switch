#ifndef PORTE_MD5_H
#define PORTE_MD5_H
#include "resumo.h"
typedef PorteResumo mbedtls_md5_context;
static inline void mbedtls_md5_init(mbedtls_md5_context *c) { resumo_abre(c); }
static inline int mbedtls_md5_starts(mbedtls_md5_context *c) { return resumo_comeca(c, EVP_md5()); }
static inline int mbedtls_md5_update(mbedtls_md5_context *c, const unsigned char *data, size_t size) { return resumo_soma(c, data, size); }
static inline int mbedtls_md5_finish(mbedtls_md5_context *c, unsigned char out[16]) { return resumo_fecha(c, out); }
static inline void mbedtls_md5_free(mbedtls_md5_context *c) { resumo_solta(c); }
#endif
