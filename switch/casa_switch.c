// A dash no lugar do menu HOME: abre, pausa e fecha jogos, atende o botão HOME, dorme e desliga.
// Tudo roda na thread da tela, chamado a cada quadro. Com um jogo na frente, a dash para aqui e só espera os avisos do sistema.
#include "caminho.h"
#include "porte.h"
#include "sistema_switch.h"
#include "../nossa-dash/system.h"
#include "../nossa-dash/work.h"

#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

void porte_entrada(uint64_t id); // main.c

// avisos do sistema que a libnx não lista (switchbrew.org, Applet Manager)
enum { MSG_HOME = 20, MSG_POWER = 22, MSG_SLEEP_HOT = 27, MSG_SLEEP_BATTERY = 28, MSG_AUTO_SLEEP = 29, MSG_TV_OFF = 32, MSG_NO_CARD = 33, MSG_LAUNCH = 34 };
// pedidos dos outros programas do sistema, como o menu que aparece ao segurar HOME
enum { ASK_MAGIC = 0x534D4153, ASK_HOME = 2, ASK_SLEEP = 3, ASK_OFF = 5, ASK_RESTART = 6, ASK_CLOSE = 100 }; // o 100 é nosso: o menu rápido pede para fechar o jogo

#define TRIES "game:\\partidas.txt"
#define SECOND 1000000000ull

static AppletApplication game;
static volatile bool playing; // há um jogo aberto, na frente ou em pausa
static volatile bool away;    // o jogo está na frente
static volatile bool wants_home, wants_close;
static volatile bool window_open; // uma janela do sistema, ou um homebrew, está por cima da dash
static bool wants_next, to_start;
static bool hosting; // o "jogo" aberto é um .nro rodando no lugar dele, com a memória toda
static u64 game_id;

bool casa_ativa(void) { return appletGetAppletType() == AppletType_SystemApplet; }

bool casa_jogando(void) { return playing; }
bool casa_na_frente(void) { return away; }
bool casa_janela(void) { return window_open || hosting; }
bool casa_hospedando(void) { return hosting; }
void casa_pede_home(void) { wants_home = true; }
void casa_pede_fim(void) { wants_close = true; }
uint64_t casa_jogo_aberto(void) { return !playing ? 0 : hosting ? 1 : game_id; }

static void note(const char *what, Result r)
{
	if (R_FAILED(r))
		xsdk_log_write("casa: %s deu %x", what, r);
}

bool porte_inicio(void)
{
	const bool r = to_start;
	to_start = false;
	return r;
}

// Os primeiros avisos ficam no registro: é por eles que se sabe se um botão chegou até aqui.
static void heard(const char *from, u32 what)
{
	static int written;
	if (written < 200) {
		written++;
		xsdk_log_write("casa: %s %u", from, (unsigned)what);
	}
}

// ---- avisos ----

bool casa_jogando(void);

static void hear(void)
{
	AppletStorage storage;
	while (R_SUCCEEDED(appletPopFromGeneralChannel(&storage))) {
		u32 head[4] = { 0 };
		const bool ok = R_SUCCEEDED(appletStorageRead(&storage, 0, head, sizeof head)) && head[0] == ASK_MAGIC;
		appletStorageClose(&storage);
		if (!ok)
			continue;
		heard("pedido", head[2]);
		if (head[2] == ASK_CLOSE)
			wants_close = true;
		else if (head[2] == ASK_HOME)
			wants_home = true;
		else if (head[2] == ASK_SLEEP)
			note("dormir", appletStartSleepSequence(true));
		else if (head[2] == ASK_OFF)
			note("desligar", appletStartShutdownSequence());
		else if (head[2] == ASK_RESTART)
			note("reiniciar", appletStartRebootSequence());
	}
	u32 message;
	while (R_SUCCEEDED(appletGetMessage(&message))) {
		heard("aviso", message);
		switch (message) {
		case MSG_HOME:
			wants_home = true;
			break;
		case MSG_POWER:
		case MSG_SLEEP_HOT:
		case MSG_SLEEP_BATTERY:
		case MSG_TV_OFF:
			note("dormir", appletStartSleepSequence(true));
			break;
		case MSG_AUTO_SLEEP:
			// na dash ele não dorme sozinho: a tela escurece e o FTP continua. Com um jogo aberto, dorme como antes.
			if (casa_jogando())
				note("dormir", appletStartSleepSequence(true));
			break;
		case MSG_NO_CARD:
			// a dash vive no cartão: sem ele não há o que mostrar
			note("desligar", appletStartShutdownSequence());
			break;
		case MSG_LAUNCH:
			wants_next = true;
			break;
		default:
			appletProcessMessage(message); // modo portátil ou TV e o resto que a libnx já sabe tratar
		}
	}
}

static void come_back(void)
{
	away = false;
	note("voltar para a dash", appletRequestToGetForeground());
}

static void go_to_game(void)
{
	const Result r = appletApplicationRequestForApplicationToGetForeground(&game);
	note("voltar para o jogo", r);
	away = R_SUCCEEDED(r);
}

static void host_cleanup(void);
#define ANSWER "game:\\abriu.txt"

static void game_over(void)
{
	// é o Join que descobre por que o jogo fechou
	appletApplicationJoin(&game);
	const AppletApplicationExitReason reason = appletApplicationGetExitReason(&game);
	const Result why = serviceDispatch(&game.s, 30); // GetResult, o número por trás do motivo
	appletApplicationClose(&game);
	playing = false;
	if (hosting) {
		hosting = false;
		host_cleanup();
		char said[256] = "";
		FILE *f = fopen(ANSWER, "rb");
		if (f) {
			said[fread(said, 1, sizeof said - 1, f)] = 0;
			fclose(f);
			said[strcspn(said, "\n")] = 0;
		}
		xsdk_log_write("casa: abridor disse %s", said[0] ? said : "nada");
	}
	xsdk_log_write("casa: %016llX fechou, motivo %d (%x, %04u-%04u)", (unsigned long long)game_id, (int)reason, why, 2000 + R_MODULE(why), R_DESCRIPTION(why));
	if (why == MAKERESULT(128, 35)) // o sistema nem chegou a abrir
		porte_avisa("O sistema não deixou este jogo abrir");
	else if (reason == AppletApplicationExitReason_Unexpected)
		porte_avisa("O jogo fechou por causa de um erro");
	if (away)
		come_back();
}

static void close_game(void)
{
	if (!playing)
		return;
	appletApplicationTerminateAllLibraryApplets(&game);
	note("fechar o jogo", appletApplicationRequestExit(&game));
	if (R_FAILED(eventWait(&game.StateChangedEvent, 15 * SECOND)))
		note("forçar o fim do jogo", appletApplicationTerminate(&game));
	game_over();
}

// ---- abrir ----

// Uma janela do sistema (perfis, homebrew): a dash espera ela fechar. HOME fecha.
static void run_window(AppletHolder *window)
{
	Result r = appletHolderStart(window);
	note("abrir a janela", r);
	bool closing = false;
	while (R_SUCCEEDED(r) && !appletHolderCheckFinished(window)) {
		hear();
		if ((wants_home || wants_next) && !closing) {
			closing = true;
			appletHolderRequestExitOrTerminate(window, 5 * SECOND);
		}
		wants_home = false;
		svcSleepThread(20000000);
	}
	if (R_SUCCEEDED(r))
		appletHolderJoin(window);
}

void casa_voltou_da_janela(void)
{
	hear();
	wants_home = false;
}

// O jogo precisa receber quem vai jogar. Com um perfil só ou um escolhido,
// é ele; senão a pessoa escolhe. false: desistiu.
static bool choose_user(u64 id, AccountUid *user)
{
	// quem foi escolhido nos perfis da dash entra direto; sem escolha e com mais de um, o sistema pergunta
	if (perfis_uid_escolhido(user))
		return true;
	AccountUid users[ACC_USER_LIST_SIZE];
	s32 count = 0;
	Result r = accountInitialize(AccountServiceType_System);
	if (R_SUCCEEDED(r))
		r = accountListAllUsers(users, ACC_USER_LIST_SIZE, &count);
	note("perfis", r);
	bool ok = false;
	if (R_SUCCEEDED(r) && count == 1) {
		*user = users[0];
		ok = true;
	} else if (R_SUCCEEDED(r)) {
		PselUserSelectionSettings settings = { 0 };
		r = pselShowUserSelectorForLauncher(user, &settings, id);
		note("escolher o perfil", r);
		ok = R_SUCCEEDED(r) && accountUidIsValid(user);
	}
	accountExit();
	// o que foi apertado com a janela aberta não vale mais
	hear();
	wants_home = false;
	return ok;
}

// O menu original cria o espaço dos saves antes de abrir um jogo; sem isso o jogo fecha com erro.
static void ensure_save(u64 id, u64 owner, const AccountUid *user, FsSaveDataType type, u64 size, u64 journal)
{
	if (!size)
		return;
	const FsSaveDataSpaceId space = type == FsSaveDataType_Temporary ? FsSaveDataSpaceId_Temporary : FsSaveDataSpaceId_User;
	FsSaveDataAttribute which = { .application_id = id, .save_data_type = (u8)type, .save_data_rank = FsSaveDataRank_Primary };
	if (user)
		which.uid = *user;
	FsFileSystem there;
	if (R_SUCCEEDED(fsOpenSaveDataFileSystem(&there, space, &which))) {
		fsFsClose(&there);
		return;
	}
	const FsSaveDataCreationInfo how = {
		.save_data_size = (s64)size, .journal_size = (s64)journal, .available_size = 0x4000, .owner_id = owner, .save_data_space_id = (u8)space };
	const bool picture = type != FsSaveDataType_Bcat;
	const FsSaveDataMetaInfo meta = { .size = picture ? 0x40060 : 0, .type = picture ? FsSaveDataMetaType_Thumbnail : FsSaveDataMetaType_None };
	const Result r = fsCreateSaveDataFileSystem(&which, &how, &meta);
	xsdk_log_write("casa: criar save tipo %d deu %x", (int)type, r);
}

// O armazenamento temporário é descartável e o menu da Nintendo limpa o que sobra. Sem essa limpeza, um resto de
// uma queda fez o Zelda fechar sozinho logo ao abrir.
static void limpar_temporario(u64 id)
{
	FsSaveDataInfoReader reader;
	if (R_FAILED(fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_Temporary)))
		return;
	u64 velhos[8];
	int n = 0;
	FsSaveDataInfo info;
	s64 lidos = 0;
	while (n < 8 && R_SUCCEEDED(fsSaveDataInfoReaderRead(&reader, &info, 1, &lidos)) && lidos == 1)
		if (info.application_id == id && info.save_data_type == FsSaveDataType_Temporary)
			velhos[n++] = info.save_data_id;
	fsSaveDataInfoReaderClose(&reader);
	for (int i = 0; i < n; i++)
		note("limpar temporario", fsDeleteSaveDataFileSystemBySaveDataSpaceId(FsSaveDataSpaceId_Temporary, velhos[i]));
}

// Enquanto o jogo carrega, o processador vai a 1785 MHz (o mesmo que o sistema usa em carregamentos), pelo sys-clk.
// Só se ninguém escolheu um perfil no menu; volta depois de 30 s.
static volatile bool acelerando;

static bool sysclk_abre(Service *s)
{
	Handle h;
	const SmServiceName nome = smEncodeName("sys:clk");
	// se dá para registrar o nome, o sys-clk não está rodando, e pedir o serviço travaria
	if (R_SUCCEEDED(smRegisterService(&h, nome, false, 1))) {
		svcCloseHandle(h);
		smUnregisterService(nome);
		return false;
	}
	return R_SUCCEEDED(smGetService(s, "sys:clk"));
}

static bool sysclk_forcadas(Service *s, u32 forcadas[3])
{
	struct {
		u8 ligado;
		u64 programa;
		u32 perfil;
		u32 freqs[3], reais[3], forcadas[3], temps[3];
		s32 energia[2];
		u32 ram[2];
	} c;
	if (R_FAILED(serviceDispatchOut(s, 2, c)))
		return false;
	memcpy(forcadas, c.forcadas, sizeof c.forcadas);
	return true;
}

static Result sysclk_cpu(Service *s, u32 hz)
{
	const struct {
		u32 modulo, hz;
	} a = { 0, hz };
	return serviceDispatchIn(s, 8, a);
}

enum { CPU_CARGA = 1785000000 };

static void *soltar(void *unused)
{
	(void)unused;
	svcSleepThread(30 * SECOND);
	Service s;
	if (sysclk_abre(&s)) {
		u32 f[3];
		// se GPU ou memória estão forçadas, a pessoa escolheu um perfil nesse meio tempo: deixa como está
		if (sysclk_forcadas(&s, f) && f[0] == CPU_CARGA && !f[1] && !f[2])
			sysclk_cpu(&s, 0);
		serviceClose(&s);
	}
	acelerando = false;
	return NULL;
}

static void acelerar_carga(void)
{
	Service s;
	if (acelerando || !sysclk_abre(&s))
		return;
	u32 f[3];
	pthread_t thread;
	if (sysclk_forcadas(&s, f) && !f[0] && !f[1] && !f[2] && R_SUCCEEDED(sysclk_cpu(&s, CPU_CARGA))) {
		acelerando = true;
		if (pthread_create(&thread, NULL, soltar, NULL) == 0)
			pthread_detach(thread);
		else {
			sysclk_cpu(&s, 0);
			acelerando = false;
		}
		xsdk_log_write("casa: processador no modo de carregamento");
	}
	serviceClose(&s);
}

static bool start(AppletApplication *next, u64 id)
{
	appletUnlockForeground();
	acelerar_carga();
	const Result r = appletApplicationStart(next);
	xsdk_log_write("casa: abrir %016llX deu %x", (unsigned long long)id, r);
	if (R_FAILED(r)) {
		appletApplicationClose(next);
		return false;
	}
	game = *next;
	game_id = id;
	playing = true;
	porte_entrada(id); // o jogo carrega enquanto a animação passa
	go_to_game();
	return true;
}

static bool push_user(AppletApplication *next, const AccountUid *user)
{
	struct {
		u32 magic;
		u8 chosen, pad[3];
		AccountUid user;
		u8 rest[0x70];
	} who = { .magic = 0xC79497CA, .chosen = 1, .user = *user };
	_Static_assert(sizeof who == 0x88, "tamanho que o jogo espera");
	AppletStorage storage;
	Result r = appletCreateStorage(&storage, sizeof who);
	if (R_FAILED(r))
		return false;
	r = appletStorageWrite(&storage, 0, &who, sizeof who);
	if (R_SUCCEEDED(r))
		r = appletApplicationPushLaunchParameter(next, AppletLaunchParameterKind_PreselectedUser, &storage);
	else
		appletStorageClose(&storage);
	note("passar o perfil", r);
	return R_SUCCEEDED(r);
}

void casa_jogo(u64 id)
{
	static u64 asked;
	static u64 asked_at;
	if (playing && id == game_id && !hosting) {
		go_to_game();
		return;
	}
	const u64 now = armTicksToNs(armGetSystemTick());
	if (playing && (asked != id || now - asked_at > 8 * SECOND)) {
		asked = id;
		asked_at = now;
		porte_avisa("Outro jogo está em pausa. Aperte A de novo para fechar ele e abrir este");
		return;
	}
	asked = 0;
	// a lista do console guarda jogos que já não têm os arquivos: abrir um deles só faria a tela piscar
	const u32 have = jogo_estado(id);
	if (have && !(have & (JOGO_ABRE | JOGO_CARTUCHO_DENTRO))) {
		xsdk_log_write("casa: %016llX sem os arquivos, estado %x", (unsigned long long)id, (unsigned)have);
		porte_avisa(have & JOGO_CARTUCHO ? "Coloque o cartucho deste jogo no console" : "Este jogo está na lista, mas não está instalado");
		return;
	}
	NsApplicationControlData *data = malloc(sizeof *data);
	u64 size = 0;
	if (!data || R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, id, data, sizeof *data, &size)) || size < sizeof data->nacp) {
		free(data);
		porte_avisa("Não consegui ler este jogo. Se for cartucho, veja se ele está no console");
		return;
	}
	const NacpStruct *n = &data->nacp;
	AccountUid user = { 0 };
	const bool needs_user = n->startup_user_account != 0;
	if (needs_user && !choose_user(id, &user)) {
		free(data);
		return;
	}
	close_game();
	const Result version = nsCheckApplicationLaunchVersion(id);
	note("conferir a versão do jogo", version);
	if (version == MAKERESULT(16, 624)) {
		porte_avisa("Falta a atualização deste jogo, e sem ela o sistema não abre ele");
		free(data);
		return;
	}
	note("preparar o jogo", nsTouchApplication(id));
	limpar_temporario(id);
	if (needs_user)
		ensure_save(id, n->save_data_owner_id, &user, FsSaveDataType_Account, n->user_account_save_data_size, n->user_account_save_data_journal_size);
	ensure_save(id, n->save_data_owner_id, NULL, FsSaveDataType_Device, n->device_save_data_size, n->device_save_data_journal_size);
	ensure_save(id, n->save_data_owner_id, NULL, FsSaveDataType_Temporary, n->temporary_storage_size, 0);
	ensure_save(id, n->save_data_owner_id, NULL, FsSaveDataType_Cache, n->cache_storage_size, n->cache_storage_journal_size);
	ensure_save(id, 0x010000000000000C, NULL, FsSaveDataType_Bcat, n->bcat_delivery_cache_storage_size, 0x200000);
	free(data);
	AppletApplication next;
	const Result r = appletCreateApplication(&next, id);
	note("criar o jogo", r);
	if (R_FAILED(r) || (needs_user && !push_user(&next, &user))) {
		if (R_SUCCEEDED(r))
			appletApplicationClose(&next);
		porte_avisa("Este jogo não abriu");
		return;
	}
	if (!start(&next, id))
		porte_avisa("Este jogo não abriu");
}

// Uma janela do sistema que não recebe nada além do começo de sempre.
static Result open_window(AppletId which, u32 version, const void *data, size_t size, const void *more, size_t more_size)
{
	AppletHolder window;
	Result r = appletCreateLibraryApplet(&window, which, LibAppletMode_AllForeground);
	if (R_FAILED(r))
		return r;
	LibAppletArgs args;
	libappletArgsCreate(&args, version);
	r = libappletArgsPush(&args, &window);
	if (R_SUCCEEDED(r) && size)
		r = libappletPushInData(&window, data, size);
	if (R_SUCCEEDED(r) && more_size)
		r = libappletPushInData(&window, more, more_size);
	if (R_SUCCEEDED(r)) {
		window_open = true;
		run_window(&window);
		window_open = false;
	}
	appletHolderClose(&window);
	return r;
}

// Parear e pôr os controles em ordem, como nas configurações do menu original.
void casa_controles(void)
{
	HidLaControllerSupportArg arg;
	hidLaCreateControllerSupportArg(&arg);
	HidLaControllerSupportArgV3 old = { .hdr = arg.hdr };
	const bool newer = hosversionAtLeast(8, 0, 0);
	arg.hdr.player_count_max = newer ? 8 : 4;
	HidLaControllerSupportArgPrivate about = { .private_size = sizeof about, .arg_size = newer ? sizeof arg : sizeof old, .flag0 = 1, .flag1 = 1,
		.mode = HidLaControllerSupportMode_ShowControllerSupport };
	hidGetSupportedNpadStyleSet(&about.npad_style_set);
	HidNpadJoyHoldType hold = HidNpadJoyHoldType_Vertical;
	hidGetNpadJoyHoldType(&hold);
	about.npad_joy_hold_type = hold;
	const u32 version = hosversionAtLeast(11, 0, 0) ? 8 : newer ? 7 : hosversionAtLeast(6, 0, 0) ? 5 : hosversionAtLeast(3, 0, 0) ? 4 : 3;
	note("controles", open_window(AppletId_LibraryAppletController, version, &about, sizeof about, newer ? (const void *)&arg : &old, about.arg_size));
}

// ---- um .nro direto ----

// A janela da eShop é um programa até certa versão do sistema e outro nas novas (no 23.5 é o segundo): o abridor vai nos dois.
#define ASK "game:\\abrir.txt"

static const u8 opener_old[] = {
#embed "abridor-010000000000100B.nsp"
};
static const u8 opener_new[] = {
#embed "abridor-0100000000001042.nsp"
};
static const struct {
	const char *folder, *mark;
	const u8 *data;
	size_t size;
} openers[] = { { "hdd:\\atmosphere\\contents\\010000000000100B", "game:\\abridor.txt", opener_old, sizeof opener_old },
	{ "hdd:\\atmosphere\\contents\\0100000000001042", "game:\\abridor-novo.txt", opener_new, sizeof opener_new } };

static bool same_opener(int k, const char *file)
{
	u8 part[4096];
	FILE *f = fopen(file, "rb");
	size_t at = 0, n;
	while (f && (n = fread(part, 1, sizeof part, f)) > 0 && at + n <= openers[k].size && !memcmp(part, openers[k].data + at, n))
		at += n;
	const bool same = f && at == openers[k].size && fgetc(f) == EOF;
	if (f)
		fclose(f);
	return same;
}

// O abridor vai dentro da dash e se instala sozinho. O que já estiver lá fica guardado.
static bool ensure_opener(void)
{
	bool all = true;
	mkdir("hdd:\\atmosphere\\contents", 0777);
	for (int k = 0; k < 2; k++) {
		char file[128], fresh[128], before[128];
		snprintf(file, sizeof file, "%s\\exefs.nsp", openers[k].folder);
		snprintf(fresh, sizeof fresh, "%s\\exefs-novo.nsp", openers[k].folder);
		snprintf(before, sizeof before, "%s\\exefs-antes.nsp", openers[k].folder);
		if (same_opener(k, file))
			continue;
		struct stat st;
		mkdir(openers[k].folder, 0777);
		if (stat(file, &st) == 0 && stat(openers[k].mark, &st) != 0)
			rename(file, before);
		FILE *f = fopen(fresh, "wb");
		bool ok = f && fwrite(openers[k].data, 1, openers[k].size, f) == openers[k].size;
		ok = f && fclose(f) == 0 && ok;
		remove(file);
		ok = ok && rename(fresh, file) == 0;
		f = ok ? fopen(openers[k].mark, "w") : NULL;
		if (f)
			fclose(f);
		xsdk_log_write("casa: abridor %d %s", k, ok ? "instalado" : "nao gravou");
		all = all && ok;
	}
	return all;
}

// ---- um .nro com a memória toda ----

// Como o "segurar R" do Atmosphère: o abridor entra, só enquanto o programa abre, no lugar do código de um jogo instalado.
// O jogo, o que foi salvo e o cartucho não são tocados. Se algo parar no meio, a próxima partida da dash tira.
#define HOSTED "game:\\hospede.txt"
#define PLACEHOLDER 0x0100000000ABCDE0ull

static const u8 opener_app[] = {
#embed "aplicativo.nsp"
};

static void host_paths(u64 id, char *folder, char *file, char *before, size_t size)
{
	snprintf(folder, size, "hdd:\\atmosphere\\contents\\%016llX", (unsigned long long)id);
	snprintf(file, size, "%s\\exefs.nsp", folder);
	snprintf(before, size, "%s\\exefs-antes.nsp", folder);
}

static void host_cleanup(void)
{
	unsigned long long id = 0;
	FILE *f = fopen(HOSTED, "r");
	if (!f)
		return;
	const bool said = fscanf(f, "%llx", &id) == 1;
	fclose(f);
	char folder[96], file[128], before[128];
	host_paths(id, folder, file, before, sizeof file);
	struct stat st;
	if (said) {
		remove(file);
		if (stat(before, &st) == 0)
			rename(before, file);
		rmdir(folder); // só sai se ficou vazia
	}
	if (!said || stat(file, &st) != 0 || stat(before, &st) != 0)
		remove(HOSTED);
}

static bool host_install(u64 id)
{
	u8 *copy = malloc(sizeof opener_app);
	if (!copy)
		return false;
	memcpy(copy, opener_app, sizeof opener_app);
	const u64 mine = PLACEHOLDER;
	int put = 0;
	for (size_t i = 0; i + 8 <= sizeof opener_app; i++)
		if (!memcmp(copy + i, &mine, 8)) {
			memcpy(copy + i, &id, 8);
			put++;
			i += 7;
		}
	char folder[96], file[128], before[128];
	host_paths(id, folder, file, before, sizeof file);
	mkdir("hdd:\\atmosphere\\contents", 0777);
	mkdir(folder, 0777);
	// o caderno vem antes: se a luz cair, ele diz o que desfazer
	FILE *f = fopen(HOSTED, "w");
	bool ok = put && f && fprintf(f, "%016llx\n", (unsigned long long)id) > 0;
	ok = f && fclose(f) == 0 && ok;
	struct stat st;
	if (ok && stat(file, &st) == 0)
		ok = stat(before, &st) != 0 && rename(file, before) == 0;
	f = ok ? fopen(file, "wb") : NULL;
	ok = f && fwrite(copy, 1, sizeof opener_app, f) == sizeof opener_app;
	ok = f && fclose(f) == 0 && ok;
	free(copy);
	if (!ok)
		host_cleanup();
	return ok;
}

// O primeiro jogo instalado que o sistema deixa abrir.
static u64 find_host(void)
{
	NsApplicationRecord records[32];
	s32 n = 0, at = 0;
	while (R_SUCCEEDED(nsListApplicationRecord(records, 32, at, &n)) && n > 0) {
		for (int i = 0; i < n; i++)
			if (R_SUCCEEDED(nsCheckApplicationLaunchVersion(records[i].application_id)))
				return records[i].application_id;
		at += n;
	}
	return 0;
}

// Pede a memória toda quem vem com bibliotecas ao lado (os carregadores de jogos de Android) ou um memoria.txt.
static bool needs_memory(const char *path)
{
	// DESLIGADO: no console o "am" do sistema abortou assim que o programa entrou no lugar do jogo (2128-0007).
	// Só volta a valer quando a causa for entendida; para testar, criar nossa-dash/memoria-cheia-teste.txt.
	struct stat on;
	if (stat("game:\\memoria-cheia-teste.txt", &on) != 0)
		return false;
	char folder[512];
	snprintf(folder, sizeof folder, "%s", path);
	char *cut = strrchr(folder, '\\');
	if (!cut)
		return false;
	*cut = 0;
	const char *name = strrchr(folder, '\\');
	if (!name || !strcasecmp(name + 1, "switch"))
		return false;
	DIR *d = opendir(folder);
	bool yes = false;
	for (struct dirent *e; d && !yes && (e = readdir(d)) != NULL;) {
		const size_t len = strlen(e->d_name);
		yes = !strcasecmp(e->d_name, "lib") || !strcasecmp(e->d_name, "memoria.txt") || (len > 3 && !strcasecmp(e->d_name + len - 3, ".so"));
	}
	if (d)
		closedir(d);
	return yes;
}

// Com o pedido já gravado. false: não deu, e o pedido continua lá para o jeito comum.
static bool start_hosted(void)
{
	const u64 id = find_host();
	if (!id || !host_install(id)) {
		xsdk_log_write("casa: sem onde abrir com a memoria toda");
		return false;
	}
	remove(ANSWER);
	nsTouchApplication(id);
	AppletApplication next;
	const Result r = appletCreateApplication(&next, id);
	note("abrir com a memoria toda", r);
	hosting = true;
	if (R_FAILED(r) || !start(&next, id)) {
		hosting = false;
		host_cleanup();
		return false;
	}
	// o abridor apaga o pedido assim que entra; daí o jogo volta a ser o jogo
	struct stat st;
	for (int i = 0; i < 200 && stat(ASK, &st) == 0; i++)
		svcSleepThread(50000000);
	xsdk_log_write("casa: programa %s", stat(ASK, &st) != 0 ? "entrou" : "nao entrou em 10 s");
	host_cleanup();
	return true;
}

void casa_programa(const char *path)
{
	struct stat st;
	if (stat(path, &st) != 0) {
		xsdk_log_write("casa: nao achei %s", path);
		porte_avisa("Este programa não está mais no cartão");
		return;
	}
	if (playing) {
		// os dois juntos não cabem na memória
		static u64 asked_at;
		const u64 now = armTicksToNs(armGetSystemTick());
		if (!asked_at || now - asked_at > 8 * SECOND) {
			asked_at = now;
			porte_avisa("Há um jogo em pausa. Aperte A de novo para fechar ele e abrir este programa");
			return;
		}
		asked_at = 0;
		close_game();
	}
	remove(ANSWER);
	FILE *f = ensure_opener() ? fopen(ASK, "wb") : NULL;
	if (f)
		fprintf(f, "%s\n\"%s\"\n", porte_caminho(path), porte_caminho(path));
	if (!f || fclose(f) != 0) {
		porte_avisa("Não consegui gravar no cartão. Veja se há espaço");
		return;
	}
	xsdk_log_write("casa: abrir %s", path);
	if (needs_memory(path)) {
		if (start_hosted())
			return;
		porte_avisa("Para este programa é preciso ter um jogo instalado");
		remove(ASK);
		return;
	}
	const Result r = open_window(AppletId_LibraryAppletShop, 0x10000, NULL, 0, NULL, 0);
	unsigned result = 0;
	f = fopen(ANSWER, "rb");
	const bool answered = f && fscanf(f, "%x", &result) == 1;
	if (f)
		fclose(f);
	const bool started = stat(ASK, &st) != 0; // o abridor apaga o pedido assim que lê
	remove(ASK);
	xsdk_log_write("casa: programa fechou, janela %x, abridor %s %x", r, answered ? "respondeu" : started ? "nao respondeu" : "nem comecou", result);
	if (R_FAILED(r) || !started || (answered && R_MODULE(result) == Module_HomebrewLoader))
		porte_avisa("Este programa não abriu");
}

// Um programa pediu para abrir outro.
static void launch_asked(void)
{
	wants_next = false;
	AppletApplication next;
	const Result r = appletPopLaunchRequestedApplication(&next);
	note("pedido para abrir outro", r);
	if (R_FAILED(r))
		return;
	u64 id = 0;
	appletApplicationGetApplicationId(&next, &id);
	close_game();
	start(&next, id);
}

static void pump(void)
{
	hear();
	if (playing && appletApplicationCheckFinished(&game))
		game_over();
	if (wants_next)
		launch_asked();
	if (wants_close) {
		wants_close = false;
		close_game();
	}
	if (wants_home) {
		wants_home = false;
		if (playing && away) {
			come_back();
			porte_avisa("Jogo em pausa. Aperte HOME para voltar a ele");
		} else if (playing) {
			go_to_game();
		} else {
			to_start = true;
		}
	}
}

// ---- cada quadro ----

void casa_quadro(void)
{
	static int frames;
	if (frames < 300 && ++frames == 300) // uns cinco segundos na tela: a partida deu certo
		remove(TRIES);
	pump();
	if (!away)
		return;
	// com o jogo na frente a dash não mexe no cartão nem gasta o processador
	work_quiet(3000);
	while (away) {
		svcSleepThread(30000000);
		pump();
	}
	work_resume();
}

bool casa_energia(bool restart)
{
	close_game();
	const Result r = restart ? appletStartRebootSequence() : appletStartShutdownSequence();
	note(restart ? "reiniciar" : "desligar", r);
	return R_SUCCEEDED(r);
}

// ---- partida ----

// Se a dash não chegar a ficar na tela em três partidas seguidas, ou se a pessoa segurar L, o menu original volta.
void casa_partida(PadState *pad)
{
	note("regras de descanso", appletLoadAndApplyIdlePolicySettings());
	host_cleanup();
	int tries = 0;
	FILE *f = fopen(TRIES, "r");
	if (f) {
		if (fscanf(f, "%d", &tries) != 1)
			tries = 0;
		fclose(f);
	}
	bool leave = tries >= 3;
	for (int i = 0; i < 40 && !leave; i++) {
		padUpdate(pad);
		leave = padGetButtons(pad) & HidNpadButton_L;
		svcSleepThread(25000000);
	}
	if (leave) {
		xsdk_log_write("casa: volta ao menu original, %d partidas sem sucesso", tries);
		remove(TRIES);
		system_set_autoboot(false);
		if (!system_autoboot()) {
			if (R_FAILED(appletStartRebootSequence()))
				spsmShutdown(true);
			svcSleepThread(30 * SECOND);
		}
	}
	f = fopen(TRIES, "w");
	if (f) {
		fprintf(f, "%d\n", tries + 1);
		fclose(f);
	}
	note("vir para a frente", appletRequestToGetForeground());
}
