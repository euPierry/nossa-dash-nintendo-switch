// Trocar o conteúdo de um save pelo de um backup. Sem sistema: testado no computador (testes/saves.c).
// Num save, nada vale até a confirmação (commit), e o diário dele é pequeno: confirma a cada pedaço.
#ifndef SAVES_COPIA_H
#define SAVES_COPIA_H
#include "../nossa-dash/arquivos_ops.h"

typedef bool (*SaveCommit)(void);
enum { SAVE_PART = 1024 * 1024 };

static bool save_put_file(const char *from, const char *to, SaveCommit commit)
{
	FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
	char *part = malloc(SAVE_PART);
	bool ok = in && out && part;
	for (size_t n; ok && (n = fread(part, 1, SAVE_PART, in)) > 0;) {
		ok = fwrite(part, 1, n, out) == n;
		// o save só confirma com o arquivo fechado
		const bool closed = fclose(out) == 0;
		out = NULL;
		ok = ok && closed && commit() && (out = fopen(to, "ab")) != NULL;
	}
	ok = ok && !ferror(in);
	if (in)
		fclose(in);
	if (out)
		ok = fclose(out) == 0 && ok;
	free(part);
	return ok && commit();
}

static bool save_put_tree(const char *from, const char *to, SaveCommit commit, int depth)
{
	DIR *d = depth > OPS_DEPTH ? NULL : opendir(from);
	bool ok = d != NULL;
	for (struct dirent *e; ok && (e = readdir(d)) != NULL;) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		char a[OPS_PATH], b[OPS_PATH];
		struct stat st;
		ok = ops_join(a, from, e->d_name) && ops_join(b, to, e->d_name) && stat(a, &st) == 0;
		if (!ok)
			break;
		if (S_ISDIR(st.st_mode))
			ok = mkdir(b, 0777) == 0 && commit() && save_put_tree(a, b, commit, depth + 1);
		else
			ok = save_put_file(a, b, commit);
	}
	if (d)
		closedir(d);
	return ok;
}

// Apaga o que está dentro de root, sem apagar root.
static bool save_empty(const char *root, SaveCommit commit)
{
	for (;;) {
		DIR *d = opendir(root);
		if (!d)
			return false;
		char child[OPS_PATH] = "";
		for (struct dirent *e; (e = readdir(d)) != NULL;)
			if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
				if (!ops_join(child, root, e->d_name))
					child[0] = 0;
				break;
			}
		closedir(d);
		if (!child[0])
			return true;
		if (!ops_remove(child, 0) || !commit())
			return false;
	}
}

static bool save_replace(const char *backup, const char *root, SaveCommit commit)
{
	struct stat st;
	if (stat(backup, &st) != 0 || !S_ISDIR(st.st_mode))
		return false;
	return save_empty(root, commit) && save_put_tree(backup, root, commit, 0);
}
#endif
