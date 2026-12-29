#ifndef PORTE_RESUMO_H
#define PORTE_RESUMO_H
#include <openssl/evp.h>
#include <stddef.h>
typedef struct {
	EVP_MD_CTX *c;
} PorteResumo;
static inline void resumo_abre(PorteResumo *r) { r->c = EVP_MD_CTX_new(); }
static inline int resumo_comeca(PorteResumo *r, const EVP_MD *which) { return EVP_DigestInit_ex(r->c, which, NULL) == 1 ? 0 : -1; }
static inline int resumo_soma(PorteResumo *r, const void *data, size_t size) { return EVP_DigestUpdate(r->c, data, size) == 1 ? 0 : -1; }
static inline int resumo_fecha(PorteResumo *r, unsigned char *out) { return EVP_DigestFinal_ex(r->c, out, NULL) == 1 ? 0 : -1; }
static inline void resumo_solta(PorteResumo *r) { EVP_MD_CTX_free(r->c); r->c = NULL; }
#endif
