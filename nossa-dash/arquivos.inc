// Ações do gerenciador de arquivos (X na tela de Arquivos): copiar, recortar, colar, nova pasta, renomear e apagar.
// Incluído por main.c.
#include "arquivos_ops.h"

enum { ACT_COPY, ACT_CUT, ACT_PASTE, ACT_FOLDER, ACT_RENAME, ACT_DELETE, ACT_CANCEL, ACT_ITEMS };

static char clip[OPS_PATH];   // o que foi copiado ou recortado
static bool clip_move;
static char acting[OPS_PATH]; // o item em que o menu foi aberto
static char acting_dir[256];
static bool naming_new;
static int files_back = -1; // para onde o B da tela de Arquivos volta, enquanto o menu dela está aberto

typedef struct {
	char from[OPS_PATH], folder[OPS_PATH];
	int what;
} FileJob;

static FileJob file_job;
static volatile bool file_busy, file_done;
static const char *volatile file_why;

static void *file_work(void *unused)
{
	(void)unused;
	WORK_SCOPE(ok);
	const char *why = "A dash está saindo";
	if (ok && file_job.what == ACT_DELETE)
		why = ops_remove(file_job.from, 0) ? "" : "Não consegui apagar tudo";
	else if (ok)
		why = ops_paste(file_job.from, file_job.folder, file_job.what == ACT_CUT);
	file_why = why;
	file_done = true;
	return NULL;
}

static void file_start(int what, const char *from, const char *folder)
{
	if (file_busy) {
		toast("Espere a ação anterior terminar");
		return;
	}
	file_job.what = what;
	snprintf(file_job.from, sizeof file_job.from, "%s", from);
	snprintf(file_job.folder, sizeof file_job.folder, "%s", folder);
	file_busy = true;
	file_done = false;
	pthread_t thread;
	if (pthread_create(&thread, NULL, file_work, NULL) != 0) {
		file_busy = false;
		toast("Sem memória para isso");
		return;
	}
	pthread_detach(thread);
	toast(what == ACT_DELETE ? "Apagando..." : "Copiando...");
}

// Chamar a cada quadro: conta o que a tarefa fez e relê a pasta.
static void file_check(void)
{
	if (!file_done)
		return;
	file_done = file_busy = false;
	toast(file_why[0] ? file_why : "Pronto");
	if (cwd[0]) {
		const int at = file_sel;
		browse(cwd);
		file_sel = at < file_count ? at : file_count ? file_count - 1 : 0;
	}
}

// nomes que o cartão aceita
static bool good_name(const char *name)
{
	return name[0] && strcmp(name, ".") && strcmp(name, "..") && !strpbrk(name, "\\/:*?\"<>|");
}

static void file_named(void)
{
	char clean[64];
	const char *start = typed + strspn(typed, " ");
	snprintf(clean, sizeof clean, "%s", start);
	for (size_t n = strlen(clean); n && clean[n - 1] == ' ';)
		clean[--n] = 0;
	char to[OPS_PATH];
	struct stat st;
	if (!good_name(clean) || !ops_join(to, acting_dir, clean))
		toast("Este nome não dá");
	else if (stat(to, &st) == 0)
		toast("Já existe um item com este nome");
	else if (naming_new ? mkdir(to, 0777) != 0 : rename(acting, to) != 0)
		toast("Não consegui gravar no cartão");
	else
		browse(acting_dir);
}

static void file_menu_open(void)
{
	if (!cwd[0] || pick) // na lista de unidades não há o que mexer
		return;
	acting[0] = 0;
	if (file_count && !ops_join(acting, cwd, files[file_sel].name))
		return;
	snprintf(acting_dir, sizeof acting_dir, "%s", cwd);
	// o menu e o teclado fecham de volta para os Arquivos
	files_back = under;
	under = FILES;
	open_panel(ACTIONS);
	confirm = -1;
}

static void file_choice(void)
{
	const int what = menu_sel;
	if ((what == ACT_COPY || what == ACT_CUT || what == ACT_RENAME || what == ACT_DELETE) && !acting[0]) {
		toast("A pasta está vazia");
		return;
	}
	if ((what == ACT_CUT || what == ACT_RENAME || what == ACT_DELETE) && ops_protected(acting)) {
		toast("Esta pasta é do desbloqueio ou da dash");
		return;
	}
	if (what == ACT_DELETE && confirm != what) {
		confirm = what;
		toast("Aperte A de novo para apagar. Não tem como desfazer");
		return;
	}
	view = under;
	confirm = -1;
	switch (what) {
	case ACT_COPY:
	case ACT_CUT:
		snprintf(clip, sizeof clip, "%s", acting);
		clip_move = what == ACT_CUT;
		toast("Agora vá até a pasta e escolha Colar");
		break;
	case ACT_PASTE:
		if (!clip[0])
			toast("Copie ou recorte alguma coisa antes");
		else {
			file_start(clip_move ? ACT_CUT : ACT_COPY, clip, acting_dir);
			if (clip_move)
				clip[0] = 0;
		}
		break;
	case ACT_FOLDER:
	case ACT_RENAME:
		naming_new = what == ACT_FOLDER;
		key_open(naming_new ? "Nova pasta" : files[file_sel].name);
		keys_for = KEYS_FILE;
		keys_title = naming_new ? "Nome da pasta" : "Novo nome";
		open_panel(KEYS);
		break;
	case ACT_DELETE:
		file_start(ACT_DELETE, acting, "");
		break;
	}
}
