// Os jogos instalados: a lista do sistema (ns) e o banco de conteúdos (ncm).
#include "gestor.h"
#include "sistema_switch.h"
#include "../nossa-dash/work.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern void xsdk_log_write(const char *format, ...);
bool instala_registro(u64 app);
bool instala_ocupada(void);
bool title_of(NacpStruct *nacp, char out[64]); // sistema_switch.c: abre os nomes comprimidos dos jogos novos

// O que o jogo ocupa em cada armazenamento: 4 entradas de 0x20 bytes (onde, jogo, atualização, extras).
static void occupied(u64 id, GestorJogo *j)
{
	NsApplicationOccupiedSize size;
	if (R_FAILED(nsCalculateApplicationOccupiedSize(id, &size)))
		return;
	for (int i = 0; i < 4; i++) {
		const u8 *e = size.unk_x0 + i * 0x20;
		u64 parts[3];
		memcpy(parts, e + 8, sizeof parts);
		const u64 sum = parts[0] + parts[1] + parts[2];
		j->size += sum;
		if (sum && e[0] == NcmStorageId_SdCard)
			j->sd = true;
	}
}

int gestor_listar(GestorJogo *out, int max)
{
	NsApplicationControlData *data = malloc(sizeof *data);
	NsApplicationRecord records[32];
	s32 got = 0;
	int n = 0;
	for (s32 at = 0; data && !work_closing() && R_SUCCEEDED(nsListApplicationRecord(records, 32, at, &got)) && got > 0; at += got)
		for (s32 i = 0; i < got && n < max && !work_closing(); i++) {
			GestorJogo *j = &out[n++];
			*j = (GestorJogo){ .id = records[i].application_id };
			const u32 flags = jogo_estado(j->id);
			j->card = flags & JOGO_CARTUCHO;
			j->files = flags & (JOGO_ABRE | JOGO_CARTUCHO_DENTRO);
			occupied(j->id, j);
			static NsApplicationContentMetaStatus parts[256];
			s32 count = 0;
			if (R_SUCCEEDED(nsListApplicationContentMetaStatus(j->id, 0, parts, 256, &count)))
				for (s32 k = 0; k < count; k++) {
					if (!parts[k].storageID)
						continue; // conhecido, mas não instalado
					if (parts[k].meta_type == NcmContentMetaType_Patch)
						j->update = true;
					else if (parts[k].meta_type == NcmContentMetaType_AddOnContent)
						j->extras++;
				}
			u64 size = 0;
			if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_CacheOnly, j->id, data, sizeof *data, &size)) &&
				R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, j->id, data, sizeof *data, &size)))
				size = 0;
			if (size >= sizeof data->nacp) {
				if (!title_of(&data->nacp, j->name))
					j->name[0] = 0;
				snprintf(j->version, sizeof j->version, "%.15s", data->nacp.display_version);
			}
			if (!j->name[0])
				snprintf(j->name, sizeof j->name, "Jogo %016llX", (unsigned long long)j->id);
		}
	free(data);
	return n;
}

static const char *busy_why(void)
{
	if (casa_jogando())
		return "Feche o jogo aberto antes";
	if (instala_ocupada())
		return "Espere a instalação terminar";
	return NULL;
}

const char *gestor_apagar(uint64_t id)
{
	const char *why = busy_why();
	if (why)
		return why;
	Result r = nsDeleteApplicationCompletely(id);
	if (R_FAILED(r)) {
		// só o nome na lista, sem arquivos: tira o registro
		const u32 flags = jogo_estado(id);
		Service ns;
		if (!(flags & (JOGO_ABRE | JOGO_CARTUCHO)) && R_SUCCEEDED(nsGetApplicationManagerInterface(&ns))) {
			const u64 app = id;
			r = serviceDispatchIn(&ns, 27, app); // DeleteApplicationRecord
			serviceClose(&ns);
		}
	}
	xsdk_log_write("jogos: apagar %016llX deu %x", (unsigned long long)id, r);
	return R_SUCCEEDED(r) ? NULL : "O sistema não deixou apagar";
}

const char *gestor_apagar_extras(uint64_t id)
{
	const char *why = busy_why();
	if (why)
		return why;
	if (R_FAILED(ncmInitialize()))
		return "O sistema não deixou apagar";
	static const NcmStorageId places[] = { NcmStorageId_SdCard, NcmStorageId_BuiltInUser };
	static NcmContentMetaKey keys[256];
	static NcmContentInfo infos[64];
	int removed = 0;
	bool failed = false;
	for (int p = 0; p < 2; p++) {
		NcmContentMetaDatabase db;
		NcmContentStorage storage;
		if (R_FAILED(ncmOpenContentMetaDatabase(&db, places[p])))
			continue;
		if (R_FAILED(ncmOpenContentStorage(&storage, places[p]))) {
			ncmContentMetaDatabaseClose(&db);
			continue;
		}
		s32 total = 0, got = 0;
		if (R_SUCCEEDED(ncmContentMetaDatabaseList(&db, &total, &got, keys, 256, NcmContentMetaType_Unknown, id, 0, UINT64_MAX, NcmContentInstallType_Full)))
			for (s32 i = 0; i < got; i++) {
				if (keys[i].type != NcmContentMetaType_Patch && keys[i].type != NcmContentMetaType_AddOnContent)
					continue;
				s32 n = 0;
				for (s32 from = 0; R_SUCCEEDED(ncmContentMetaDatabaseListContentInfo(&db, &n, infos, 64, &keys[i], from)) && n > 0; from += n)
					for (s32 k = 0; k < n; k++)
						ncmContentStorageDelete(&storage, &infos[k].content_id);
				if (R_SUCCEEDED(ncmContentMetaDatabaseRemove(&db, &keys[i])))
					removed++;
				else
					failed = true;
			}
		if (R_FAILED(ncmContentMetaDatabaseCommit(&db)))
			failed = true;
		ncmContentStorageClose(&storage);
		ncmContentMetaDatabaseClose(&db);
	}
	// a lista do console precisa ficar só com o que sobrou
	if (removed && !instala_registro(id))
		failed = true;
	ncmExit();
	xsdk_log_write("jogos: atualização e extras de %016llX: %d apagados%s", (unsigned long long)id, removed, failed ? ", com erro" : "");
	return failed ? "Não consegui apagar tudo" : removed ? NULL : "Não achei atualização nem extra";
}
