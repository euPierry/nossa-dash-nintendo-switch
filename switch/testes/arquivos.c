// Testa copiar, mover e apagar no computador, com os caminhos da dash. Roda: switch/testes/arquivos.sh
#include <assert.h>
#include <stdlib.h>
#include "arquivos_ops.h"

const char *const porte_raiz = "."; // o "cartão" é a pasta atual

static void put(const char *p, const char *s) { FILE *f = fopen(p, "w"); assert(f); fputs(s, f); fclose(f); }
static bool has(const char *p) { struct stat st; return !stat(p, &st); }

int main(void)
{
	assert(ops_protected("hdd:\\atmosphere") && ops_protected("hdd:\\atmosphere\\") && ops_protected("hdd:\\Bootloader") && ops_protected("hdd:\\"));
	assert(!ops_protected("hdd:\\switch") && !ops_protected("hdd:\\atmosphere\\contents"));
	assert(!mkdir("hdd:\\a", 0777) && !mkdir("hdd:\\a\\sub", 0777) && !mkdir("hdd:\\b", 0777));
	put("hdd:\\a\\um.txt", "1");
	put("hdd:\\a\\sub\\dois.txt", "2");
	assert(!*ops_paste("hdd:\\a", "hdd:\\b\\", false) && has("hdd:\\b\\a\\sub\\dois.txt") && has("hdd:\\a\\um.txt"));
	assert(*ops_paste("hdd:\\a", "hdd:\\b\\", false));       // já existe: não passa por cima
	assert(*ops_paste("hdd:\\a", "hdd:\\a\\sub\\", false));  // dentro dela mesma
	assert(!*ops_paste("hdd:\\a\\um.txt", "hdd:\\", false) && has("hdd:\\um.txt"));
	assert(ops_remove("hdd:\\a", 0) && !has("hdd:\\a"));
	assert(!*ops_paste("hdd:\\b\\a", "hdd:\\", true) && has("hdd:\\a\\sub\\dois.txt") && !has("hdd:\\b\\a"));
	assert(ops_remove("hdd:\\a", 0) && ops_remove("hdd:\\b", 0) && ops_remove("hdd:\\um.txt", 0));
	puts("ok");
	return 0;
}
