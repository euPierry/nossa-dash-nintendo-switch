// Configurações > Armazenamento > Jogos instalados: tamanho, atualização e extras de cada um, e apagar.
// Incluído por main.c.
#include "../switch/gestor.h"

enum { GAME_UPDATE, GAME_DELETE, GAME_CANCEL, GAME_ITEMS };

static GestorJogo jogos[GESTOR_MAX];
static int jogo_count, jogo_sel;
static int jogo_back = SETTINGS;
static GestorJogo acting_game;
static int jogo_job; // 0 listar, ou GAME_* + 1
static volatile bool jogo_busy, jogo_done;
static const char *volatile jogo_why;
static volatile int jogo_read;

static void *jogo_work(void *unused)
{
	(void)unused;
	WORK_SCOPE(ok);
	static GestorJogo fresh[GESTOR_MAX];
	jogo_why = NULL;
	if (ok && jogo_job == GAME_DELETE + 1)
		jogo_why = gestor_apagar(acting_game.id);
	else if (ok && jogo_job == GAME_UPDATE + 1)
		jogo_why = gestor_apagar_extras(acting_game.id);
	const int n = ok ? gestor_listar(fresh, GESTOR_MAX) : 0;
	memcpy(jogos, fresh, (size_t)n * sizeof *fresh);
	jogo_read = n;
	jogo_done = true;
	return NULL;
}

static void jogo_start(int job)
{
	if (jogo_busy) {
		toast("Espere a ação anterior terminar");
		return;
	}
	jogo_job = job;
	jogo_busy = true;
	jogo_done = false;
	jogo_count = 0; // a tarefa reescreve a lista
	pthread_t thread;
	if (pthread_create(&thread, NULL, jogo_work, NULL) != 0) {
		jogo_busy = false;
		toast("Sem memória para isso");
		return;
	}
	pthread_detach(thread);
}

static void jogos_open(void)
{
	jogo_back = view;
	view = INSTALLED;
	jogo_sel = 0;
	if (!jogo_busy)
		jogo_start(0);
}

// Chamar a cada quadro.
static void jogo_check(void)
{
	if (!jogo_done)
		return;
	jogo_done = jogo_busy = false;
	jogo_count = jogo_read;
	if (jogo_sel >= jogo_count)
		jogo_sel = jogo_count ? jogo_count - 1 : 0;
	if (jogo_job) {
		toast(jogo_why ? jogo_why : "Pronto");
		scan_wanted = true;
	}
}

static void input_installed(uint16_t pressed, int dx, int dy)
{
	const int move = dy + dx * 8;
	if (jogo_count && move) {
		jogo_sel += move;
		jogo_sel = jogo_sel < 0 ? 0 : jogo_sel >= jogo_count ? jogo_count - 1 : jogo_sel;
	}
	if (pressed & INPUT_GAMEPAD_B) {
		view = jogo_back;
		return;
	}
	if ((pressed & (INPUT_GAMEPAD_A | INPUT_GAMEPAD_X)) && jogo_count) {
		acting_game = jogos[jogo_sel];
		under = INSTALLED;
		open_panel(GAME_ACTIONS);
		menu_sel = GAME_CANCEL;
		confirm = -1;
	}
}

static void game_choice(void)
{
	const int what = menu_sel;
	if (what != GAME_CANCEL) {
		if (acting_game.card) {
			toast("Jogo de cartucho não se apaga por aqui");
			return;
		}
		if (what == GAME_UPDATE && !acting_game.update && !acting_game.extras) {
			toast("Este jogo não tem atualização nem extra instalado");
			return;
		}
		if (confirm != what) {
			confirm = what;
			toast("Aperte A de novo para apagar. O save fica");
			return;
		}
	}
	view = under;
	confirm = -1;
	if (what != GAME_CANCEL)
		jogo_start(what + 1);
}

static void bytes_text(char *out, size_t room, uint64_t bytes)
{
	if (bytes >= 1024ull * 1024 * 1024)
		snprintf(out, room, "%.1f GB", bytes / (1024.0 * 1024 * 1024));
	else
		snprintf(out, room, "%.0f MB", bytes / (1024.0 * 1024));
}

static void draw_installed(void)
{
	uint64_t total = 0;
	for (int i = 0; i < jogo_count; i++)
		total += jogos[i].size;
	char sub[96], size[32];
	bytes_text(size, sizeof size, total);
	if (jogo_busy)
		snprintf(sub, sizeof sub, "%s", jogo_job ? "Apagando..." : "Lendo o console...");
	else
		snprintf(sub, sizeof sub, "%d na lista do console, %s ocupados", jogo_count, size);
	const Area a = page("Jogos instalados", sub, GO_SETTINGS);
	const float step = 52;
	const int seen = (int)((a.bottom - a.y) / step);
	static int from;
	const int first = keep_first(&from, jogo_sel, seen);
	for (int i = first; i < jogo_count && i < first + seen; i++) {
		const GestorJogo *j = &jogos[i];
		const float y = a.y + (i - first) * step;
		const bool lit = i == jogo_sel;
		touch(a.x, y, a.w, step, T_TWICE, INPUT_GAMEPAD_A, SET(jogo_sel, i));
		uint32_t colour = TEXT, dim = DIM;
		if (lit) {
			const uint32_t back = STEAMY || STYLE == STYLE_PS5 ? WHITE : ACCENT;
			ui_round(a.x, y, a.w, step - 4, STEAMY ? 4 : 10, back, back);
			colour = back == WHITE ? 0xFF0E141B : WHITE;
			dim = fade(colour, 0.75f);
		}
		ui_text(a.x + 16, y + 6, UI_BODY, colour, 700, j->name);
		char info[128], extras[32] = "";
		if (j->extras)
			snprintf(extras, sizeof extras, " · %d %s", j->extras, j->extras == 1 ? "extra" : "extras");
		snprintf(info, sizeof info, "%s%s%s%s%s", !j->files ? "Sem arquivos (só o nome na lista)" : j->card ? "Cartucho" : j->sd ? "Cartão SD" : "Memória do console",
			j->version[0] ? " · versão " : "", j->version, j->update ? " · com atualização" : "", extras);
		ui_text(a.x + 16, y + 28, UI_SMALL, dim, 0, info);
		bytes_text(size, sizeof size, j->size);
		right_text(a.x + a.w - 16, y + 16, UI_BODY, colour, size);
	}
	if (!jogo_count && !jogo_busy)
		ui_text(a.x + 14, a.y + 8, UI_BODY, DIM, 0, "Nenhum jogo na lista do console.");
	if (STEAMY)
		hints((const Hint[]){ { "A", "AÇÕES" }, { "B", "VOLTAR" } }, 2, NULL);
	else
		hints((const Hint[]){ { "A", "Ações" }, { "B", "Voltar" } }, 2, NULL);
}
