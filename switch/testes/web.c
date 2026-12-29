// Ver web.py.
#include <assert.h>
#include "../web.h"

bool work_closing(void) { return false; }

static unsigned char want(uint64_t i) { return (unsigned char)(i * 31 + (i >> 11)); }

static void check(FILE *f, long at, size_t n)
{
	static unsigned char buf[1 << 21];
	assert(!fseeko(f, at, SEEK_SET) && fread(buf, 1, n, f) == n);
	for (size_t i = 0; i < n; i++)
		assert(buf[i] == want((uint64_t)at + i));
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	static WebEntry e[16];
	const int n = web_list(argv[1], e, 16);
	assert(n == 3); // o .txt não entra
	int game = -1, folder = -1;
	for (int i = 0; i < n; i++) {
		if (e[i].folder)
			folder = i;
		else if (strstr(e[i].name, ".nsp"))
			game = i;
	}
	assert(game >= 0 && folder >= 0 && !strcmp(e[game].name, "Jogo Um [v0] & cia.nsp") && !strcmp(e[folder].name, "sub pasta"));
	assert(!web_list(e[folder].url, e + 8, 8));
	FILE *f = web_file(e[game].url);
	assert(f && !fseeko(f, 0, SEEK_END) && ftello(f) == 3000000);
	check(f, 0, 16);
	check(f, 2999000, 1000); // um salto grande para a frente
	check(f, 100, 5000);     // e de volta
	check(f, 5200, 2000000);
	fclose(f);
	f = web_file(e[game].url);
	assert(f && !setvbuf(f, NULL, _IOFBF, 0x40000));
	for (long at = 0; at + 300000 < 3000000; at += 300000 - 1000)
		check(f, at, 300000);
	fclose(f);
	assert(web_ranges(e[game].url) == (getenv("COM_RANGE") != NULL));
	assert(!web_file("http://127.0.0.1:1/nada") && web_list("http://127.0.0.1:1/", e, 16) < 0);
	puts("web ok");
	return 0;
}
