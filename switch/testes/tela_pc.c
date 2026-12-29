// A placa de vídeo, o controle e os jogos feitos no PC, para ver as telas sem console. Faz a mesma conta de tela.frag, ponto a ponto.
// O roteiro ($PORTE_ROTEIRO) tem uma ação por linha: "<quadro> <botão em hexa>", "<quadro> foto <arquivo.ppm>", "<quadro> casa" (o botão HOME), "<quadro> toque x y" (o dedo na tela só nesse quadro) ou "<quadro> fim".
#include "caminho.h"
#include "porte.h"

#include <math.h>
#include <stdlib.h>
#include <sys/random.h>
#include <time.h>

enum { W = 1280, H = 720, MAX_LEVELS = 5 };
const char *const porte_raiz = "casa";

struct PorteImagem {
	XsdkFormat format;
	int w, h, levels;
	bool alpha_only;
	uint32_t *level[MAX_LEVELS]; // ARGB
};

static uint32_t *screen;
static uint32_t clear_colour = 0xFF000000;
static int clip_x0, clip_y0, clip_x1 = W, clip_y1 = H;
static const struct PorteImagem *bound;
static const float *stream;
static uint8_t *memory[8];
static uint32_t memory_size[8];
static int memories;
static uint32_t frame;
static struct {
	uint32_t frame;
	char what[80];
} steps[2048];
static int step_count;

void xsdk_log_write(const char *format, ...)
{
	va_list a;
	va_start(a, format);
	vfprintf(stderr, format, a);
	va_end(a);
	fputc('\n', stderr);
}
void xsdk_thread_move(uint32_t core) { (void)core; }
int xsdk_net_address(struct in_addr *address)
{
	const uint8_t here[4] = { 127, 0, 0, 1 };
	memcpy(address, here, 4);
	return getenv("PORTE_REDE") ? 0 : -1;
}
void porte_sorteia(void *out, size_t size)
{
	if (getrandom(out, size, 0) != (ssize_t)size)
		abort();
}
void xsdk_launch(const char *path, const void *data, uint32_t size) { (void)data; (void)size; xsdk_log_write("pc: abriria %s", path); }
void system_power(bool restart) { xsdk_log_write("pc: %s", restart ? "reiniciaria" : "desligaria"); }

bool system_autoboot(void) { return false; }
const char *system_set_autoboot(bool on) { (void)on; return ""; }
const char *porte_aviso(void) { return NULL; }
bool porte_inicio(void)
{
	for (int i = 0; i < step_count; i++)
		if (steps[i].frame == frame && !strcmp(steps[i].what, "casa"))
			return true;
	return false;
}

static int level_w(const struct PorteImagem *m, int l) { return m->w >> l > 0 ? m->w >> l : 1; }
static int level_h(const struct PorteImagem *m, int l) { return m->h >> l > 0 ? m->h >> l : 1; }

NTSTATUS xsdk_texture_create(XsdkTexture *t, XsdkFormat format, uint32_t w, uint32_t h, uint32_t levels, bool tiled)
{
	(void)tiled;
	struct PorteImagem *m = calloc(1, sizeof *m);
	m->format = format;
	m->w = (int)w;
	m->h = (int)h;
	m->levels = (int)levels;
	for (int l = 0; l < m->levels; l++)
		m->level[l] = calloc((size_t)level_w(m, l) * level_h(m, l), 4);
	*t = (XsdkTexture){ .size_bytes = w * h * 4, .imagem = m };
	return 0;
}

static uint32_t c565(uint16_t c)
{
	const uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
	return 0xFF000000 | (r * 255 / 31) << 16 | (g * 255 / 63) << 8 | b * 255 / 31;
}

static uint32_t mix(uint32_t a, uint32_t b, int wa, int wb)
{
	uint32_t out = 0xFF;
	for (int s = 16; s >= 0; s -= 8)
		out = out << 8 | ((a >> s & 255) * wa + (b >> s & 255) * wb) / (wa + wb);
	return out;
}

void xsdk_texture_upload(XsdkTexture *t, uint32_t level, const void *data, uint32_t pitch)
{
	struct PorteImagem *m = t->imagem;
	const int w = level_w(m, (int)level), h = level_h(m, (int)level);
	uint32_t *out = m->level[level];
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const uint8_t *row = (const uint8_t *)data + (size_t)pitch * (m->format == XSDK_FORMAT_DXT1 ? y / 4 : y);
			if (m->format == XSDK_FORMAT_R8) {
				out[y * w + x] = (uint32_t)row[x] << 24 | 0xFFFFFF;
			} else if (m->format == XSDK_FORMAT_A8R8G8B8) {
				memcpy(&out[y * w + x], row + x * 4, 4);
			} else {
				const uint8_t *b = row + x / 4 * 8;
				const uint16_t p = (uint16_t)(b[0] | b[1] << 8), q = (uint16_t)(b[2] | b[3] << 8);
				const int k = b[4 + y % 4] >> x % 4 * 2 & 3;
				const uint32_t c0 = c565(p), c1 = c565(q);
				out[y * w + x] = k == 0 ? c0 : k == 1 ? c1 : p > q ? (k == 2 ? mix(c0, c1, 2, 1) : mix(c0, c1, 1, 2)) : k == 2 ? mix(c0, c1, 1, 1) : 0xFF000000;
			}
		}
}

void xsdk_texture_swizzle(XsdkTexture *t, const uint32_t channel[4]) { (void)t; (void)channel; } // o envio de R8 já faz

void xsdk_texture_free(XsdkTexture *t)
{
	for (int l = 0; t->imagem && l < MAX_LEVELS; l++)
		free(t->imagem->level[l]);
	free(t->imagem);
	t->imagem = NULL;
}

NTSTATUS xsdk_gpu_open(void) { return (screen = malloc(W * H * 4)) ? 0 : PORTE_FALHOU; }
void xsdk_gpu_close(void) { free(screen); }
void *xsdk_gpu_alloc(uint32_t size)
{
	memory_size[memories] = size;
	return memory[memories++] = malloc(size);
}
uint32_t xsdk_gpu_address(const volatile void *p)
{
	for (int i = 0; i < memories; i++)
		if ((const uint8_t *)p >= memory[i] && (const uint8_t *)p < memory[i] + memory_size[i])
			return (uint32_t)i << 24 | (uint32_t)((const uint8_t *)p - memory[i]);
	return 0;
}
void xsdk_gpu_set_target(uint32_t w, uint32_t h)
{
	for (uint32_t i = 0; i < w * h; i++)
		screen[i] = clear_colour;
}
void xsdk_gpu_set_scissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	clip_x0 = (int)x, clip_y0 = (int)y, clip_x1 = (int)(x + w), clip_y1 = (int)(y + h);
}
void xsdk_gpu_set_texture(uint32_t slot, const XsdkTexture *t, const XsdkSamplerState *s) { (void)slot; (void)s; bound = t->imagem; }
void xsdk_gpu_set_vertices(uint32_t s, uint32_t address, uint32_t size) { (void)s; (void)size; stream = (const float *)(const void *)(memory[address >> 24] + (address & 0xFFFFFF)); }

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static void sample(const struct PorteImagem *m, int l, float u, float v, float out[4])
{
	const int w = level_w(m, l), h = level_h(m, l);
	const float x = clamp01(u) * w - 0.5f, y = clamp01(v) * h - 0.5f;
	const int x0 = (int)floorf(x), y0 = (int)floorf(y);
	const float fx = x - x0, fy = y - y0;
	out[0] = out[1] = out[2] = out[3] = 0;
	for (int k = 0; k < 4; k++) {
		int px = x0 + k % 2, py = y0 + k / 2;
		px = px < 0 ? 0 : px >= w ? w - 1 : px;
		py = py < 0 ? 0 : py >= h ? h - 1 : py;
		const float a = (k % 2 ? fx : 1 - fx) * (k / 2 ? fy : 1 - fy);
		const uint32_t c = m->level[l][py * w + px];
		for (int i = 0; i < 4; i++)
			out[i] += a * (c >> (i == 3 ? 24 : 16 - i * 8) & 255) / 255.0f;
	}
}

static void quad(const float *v)
{
	enum { N = 16 };
	const float *tl = v, *tr = v + N, *bl = v + 2 * N, *br = v + 5 * N;
	const float w = br[0] - tl[0], h = br[1] - tl[1];
	if (w <= 0 || h <= 0)
		return;
	// o nível de detalhe é o mesmo no quadrado inteiro
	const float du = hypotf((tr[6] - tl[6]) * bound->w, (tr[7] - tl[7]) * bound->h) / w, dv = hypotf((bl[6] - tl[6]) * bound->w, (bl[7] - tl[7]) * bound->h) / h;
	float lod = log2f(fmaxf(fmaxf(du, dv), 1));
	lod = lod > bound->levels - 1 ? bound->levels - 1 : lod;
	const int l0 = (int)lod, l1 = l0 + 1 < bound->levels ? l0 + 1 : l0;
	const int x0 = (int)fmaxf(ceilf(tl[0] - 0.5f), clip_x0), y0 = (int)fmaxf(ceilf(tl[1] - 0.5f), clip_y0);
	for (int y = y0; y < clip_y1 && y + 0.5f < br[1]; y++)
		for (int x = x0; x < clip_x1 && x + 0.5f < br[0]; x++) {
			const float s = (x + 0.5f - tl[0]) / w, t = (y + 0.5f - tl[1]) / h;
			float a[N];
			for (int i = 2; i < N; i++)
				a[i] = (tl[i] * (1 - s) + tr[i] * s) * (1 - t) + (bl[i] * (1 - s) + br[i] * s) * t;
			const float qx = fabsf(a[8]) - a[10] + a[12], qy = fabsf(a[9]) - a[11] + a[12];
			const float d = hypotf(fmaxf(qx, 0), fmaxf(qy, 0)) + fminf(fmaxf(qx, qy), 0) - a[12];
			float m = clamp01(0.5f - d * a[13]) * clamp01(0.5f + (d + a[14]) * a[13]);
			m = m * m * (3 - 2 * m);
			if (m <= 0)
				continue;
			float c[4], e[4];
			sample(bound, l0, a[6], a[7], c);
			if (l1 != l0) {
				sample(bound, l1, a[6], a[7], e);
				for (int i = 0; i < 4; i++)
					c[i] += (e[i] - c[i]) * (lod - l0);
			}
			const float alpha = c[3] * a[5] * m;
			uint32_t *p = &screen[y * W + x], out = 0xFF;
			for (int i = 0; i < 3; i++) {
				const float old = (*p >> (16 - i * 8) & 255) / 255.0f;
				out = out << 8 | (uint32_t)(clamp01(c[i] * a[2 + i] * alpha + old * (1 - alpha)) * 255 + 0.5f);
			}
			*p = out;
		}
}

void xsdk_gpu_draw(int primitive, uint32_t count)
{
	(void)primitive;
	// só os quadros com foto precisam ser desenhados
	bool wanted = false;
	for (int i = 0; i < step_count; i++)
		wanted |= steps[i].frame == frame && !strncmp(steps[i].what, "foto ", 5);
	for (uint32_t i = 0; wanted && i < count; i += 6)
		quad(stream + i * 16);
}
void xsdk_gpu_resolve(uint32_t address, uint32_t w, uint32_t h, uint32_t clear) { (void)address; (void)w; (void)h; clear_colour = clear; }

// ---- roteiro ----


NTSTATUS xsdk_present_open(int mode, uint32_t buffers, uint32_t interval, uint32_t *w, uint32_t *h)
{
	(void)mode, (void)buffers, (void)interval;
	*w = W;
	*h = H;
	FILE *f = fopen(getenv("PORTE_ROTEIRO"), "r");
	while (f && step_count < 2048 && fscanf(f, "%u %79[^\n]", &steps[step_count].frame, steps[step_count].what) == 2)
		step_count++;
	if (f)
		fclose(f);
	return 0;
}

NTSTATUS xsdk_present_begin(uint32_t *address, uint32_t wait_ms)
{
	(void)wait_ms;
	*address = 0;
	for (int i = 0; i < step_count; i++)
		if (steps[i].frame == frame && !strcmp(steps[i].what, "fim"))
			return PORTE_FALHOU;
	return 0;
}

void xsdk_present_end(void)
{
	for (int i = 0; i < step_count; i++)
		if (steps[i].frame == frame && !strncmp(steps[i].what, "foto ", 5)) {
			FILE *f = fopen(steps[i].what + 5, "wb");
			if (!f)
				continue;
			fprintf(f, "P6 %d %d 255\n", W, H);
			for (int k = 0; k < W * H; k++)
				fwrite((const uint8_t[]){ (uint8_t)(screen[k] >> 16), (uint8_t)(screen[k] >> 8), (uint8_t)screen[k] }, 1, 3, f);
			fclose(f);
		}
	frame++;
	// dá tempo às threads das capas
	nanosleep(&(struct timespec){ .tv_nsec = 4000000 }, NULL);
}
bool porte_mudou(void) { return false; }
const char *porte_abrir(void) { return NULL; }
const char *porte_site(const char *arg) { (void)arg; return NULL; }
void xsdk_present_close(void) {}

uint32_t XamInputGetState(uint32_t user, uint32_t flags, INPUT_STATE *state)
{
	(void)flags;
	memset(state, 0, sizeof *state);
	for (int i = 0; i < step_count; i++)
		if (steps[i].frame == frame && strncmp(steps[i].what, "foto", 4) && strncmp(steps[i].what, "toque", 5) && strcmp(steps[i].what, "fim") && strcmp(steps[i].what, "casa"))
			state->gamepad.buttons |= (uint16_t)strtoul(steps[i].what, NULL, 16);
	return user ? ERROR_NOT_FOUND : ERROR_SUCCESS;
}

// casa/jogos.txt: "J id|nome" ou "P caminho|nome"
void porte_jogos(PorteAchou achou)
{
	FILE *f = fopen("casa/jogos.txt", "r");
	char line[300], path[256];
	while (f && fgets(line, sizeof line, f)) {
		line[strcspn(line, "\n")] = 0;
		char *bar = strchr(line, '|');
		if (!bar)
			continue;
		*bar = 0;
		snprintf(path, sizeof path, line[0] == 'J' ? "nx:\\%.200s\\jogo" : "%.200s", line + 2);
		achou(path, bar + 1, line[0] == 'J');
	}
	if (f)
		fclose(f);
}

void porte_controles(void) {}

bool porte_toque(float *x, float *y)
{
	for (int i = 0; i < step_count; i++)
		if (steps[i].frame == frame && sscanf(steps[i].what, "toque %f %f", x, y) == 2)
			return true;
	return false;
}

// ---- usuários inventados ----

#include <string.h>
#include "perfis.h"

static uint64_t fake_chosen = 1;
int perfis_lista(Perfil out[PERFIS_MAX])
{
	static const char *const names[] = { "Ana", "Bia" };
	for (int i = 0; i < 2; i++) {
		out[i] = (Perfil){ .id = (uint64_t)i + 1 };
		strcpy(out[i].name, names[i]);
	}
	return 2;
}
uint64_t perfis_escolhido(void) { return fake_chosen; }
void perfis_escolhe(uint64_t id) { fake_chosen = id; }
bool perfis_janela(int which, uint64_t id) { (void)which; (void)id; return false; }

uint64_t casa_jogo_aberto(void) { return 0; }
void casa_pede_fim(void) {}

bool system_battery(int *percent, bool *charging)
{
	*percent = 82;
	*charging = true;
	return true;
}

// jogos inventados, para a tela de Jogos instalados
#include "../gestor.h"
int gestor_listar(GestorJogo *out, int max)
{
	static const GestorJogo fake[] = {
		{ .id = 1, .name = "Lua de Papel", .version = "1.2.1", .size = 18ull << 30, .update = true, .files = true, .extras = 2 },
		{ .id = 2, .name = "Corrida Neon", .version = "1.0.0", .size = 5ull << 30, .files = true, .sd = true },
		{ .id = 3, .name = "Vale das Raposas", .version = "1.0.3", .size = 700ull << 20, .card = true, .files = true, .update = true },
		{ .id = 4, .name = "Jogo 0000000000000004" },
	};
	const int n = max < 4 ? max : 4;
	for (int i = 0; i < n; i++)
		out[i] = fake[i];
	return n;
}
const char *gestor_apagar(uint64_t id) { (void)id; return NULL; }
const char *gestor_apagar_extras(uint64_t id) { (void)id; return NULL; }
#include "../saves.h"
int saves_listar(SaveItem *out, int max)
{
	static const SaveItem fake[] = {
		{ .app = 1, .size = 12u << 20, .game = "Lua de Papel", .who = "ana" },
		{ .app = 2, .size = 3u << 20, .game = "Corrida Neon", .who = "ana" },
	};
	const int n = max < 2 ? max : 2;
	for (int i = 0; i < n; i++)
		out[i] = fake[i];
	return n;
}
int saves_backups(const SaveItem *save, SaveBackup *out, int max)
{
	(void)save;
	if (max < 2)
		return 0;
	strcpy(out[0].name, "2026-12-29 19.20.05 ana");
	strcpy(out[1].name, "2026-12-20 10.02.11 ana");
	return 2;
}
const char *saves_guardar(const SaveItem *save) { (void)save; return NULL; }
const char *saves_restaurar(const SaveItem *save, const char *backup) { (void)save; (void)backup; return NULL; }
int instala_progresso(void) { return getenv("PORTE_BARRA") ? atoi(getenv("PORTE_BARRA")) : -1; }
bool instala_comecar(const char *path) { (void)path; return false; }
const char *instala_aviso(void) { return 0; }
void porte_avisa(const char *text) { (void)text; }
bool porte_arquivo_grande(const char *path, long long size) { (void)path, (void)size; return false; }
