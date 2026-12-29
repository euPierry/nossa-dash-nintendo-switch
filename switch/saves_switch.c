// Os saves: o serviço fs diz quais existem, e cada um é montado como um disco "save:".
#include "saves.h"
#include "saves_copia.h"
#include "sistema_switch.h"
#include "../nossa-dash/work.h"
#include <switch.h>
#include <time.h>

extern void xsdk_log_write(const char *format, ...);
bool title_of(NacpStruct *nacp, char out[64]); // sistema_switch.c
bool instala_ocupada(void);

#define BACKUPS "hdd:\\nossa-dash\\saves"

int saves_listar(SaveItem *out, int max)
{
	FsSaveDataInfoReader reader;
	if (R_FAILED(fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User)))
		return 0;
	NsApplicationControlData *data = malloc(sizeof *data);
	const bool accounts = R_SUCCEEDED(accountInitialize(AccountServiceType_System));
	static FsSaveDataInfo infos[32];
	s64 got = 0;
	int n = 0;
	while (data && n < max && !work_closing() && R_SUCCEEDED(fsSaveDataInfoReaderRead(&reader, infos, 32, &got)) && got > 0)
		for (s64 i = 0; i < got && n < max; i++) {
			const FsSaveDataInfo *info = &infos[i];
			if (info->save_data_type != FsSaveDataType_Account && info->save_data_type != FsSaveDataType_Device)
				continue;
			SaveItem *s = &out[n++];
			*s = (SaveItem){ .app = info->application_id, .size = info->size };
			if (info->save_data_type == FsSaveDataType_Account)
				memcpy(s->user, info->uid.uid, sizeof s->user);
			u64 size = 0;
			if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_CacheOnly, s->app, data, sizeof *data, &size)) &&
				R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, s->app, data, sizeof *data, &size)))
				size = 0;
			if (size < sizeof data->nacp || !title_of(&data->nacp, s->game))
				snprintf(s->game, sizeof s->game, "Jogo %016llX", (unsigned long long)s->app);
			snprintf(s->who, sizeof s->who, "%s", info->save_data_type == FsSaveDataType_Device ? "Console" : "Outro perfil");
			AccountProfile profile;
			if (accounts && info->save_data_type == FsSaveDataType_Account && R_SUCCEEDED(accountGetProfile(&profile, info->uid))) {
				AccountProfileBase base;
				if (R_SUCCEEDED(accountProfileGet(&profile, NULL, &base)))
					snprintf(s->who, sizeof s->who, "%.*s", (int)sizeof base.nickname, base.nickname);
				accountProfileClose(&profile);
			}
		}
	if (accounts)
		accountExit();
	fsSaveDataInfoReaderClose(&reader);
	free(data);
	return n;
}

// um nome que o cartão aceita
static void safe(char *out, size_t room, const char *text)
{
	snprintf(out, room, "%s", text);
	for (char *c = out; *c; c++)
		if (strchr("\\/:*?\"<>|", *c) || (unsigned char)*c < 32)
			*c = '_';
	for (size_t n = strlen(out); n && (out[n - 1] == ' ' || out[n - 1] == '.');)
		out[--n] = 0;
}

static void game_folder(const SaveItem *s, char out[OPS_PATH])
{
	char name[48];
	safe(name, sizeof name, s->game);
	snprintf(out, OPS_PATH, BACKUPS "\\%s [%016llX]", name, (unsigned long long)s->app);
}

static int newest_first(const void *a, const void *b)
{
	return strcmp(((const SaveBackup *)b)->name, ((const SaveBackup *)a)->name);
}

int saves_backups(const SaveItem *save, SaveBackup *out, int max)
{
	char folder[OPS_PATH];
	game_folder(save, folder);
	DIR *d = opendir(folder);
	int n = 0;
	for (struct dirent *e; d && n < max && (e = readdir(d)) != NULL;)
		if (e->d_name[0] != '.' && strlen(e->d_name) < sizeof out->name)
			strcpy(out[n++].name, e->d_name);
	if (d)
		closedir(d);
	qsort(out, (size_t)n, sizeof *out, newest_first);
	return n;
}

static const char *mount(const SaveItem *s, bool writing)
{
	if (casa_jogando())
		return "Feche o jogo aberto antes";
	if (instala_ocupada())
		return "Espere a instalação terminar";
	AccountUid uid;
	memcpy(uid.uid, s->user, sizeof s->user);
	Result r;
	if (!s->user[0] && !s->user[1])
		r = fsdevMountDeviceSaveData("save", s->app);
	else if (writing)
		r = fsdevMountSaveData("save", s->app, uid);
	else
		r = fsdevMountSaveDataReadOnly("save", s->app, uid);
	if (R_FAILED(r))
		xsdk_log_write("saves: montar %016llX deu %x", (unsigned long long)s->app, r);
	return R_FAILED(r) ? "O sistema não deixou abrir este save" : NULL;
}

// copia o save montado para uma pasta nova no cartão
static const char *keep(const SaveItem *s, const char *suffix, char to[OPS_PATH])
{
	char folder[OPS_PATH], name[96], who[40];
	game_folder(s, folder);
	mkdir(BACKUPS, 0777);
	mkdir(folder, 0777);
	const time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	safe(who, sizeof who, s->who);
	const size_t at = strftime(name, sizeof name, "%Y-%m-%d %H.%M.%S ", &tm);
	snprintf(name + at, sizeof name - at, "%s%s", who, suffix);
	if (!ops_join(to, folder, name))
		return "O caminho ficou longo demais";
	if (!ops_copy_tree("save:\\", to, 0)) {
		ops_remove(to, 0);
		return "Não consegui copiar o save. Veja o espaço no cartão";
	}
	return NULL;
}

const char *saves_guardar(const SaveItem *save)
{
	const char *why = mount(save, false);
	if (why)
		return why;
	char to[OPS_PATH];
	why = keep(save, "", to);
	fsdevUnmountDevice("save");
	xsdk_log_write("saves: backup de %016llX: %s", (unsigned long long)save->app, why ? why : "pronto");
	return why;
}

static bool commit(void)
{
	return R_SUCCEEDED(fsdevCommitDevice("save"));
}

const char *saves_restaurar(const SaveItem *save, const char *backup)
{
	char folder[OPS_PATH], from[OPS_PATH], before[OPS_PATH];
	game_folder(save, folder);
	if (!ops_join(from, folder, backup))
		return "O caminho ficou longo demais";
	const char *why = mount(save, true);
	if (why)
		return why;
	// antes de mexer, guarda o que está lá
	why = keep(save, " (antes de restaurar)", before);
	if (!why && !save_replace(from, "save:\\", commit)) {
		why = save_replace(before, "save:\\", commit) ? "Não coube ou deu erro. O save ficou como estava"
			: "Deu erro. O save antigo está no backup \"antes de restaurar\"";
	}
	fsdevUnmountDevice("save");
	xsdk_log_write("saves: restaurar %016llX: %s", (unsigned long long)save->app, why ? why : "pronto");
	return why;
}
