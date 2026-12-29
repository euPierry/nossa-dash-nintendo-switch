// A parte que só lê o arquivo: o índice de um .nsp (PFS0) e a ficha de conteúdo (.cnmt). Testada no computador.
#ifndef INSTALA_NSP_H
#define INSTALA_NSP_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { NSP_MAX = 128, CNMT_HEADER = 0x20, CNMT_CONTENT = 0x38, CNMT_META = 0x10 };

typedef struct {
	char name[96];
	uint64_t at, size; // posição no arquivo e tamanho
} NspFile;

static inline uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p + 2) << 16; }
static inline uint64_t le64(const uint8_t *p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }

// Quantos arquivos há no índice, ou -1 se não é um .nsp inteiro.
static inline int nsp_index(FILE *f, NspFile out[NSP_MAX])
{
	uint8_t head[16], entry[24];
	static char names[0x4000];
	if (fseeko(f, 0, SEEK_END))
		return -1;
	const uint64_t total = (uint64_t)ftello(f);
	if (fseeko(f, 0, SEEK_SET) || fread(head, 1, 16, f) != 16 || memcmp(head, "PFS0", 4))
		return -1;
	const uint32_t count = le32(head + 4), text = le32(head + 8);
	if (!count || count > NSP_MAX || !text || text >= sizeof names)
		return -1;
	const uint64_t data = 16 + (uint64_t)count * 24 + text;
	if (data > total || fseeko(f, 16 + (long)count * 24, SEEK_SET) || fread(names, 1, text, f) != text)
		return -1;
	names[text] = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (fseeko(f, 16 + (long)i * 24, SEEK_SET) || fread(entry, 1, 24, f) != 24)
			return -1;
		const uint64_t at = le64(entry), size = le64(entry + 8);
		const uint32_t name = le32(entry + 16);
		if (name >= text || at > total - data || size > total - data - at || strlen(names + name) >= sizeof out[i].name)
			return -1;
		snprintf(out[i].name, sizeof out[i].name, "%s", names + name);
		out[i].at = data + at;
		out[i].size = size;
	}
	return (int)count;
}

static inline bool nsp_ends(const char *name, const char *end)
{
	const size_t n = strlen(name), m = strlen(end);
	return n > m && !strcasecmp(name + n - m, end);
}

// O nome de um .nca são os 16 bytes do identificador em hexadecimal.
static inline bool nsp_id(const char *name, uint8_t id[16])
{
	for (int i = 0; i < 16; i++) {
		unsigned v;
		if (!name[2 * i] || !name[2 * i + 1] || sscanf(name + 2 * i, "%2x", &v) != 1)
			return false;
		id[i] = (uint8_t)v;
	}
	return name[32] == '.';
}

// A ficha cabe no tamanho que tem? Depois daqui os pedaços podem ser lidos sem conferir de novo.
static inline bool cnmt_ok(const uint8_t *c, size_t n)
{
	if (n < CNMT_HEADER)
		return false;
	const size_t ext = le16(c + 0xE), contents = le16(c + 0x10), metas = le16(c + 0x12);
	const uint8_t type = c[0xC];
	const size_t need = CNMT_HEADER + ext + contents * CNMT_CONTENT + metas * CNMT_META;
	// aplicativo, atualização e conteúdo extra são os que dá para instalar
	return (type == 0x80 || type == 0x81 || type == 0x82) && ext >= 8 && contents < NSP_MAX && need <= n &&
		(type != 0x81 || (ext >= 0x10 && need + le32(c + CNMT_HEADER + 0xC) <= n));
}
#endif
