// Testes de longe, pedidos pelo FTP: foto da tela, um controle de mentira que aperta botões, e o ensaio de um jogo.
#include "caminho.h"
#include "ensaio.h"
#include "porte.h"
#include "sistema_switch.h"

#include <stdlib.h>
#include <switch.h>

static void wait_ms(int ms)
{
	const struct timespec t = { .tv_sec = ms / 1000, .tv_nsec = ms % 1000 * 1000000l };
	nanosleep(&t, NULL);
}

// ---- foto ----

bool ensaio_foto(const char *path)
{
	enum { ROOM = 0x80000 };
	Result r = capsscInitialize();
	uint8_t *jpeg = malloc(ROOM);
	u64 size = 0;
	if (R_SUCCEEDED(r)) {
		r = jpeg ? capsscCaptureJpegScreenShot(&size, jpeg, ROOM, ViLayerStack_Screenshot, 1000000000) : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
		capsscExit();
	}
	bool ok = R_SUCCEEDED(r) && size && size <= ROOM;
	if (ok) {
		FILE *f = fopen(path, "wb");
		ok = f && fwrite(jpeg, 1, size, f) == size;
		if (f)
			ok = fclose(f) == 0 && ok;
	}
	free(jpeg);
	xsdk_log_write("ensaio: foto %s deu %x", path, r);
	return ok;
}

// ---- controle de mentira ----

// Liga um controle, aperta os botões por um instante e desliga. O console vê como um controle de verdade.
bool ensaio_aperta(u64 buttons)
{
	static u8 work[0x1000] __attribute__((aligned(0x1000)));
	static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
	pthread_mutex_lock(&one);
	HiddbgHdlsSessionId session = { 0 };
	HiddbgHdlsHandle pad = { 0 };
	Result r = hiddbgInitialize();
	if (R_SUCCEEDED(r)) {
		r = hiddbgAttachHdlsWorkBuffer(&session, work, sizeof work);
		if (R_SUCCEEDED(r)) {
			const HiddbgHdlsDeviceInfo device = { .deviceType = HidDeviceType_FullKey3, .npadInterfaceType = HidNpadInterfaceType_Bluetooth,
				.singleColorBody = 0xFFFFFFFF, .singleColorButtons = 0xFF000000, .colorLeftGrip = 0xFFFFFFFF, .colorRightGrip = 0xFFFFFFFF };
			r = hiddbgAttachHdlsVirtualDevice(&pad, &device);
			if (R_SUCCEEDED(r)) {
				HiddbgHdlsState state = { .battery_level = 4 };
				r = hiddbgSetHdlsState(pad, &state);
				wait_ms(800);
				state.buttons = buttons;
				if (R_SUCCEEDED(r))
					r = hiddbgSetHdlsState(pad, &state);
				wait_ms(120);
				state.buttons = 0;
				hiddbgSetHdlsState(pad, &state);
				wait_ms(400);
				hiddbgDetachHdlsVirtualDevice(pad);
			}
			hiddbgReleaseHdlsWorkBuffer(session);
		}
		hiddbgExit();
	}
	pthread_mutex_unlock(&one);
	xsdk_log_write("ensaio: apertar %llx deu %x", (unsigned long long)buttons, r);
	return R_SUCCEEDED(r);
}

// Um dedo de mentira: "x y" toca, "x y x2 y2" arrasta, "x y ms" segura.
static bool ensaio_toca(const char *what)
{
	int x = 0, y = 0, x2 = 0, y2 = 0;
	const int got = sscanf(what, "%d %d %d %d", &x, &y, &x2, &y2);
	if (got < 2 || R_FAILED(hiddbgInitialize()))
		return false;
	const bool drag = got == 4;
	const int steps = drag ? 24 : (got == 3 ? (x2 < 80 ? 80 : x2 > 5000 ? 5000 : x2) : 80) / 16;
	Result r = 0;
	for (int i = 0; i <= steps && R_SUCCEEDED(r); i++) {
		const HidTouchState finger = { .x = (u32)(drag ? x + (x2 - x) * i / steps : x), .y = (u32)(drag ? y + (y2 - y) * i / steps : y),
			.diameter_x = 15, .diameter_y = 15 };
		r = hiddbgSetTouchScreenAutoPilotState(&finger, 1);
		wait_ms(16);
	}
	hiddbgSetTouchScreenAutoPilotState(NULL, 0);
	wait_ms(50);
	hiddbgUnsetTouchScreenAutoPilotState();
	hiddbgExit();
	xsdk_log_write("ensaio: toque %s deu %x", what, r);
	return R_SUCCEEDED(r);
}

// ---- ensaio de um jogo ----
// Com o jogo na frente o FTP para, então ninguém comanda de longe: esta sequência anda sozinha e deixa tudo no registro e em fotos.

static volatile bool running;
static char wanted[256];
static volatile bool asked;
static int seconds;

const char *porte_abrir(void)
{
	if (!asked)
		return NULL;
	asked = false;
	return wanted;
}

static bool until_front(bool game, int ms)
{
	for (int t = 0; t < ms && casa_na_frente() != game; t += 50)
		wait_ms(50);
	return casa_na_frente() == game;
}

// O botão de verdade primeiro. Se ele não resolver, volta por dentro, para o console não ficar preso no jogo.
static bool home(bool game)
{
	ensaio_aperta(HiddbgNpadButton_Home);
	if (until_front(game, 8000))
		return true;
	xsdk_log_write("ensaio: o botao HOME nao funcionou, indo por dentro");
	casa_pede_home();
	until_front(game, 8000);
	return false;
}

static void *rehearse(void *unused)
{
	(void)unused;
	xsdk_log_write("ensaio: abrir %s", wanted);
	asked = true;
	bool front = until_front(true, 15000);
	if (!front) {
		// pode ser a escolha de perfil
		ensaio_foto("game:\\ensaio-0.jpg");
		ensaio_aperta(HidNpadButton_A);
		front = until_front(true, 15000);
	}
	if (front) {
		wait_ms(seconds * 1000);
		ensaio_foto("game:\\ensaio-1.jpg");
		if (!casa_na_frente())
			xsdk_log_write("ensaio: o jogo saiu da frente sozinho");
		else
			xsdk_log_write("ensaio: HOME no jogo %s", home(false) ? "voltou para a dash" : "falhou");
		wait_ms(2000);
		ensaio_foto("game:\\ensaio-2.jpg");
		if (casa_jogando()) {
			xsdk_log_write("ensaio: HOME na dash %s", home(true) ? "voltou para o jogo" : "falhou");
			wait_ms(5000);
			ensaio_foto("game:\\ensaio-3.jpg");
			if (casa_na_frente())
				xsdk_log_write("ensaio: HOME de novo %s", home(false) ? "voltou para a dash" : "falhou");
			casa_pede_fim();
			for (int t = 0; t < 25000 && casa_jogando(); t += 100)
				wait_ms(100);
			wait_ms(2000);
			ensaio_foto("game:\\ensaio-4.jpg");
		}
	} else
		xsdk_log_write("ensaio: o jogo nao abriu");
	xsdk_log_write("ensaio: fim, jogo %s", casa_jogando() ? "ainda aberto" : "fechado");
	running = false;
	return NULL;
}

const char *ensaio_jogo(const char *what)
{
	unsigned long long id = 0;
	int s = 15;
	if (sscanf(what, "%16llx %d", &id, &s) < 1 || !id)
		return "501 falta o jogo";
	if (!casa_ativa())
		return "451 so no lugar do menu HOME";
	if (running || casa_jogando())
		return "451 ja ha um jogo aberto";
	running = true;
	seconds = s < 1 ? 1 : s > 120 ? 120 : s;
	snprintf(wanted, sizeof wanted, "nx:\\%016llX\\jogo", id);
	pthread_t thread;
	if (pthread_create(&thread, NULL, rehearse, NULL) != 0) {
		running = false;
		return "451 sem memoria";
	}
	pthread_detach(thread);
	return "200 veja registro.txt";
}

// O mesmo para um homebrew: abre, espera, tira uma foto e sai pelo botão HOME.
static bool until_window(bool open, int ms)
{
	for (int t = 0; t < ms && casa_janela() != open; t += 50)
		wait_ms(50);
	return casa_janela() == open;
}

static void *rehearse_program(void *unused)
{
	(void)unused;
	xsdk_log_write("ensaio: abrir %s", wanted);
	asked = true;
	if (until_window(true, 15000)) {
		wait_ms(seconds * 1000);
		ensaio_foto("game:\\ensaio-1.jpg");
		if (!casa_janela())
			xsdk_log_write("ensaio: o programa fechou sozinho");
		if (casa_hospedando())
			casa_pede_fim(); // no lugar de um jogo o HOME só pausa
		else
			ensaio_aperta(HiddbgNpadButton_Home);
		if (!until_window(false, 25000)) {
			xsdk_log_write("ensaio: o botao HOME nao fechou, indo por dentro");
			casa_pede_home();
			until_window(false, 12000);
		}
		wait_ms(2000);
		ensaio_foto("game:\\ensaio-2.jpg");
	}
	xsdk_log_write("ensaio: fim, programa %s", casa_janela() ? "ainda aberto" : "fechado");
	running = false;
	return NULL;
}

// "15 switch/pasta/programa.nro"
static const char *ensaio_programa(const char *what)
{
	int s = 0, at = 0;
	if (sscanf(what, "%d %n", &s, &at) < 1 || !what[at])
		return "501 faltam os segundos e o programa";
	if (!casa_ativa())
		return "451 so no lugar do menu HOME";
	if (running || casa_jogando())
		return "451 ja ha algo aberto";
	running = true;
	seconds = s < 1 ? 1 : s > 120 ? 120 : s;
	snprintf(wanted, sizeof wanted, "hdd:\\%s", what + at + (what[at] == '/'));
	for (char *c = wanted; *c; c++)
		if (*c == '/')
			*c = '\\';
	pthread_t thread;
	if (pthread_create(&thread, NULL, rehearse_program, NULL) != 0) {
		running = false;
		return "451 sem memoria";
	}
	pthread_detach(thread);
	return "200 veja registro.txt";
}

// ---- por que um jogo não abre ----

// Tudo o que o sistema diz de cada jogo, em jogos.txt: onde estão os arquivos e se ele deixa abrir.
static bool describe_games(void)
{
	FILE *f = fopen("game:\\jogos.txt", "wb");
	if (!f)
		return false;
	Service ns;
	const bool open = R_SUCCEEDED(nsGetApplicationManagerInterface(&ns));
	NsApplicationRecord records[32];
	s32 got = 0;
	for (s32 at = 0; R_SUCCEEDED(nsListApplicationRecord(records, 32, at, &got)) && got > 0; at += got)
		for (s32 i = 0; i < got; i++) {
			const u64 id = records[i].application_id;
			fprintf(f, "%016llX estado %x evento %u versao %x", (unsigned long long)id, (unsigned)jogo_estado(id), records[i].last_event,
				nsCheckApplicationLaunchVersion(id));
			if (open)
				fprintf(f, " direitos %x", serviceDispatchIn(&ns, 39, id)); // CheckApplicationLaunchRights
			NsApplicationOccupiedSize size = { 0 };
			const Result r = nsCalculateApplicationOccupiedSize(id, &size);
			fprintf(f, " tamanho %x", r);
			for (size_t k = 0; R_SUCCEEDED(r) && k < sizeof size / 8; k++) {
				u64 v;
				memcpy(&v, size.unk_x0 + k * 8, 8);
				if (v)
					fprintf(f, " [%u]=%llx", (unsigned)k, (unsigned long long)v);
			}
			fputc('\n', f);
			NsApplicationContentMetaStatus parts[32];
			s32 count = 0;
			if (R_SUCCEEDED(nsListApplicationContentMetaStatus(id, 0, parts, 32, &count)))
				for (s32 k = 0; k < count; k++)
					fprintf(f, "  %016llX tipo %x lugar %u direitos %u versao %u\n", (unsigned long long)parts[k].application_id, parts[k].meta_type,
						parts[k].storageID, parts[k].rights_check, (unsigned)parts[k].version);
		}
	if (open)
		serviceClose(&ns);
	return fclose(f) == 0;
}

// ---- pedidos do FTP ----

const char *instala_ensaio_ficha(void);

const char *porte_site(const char *arg)
{
	if (!strcasecmp(arg, "FICHA"))
		return instala_ensaio_ficha();
	if (!strcasecmp(arg, "SHOT"))
		return ensaio_foto("game:\\tela.jpg") ? "200 tela.jpg" : "451 sem captura";
	if (!strcasecmp(arg, "HOME"))
		return ensaio_aperta(HiddbgNpadButton_Home) ? "200 apertado" : "451 nao apertou";
	if (!strcasecmp(arg, "GAMES"))
		return describe_games() ? "200 jogos.txt" : "451 nao gravou";
	if (!strncasecmp(arg, "GAME ", 5))
		return ensaio_jogo(arg + 5);
	if (!strncasecmp(arg, "TOUCH ", 6))
		return ensaio_toca(arg + 6) ? "200 tocado" : "451 nao tocou";
	if (!strncasecmp(arg, "NRO ", 4))
		return ensaio_programa(arg + 4);
	// reiniciar com um jogo aberto perderia o que a pessoa não salvou
	if (!strncasecmp(arg, "RUN ", 4) && casa_jogando())
		return "451 ha um jogo aberto";
	return NULL;
}
