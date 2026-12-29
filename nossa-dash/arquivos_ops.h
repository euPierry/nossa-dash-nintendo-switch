// Copiar, mover e apagar, com caminhos da dash ("hdd:\pasta\arquivo"). Sem tela: testado no computador.
#ifndef ARQUIVOS_OPS_H
#define ARQUIVOS_OPS_H
#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

enum { OPS_PATH = 512, OPS_DEPTH = 16 };
static volatile bool ops_cancel; // a dash vai sair

#ifdef NOSSA_SWITCH
// instala_switch.c: no FAT32, um arquivo de 4 GB ou mais precisa ser criado dividido
bool porte_arquivo_grande(const char *path, long long size);
#endif

static bool ops_join(char *out, const char *dir, const char *name)
{
	const size_t n = strlen(dir);
	return snprintf(out, OPS_PATH, "%s%s%s", dir, n && dir[n - 1] == '\\' ? "" : "\\", name) < OPS_PATH;
}

// inside é o próprio path ou algo dentro dele? (o cartão não diferencia maiúsculas)
static bool ops_inside(const char *inside, const char *path)
{
	const size_t n = strlen(path);
	return !strncasecmp(inside, path, n) && (!inside[n] || inside[n] == '\\');
}

// As pastas do desbloqueio e da dash, na raiz do cartão, não se apagam nem se movem por aqui.
static bool ops_protected(const char *path)
{
	static const char *const keep[] = { "hdd:\\atmosphere", "hdd:\\bootloader", "game:", "hdd:\\nossa-dash", "hdd:\\emuMMC" };
	for (size_t i = 0; i < sizeof keep / sizeof keep[0]; i++) {
		const size_t n = strlen(keep[i]);
		if (!strncasecmp(path, keep[i], n) && (!path[n] || (path[n] == '\\' && !path[n + 1])))
			return true;
	}
	const char *slash = strchr(path, '\\');
	return !slash || !slash[1]; // uma unidade inteira
}

static bool ops_remove(const char *path, int depth)
{
	struct stat st;
	if (ops_cancel || depth > OPS_DEPTH || stat(path, &st) != 0)
		return false;
	if (!S_ISDIR(st.st_mode))
		return remove(path) == 0;
	// apagar enquanto lê pula entradas: um nome por vez
	for (;;) {
		DIR *d = opendir(path);
		if (!d)
			return false;
		char child[OPS_PATH] = "";
		for (struct dirent *e; (e = readdir(d)) != NULL;)
			if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
				if (!ops_join(child, path, e->d_name))
					child[0] = 0;
				break;
			}
		closedir(d);
		if (!child[0])
			break;
		if (!ops_remove(child, depth + 1))
			return false;
	}
	return rmdir(path) == 0;
}

static bool ops_copy_file(const char *from, const char *to, long long size)
{
	enum { PART = 512 * 1024 };
	const char *mode = "wb";
#ifdef NOSSA_SWITCH
	if (size >= 0xFFFF0000ll && porte_arquivo_grande(to, size))
		mode = "r+b";
#else
	(void)size;
#endif
	FILE *in = fopen(from, "rb"), *out = in ? fopen(to, mode) : NULL;
	char *part = malloc(PART);
	bool ok = in && out && part;
	for (size_t n; ok && (n = fread(part, 1, PART, in)) > 0;)
		ok = !ops_cancel && fwrite(part, 1, n, out) == n;
	ok = ok && !ferror(in);
	if (in)
		fclose(in);
	if (out)
		ok = fclose(out) == 0 && ok;
	free(part);
	return ok;
}

static bool ops_copy_tree(const char *from, const char *to, int depth)
{
	struct stat st;
	if (ops_cancel || depth > OPS_DEPTH || stat(from, &st) != 0)
		return false;
	if (!S_ISDIR(st.st_mode))
		return ops_copy_file(from, to, (long long)st.st_size);
	if (mkdir(to, 0777) != 0)
		return false;
	DIR *d = opendir(from);
	bool ok = d != NULL;
	for (struct dirent *e; ok && (e = readdir(d)) != NULL;) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		char a[OPS_PATH], b[OPS_PATH];
		ok = ops_join(a, from, e->d_name) && ops_join(b, to, e->d_name) && ops_copy_tree(a, b, depth + 1);
	}
	if (d)
		closedir(d);
	return ok;
}

// Cola dentro de folder o que está em from. Nunca passa por cima do que já existe. "" ou por que não deu.
static const char *ops_paste(const char *from, const char *folder, bool move)
{
	char base[OPS_PATH], to[OPS_PATH];
	snprintf(base, sizeof base, "%s", from);
	const char *name = strrchr(base, '\\');
	struct stat st;
	if (!name || !name[1] || stat(from, &st) != 0)
		return "O que foi copiado não existe mais";
	if (!ops_join(to, folder, name + 1))
		return "O caminho ficou longo demais";
	if (ops_inside(to, from))
		return "Não dá para colar uma pasta dentro dela mesma";
	if (stat(to, &st) == 0)
		return "Já existe um item com este nome aqui";
	if (move) {
		if (ops_protected(from))
			return "Esta pasta é do desbloqueio ou da dash";
		if (rename(from, to) == 0)
			return "";
	}
	if (!ops_copy_tree(from, to, 0)) {
		ops_remove(to, 0); // não deixa pela metade
		return "Não consegui copiar. Veja o espaço no cartão";
	}
	if (move && !ops_remove(from, 0))
		return "Copiei, mas não consegui apagar o original";
	return "";
}
#endif
