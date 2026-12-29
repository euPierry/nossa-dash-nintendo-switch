#include "package.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include "mbedtls/md5.h"
#include "mbedtls/sha256.h"
#include "system.h"
#include "update.h"
#include "work.h"
#include "xsdk/log.h"

#define DISK "hdd:\\"
#define NOTES "game:\\loja\\instalados"
#define TEMP "game:\\loja\\baixando.tmp"

enum { MAX_PATH_BYTES = 250, MAX_ENTRIES = 20000, MAX_LIST = 8 * 1024 * 1024, BLOCK = 256 * 1024, STACK_BYTES = 256 * 1024 };
#define MAX_PACKAGE (2000u * 1024 * 1024)
#define ROOM_LEFT 64e6

static volatile int state = PACKAGE_IDLE;
static volatile bool stop;
static bool left_over;
static volatile uint32_t done, total;
static char error_text[128];
static bool by_network; // o que falhou foi a internet: tentar de novo pode resolver
static Package job;

static int fail(const char *why)
{
	snprintf(error_text, sizeof error_text, "%s", why);
	xsdk_log_write("pacote: %s", why);
	return PACKAGE_FAILED;
}

static bool leaving(void) { return stop || work_closing(); }

// ---- arquivos ----

// Os nomes do pacote usam / e contam a partir da raiz do cartão.
static bool on_disk(char out[256], const char *name) { return snprintf(out, 256, DISK "%s", name) <= MAX_PATH_BYTES; }
static void note_path(char out[256], const char *id) { snprintf(out, 256, NOTES "\\%s.txt", id); }

static bool here(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0;
}

static char made[256]; // a última pasta criada nesta instalação: os arquivos vêm em grupos da mesma pasta

static void make_parents(const char *name)
{
	char folder[256], path[256];
	snprintf(folder, sizeof folder, "%s", name);
	char *end = strrchr(folder, '/');
	if (!end)
		return;
	*end = 0;
	if (!strcmp(folder, made))
		return;
	snprintf(made, sizeof made, "%s", folder);
	*end = '/';
	for (char *p = strchr(folder, '/'); p; p = strchr(p + 1, '/')) {
		*p = 0;
		if (on_disk(path, folder) && !here(path))
			mkdir(path, 0777);
		*p = '/';
	}
}

typedef struct {
	int file;
	uint8_t *data;
	size_t have;
	bool ok;
} Out;

static bool out_open(Out *o, const char *path)
{
	o->have = 0;
	o->data = malloc(BLOCK);
	o->file = o->data ? open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666) : -1;
	return o->ok = o->file >= 0;
}

static void out_flush(Out *o)
{
	for (size_t at = 0; o->ok && at < o->have;) {
		const ssize_t n = write(o->file, o->data + at, o->have - at);
		o->ok = n > 0;
		at += n > 0 ? (size_t)n : 0;
	}
	o->have = 0;
}

static bool out_put(Out *o, const uint8_t *from, size_t size)
{
	while (o->ok && size) {
		const size_t part = size < BLOCK - o->have ? size : BLOCK - o->have;
		memcpy(o->data + o->have, from, part);
		o->have += part;
		from += part;
		size -= part;
		if (o->have == BLOCK)
			out_flush(o);
	}
	return o->ok;
}

static bool out_close(Out *o)
{
	if (o->file >= 0) {
		out_flush(o);
		o->ok = close(o->file) == 0 && o->ok;
	}
	free(o->data);
	o->data = NULL;
	o->file = -1;
	return o->ok;
}

// ---- caderno: o que foi instalado ----

// "versao X", "pronto" quando terminou, e uma linha "arquivo nome" para cada coisa posta.
static char *read_note(const char *id)
{
	char path[256];
	note_path(path, id);
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	char *text = malloc(MAX_LIST + 1);
	const size_t n = text ? fread(text, 1, MAX_LIST, f) : 0;
	fclose(f);
	if (text)
		text[n] = 0;
	return text;
}

// A próxima linha do texto, sem o fim; NULL quando acaba. Muda o texto.
static char *next_line(char **at)
{
	char *line = *at;
	if (!line || !*line)
		return NULL;
	const size_t n = strcspn(line, "\r\n");
	*at = line + n + strspn(line + n, "\r\n");
	line[n] = 0;
	return line;
}

static const char *after(const char *line, const char *word)
{
	const size_t n = strlen(word);
	return !strncmp(line, word, n) && line[n] == ' ' ? line + n + 1 : NULL;
}

// Um nome que fica mesmo dentro do cartão e que ele aceita.
static bool good_name(const char *name)
{
	if (!*name || strlen(name) >= 240)
		return false;
	for (const char *part = name;;) {
		const size_t n = strcspn(part, "/");
		if (!n || part[n - 1] == '.' || part[n - 1] == ' ')
			return false;
		for (size_t i = 0; i < n; i++)
			if ((unsigned char)part[i] < 32 || strchr("\\:*?\"<>|", part[i]))
				return false;
		if (!part[n])
			return true;
		part += n + 1;
	}
}

// O que faz o console ligar, o menu da dash e a pasta dos jogos: nenhum programa da loja mexe aqui.
static bool forbidden(const char *name)
{
	static const char *const tops[] = { "atmosphere", "bootloader", "nossa-dash", "nintendo", "emummc", "sept", "bootloader.ini", "stratosphere" };
	const size_t n = strcspn(name, "/");
	for (size_t i = 0; i < sizeof tops / sizeof *tops; i++)
		if (n == strlen(tops[i]) && !strncasecmp(name, tops[i], n))
			return true;
	return !strncasecmp(name, "switch/nossa-dash", 17);
}

int package_look(const char *id, char *version, size_t size)
{
	if (size)
		version[0] = 0;
	char path[256], line[256];
	note_path(path, id);
	FILE *f = fopen(path, "rb");
	if (!f)
		return PACKAGE_NONE;
	bool ready = false;
	for (int i = 0; i < 2 && fgets(line, sizeof line, f); i++) {
		line[strcspn(line, "\r\n")] = 0;
		const char *v = after(line, "versao");
		if (v && size)
			snprintf(version, size, "%s", v);
		ready |= !strcmp(line, "pronto");
	}
	fclose(f);
	return ready ? PACKAGE_HERE : PACKAGE_BROKEN;
}

// Apaga as pastas do caminho que ficaram vazias, de baixo para cima; switch sempre fica. false se sobrou algo dentro.
static bool drop_empty(char *name)
{
	char path[256];
	for (char *slash; (slash = strrchr(name, '/')) != NULL;) {
		*slash = 0;
		if (!strcasecmp(name, "switch") || !on_disk(path, name))
			return true;
		DIR *dir = opendir(path);
		if (!dir)
			continue;
		bool empty = true;
		struct dirent *e;
		while (empty && (e = readdir(dir)) != NULL)
			empty = !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..");
		closedir(dir);
		if (!empty || rmdir(path) != 0)
			return false;
	}
	return true;
}

// Tira o que foi instalado e as pastas que ficarem vazias. left: sobrou algo da pessoa. false se algo não saiu.
static bool take_out(const char *id, bool *left)
{
	char path[256], name[256];
	bool ok = true;
	*left = false;
	char *text = read_note(id), *at = text, *line;
	if (!text)
		return false;
	while ((line = next_line(&at)) != NULL) {
		const char *file = after(line, "arquivo");
		if (file && good_name(file) && !forbidden(file) && on_disk(path, file) && remove(path) != 0 && errno != ENOENT)
			ok = false;
	}
	free(text);
	text = at = read_note(id);
	char last[256] = "";
	while ((line = next_line(&at)) != NULL) {
		const char *file = after(line, "arquivo");
		if (!file || !good_name(file))
			continue;
		snprintf(name, sizeof name, "%s", file);
		const size_t n = (size_t)(strrchr(name, '/') ? strrchr(name, '/') - name : 0);
		if (strlen(last) == n && !strncmp(last, name, n))
			continue;
		snprintf(last, sizeof last, "%.*s", (int)n, name);
		// a pasta com mais programas soltos, switch/, não conta como sobra
		*left |= !drop_empty(name);
	}
	free(text);
	note_path(path, id);
	// o caderno sai por último: se algo falhou, dá para tentar de novo
	if (ok)
		remove(path);
	xsdk_log_write("pacote: %s %s", id, ok ? "removido" : "nao saiu inteiro");
	return ok;
}

// ---- zip ----

typedef struct {
	char *name;
	uint32_t size, packed, crc, at;
	uint16_t method;
	bool keep; // "G" no pacote: configuração da pessoa, só entra se ainda não existir
} Entry;

typedef struct {
	int file;
	uint32_t bytes;
	uint8_t *list;
	char *names;
	Entry *entries, rules; // rules: o manifest.install
	int count;
	uint64_t open_size;
	bool system; // quer mexer em pasta proibida
} Zip;

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static bool read_at(const Zip *z, uint32_t at, void *to, size_t size)
{
	if (lseek(z->file, (off_t)at, SEEK_SET) != (off_t)at)
		return false;
	for (size_t have = 0; have < size;) {
		const ssize_t n = read(z->file, (uint8_t *)to + have, size - have);
		if (n <= 0)
			return false;
		have += (size_t)n;
	}
	return true;
}

static void zip_close(Zip *z)
{
	if (z->file >= 0)
		close(z->file);
	free(z->list);
	free(z->names);
	free(z->entries);
}

// Lê a lista do fim do zip e confere tudo antes de gravar qualquer coisa.
static bool zip_open(Zip *z, const char *path)
{
	*z = (Zip){ .file = open(path, O_RDONLY) };
	const off_t end = z->file < 0 ? -1 : lseek(z->file, 0, SEEK_END);
	if (end < 22 || end > 0x7FFFFFFF)
		return false;
	z->bytes = (uint32_t)end;
	enum { TAIL = 22 + 65535 };
	const uint32_t tail = z->bytes < TAIL ? z->bytes : TAIL;
	uint8_t *last = malloc(tail);
	if (!last || !read_at(z, z->bytes - tail, last, tail)) {
		free(last);
		return false;
	}
	int64_t mark = (int64_t)tail - 22;
	while (mark >= 0 && !(le32(last + mark) == 0x06054B50 && (uint32_t)mark + 22 + le16(last + mark + 20) <= tail))
		mark--;
	uint32_t count = 0, size = 0, at = 0;
	if (mark >= 0) {
		count = le16(last + mark + 10);
		size = le32(last + mark + 12);
		at = le32(last + mark + 16);
	}
	free(last);
	if (!count || count > MAX_ENTRIES || !size || size > MAX_LIST || at > z->bytes || size > z->bytes - at)
		return false;
	z->list = malloc(size);
	z->names = malloc(size + count);
	z->entries = calloc(count, sizeof *z->entries);
	if (!z->list || !z->names || !z->entries || !read_at(z, at, z->list, size))
		return false;
	char *text = z->names;
	for (uint32_t i = 0, p = 0; i < count; i++) {
		const uint8_t *h = z->list + p;
		if (size - p < 46 || le32(h) != 0x02014B50)
			return false;
		const uint32_t name = le16(h + 28), whole = 46 + name + le16(h + 30) + le16(h + 32);
		if (whole > size - p || !name)
			return false;
		Entry e = { .name = text, .method = le16(h + 10), .crc = le32(h + 16), .packed = le32(h + 20), .size = le32(h + 24), .at = le32(h + 42) };
		memcpy(text, h + 46, name);
		text[name] = 0;
		if (strlen(text) != name)
			return false;
		text += name + 1;
		p += whole;
		if (e.name[name - 1] == '/')
			continue;
		// senha, zip64 e outras compressões ficam de fora
		if (!good_name(e.name) || le16(h + 8) & 1 || e.size > 0x7FFFFFFF || e.at >= z->bytes || (e.method != 0 && e.method != 8) || (e.method == 0 && e.packed != e.size))
			return false;
		// na raiz só há o que é do próprio pacote, como o manifest.install, e textos soltos
		if (!strchr(e.name, '/')) {
			if (!strcmp(e.name, "manifest.install"))
				z->rules = e;
			continue;
		}
		z->system |= forbidden(e.name);
		z->open_size += e.size;
		z->entries[z->count++] = e;
	}
	return z->count > 0;
}

enum { OPEN_BAD, OPEN_NO_ROOM, OPEN_LEFT, OPEN_DONE };

// Para path, ou para a memória em to, que tem e->size bytes.
static int extract(const Zip *z, const Entry *e, const char *path, uint8_t *to)
{
	uint8_t head[30];
	if (!read_at(z, e->at, head, sizeof head) || le32(head) != 0x04034B50)
		return OPEN_BAD;
	const uint64_t from = (uint64_t)e->at + 30 + le16(head + 26) + le16(head + 28);
	if (from + e->packed > z->bytes)
		return OPEN_BAD;
	enum { PART = 128 * 1024 };
	uint8_t *in = malloc(PART), *fresh = malloc(PART);
	Out out = { .file = -1, .ok = true };
	z_stream s = { 0 };
	int result = OPEN_NO_ROOM;
	uint32_t left = e->packed, written = 0, at = (uint32_t)from;
	uLong crc = crc32(0, NULL, 0);
	const bool started = in && fresh && inflateInit2(&s, -MAX_WBITS) == Z_OK;
	bool finished = false;
	if (!started || (path && !out_open(&out, path)))
		goto end;
	while (!finished) {
		if (leaving()) {
			result = OPEN_LEFT;
			goto end;
		}
		if (!s.avail_in && left) {
			const uint32_t have = left < PART ? left : PART;
			if (!read_at(z, at, in, have)) {
				result = OPEN_BAD;
				goto end;
			}
			s.next_in = in;
			s.avail_in = have;
			at += have;
			left -= have;
		}
		const uint8_t *got = fresh;
		size_t n;
		if (e->method == 0) {
			got = in;
			n = s.avail_in;
			s.avail_in = 0;
			finished = !left;
		} else {
			s.next_out = fresh;
			s.avail_out = PART;
			const int r = inflate(&s, Z_NO_FLUSH);
			n = PART - s.avail_out;
			finished = r == Z_STREAM_END;
			if ((r != Z_OK && !finished) || (!finished && !n && !s.avail_in && !left)) {
				result = OPEN_BAD;
				goto end;
			}
		}
		// nunca mais do que o zip prometeu: o espaço foi conferido por esse número
		if (n > e->size - written) {
			result = OPEN_BAD;
			goto end;
		}
		crc = crc32(crc, got, (uInt)n);
		if (to)
			memcpy(to + written, got, n);
		else if (!out_put(&out, got, n))
			goto end;
		written += (uint32_t)n;
		if (path)
			done += (uint32_t)n;
	}
	result = written == e->size && crc == e->crc ? OPEN_DONE : OPEN_BAD;
end:
	if (path && !out_close(&out) && result == OPEN_DONE)
		result = OPEN_NO_ROOM;
	if (started)
		inflateEnd(&s);
	free(in);
	free(fresh);
	return result;
}

static int by_name(const void *a, const void *b) { return strcmp((*(Entry *const *)a)->name, (*(Entry *const *)b)->name); }

// As linhas "G: nome" do manifest.install: arquivos que não se trocam por cima.
static void read_rules(Zip *z)
{
	if (!z->rules.name || z->rules.size > MAX_LIST)
		return;
	char *text = malloc(z->rules.size + 1);
	Entry **sorted = malloc((size_t)z->count * sizeof *sorted);
	if (text && sorted && extract(z, &z->rules, NULL, (uint8_t *)text) == OPEN_DONE) {
		text[z->rules.size] = 0;
		for (int i = 0; i < z->count; i++)
			sorted[i] = &z->entries[i];
		qsort(sorted, (size_t)z->count, sizeof *sorted, by_name);
		char *at = text, *line;
		while ((line = next_line(&at)) != NULL) {
			if (line[0] != 'G' || line[1] != ':')
				continue;
			Entry key = { .name = line + 2 + strspn(line + 2, " /") }, *want = &key;
			Entry **found = bsearch(&want, sorted, (size_t)z->count, sizeof *sorted, by_name);
			if (found)
				(*found)->keep = true;
		}
	}
	free(sorted);
	free(text);
}

// ---- instalar ----

typedef struct {
	Out out;
	mbedtls_sha256_context sha;
	mbedtls_md5_context md5;
	bool begun, page; // page: veio uma página no lugar do arquivo
} Load;

static bool take_bytes(void *context, const uint8_t *from, size_t size)
{
	Load *l = context;
	if (!l->begun && size) {
		l->begun = true;
		l->page = from[0] != 'P';
	}
	mbedtls_sha256_update(&l->sha, from, size);
	mbedtls_md5_update(&l->md5, from, size);
	done += (uint32_t)size;
	return !l->page && out_put(&l->out, from, size);
}

static void hex(const uint8_t *hash, int n, char *text)
{
	for (int i = 0; i < n; i++)
		snprintf(text + i * 2, 3, "%02x", hash[i]);
}

static int download(void)
{
	Load l = { 0 };
	uint8_t hash[32];
	char sha[65], md5[33];
	uint32_t size = 0;
	const bool opened = out_open(&l.out, TEMP);
	mbedtls_sha256_init(&l.sha);
	mbedtls_sha256_starts(&l.sha, 0);
	mbedtls_md5_init(&l.md5);
	mbedtls_md5_starts(&l.md5);
	const int n = opened ? update_pull(job.url, MAX_PACKAGE, &size, take_bytes, &l, &stop) : 0;
	const bool wrote = l.out.ok;
	const bool saved = out_close(&l.out);
	mbedtls_sha256_finish(&l.sha, hash);
	hex(hash, 32, sha);
	mbedtls_md5_finish(&l.md5, hash);
	hex(hash, 16, md5);
	mbedtls_sha256_free(&l.sha);
	mbedtls_md5_free(&l.md5);
	if (leaving())
		return PACKAGE_CANCELLED;
	if (!opened || !wrote || (n >= 0 && !saved))
		return fail("Não consegui gravar no cartão. Veja se há espaço livre.");
	by_network = true;
	if (l.page)
		return fail("A loja de origem está ocupada. Tente de novo daqui a pouco.");
	if (n < 0)
		return fail(update_why(n));
	if (strcasecmp(md5, job.md5) || (job.sha256[0] && strcasecmp(sha, job.sha256))) {
		xsdk_log_write("pacote: %s veio com md5 %s, a lista diz %s", job.id, md5, job.md5);
		return fail("O arquivo chegou diferente do conferido. Nada foi instalado.");
	}
	by_network = false;
	return PACKAGE_READY;
}

static bool is_program(const char *name)
{
	const size_t n = strlen(name);
	return n > 4 && !strcasecmp(name + n - 4, ".nro");
}

static bool write_note(const Zip *z, bool ready)
{
	char path[256];
	note_path(path, job.id);
	FILE *f = fopen(path, "wb");
	if (!f)
		return false;
	fprintf(f, "versao %s\n%s\n", job.version, ready ? "pronto" : "instalando");
	for (int i = 0; i < z->count; i++)
		fprintf(f, "arquivo %s\n", z->entries[i].name);
	return fclose(f) == 0;
}

static int line_order(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

// O que a versão anterior pôs e a nova não tem mais.
static void drop_old(char *old, const Zip *z)
{
	char **names = malloc((size_t)z->count * sizeof *names), *at = old, *line, path[256];
	if (!names)
		return;
	for (int i = 0; i < z->count; i++)
		names[i] = z->entries[i].name;
	qsort(names, (size_t)z->count, sizeof *names, line_order);
	while ((line = next_line(&at)) != NULL) {
		char *file = (char *)after(line, "arquivo");
		if (file && good_name(file) && !forbidden(file) && !bsearch(&file, names, (size_t)z->count, sizeof *names, line_order) && on_disk(path, file))
			remove(path);
	}
	free(names);
}

static bool noted(const char *old, const char *name)
{
	if (!old)
		return false;
	char line[280];
	const int n = snprintf(line, sizeof line, "\narquivo %s\n", name);
	return n < (int)sizeof line && strstr(old, line);
}

static int install(void)
{
	Zip z;
	char path[256], *old = NULL;
	int result = PACKAGE_FAILED;
	if (!zip_open(&z, TEMP)) {
		fail("Não consegui abrir este pacote. Nada foi instalado.");
		goto end;
	}
	if (z.system) {
		fail("Este programa mexe no sistema do desbloqueio. A loja não instala.");
		goto end;
	}
	bool program = false;
	for (int i = 0; i < z.count; i++)
		program |= !strcasecmp(z.entries[i].name, job.program);
	if (!program) {
		fail("O pacote veio sem o programa. Nada foi instalado.");
		goto end;
	}
	float free_gb, total_gb;
	if (system_space(DISK, &free_gb, &total_gb) && free_gb * 1e9 < (double)z.open_size + ROOM_LEFT) {
		fail("Falta espaço no cartão para abrir este pacote.");
		goto end;
	}
	read_rules(&z);
	total = z.open_size ? (uint32_t)(z.open_size > UINT32_MAX ? UINT32_MAX : z.open_size) : 1;
	done = 0;
	__sync_synchronize();
	state = PACKAGE_OPENING;
	made[0] = 0;
	old = read_note(job.id);
	int kept = 0;
	for (int i = 0; i < z.count; i++) {
		Entry *e = &z.entries[i];
		if (e->keep && on_disk(path, e->name) && here(path)) {
			// o arquivo da pessoa fica como está; se não foi a loja que pôs, também não sai quando remover
			if (!noted(old, e->name))
				continue;
			e->at = UINT32_MAX;
		}
		z.entries[kept++] = *e;
	}
	z.count = kept;
	// o caderno vem antes dos arquivos: se a luz cair no meio, dá para saber o que tirar
	bool wrote = write_note(&z, false);
	int opened = OPEN_DONE;
	// os programas por último: enquanto faltarem, a dash não põe na lista
	for (int pass = 0; pass < 2 && wrote && opened == OPEN_DONE; pass++)
		for (int i = 0; i < z.count && opened == OPEN_DONE; i++) {
			const Entry *e = &z.entries[i];
			if (e->at == UINT32_MAX || is_program(e->name) != (pass == 1))
				continue;
			make_parents(e->name);
			opened = on_disk(path, e->name) ? extract(&z, e, path, NULL) : OPEN_BAD;
		}
	if (wrote && opened == OPEN_DONE)
		wrote = write_note(&z, true);
	if (wrote && opened == OPEN_DONE) {
		if (old)
			drop_old(old, &z);
		result = PACKAGE_READY;
		goto end;
	}
	// ao sair da dash não há tempo de limpar: fica anotado como instalação pela metade
	if (!old && !work_closing())
		take_out(job.id, &(bool){ false });
	if (opened == OPEN_LEFT)
		result = PACKAGE_CANCELLED;
	else
		fail(opened == OPEN_BAD ? "O pacote tem um defeito. Tente baixar de novo." : "Não consegui gravar no cartão. Veja se há espaço livre.");
end:
	free(old);
	zip_close(&z);
	return result;
}

static int run(void)
{
	mkdir("game:\\loja", 0777);
	mkdir(NOTES, 0777);
	remove(TEMP);
	float free_gb, total_gb;
	if (!system_space(DISK, &free_gb, &total_gb))
		return fail("Não achei o cartão SD.");
	if (free_gb * 1e9 < (double)job.size + (double)job.open_size + ROOM_LEFT)
		return fail("Falta espaço livre no cartão para este item.");
	int result = download();
	if (result == PACKAGE_READY)
		result = install();
	remove(TEMP);
	return result;
}

static void *work(void *removing)
{
	WORK_SCOPE(ok);
	int result = PACKAGE_IDLE;
	if (ok && removing)
		result = take_out(job.id, &left_over) ? PACKAGE_REMOVED : fail("Alguns arquivos não saíram. Tente de novo.");
	else if (ok)
		result = run();
	xsdk_log_write("pacote: %s terminou em %d", job.id, result);
	__sync_synchronize();
	state = result;
	return NULL;
}

static void start(bool removing)
{
	by_network = false;
	done = 0;
	total = job.size ? (uint32_t)job.size : 1;
	stop = false;
	state = removing ? PACKAGE_REMOVING : PACKAGE_LOADING;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, STACK_BYTES);
	pthread_t thread;
	if (pthread_create(&thread, &attr, work, removing ? (void *)1 : NULL) == 0)
		pthread_detach(thread);
	else
		state = fail("Faltou memória. Reinicie o Switch e tente de novo.");
	pthread_attr_destroy(&attr);
}

bool package_install(const Package *package)
{
	if (package_busy())
		return false;
	job = *package;
	start(false);
	return true;
}

bool package_remove(const char *id)
{
	if (package_busy())
		return false;
	job = (Package){ 0 };
	snprintf(job.id, sizeof job.id, "%s", id);
	start(true);
	return true;
}

bool package_left_over(void) { return left_over; }

void package_cancel(void) { stop = true; }
int package_state(void) { return state; }
bool package_busy(void) { return state == PACKAGE_LOADING || state == PACKAGE_OPENING || state == PACKAGE_REMOVING; }
const char *package_error(void) { return error_text; }
bool package_try_again(void) { return state == PACKAGE_FAILED && by_network; }

float package_progress(void)
{
	float part = total ? (float)done / (float)total : 0;
	part = part > 1 ? 1 : part; // o tamanho da lista é arredondado
	// baixar é quase todo o tempo; abrir fica com o fim da barra
	return state == PACKAGE_LOADING ? part * 0.85f : state == PACKAGE_OPENING ? 0.85f + part * 0.15f : state == PACKAGE_READY ? 1 : 0;
}

void package_seen(void)
{
	if (!package_busy())
		state = PACKAGE_IDLE;
}
