// Ler de um servidor HTTP da casa, como o DBI faz: a listagem de uma pasta e um arquivo aberto como se fosse do cartão.
// Sem HTTPS. Pede pedaços com Range; num servidor que não aceita, lê e joga fora até o ponto. Testado no computador.
#ifndef WEB_H
#define WEB_H
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "../nossa-dash/work.h"

enum { WEB_WINDOW = 0x80000, WEB_URL = 1024, WEB_BUF = 0x10000, WEB_SKIP = 1 << 20, WEB_PAGE = 1 << 20 };

typedef struct {
	char url[WEB_URL];
	int fd;
	uint64_t at;     // onde o FILE está
	uint64_t stream; // onde a conexão está
	uint64_t size;   // 0: ainda não se sabe
	char buf[WEB_BUF];
	size_t have, used;
	bool whole; // este servidor não entrega pedaços
	char start[WEB_BUF]; // o começo do arquivo: o índice do .nsp vai e volta nele
	size_t kept;
	// o que acabou de passar, para voltar um pouco sem pedir de novo: o FILE lê adiantado
	char window[WEB_WINDOW];
	size_t valid; // quantos bytes antes de stream estão aqui
} Web;

typedef struct {
	char name[96];
	char url[WEB_URL];
	bool folder;
} WebEntry;

static bool web_no_range; // o último servidor mandou o arquivo desde o começo quando pedimos um pedaço

// "http://máquina:porta/caminho" em pedaços
static inline bool web_split(const char *url, char host[128], char port[8], const char **path)
{
	if (strncasecmp(url, "http://", 7))
		return false;
	const char *h = url + 7, *slash = strchr(h, '/');
	const size_t n = slash ? (size_t)(slash - h) : strlen(h);
	if (!n || n >= 128)
		return false;
	memcpy(host, h, n);
	host[n] = 0;
	char *colon = strrchr(host, ':');
	snprintf(port, 8, "%s", colon ? colon + 1 : "80");
	if (colon)
		*colon = 0;
	*path = slash ? slash : "/";
	return true;
}

// Liga e pede a partir de from. Devolve o código da resposta (0: não ligou); w->buf fica com o começo do corpo.
static inline int web_request(Web *w, uint64_t from, uint64_t *length, uint64_t *total)
{
	char host[128], port[8];
	const char *path;
	*length = *total = 0;
	w->have = w->used = 0;
	if (w->fd >= 0)
		close(w->fd);
	w->fd = -1;
	if (!web_split(w->url, host, port, &path))
		return 0;
	struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *a = NULL;
	if (getaddrinfo(host, port, &hints, &a) || !a)
		return 0;
	w->fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
	const struct timeval wait = { .tv_sec = 15 };
	if (w->fd >= 0) {
		setsockopt(w->fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
		setsockopt(w->fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
		const int room = 0x40000; // o padrão do Switch é pequeno e deixa o download lento
		setsockopt(w->fd, SOL_SOCKET, SO_RCVBUF, &room, sizeof room);
	}
	const bool linked = w->fd >= 0 && connect(w->fd, a->ai_addr, a->ai_addrlen) == 0;
	freeaddrinfo(a);
	if (!linked)
		return 0;
	// HTTP/1.0: a resposta vem inteira, sem pedaços "chunked", e a conexão fecha no fim
	char ask[WEB_URL + 256];
	int n = snprintf(ask, sizeof ask, "GET %s HTTP/1.0\r\nHost: %s:%s\r\nUser-Agent: nossa-dash\r\n", path, host, port);
	if (from)
		n += snprintf(ask + n, sizeof ask - (size_t)n, "Range: bytes=%llu-\r\n", (unsigned long long)from);
	n += snprintf(ask + n, sizeof ask - (size_t)n, "\r\n");
	for (int sent = 0; sent < n;) {
		const ssize_t s = send(w->fd, ask + sent, (size_t)(n - sent), 0);
		if (s <= 0)
			return 0;
		sent += (int)s;
	}
	char *end = NULL;
	while (!end && w->have < sizeof w->buf - 1) {
		const ssize_t r = recv(w->fd, w->buf + w->have, sizeof w->buf - 1 - w->have, 0);
		if (r <= 0)
			return 0;
		w->have += (size_t)r;
		w->buf[w->have] = 0;
		end = strstr(w->buf, "\r\n\r\n");
	}
	if (!end || strncmp(w->buf, "HTTP/", 5))
		return 0;
	const char *space = strchr(w->buf, ' ');
	const int code = space ? atoi(space + 1) : 0;
	for (char *line = strstr(w->buf, "\r\n"); line && line < end; line = strstr(line + 2, "\r\n")) {
		if (!strncasecmp(line + 2, "Content-Length:", 15))
			*length = strtoull(line + 17, NULL, 10);
		else if (!strncasecmp(line + 2, "Content-Range:", 14)) {
			const char *slash = strchr(line + 16, '/');
			if (slash && slash < strstr(line + 2, "\r\n"))
				*total = strtoull(slash + 1, NULL, 10);
		}
	}
	w->used = (size_t)(end + 4 - w->buf);
	return code;
}

static inline ssize_t web_body(Web *w, char *out, size_t n)
{
	if (w->used < w->have) {
		const size_t part = w->have - w->used < n ? w->have - w->used : n;
		memcpy(out, w->buf + w->used, part);
		w->used += part;
		return (ssize_t)part;
	}
	return w->fd < 0 ? -1 : recv(w->fd, out, n, 0);
}

// bytes que acabaram de chegar pela conexão
static inline void web_passed(Web *w, const char *data, size_t n)
{
	for (size_t done = 0; done < n;) {
		const size_t to = (size_t)((w->stream + done) % WEB_WINDOW);
		const size_t part = n - done < WEB_WINDOW - to ? n - done : WEB_WINDOW - to;
		memcpy(w->window + to, data + done, part);
		done += part;
	}
	w->stream += n;
	w->valid = w->valid + n < WEB_WINDOW ? w->valid + n : WEB_WINDOW;
}

static inline bool web_skip(Web *w, uint64_t n)
{
	static _Thread_local char waste[0x4000];
	while (n) {
		if (work_closing())
			return false;
		const ssize_t r = web_body(w, waste, n < sizeof waste ? (size_t)n : sizeof waste);
		if (r <= 0)
			return false;
		n -= (uint64_t)r;
		web_passed(w, waste, (size_t)r);
	}
	return true;
}

// Uma conexão que dá o byte at em seguida.
static inline bool web_open_at(Web *w, uint64_t at)
{
	uint64_t length, total;
	const int code = web_request(w, at, &length, &total);
	w->valid = 0;
	if (code == 206) {
		w->stream = at;
		if (total)
			w->size = total;
		return true;
	}
	if (code != 200)
		return false;
	if (at)
		w->whole = web_no_range = true;
	w->stream = 0;
	if (length)
		w->size = length;
	return web_skip(w, at);
}

static inline ssize_t web_read(void *cookie, char *out, size_t n)
{
	Web *w = cookie;
	if (w->size && w->at >= w->size)
		return 0;
	if (w->size && n > w->size - w->at)
		n = (size_t)(w->size - w->at);
	if (w->at < w->kept) {
		if (n > w->kept - w->at)
			n = (size_t)(w->kept - w->at);
		memcpy(out, w->start + w->at, n);
		w->at += n;
		return (ssize_t)n;
	}
	for (int tries = 0; tries < 3; tries++) {
		// sem pedaços, seguir na mesma conexão é sempre melhor que recomeçar
		if (w->at < w->stream && w->stream - w->at <= w->valid) {
			const size_t from = (size_t)(w->at % WEB_WINDOW);
			size_t part = (size_t)(w->stream - w->at);
			part = part < WEB_WINDOW - from ? part : WEB_WINDOW - from;
			part = part < n ? part : n;
			memcpy(out, w->window + from, part);
			w->at += part;
			return (ssize_t)part;
		}
		if (w->fd >= 0 && w->at > w->stream && (w->whole || w->at - w->stream <= WEB_SKIP))
			web_skip(w, w->at - w->stream);
		if ((w->fd < 0 || w->stream != w->at) && !web_open_at(w, w->at))
			continue;
		const ssize_t r = web_body(w, out, n);
		if (r > 0) {
			w->at += (uint64_t)r;
			web_passed(w, out, (size_t)r);
			return r;
		}
		close(w->fd); // caiu no meio: liga de novo de onde parou
		w->fd = -1;
	}
	errno = EIO;
	return -1;
}

static inline int web_seek(void *cookie, off_t *off, int whence)
{
	Web *w = cookie;
	const int64_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (int64_t)w->at : (int64_t)w->size;
	if (base + *off < 0)
		return -1;
	w->at = (uint64_t)(base + *off);
	*off = (off_t)w->at;
	return 0;
}

static inline int web_close(void *cookie)
{
	Web *w = cookie;
	if (w->fd >= 0)
		close(w->fd);
	free(w);
	return 0;
}

// O servidor entrega um pedaço do meio?
static inline bool web_ranges(const char *url)
{
	Web *w = calloc(1, sizeof *w);
	if (!w)
		return false;
	w->fd = -1;
	snprintf(w->url, sizeof w->url, "%s", url);
	uint64_t length, total;
	const bool yes = web_request(w, 1, &length, &total) == 206;
	if (w->fd >= 0)
		close(w->fd);
	free(w);
	return yes;
}

// O arquivo do servidor como um FILE só de leitura; NULL se não respondeu.
static inline FILE *web_file(const char *url)
{
	Web *w = calloc(1, sizeof *w);
	if (!w)
		return NULL;
	w->fd = -1;
	web_no_range = false;
	snprintf(w->url, sizeof w->url, "%s", url);
	if (!web_open_at(w, 0) || !w->size) {
		web_close(w);
		return NULL;
	}
	while (w->kept < sizeof w->start && w->kept < w->size) {
		const ssize_t r = web_body(w, w->start + w->kept, sizeof w->start - w->kept);
		if (r <= 0)
			break;
		web_passed(w, w->start + w->kept, (size_t)r);
		w->kept += (size_t)r;
	}
	const cookie_io_functions_t io = { .read = web_read, .seek = web_seek, .close = web_close };
	FILE *f = fopencookie(w, "rb", io);
	if (!f)
		web_close(w);
	return f;
}

static inline void web_decode(char *out, size_t room, const char *in, size_t n)
{
	size_t at = 0;
	for (size_t i = 0; i < n && at + 1 < room; i++) {
		unsigned v;
		if (in[i] == '%' && i + 2 < n && sscanf(in + i + 1, "%2x", &v) == 1) {
			out[at++] = (char)v;
			i += 2;
		} else if (!strncmp(in + i, "&amp;", 5)) {
			out[at++] = '&';
			i += 4;
		} else
			out[at++] = in[i];
	}
	out[at] = 0;
}

static inline bool web_game(const char *name)
{
	const size_t n = strlen(name);
	return n > 4 && (!strcasecmp(name + n - 4, ".nsp") || !strcasecmp(name + n - 4, ".nsz"));
}

// Os links de uma listagem (Apache, nginx, python -m http.server, DBI): pastas e jogos dentro de url.
static inline int web_links(const char *html, const char *url, WebEntry *out, int max)
{
	char host[128], port[8], base[WEB_URL];
	const char *path;
	if (!web_split(url, host, port, &path))
		return 0;
	snprintf(base, sizeof base, "%s%s", url, url[strlen(url) - 1] == '/' ? "" : "/");
	int n = 0;
	for (const char *p = html; n < max && (p = strstr(p, "href=")) != NULL;) {
		p += 5;
		const char quote = *p;
		if (quote != '"' && quote != '\'')
			continue;
		const char *start = ++p, *end = strchr(p, quote);
		if (!end)
			break;
		p = end + 1;
		const size_t len = (size_t)(end - start);
		if (!len || len >= 512 || *start == '?' || *start == '#' || *start == '.')
			continue;
		char link[512];
		memcpy(link, start, len);
		link[len] = 0;
		if (strstr(link, "://") || strstr(link, "..") || strchr(link, '?'))
			continue;
		WebEntry *e = &out[n];
		e->folder = link[len - 1] == '/';
		const size_t text = len - e->folder;
		if (!text)
			continue;
		const char *leaf = link + text;
		while (leaf > link && leaf[-1] != '/')
			leaf--;
		web_decode(e->name, sizeof e->name, leaf, (size_t)(link + text - leaf));
		if (!e->folder && !web_game(e->name))
			continue;
		if (link[0] == '/') {
			// caminho inteiro: só vale o que está dentro da pasta atual
			const char *here = strstr(base + 7, "/");
			if (!here || strncmp(link, here, strlen(here)) || strlen(link) <= strlen(here))
				continue;
			if (snprintf(e->url, sizeof e->url, "http://%s:%s%s", host, port, link) >= (int)sizeof e->url)
				continue;
		} else {
			// nomes com espaço que o servidor não codificou
			char safe[1536];
			size_t at = 0;
			for (size_t i = 0; i < len && at + 4 < sizeof safe; i++)
				if (link[i] == ' ')
					at += (size_t)snprintf(safe + at, 4, "%%20");
				else
					safe[at++] = link[i];
			safe[at] = 0;
			if (snprintf(e->url, sizeof e->url, "%s%s", base, safe) >= (int)sizeof e->url)
				continue;
		}
		n++;
	}
	return n;
}

// Quantas entradas, ou -1 se o servidor não respondeu a listagem.
static inline int web_list(const char *url, WebEntry *out, int max)
{
	Web *w = calloc(1, sizeof *w);
	char *page = malloc(WEB_PAGE);
	int n = -1;
	if (w && page) {
		w->fd = -1;
		snprintf(w->url, sizeof w->url, "%s%s", url, url[strlen(url) - 1] == '/' ? "" : "/");
		uint64_t length, total;
		if (web_request(w, 0, &length, &total) == 200) {
			size_t at = 0;
			for (ssize_t r; at < WEB_PAGE - 1 && (r = web_body(w, page + at, WEB_PAGE - 1 - at)) > 0;)
				at += (size_t)r;
			page[at] = 0;
			n = web_links(page, url, out, max);
		}
		if (w->fd >= 0)
			close(w->fd);
	}
	free(page);
	free(w);
	return n;
}
#endif
