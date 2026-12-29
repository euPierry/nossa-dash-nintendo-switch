// Configurações > Armazenamento > Saves: guardar no cartão e restaurar. Incluído por main.c.
#include "../switch/saves.h"

enum { SAVE_KEEP, SAVE_RESTORE, SAVE_CANCEL, SAVE_ITEMS };

static SaveItem saves[SAVES_MAX];
static SaveBackup backups[BACKUPS_MAX];
static int save_count, save_sel, backup_count, backup_sel;
static bool picking_backup; // a tela mostra os backups do save escolhido
static int saves_back = SETTINGS;
static SaveItem acting_save;
static char acting_backup[96];
enum { JOB_LIST, JOB_KEEP, JOB_RESTORE };
static int save_job;
static volatile bool save_busy, save_done;
static const char *volatile save_why;
static volatile int save_read;

static void *save_work(void *unused)
{
	(void)unused;
	WORK_SCOPE(ok);
	static SaveItem fresh[SAVES_MAX];
	save_why = NULL;
	if (ok && save_job == JOB_KEEP)
		save_why = saves_guardar(&acting_save);
	else if (ok && save_job == JOB_RESTORE)
		save_why = saves_restaurar(&acting_save, acting_backup);
	else if (ok) {
		const int n = saves_listar(fresh, SAVES_MAX);
		memcpy(saves, fresh, (size_t)n * sizeof *fresh);
		save_read = n;
	}
	save_done = true;
	return NULL;
}

static void save_start(int job)
{
	if (save_busy) {
		toast("Espere a ação anterior terminar");
		return;
	}
	save_job = job;
	save_busy = true;
	save_done = false;
	if (job == JOB_LIST)
		save_count = 0;
	pthread_t thread;
	if (pthread_create(&thread, NULL, save_work, NULL) != 0) {
		save_busy = false;
		toast("Sem memória para isso");
		return;
	}
	pthread_detach(thread);
	if (job != JOB_LIST)
		toast(job == JOB_KEEP ? "Guardando o save..." : "Restaurando... não desligue");
}

static void saves_open(void)
{
	saves_back = view;
	view = SAVES;
	save_sel = 0;
	picking_backup = false;
	if (!save_busy)
		save_start(JOB_LIST);
}

// Chamar a cada quadro.
static void save_check(void)
{
	if (!save_done)
		return;
	save_done = save_busy = false;
	if (save_job == JOB_LIST) {
		save_count = save_read;
		if (save_sel >= save_count)
			save_sel = save_count ? save_count - 1 : 0;
	} else
		toast(save_why ? save_why : save_job == JOB_KEEP ? "Backup guardado no cartão" : "Save restaurado");
}

static void input_saves(uint16_t pressed, int dx, int dy)
{
	const int move = dy + dx * 8, count = picking_backup ? backup_count : save_count;
	int *sel = picking_backup ? &backup_sel : &save_sel;
	if (count && move) {
		*sel += move;
		*sel = *sel < 0 ? 0 : *sel >= count ? count - 1 : *sel;
		confirm = -1;
	}
	if (pressed & INPUT_GAMEPAD_B) {
		if (picking_backup)
			picking_backup = false;
		else
			view = saves_back;
		confirm = -1;
		return;
	}
	if (!(pressed & (INPUT_GAMEPAD_A | INPUT_GAMEPAD_X)) || !count || save_busy)
		return;
	if (picking_backup) {
		if (confirm != *sel) {
			confirm = *sel;
			toast("Aperte A de novo: o save de agora é trocado por este");
			return;
		}
		confirm = -1;
		picking_backup = false;
		snprintf(acting_backup, sizeof acting_backup, "%s", backups[*sel].name);
		save_start(JOB_RESTORE);
		return;
	}
	acting_save = saves[save_sel];
	under = SAVES;
	open_panel(SAVE_ACTIONS);
	confirm = -1;
}

static void save_choice(void)
{
	const int what = menu_sel;
	view = under;
	confirm = -1;
	if (what == SAVE_KEEP)
		save_start(JOB_KEEP);
	else if (what == SAVE_RESTORE) {
		backup_count = saves_backups(&acting_save, backups, BACKUPS_MAX);
		backup_sel = 0;
		picking_backup = backup_count > 0;
		if (!backup_count)
			toast("Este jogo ainda não tem backup no cartão");
	}
}

static void draw_saves(void)
{
	char sub[128];
	const int count = picking_backup ? backup_count : save_count, sel = picking_backup ? backup_sel : save_sel;
	if (picking_backup)
		snprintf(sub, sizeof sub, "%s, perfil %s: escolha o backup", acting_save.game, acting_save.who);
	else if (save_busy)
		snprintf(sub, sizeof sub, "%s", save_job == JOB_LIST ? "Lendo o console..." : save_job == JOB_KEEP ? "Guardando..." : "Restaurando... não desligue");
	else
		snprintf(sub, sizeof sub, "%d no console. Os backups ficam em nossa-dash/saves no cartão", save_count);
	const Area a = page(picking_backup ? "Restaurar save" : "Saves", sub, GO_SETTINGS);
	const float step = picking_backup ? 40 : 52;
	const int seen = (int)((a.bottom - a.y) / step);
	static int from;
	const int first = keep_first(&from, sel, seen);
	for (int i = first; i < count && i < first + seen; i++) {
		const float y = a.y + (i - first) * step;
		const bool lit = i == sel;
		if (picking_backup)
			touch(a.x, y, a.w, step, T_TWICE, INPUT_GAMEPAD_A, SET(backup_sel, i));
		else
			touch(a.x, y, a.w, step, T_TWICE, INPUT_GAMEPAD_A, SET(save_sel, i));
		uint32_t colour = TEXT, dim = DIM;
		if (lit) {
			const uint32_t back = STEAMY || STYLE == STYLE_PS5 ? WHITE : ACCENT;
			ui_round(a.x, y, a.w, step - 4, STEAMY ? 4 : 10, back, back);
			colour = back == WHITE ? 0xFF0E141B : WHITE;
			dim = fade(colour, 0.75f);
		}
		if (picking_backup) {
			ui_text(a.x + 16, y + 8, UI_BODY, colour, 700, backups[i].name);
			continue;
		}
		char size[32];
		ui_text(a.x + 16, y + 6, UI_BODY, colour, 700, saves[i].game);
		ui_text(a.x + 16, y + 28, UI_SMALL, dim, 0, saves[i].who);
		bytes_text(size, sizeof size, saves[i].size);
		right_text(a.x + a.w - 16, y + 16, UI_BODY, colour, size);
	}
	if (!count && !save_busy)
		ui_text(a.x + 14, a.y + 8, UI_BODY, DIM, 0, "Nenhum save no console. Abra o jogo uma vez para ele criar o dele.");
	const char *act = picking_backup ? (STEAMY ? "RESTAURAR" : "Restaurar") : (STEAMY ? "AÇÕES" : "Ações");
	hints((const Hint[]){ { "A", act }, { "B", STEAMY ? "VOLTAR" : "Voltar" } }, 2, NULL);
}
