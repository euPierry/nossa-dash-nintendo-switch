// Memória toda para um .nro: o mesmo recurso do "segurar R" do Atmosphère, ligado só durante uma abertura.
// A dash põe no override_config.ini um jogo instalado para abrir o carregador de homebrew (switch/hbl) no lugar dele,
// e tira logo depois. O Atmosphère relê esse arquivo a cada programa que abre. O jogo e o que foi salvo não são tocados.
#include "caminho.h"
#include "porte.h"
#include "sistema_switch.h"
#include "../nossa-dash/system.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <switch.h>

#define INI "hdd:\\atmosphere\\config\\override_config.ini"
#define MARK "; --- nossa-dash ---"
#define OURS "nossa-dash/hbl.nsp"
#define LOADER "game:\\hbl.nsp"

static const u8 loader[] = {
#embed "hbl.nsp"
};

static char text[0x8000];

// O que é da pessoa: o arquivo sem o nosso pedaço, que fica sempre no fim.
static void read_base(void)
{
	FILE *f = fopen(INI, "rb");
	size_t n = f ? fread(text, 1, sizeof text - 512, f) : 0;
	if (f)
		fclose(f);
	text[n] = 0;
	char *mark = strstr(text, MARK);
	if (mark)
		*mark = 0;
	n = strlen(text);
	while (n && (text[n - 1] == '\n' || text[n - 1] == '\r'))
		text[--n] = 0;
}

static bool has_key(const char *key)
{
	const size_t len = strlen(key);
	for (const char *line = text; line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
		const char *c = line + strspn(line, " \t");
		if (!strncasecmp(c, key, len) && strchr(" \t=:", c[len]))
			return true;
	}
	return false;
}

static bool write_ini(const char *ours)
{
	mkdir("hdd:\\atmosphere\\config", 0777);
	FILE *f = fopen(INI, "wb");
	bool ok = f && fprintf(f, "%s%s" MARK "\n[hbl_config]\n%s", text, text[0] ? "\n" : "", ours) > 0;
	return f && fclose(f) == 0 && ok;
}

// O carregador do sistema guarda o último valor lido até reiniciar, então desfazer é escrever o valor neutro.
void cheio_desfaz(void)
{
	read_base();
	char neutral[96];
	snprintf(neutral, sizeof neutral, "%s%s", has_key("program_id_7") ? "" : "program_id_7=0000000000000000\n",
		has_key("path") ? "" : "path=atmosphere/hbl.nsp\n");
	if (!write_ini(neutral))
		xsdk_log_write("casa: nao consegui desfazer o override_config.ini");
}

// Se uma queda deixou o nosso desvio ligado, o jogo escolhido abriria o homebrew: tira na partida.
void cheio_limpa(void)
{
	FILE *f = fopen(INI, "rb");
	const size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
	if (f)
		fclose(f);
	text[n] = 0;
	if (strstr(text, OURS))
		cheio_desfaz();
}

static bool same_loader(void)
{
	static u8 part[4096];
	FILE *f = fopen(LOADER, "rb");
	size_t at = 0, n;
	while (f && (n = fread(part, 1, sizeof part, f)) > 0 && at + n <= sizeof loader && !memcmp(part, loader + at, n))
		at += n;
	const bool same = f && at == sizeof loader && fgetc(f) == EOF;
	if (f)
		fclose(f);
	return same;
}

bool cheio_prepara(u64 host)
{
	if (!same_loader()) {
		FILE *f = fopen(LOADER, "wb");
		bool ok = f && fwrite(loader, 1, sizeof loader, f) == sizeof loader;
		if (!(f && fclose(f) == 0 && ok))
			return false;
	}
	read_base();
	char ours[160];
	snprintf(ours, sizeof ours, "program_id_7=%016llX\noverride_key_7=!R\npath=" OURS "\n", (unsigned long long)host);
	return write_ini(ours);
}
