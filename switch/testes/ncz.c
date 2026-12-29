// Monta um .ncz (inteiro e em blocos) de um .nca inventado e confere que volta igual. Roda: switch/testes/arquivos.sh
#include <assert.h>
#include <openssl/evp.h>
#include "../ncz.h"

static void crypt(const uint8_t key[16], const uint8_t counter[8], uint64_t at, uint8_t *data, size_t n)
{
	uint8_t iv[16], skip[16] = { 0 };
	memcpy(iv, counter, 8);
	for (int i = 0; i < 8; i++)
		iv[15 - i] = (uint8_t)((at >> 4) >> (8 * i));
	EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
	int got;
	EVP_EncryptInit_ex(c, EVP_aes_128_ctr(), NULL, key, iv);
	EVP_EncryptUpdate(c, skip, &got, skip, (int)(at & 15));
	EVP_EncryptUpdate(c, data, &got, data, (int)n);
	EVP_CIPHER_CTX_free(c);
}

static void le(FILE *f, uint64_t v, int n)
{
	for (int i = 0; i < n; i++)
		fputc((int)(v >> (8 * i)) & 255, f);
}

enum { TOTAL = 0x4000 + 300000 + 70007 };

static void check(int exponent)
{
	static uint8_t plain[TOTAL], nca[TOTAL], out[TOTAL + 100], packed[TOTAL * 2];
	for (int i = 0; i < TOTAL; i++)
		plain[i] = (uint8_t)((i * 7) ^ (i >> 9));
	const uint8_t key[16] = "0123456789abcde", ctr[16] = "contador-teste!";
	memcpy(nca, plain, TOTAL);
	crypt(key, ctr, 0x4000, nca + 0x4000, 300000); // primeira seção cifrada, a segunda não

	FILE *f = tmpfile();
	for (int i = 0; i < 33; i++)
		fputc('x', f); // o .ncz não começa no começo do .nsz
	fwrite(nca, 1, 0x4000, f);
	fwrite("NCZSECTN", 1, 8, f);
	le(f, 2, 8);
	const uint64_t sec[2][3] = { { 0x4000, 300000, 3 }, { 0x4000 + 300000, 70007, 1 } };
	for (int i = 0; i < 2; i++) {
		le(f, sec[i][0], 8);
		le(f, sec[i][1], 8);
		le(f, sec[i][2], 8);
		le(f, 0, 8);
		fwrite(key, 1, 16, f);
		fwrite(ctr, 1, 16, f);
	}
	const size_t rest = TOTAL - 0x4000;
	if (!exponent) {
		const size_t n = ZSTD_compress(packed, sizeof packed, plain + 0x4000, rest, 3);
		fwrite(packed, 1, n, f);
	} else {
		const size_t block = (size_t)1 << exponent, count = (rest + block - 1) / block;
		static uint32_t sizes[64];
		size_t at = 0;
		for (size_t i = 0; i < count; i++) {
			const size_t len = rest - i * block < block ? rest - i * block : block;
			size_t n = ZSTD_compress(packed + at, sizeof packed - at, plain + 0x4000 + i * block, len, 3);
			if (i == 1 || n >= len) // um bloco guardado sem comprimir
				memcpy(packed + at, plain + 0x4000 + i * block, n = len);
			sizes[i] = (uint32_t)n;
			at += n;
		}
		fwrite("NCZBLOCK\2\1\0", 1, 11, f);
		fputc(exponent, f);
		le(f, count, 4);
		le(f, rest, 8);
		for (size_t i = 0; i < count; i++)
			le(f, sizes[i], 4);
		fwrite(packed, 1, at, f);
	}
	const uint64_t length = (uint64_t)ftello(f) - 33;
	fputs("sobra do nsz", f);

	Ncz z;
	assert(ncz_open(&z, f, 33, length, crypt) && z.size == TOTAL && ncz_start(&z, 33, length));
	size_t at = 0;
	for (size_t n, step = 1; (n = ncz_read(&z, 33, length, out + at, step)) > 0; at += n, step = step * 3 + 1)
		;
	assert(at == TOTAL && !memcmp(out, nca, TOTAL));
	ncz_close(&z);
	fclose(f);
}

int main(void)
{
	check(0);
	check(16);
	puts("ncz ok");
	return 0;
}
