// .ncz (o conteúdo comprimido de um .nsz) de volta a .nca, aos pedaços e em ordem. Os primeiros 0x4000 bytes vêm como
// são; o resto vem descomprimido e é cifrado de novo (AES-CTR) com a chave que o próprio arquivo traz, para ficar igual
// ao original: quem confere é a soma da ficha. Formato: o mesmo do projeto nsz. Testado no computador (testes/ncz.c).
#ifndef NCZ_H
#define NCZ_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

enum { NCZ_HEADER = 0x4000, NCZ_SECTIONS = 64, NCZ_BLOCK_MAX = 24, NCZ_IN = 0x20000 };

// cifra n bytes que ficam na posição at do .nca (counter: os 8 primeiros bytes do contador)
typedef void (*NczCrypt)(const uint8_t key[16], const uint8_t counter[8], uint64_t at, uint8_t *data, size_t n);

typedef struct {
	uint64_t at, size, crypto;
	uint8_t key[16], counter[16];
} NczSection;

typedef struct {
	FILE *in;
	NczCrypt crypt;
	NczSection sections[NCZ_SECTIONS];
	int count;
	uint64_t at, size; // posição e tamanho no .nca
	uint64_t left;     // bytes do .ncz ainda não lidos
	// fluxo único
	ZSTD_DStream *stream;
	ZSTD_inBuffer input;
	uint8_t *packed;
	// em blocos
	uint32_t *sizes, blocks, block;
	uint64_t unpacked; // o que os blocos ainda vão dar
	uint8_t *plain;
	size_t block_size, have, used;
} Ncz;

static inline uint64_t ncz_le(const uint8_t *p, int n)
{
	uint64_t v = 0;
	while (n--)
		v = v << 8 | p[n];
	return v;
}

static inline bool ncz_get(Ncz *z, void *out, size_t n)
{
	if (n > z->left || fread(out, 1, n, z->in) != n)
		return false;
	z->left -= n;
	return true;
}

static inline void ncz_close(Ncz *z)
{
	ZSTD_freeDStream(z->stream);
	free(z->packed);
	free(z->sizes);
	free(z->plain);
	memset(z, 0, sizeof *z);
}

// at e length: onde o .ncz está dentro de in.
static inline bool ncz_open(Ncz *z, FILE *in, uint64_t at, uint64_t length, NczCrypt crypt)
{
	memset(z, 0, sizeof *z);
	z->in = in;
	z->crypt = crypt;
	z->left = length;
	uint8_t head[16], s[64];
	if (length < NCZ_HEADER + 16 || fseeko(in, (off_t)(at + NCZ_HEADER), SEEK_SET))
		return false;
	z->left -= NCZ_HEADER;
	if (!ncz_get(z, head, 16) || memcmp(head, "NCZSECTN", 8))
		return false;
	const uint64_t count = ncz_le(head + 8, 8);
	if (!count || count > NCZ_SECTIONS)
		return false;
	for (uint64_t i = 0; i < count; i++) {
		if (!ncz_get(z, s, 64))
			return false;
		NczSection *one = &z->sections[z->count++];
		one->at = ncz_le(s, 8);
		one->size = ncz_le(s + 8, 8);
		one->crypto = ncz_le(s + 16, 8);
		memcpy(one->key, s + 32, 16);
		memcpy(one->counter, s + 48, 16);
		if (one->at > 1ull << 40 || one->size > 1ull << 40)
			return false;
		if (one->at + one->size > z->size)
			z->size = one->at + one->size;
	}
	if (z->size <= NCZ_HEADER)
		return false;
	// o primeiro pedaço comprimido começa em 0x4000, ou depois se a primeira seção começa antes e já veio no cabeçalho
	uint8_t magic[8];
	const off_t here = ftello(in);
	if (!ncz_get(z, magic, 8))
		return false;
	if (!memcmp(magic, "NCZBLOCK", 8)) {
		uint8_t b[16];
		if (!ncz_get(z, b, 16) || b[3] < 14 || b[3] > NCZ_BLOCK_MAX)
			return false;
		z->block_size = (size_t)1 << b[3];
		z->blocks = (uint32_t)ncz_le(b + 4, 4);
		z->unpacked = ncz_le(b + 8, 8);
		if (!z->blocks || z->blocks > 1u << 24 || z->unpacked > (uint64_t)z->blocks * z->block_size)
			return false;
		z->sizes = malloc(z->blocks * sizeof *z->sizes);
		z->packed = malloc(z->block_size);
		z->plain = malloc(z->block_size);
		if (!z->sizes || !z->packed || !z->plain)
			return false;
		for (uint32_t i = 0; i < z->blocks; i++) {
			uint8_t n[4];
			if (!ncz_get(z, n, 4) || (z->sizes[i] = (uint32_t)ncz_le(n, 4)) > z->block_size)
				return false;
		}
	} else {
		if (fseeko(in, here, SEEK_SET))
			return false;
		z->left += 8;
		z->stream = ZSTD_createDStream();
		z->packed = malloc(NCZ_IN);
		if (!z->stream || !z->packed || ZSTD_isError(ZSTD_initDStream(z->stream)))
			return false;
	}
	return true;
}

// onde a leitura do .ncz parou, para voltar depois de ler o cabeçalho
static inline bool ncz_start(Ncz *z, uint64_t at, uint64_t length)
{
	return fseeko(z->in, (off_t)(at + length - z->left), SEEK_SET) == 0;
}

static inline size_t ncz_unpack(Ncz *z, uint8_t *out, size_t n)
{
	size_t done = 0;
	if (z->stream) {
		while (done < n) {
			if (z->input.pos == z->input.size) {
				const size_t more = z->left < NCZ_IN ? (size_t)z->left : NCZ_IN;
				if (more && !ncz_get(z, z->packed, more))
					return done;
				z->input = (ZSTD_inBuffer){ z->packed, more, 0 };
			}
			ZSTD_outBuffer o = { out + done, n - done, 0 };
			const size_t r = ZSTD_decompressStream(z->stream, &o, &z->input);
			if (ZSTD_isError(r) || (!o.pos && !z->input.size))
				return done;
			done += o.pos;
		}
		return done;
	}
	while (done < n) {
		if (z->used == z->have) {
			if (z->block == z->blocks)
				break;
			const size_t plain = z->unpacked < z->block_size ? (size_t)z->unpacked : z->block_size;
			const size_t packed = z->sizes[z->block++];
			if (!plain)
				break;
			if (packed < plain) {
				if (!ncz_get(z, z->packed, packed) || ZSTD_decompress(z->plain, plain, z->packed, packed) != plain)
					break;
			} else if (!ncz_get(z, z->plain, plain))
				break;
			z->have = plain;
			z->used = 0;
			z->unpacked -= plain;
		}
		const size_t part = z->have - z->used < n - done ? z->have - z->used : n - done;
		memcpy(out + done, z->plain + z->used, part);
		z->used += part;
		done += part;
	}
	return done;
}

// Os próximos bytes do .nca. header_at e length: os mesmos de ncz_open. Devolve quantos deu (menos que n: acabou ou erro).
static inline size_t ncz_read(Ncz *z, uint64_t at, uint64_t length, uint8_t *out, size_t n)
{
	size_t done = 0;
	if (n > z->size - z->at)
		n = (size_t)(z->size - z->at);
	if (z->at < NCZ_HEADER && n) {
		const off_t here = ftello(z->in);
		const size_t part = NCZ_HEADER - z->at < n ? (size_t)(NCZ_HEADER - z->at) : n;
		if (fseeko(z->in, (off_t)(at + z->at), SEEK_SET) || fread(out, 1, part, z->in) != part || fseeko(z->in, here, SEEK_SET))
			return 0;
		done = part;
		z->at += part;
	}
	(void)length;
	if (done == n)
		return done;
	const uint64_t from = z->at;
	const size_t got = ncz_unpack(z, out + done, n - done);
	for (int i = 0; i < z->count; i++) {
		const NczSection *s = &z->sections[i];
		if (s->crypto != 3 && s->crypto != 4)
			continue;
		const uint64_t a = s->at > from ? s->at : from;
		const uint64_t b = s->at + s->size < from + got ? s->at + s->size : from + got;
		if (a < b)
			z->crypt(s->key, s->counter, a, out + done + (a - from), (size_t)(b - a));
	}
	z->at += got;
	return done + got;
}
#endif
