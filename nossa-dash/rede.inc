// Instalar pela rede, como no DBI: a pasta de um servidor HTTP da casa, e o jogo vai direto para o console.
// Incluído por main.c.
#include "../switch/web.h"

enum { NET_MAX = 512 };
static const char *const NET_FILE = "game:\\rede-instalar.txt";
static char net_root[400];                // o endereço guardado
static char net_folder[WEB_URL];          // a pasta na tela
static WebEntry net_items[NET_MAX];
static int net_count, net_sel, net_confirm = -1;
static int net_back = SETTINGS;
static volatile bool net_busy, net_done;
static volatile int net_read;

static void *net_work(void *unused)
{
	(void)unused;
	WORK_SCOPE(ok);
	static WebEntry fresh[NET_MAX];
	static char url[WEB_URL];
	snprintf(url, sizeof url, "%s", net_folder);
	const int n = ok ? web_list(url, fresh, NET_MAX) : -1;
	if (n > 0)
		memcpy(net_items, fresh, (size_t)n * sizeof *fresh);
	net_read = n;
	net_done = true;
	return NULL;
}

static void net_load(const char *folder)
{
	if (net_busy) {
		toast("Espere a lista anterior");
		return;
	}
	snprintf(net_folder, sizeof net_folder, "%s", folder);
	net_count = net_sel = 0;
	net_confirm = -1;
	net_done = false;
	net_busy = true;
	pthread_t thread;
	if (pthread_create(&thread, NULL, net_work, NULL) != 0) {
		net_busy = false;
		toast("Sem memória para isso");
		return;
	}
	pthread_detach(thread);
}

static void net_address(void)
{
	under = NETINSTALL;
	key_open(net_root[0] ? net_root + 7 : "192.168.");
	typed_max = 200;
	key_slash = true;
	keys_for = KEYS_NET;
	keys_title = "Endereço do servidor (máquina:porta/pasta)";
	open_panel(KEYS);
}

static void net_named(void)
{
	const char *start = typed + strspn(typed, " ");
	if (!strncasecmp(start, "http:", 5))
		start += 5 + strspn(start + 5, "/");
	if (!*start)
		return;
	snprintf(net_root, sizeof net_root, "http://%.380s%s", start, start[strlen(start) - 1] == '/' ? "" : "/");
	FILE *f = fopen(NET_FILE, "w");
	if (f) {
		fputs(net_root, f);
		fclose(f);
	}
	net_load(net_root);
}

static void net_open(void)
{
	net_back = view;
	view = NETINSTALL;
	net_root[0] = 0;
	FILE *f = fopen(NET_FILE, "r");
	if (f) {
		if (!fgets(net_root, sizeof net_root, f))
			net_root[0] = 0;
		fclose(f);
		net_root[strcspn(net_root, "\r\n")] = 0;
	}
	if (!strncasecmp(net_root, "http://", 7))
		net_load(net_root);
	else {
		net_root[0] = 0;
		net_address();
	}
}

// Chamar a cada quadro.
static void net_check(void)
{
	if (!net_done)
		return;
	net_done = net_busy = false;
	net_count = net_read > 0 ? net_read : 0;
	if (net_read < 0)
		toast("O servidor não respondeu");
}

static void input_net(uint16_t pressed, int dx, int dy)
{
	const int move = dy + dx * 10;
	if (net_count && move) {
		net_sel += move;
		net_sel = net_sel < 0 ? 0 : net_sel >= net_count ? net_count - 1 : net_sel;
		net_confirm = -1;
	}
	if (pressed & INPUT_GAMEPAD_X) {
		net_address();
		return;
	}
	if (pressed & INPUT_GAMEPAD_Y && net_folder[0])
		net_load(net_folder);
	if (pressed & INPUT_GAMEPAD_B) {
		// uma pasta acima, até a do endereço
		if (strlen(net_folder) > strlen(net_root) && !net_busy) {
			char up[WEB_URL];
			snprintf(up, sizeof up, "%s", net_folder);
			up[strlen(up) - 1] = 0;
			char *slash = strrchr(up, '/');
			if (slash)
				slash[1] = 0;
			net_load(up);
		} else
			view = net_back;
		return;
	}
	if (!(pressed & INPUT_GAMEPAD_A) || !net_count)
		return;
	const WebEntry *e = &net_items[net_sel];
	if (e->folder) {
		static char into[WEB_URL];
		snprintf(into, sizeof into, "%s", e->url);
		net_load(into);
	} else if (net_confirm != net_sel) {
		net_confirm = net_sel;
		toast("Aperte A de novo para instalar");
	} else {
		net_confirm = -1;
		toast(instala_comecar(e->url) ? "Instalando..." : "Espere a instalação anterior terminar");
	}
}

static void draw_net(void)
{
	char where[160];
	const size_t n = strlen(net_folder);
	if (net_busy)
		snprintf(where, sizeof where, "Lendo o servidor...");
	else
		snprintf(where, sizeof where, "%s%s", n > 90 ? "..." : "", net_folder + (n > 90 ? n - 90 : 0));
	const Area a = page("Instalar pela rede", where, GO_SETTINGS);
	const float step = 38;
	const int seen = (int)((a.bottom - a.y) / step);
	static int from;
	const int first = keep_first(&from, net_sel, seen);
	for (int i = first; i < net_count && i < first + seen; i++) {
		const float y = a.y + (i - first) * step;
		const bool lit = i == net_sel;
		touch(a.x, y, a.w, step, T_DOWN | (net_items[i].folder ? T_NOW : T_TWICE), INPUT_GAMEPAD_A, SET(net_sel, i));
		uint32_t colour = TEXT;
		if (lit) {
			const uint32_t back = STEAMY || STYLE == STYLE_PS5 ? WHITE : ACCENT;
			ui_round(a.x, y, a.w, step - 2, STEAMY ? 4 : 10, back, back);
			colour = back == WHITE ? 0xFF0E141B : WHITE;
		}
		ui_icon(net_items[i].folder ? ICON_FOLDER : ICON_DOWNLOAD, a.x + 14, y + 7, 22, lit ? colour : ACCENT);
		ui_text(a.x + 50, y + 7, UI_BODY, colour, 700, net_items[i].name);
	}
	if (!net_count && !net_busy)
		ui_text(a.x + 14, a.y + 8, UI_BODY, DIM, 0, "Nada para instalar aqui. X muda o endereço.");
	hints((const Hint[]){ { "A", STEAMY ? "ABRIR" : "Abrir" }, { "X", STEAMY ? "ENDEREÇO" : "Endereço" }, { "Y", STEAMY ? "ATUALIZAR" : "Atualizar" },
		{ "B", STEAMY ? "VOLTAR" : "Voltar" } }, 4, NULL);
}
