#include "ports.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "package.h"
#include "system.h"
#include "update.h"
#include "work.h"
#include "xsdk/log.h"

#define PLACE "https://switch.cdn.fortheusers.org/"
#define SAVED "game:\\loja\\lista.json"
#define ARTS "game:\\loja\\icones"
#define DISK "hdd:\\"

enum { MAX_TEXT = 8 * 1024 * 1024, MAX_ART = 2 * 1024 * 1024, STACK_BYTES = 256 * 1024, TOP = 36 };

// As frases do catálogo são em inglês: estas são as dos mais baixados, uma por linha, "id|frase".
static const char phrases[] = {
#embed "frases.txt"
	, 0
};

typedef struct {
	Port ports[PORTS_MAX];
	int count;
} List;

// now: o que a tela usa, trocado só na thread dela. next: o que a outra thread montou, enquanto swap estiver ligado.
static List now, *next;
static volatile bool swap, watched, look_wanted, looked, failed;
static volatile uint8_t states[PORTS_MAX], arts[PORTS_MAX], old[PORTS_MAX], by_hand[PORTS_MAX];
static volatile uint8_t wants[PORTS_MAX]; // o ícone que a tela pediu e não tinha: só esses são baixados
static volatile float disk_free = -1, disk_total;
static char working[40]; // id do que está baixando
static int working_tries;

// A fila guarda o id, porque a lista pode mudar de ordem enquanto ela anda. Só a thread da tela mexe nela.
typedef struct {
	char id[40];
	bool leaving; // é para remover
	int tries;    // quantas vezes já falhou pela internet
} Waiting;
static Waiting queue[PORTS_MAX];
static int queue_count, queue_pause;
enum { TRIES = 3, RETRY_FRAMES = 600 };

// ---- a lista ----

// Ficam de fora os que trocam o que liga o console ou o menu, que aqui é a própria dash, e os que são só teste.
static bool unwanted(const char *id)
{
	static const char *const ids[] = { "hbmenu", "uLaunch", "DC-uLaunch_Updater", "Hekate", "HekateBrew", "EmuMmcConfig", "emummc-toggler", "emummc-toggle",
		"EmuNand-Swapper", "prodinfoenabler", "CustomBootScreen", "KipSelect", "NXDucoMiner", "test-pkg", "game-example", "Homebrew_SD_Setup" };
	for (size_t i = 0; i < sizeof ids / sizeof *ids; i++)
		if (!strcasecmp(id, ids[i]))
			return true;
	return false;
}

static bool good_id(const char *s)
{
	return s[0] && strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == strlen(s);
}

// A lista vem da internet: só entra o que é um programa solto na pasta switch.
static bool good(const Port *p, const char *category)
{
	const size_t n = strlen(p->program);
	return good_id(p->id) && !unwanted(p->id) && p->name[0] && !strncmp(p->program, "switch/", 7) && n > 11 && n < sizeof p->program - 1 &&
		!strcasecmp(p->program + n - 4, ".nro") && !strstr(p->program, "..") && !strpbrk(p->program, "\\:") && strlen(p->md5) == 32 && p->size &&
		strcmp(category, "advanced") && strcmp(category, "n/a") && strcmp(category, "theme");
}

// Um texto entre aspas, já sem os escapes; at fica depois dele. NULL se não é um texto. Muda o original.
static char *json_text(char **at)
{
	char *p = *at;
	if (*p != '"')
		return NULL;
	char *start = ++p, *out = start;
	for (; *p && *p != '"'; p++) {
		if (*p != '\\') {
			*out++ = *p;
			continue;
		}
		if (!*++p)
			return NULL;
		if (*p == 'u') {
			unsigned c = 0;
			int used = 0;
			if (sscanf(p + 1, "%4x%n", &c, &used) != 1 || used != 4)
				return NULL;
			p += 4;
			// fora do plano básico, como emojis, não há letra na dash
			if (c >= 0xD800 && c < 0xE000)
				continue;
			if (c < 0x80) {
				*out++ = c < 32 ? ' ' : (char)c;
			} else if (c < 0x800) {
				*out++ = (char)(0xC0 | c >> 6);
				*out++ = (char)(0x80 | (c & 63));
			} else {
				*out++ = (char)(0xE0 | c >> 12);
				*out++ = (char)(0x80 | (c >> 6 & 63));
				*out++ = (char)(0x80 | (c & 63));
			}
		} else {
			*out++ = *p == 'n' || *p == 'r' || *p == 't' || *p == 'b' || *p == 'f' ? ' ' : *p;
		}
	}
	if (*p != '"')
		return NULL;
	*out = 0;
	*at = p + 1;
	return start;
}

static char *space(char *p) { return p + strspn(p, " \t\r\n"); }

// Cabe em size sem partir uma letra ao meio.
static void put(char *out, size_t size, const char *text)
{
	while (*text == ' ')
		text++;
	size_t n = strlen(text);
	if (n >= size) {
		n = size - 1;
		while (n && ((unsigned char)text[n] & 0xC0) == 0x80)
			n--;
	}
	memcpy(out, text, n);
	while (n && out[n - 1] == ' ')
		n--;
	out[n] = 0;
	for (char *c = out; *c; c++)
		if ((unsigned char)*c < 32)
			*c = ' ';
}

static void translate(Port *p)
{
	const size_t n = strlen(p->id);
	for (const char *line = phrases; *line; line += strcspn(line, "\n"), line += *line == '\n')
		if (!strncmp(line, p->id, n) && line[n] == '|') {
			snprintf(p->phrase, sizeof p->phrase, "%.*s", (int)strcspn(line + n + 1, "\r\n"), line + n + 1);
			return;
		}
}

static int by_downloads(const void *a, const void *b)
{
	const uint32_t x = ((const Port *)a)->downloads, y = ((const Port *)b)->downloads;
	return x < y ? 1 : x > y ? -1 : strcasecmp(((const Port *)a)->name, ((const Port *)b)->name);
}

// "15/12/2026" vira 202612
static int month_of(const char *date)
{
	int d = 0, m = 0, y = 0;
	return sscanf(date, "%d/%d/%d", &d, &m, &y) == 3 ? y * 100 + m : 0;
}

// Lê {"packages":[{...},...]}. Muda o texto.
static bool parse(char *text, List *l)
{
	memset(l, 0, sizeof *l);
	char *at = strstr(text, "\"packages\"");
	at = at ? strchr(at, '[') : NULL;
	if (!at)
		return false;
	at++;
	for (;;) {
		at = space(at);
		if (*at == ',')
			at = space(at + 1);
		if (*at != '{')
			break;
		at++;
		Port p = { 0 };
		char category[16] = "";
		for (;;) {
			at = space(at);
			if (*at == ',')
				at = space(at + 1);
			if (*at == '}') {
				at++;
				break;
			}
			const char *key = json_text(&at);
			at = space(at);
			if (!key || *at != ':')
				return false;
			at = space(at + 1);
			if (*at == '"') {
				const char *value = json_text(&at);
				if (!value)
					return false;
				const struct {
					const char *key;
					char *to;
					size_t room;
				} texts[] = { { "name", p.id, sizeof p.id }, { "title", p.name, sizeof p.name }, { "description", p.phrase, sizeof p.phrase },
					{ "author", p.author, sizeof p.author }, { "license", p.licence, sizeof p.licence }, { "version", p.version, sizeof p.version },
					{ "updated", p.updated, sizeof p.updated }, { "md5", p.md5, sizeof p.md5 }, { "sha256", p.sha256, sizeof p.sha256 },
					{ "category", category, sizeof category }, { "binary", p.program, sizeof p.program } };
				for (size_t i = 0; i < sizeof texts / sizeof *texts; i++)
					if (!strcmp(key, texts[i].key))
						put(texts[i].to, texts[i].room, texts[i].to == p.program ? value + strspn(value, "/") : value);
			} else if (*at == '[' || *at == '{') {
				return false; // o catálogo não tem nada assim
			} else {
				const uint32_t number = (uint32_t)strtoul(at, NULL, 10);
				at += strcspn(at, ",}");
				if (!strcmp(key, "filesize"))
					p.size = number;
				else if (!strcmp(key, "extracted"))
					p.open_size = number;
				else if (!strcmp(key, "app_dls"))
					p.downloads = number;
			}
		}
		if (strlen(p.sha256) != 64)
			p.sha256[0] = 0;
		if (!p.licence[0] || !strcasecmp(p.licence, "n/a") || !strncasecmp(p.licence, "none", 4) || !strcmp(p.licence, "."))
			snprintf(p.licence, sizeof p.licence, "Não informada");
		p.kind = !strcmp(category, "emu") ? PORT_EMULATOR : !strcmp(category, "game") ? PORT_GAME : PORT_APP;
		if (good(&p, category) && l->count < PORTS_MAX) {
			translate(&p);
			l->ports[l->count++] = p;
		}
	}
	qsort(l->ports, (size_t)l->count, sizeof *l->ports, by_downloads);
	int newest = 0, seen[3] = { 0 };
	for (int i = 0; i < l->count; i++)
		newest = month_of(l->ports[i].updated) > newest ? month_of(l->ports[i].updated) : newest;
	for (int i = 0; i < l->count; i++) {
		Port *p = &l->ports[i];
		p->group = seen[p->kind]++ < TOP ? "Mais baixados" : month_of(p->updated) >= newest - 100 ? "Atualizados" : "Outros";
	}
	return l->count > 0;
}

static char *read_text(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *text = n > 0 && n <= MAX_TEXT ? malloc((size_t)n + 1) : NULL;
	if (text)
		text[fread(text, 1, (size_t)n, f)] = 0;
	fclose(f);
	return text;
}

static bool save_file(const char *path, const void *data, size_t size)
{
	char part[160];
	snprintf(part, sizeof part, "%s.novo", path);
	FILE *f = fopen(part, "wb");
	bool ok = f && fwrite(data, 1, size, f) == size;
	ok = f && fclose(f) == 0 && ok;
	// o nome certo só aparece com o arquivo inteiro
	ok = ok && rename(part, path) == 0;
	if (!ok)
		remove(part);
	return ok;
}

static bool load_saved(List *to)
{
	char *text = read_text(SAVED);
	const bool ok = text && parse(text, to);
	free(text);
	return ok;
}

static bool fetch_list(void)
{
	char *text = malloc(MAX_TEXT + 1);
	const int n = text ? update_get(PLACE "repo.json", (uint8_t *)text, MAX_TEXT) : -1;
	List *fresh = n > 0 ? malloc(sizeof *fresh) : NULL;
	char *copy = fresh ? malloc((size_t)n + 1) : NULL;
	bool ok = false;
	if (copy) {
		text[n] = 0;
		memcpy(copy, text, (size_t)n + 1);
		if (parse(copy, fresh)) {
			save_file(SAVED, text, (size_t)n);
			xsdk_log_write("loja: %d itens na lista", fresh->count);
			next = fresh;
			fresh = NULL;
			ok = true;
			__sync_synchronize();
			swap = true;
		}
	}
	free(fresh);
	free(copy);
	free(text);
	if (!ok)
		xsdk_log_write("loja: a lista nao veio, fica a de antes");
	return ok;
}

// ---- ícones ----

static bool here(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0;
}

static void art_path(const Port *p, char *out, size_t size) { snprintf(out, size, ARTS "\\%s\\cover.jpg", p->id); }

static uint8_t look_art(const Port *p)
{
	char path[96];
	art_path(p, path, sizeof path);
	return here(path);
}

static bool fetch_art(const Port *p)
{
	char address[128], path[96];
	mkdir(ARTS, 0777);
	snprintf(path, sizeof path, ARTS "\\%s", p->id);
	mkdir(path, 0777);
	art_path(p, path, sizeof path);
	snprintf(address, sizeof address, PLACE "packages/%s/icon.png", p->id);
	uint8_t *data = malloc(MAX_ART);
	const int n = data ? update_get(address, data, MAX_ART) : -1;
	// uma página de aviso no lugar da imagem não serve
	const bool ok = n > 8 && (!memcmp(data, "\x89PNG", 4) || !memcmp(data, "\xFF\xD8", 2)) && save_file(path, data, (size_t)n);
	free(data);
	return ok;
}

// ---- o que está no console ----

static void look_at(int i)
{
	const Port *p = &now.ports[i];
	char path[256], version[32];
	const int installed = package_look(p->id, version, sizeof version);
	snprintf(path, sizeof path, DISK "%s", p->program);
	const bool program = here(path);
	states[i] = installed == PACKAGE_BROKEN ? PORT_BROKEN : program ? PORT_DONE : PORT_NEW;
	old[i] = installed == PACKAGE_HERE && program && strcmp(version, p->version) != 0;
	by_hand[i] = installed == PACKAGE_NONE && program;
}

static void look_space(void)
{
	float free_gb, total_gb;
	if (system_space(DISK, &free_gb, &total_gb)) {
		disk_total = total_gb;
		disk_free = free_gb;
	}
}

static void look(void)
{
	// o que acabou de instalar ou sair vem primeiro: a tela está esperando por ele
	const int first = port_working();
	if (first >= 0)
		look_at(first);
	for (int i = 0; i < now.count && !work_closing() && !swap; i++) {
		look_at(i);
		if (!arts[i])
			arts[i] = look_art(&now.ports[i]);
	}
	look_space();
	__sync_synchronize();
	looked = true;
}

// O próximo ícone pedido pela tela, na ordem da lista.
static int next_art(const uint8_t tried[PORTS_MAX])
{
	for (int i = 0; i < now.count; i++)
		if (wants[i] && !arts[i] && !tried[i])
			return i;
	return -1;
}

// Uma thread só, que dorme enquanto a loja está fechada. now não muda enquanto ela trabalha: a troca espera swap,
// e com swap ligado ela não mexe em nada.
static void *work(void *unused)
{
	(void)unused;
	bool loaded = false, listed = false, was = false;
	uint8_t tried[PORTS_MAX] = { 0 };
	mkdir("game:\\loja", 0777);
	int turn = 0;
	for (;;) {
		nanosleep(&(struct timespec){ .tv_nsec = 100000000 }, NULL);
		const bool seen = watched;
		if (seen && !was) {
			memset(tried, 0, sizeof tried); // abriu a loja de novo: tenta outra vez o que não veio
			listed = listed && !failed;
		}
		if (seen != was)
			turn = 0;
		was = seen;
		if (swap || (loaded && !seen && !look_wanted && next_art(tried) < 0))
			continue;
		WORK_SCOPE(ok);
		if (!ok)
			continue;
		if (!loaded) {
			loaded = true;
			List *kept = malloc(sizeof *kept);
			if (kept && load_saved(kept)) {
				next = kept;
				__sync_synchronize();
				swap = true;
			} else
				free(kept);
			continue;
		}
		if (look_wanted || !looked) {
			look_wanted = false;
			look();
			continue;
		}
		// a pessoa pode estar mexendo no cartão pelo FTP agora mesmo: olha uns poucos por vez, sem parar
		for (int k = 0; k < 6 && seen && now.count; k++, turn++)
			look_at(turn % now.count);
		if (seen && turn % 120 < 6)
			look_space();
		if (!listed && seen) {
			// uma vez por vez que a dash abre
			listed = true;
			failed = !fetch_list();
			memset(tried, 0, sizeof tried);
			continue;
		}
		const int i = next_art(tried);
		if (i >= 0) {
			tried[i] = 1;
			if (fetch_art(&now.ports[i]))
				arts[i] = 1;
		}
		// só o que estiver na tela agora volta a pedir
		memset((void *)wants, 0, sizeof wants);
	}
	return NULL;
}

// ---- para a tela ----

void ports_start(void)
{
	static bool started;
	if (started)
		return;
	started = look_wanted = true;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, STACK_BYTES);
	pthread_t thread;
	if (pthread_create(&thread, &attr, work, NULL) == 0)
		pthread_detach(thread);
	pthread_attr_destroy(&attr);
}

static void next_in_queue(void);

bool ports_frame(bool seen)
{
	watched = seen;
	if (seen)
		ports_start();
	if (!swap || package_busy()) {
		next_in_queue();
		return false;
	}
	now = *next;
	free(next);
	next = NULL;
	memset((void *)states, 0, sizeof states);
	memset((void *)arts, 0, sizeof arts);
	memset((void *)old, 0, sizeof old);
	memset((void *)wants, 0, sizeof wants);
	memset((void *)by_hand, 0, sizeof by_hand);
	look_wanted = true;
	__sync_synchronize();
	swap = false;
	return true;
}

void ports_look(void) { look_wanted = true; }
bool ports_looked(void) { return looked; }
bool ports_failed(void) { return failed; }
int ports_count(void) { return now.count; }
const Port *port_at(int i) { return &now.ports[i]; }
int port_state(int i) { return states[i]; }
bool port_old(int i) { return old[i]; }
bool port_by_hand(int i) { return by_hand[i]; }

bool port_has_art(int i)
{
	if (!arts[i])
		wants[i] = 1;
	return arts[i];
}

void port_art(int i, char *out, size_t size) { art_path(&now.ports[i], out, size); }

void port_program(int i, char *out, size_t size)
{
	snprintf(out, size, DISK "%s", now.ports[i].program);
	for (char *c = out; *c; c++)
		if (*c == '/')
			*c = '\\';
}

static void install_now(int i)
{
	const Port *p = &now.ports[i];
	Package job = { .size = (uint64_t)p->size * 1024, .open_size = (uint64_t)p->open_size * 1024 };
	snprintf(job.id, sizeof job.id, "%s", p->id);
	snprintf(job.url, sizeof job.url, PLACE "zips/%s.zip", p->id);
	snprintf(job.md5, sizeof job.md5, "%s", p->md5);
	snprintf(job.sha256, sizeof job.sha256, "%s", p->sha256);
	snprintf(job.program, sizeof job.program, "%s", p->program);
	snprintf(job.version, sizeof job.version, "%s", p->version);
	snprintf(working, sizeof working, "%s", p->id);
	package_install(&job);
}

static void remove_now(int i)
{
	snprintf(working, sizeof working, "%s", now.ports[i].id);
	package_remove(now.ports[i].id);
}

static void take_from_queue(int at)
{
	memmove(queue + at, queue + at + 1, (size_t)(--queue_count - at) * sizeof *queue);
}

static void put_in_queue(int at, const char *id, bool leaving, int tries)
{
	if (queue_count == PORTS_MAX)
		return;
	memmove(queue + at + 1, queue + at, (size_t)(queue_count++ - at) * sizeof *queue);
	queue[at] = (Waiting){ .leaving = leaving, .tries = tries };
	snprintf(queue[at].id, sizeof queue[at].id, "%s", id);
}

static void next_in_queue(void)
{
	if (queue_pause > 0)
		queue_pause--;
	if (!queue_count || package_state() != PACKAGE_IDLE || (queue_pause && !queue[0].leaving))
		return;
	const Waiting first = queue[0];
	take_from_queue(0);
	for (int i = 0; i < now.count; i++)
		if (!strcmp(now.ports[i].id, first.id)) {
			working_tries = first.tries;
			if (first.leaving)
				remove_now(i);
			else
				install_now(i);
			return;
		}
}

int port_place(int i)
{
	for (int k = 0; k < queue_count; k++)
		if (!strcmp(queue[k].id, now.ports[i].id))
			return k + 1;
	return 0;
}

bool port_leaving(int i) { return port_place(i) && queue[port_place(i) - 1].leaving; }
int ports_waiting(void) { return queue_count; }

void port_unqueue(int i)
{
	if (port_place(i))
		take_from_queue(port_place(i) - 1);
}

bool port_install(int i)
{
	if (port_working() == i || port_place(i))
		return false;
	put_in_queue(queue_count, now.ports[i].id, false, 0);
	next_in_queue();
	return !port_place(i);
}

bool port_remove(int i)
{
	if (port_working() == i || port_place(i))
		return false;
	int at = 0;
	while (at < queue_count && queue[at].leaving)
		at++;
	put_in_queue(at, now.ports[i].id, true, 0);
	next_in_queue();
	return !port_place(i);
}

bool ports_retry(void)
{
	const int i = port_working();
	// sozinho e na primeira vez, é melhor dizer logo que falhou
	if (i < 0 || !package_try_again() || working_tries + 1 >= TRIES || (!queue_count && !working_tries))
		return false;
	put_in_queue(queue_count, working, false, working_tries + 1);
	queue_pause = RETRY_FRAMES;
	return true;
}

int port_working(void)
{
	for (int i = 0; i < now.count && package_state() != PACKAGE_IDLE; i++)
		if (!strcmp(now.ports[i].id, working))
			return i;
	return -1;
}

bool ports_space(float *free_gb, float *total_gb)
{
	*free_gb = disk_free;
	*total_gb = disk_total;
	return disk_free >= 0 && disk_total > 0;
}
