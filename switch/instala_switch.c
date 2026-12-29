// Instala um .nsp do cartão, pelos serviços do próprio sistema (ncm, es e ns). Cada conteúdo é conferido com a soma que
// está na ficha. Não mexe em assinatura nenhuma: o que o console não aceita continua sem abrir.
#include "caminho.h"
#include "porte.h"
#include "sistema_switch.h"
#include "instala_nsp.h"
#include "ncz.h"
#include "web.h"
#include "../nossa-dash/work.h"

#include <pthread.h>
#include <stdlib.h>
#include <switch.h>

#define STORAGE NcmStorageId_SdCard
enum { PART = 0x100000, CNMT_MAX = 0x10000 };

static char file[WEB_URL], said[160];
static volatile bool busy, fresh;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void say(const char *format, const char *what, int n)
{
	pthread_mutex_lock(&lock);
	snprintf(said, sizeof said, format, what, n);
	fresh = true;
	pthread_mutex_unlock(&lock);
}

const char *instala_aviso(void)
{
	static char out[sizeof said];
	if (!fresh)
		return NULL;
	pthread_mutex_lock(&lock);
	memcpy(out, said, sizeof out);
	fresh = false;
	pthread_mutex_unlock(&lock);
	return out;
}

typedef struct {
	FILE *in;
	NcmContentStorage storage;
	NcmContentMetaDatabase db;
	u8 *part;
	u64 done, total;
	int shown;
	NcmContentId added[NSP_MAX]; // o que esta instalação gravou, para desfazer se parar no meio
	int added_count;
} Job;

// o contador do AES-CTR: 8 bytes do arquivo e a posição (em blocos de 16) do byte dentro do .nca
static void ncz_crypt(const uint8_t key[16], const uint8_t counter[8], uint64_t at, uint8_t *data, size_t n)
{
	u8 iv[16], skip[16] = { 0 };
	memcpy(iv, counter, 8);
	const u64 block = __builtin_bswap64(at >> 4);
	memcpy(iv + 8, &block, 8);
	Aes128CtrContext aes;
	aes128CtrContextCreate(&aes, key, iv);
	aes128CtrCrypt(&aes, skip, skip, (size_t)(at & 15));
	aes128CtrCrypt(&aes, data, data, n);
}

// Grava um conteúdo. hash == NULL só para a ficha, cujo nome é o começo da própria soma.
static const char *put(Job *j, const NspFile *from, const NcmContentId *id, const u8 *hash)
{
	static Ncz ncz;
	bool have = false;
	if (R_SUCCEEDED(ncmContentStorageHas(&j->storage, &have, id)) && have) {
		j->done += from->size;
		return NULL;
	}
	const bool packed = nsp_ends(from->name, ".ncz");
	u64 size = from->size;
	const u64 before = j->done;
	if (packed) {
		if (!ncz_open(&ncz, j->in, from->at, from->size, ncz_crypt) || !ncz_start(&ncz, from->at, from->size)) {
			ncz_close(&ncz);
			return "Não consegui ler este conteúdo comprimido (.ncz)";
		}
		size = ncz.size;
	}
	NcmPlaceHolderId hold;
	if (R_FAILED(ncmContentStorageGeneratePlaceHolderId(&j->storage, &hold)) || (!packed && fseeko(j->in, (off_t)from->at, SEEK_SET))) {
		if (packed)
			ncz_close(&ncz);
		return "Não consegui começar a gravar";
	}
	if (R_FAILED(ncmContentStorageCreatePlaceHolder(&j->storage, id, &hold, (s64)size))) {
		if (packed)
			ncz_close(&ncz);
		return "Não há espaço no cartão";
	}
	Sha256Context sha;
	sha256ContextCreate(&sha);
	const char *why = NULL;
	for (u64 at = 0; !why && at < size;) {
		const size_t n = size - at < PART ? (size_t)(size - at) : PART;
		if (work_closing())
			why = "A instalação parou porque a dash ia sair";
		else if ((packed ? ncz_read(&ncz, from->at, from->size, j->part, n) : fread(j->part, 1, n, j->in)) != n)
			why = "Não consegui ler o arquivo";
		else if (R_FAILED(ncmContentStorageWritePlaceHolder(&j->storage, &hold, at, j->part, n)))
			why = "Não consegui gravar. Veja o espaço no cartão";
		else {
			sha256ContextUpdate(&sha, j->part, n);
			at += n;
			j->done = before + (u64)((double)from->size * at / size);
			const int percent = (int)(j->done * 100 / (j->total ? j->total : 1));
			if (percent >= j->shown + 5) {
				j->shown = percent;
				say("%s: %d%%", "Instalando", percent);
			}
		}
	}
	if (packed)
		ncz_close(&ncz);
	u8 sum[SHA256_HASH_SIZE];
	sha256ContextGetHash(&sha, sum);
	if (!why && (hash ? memcmp(sum, hash, sizeof sum) : memcmp(sum, id->c, sizeof id->c)))
		why = "O arquivo está corrompido: a conferência não bateu";
	if (!why && R_FAILED(ncmContentStorageRegister(&j->storage, id, &hold)))
		why = "O sistema não aceitou o conteúdo";
	if (why)
		ncmContentStorageDeletePlaceHolder(&j->storage, &hold);
	else
		j->added[j->added_count++] = *id;
	return why;
}

// A ficha vem cifrada dentro do próprio conteúdo; quem abre é o sistema.
static size_t read_cnmt(Job *j, const NcmContentId *id, u8 *out)
{
	static char where[FS_MAX_PATH];
	FsFileSystem fs;
	FsDir dir;
	size_t size = 0;
	if (R_FAILED(ncmContentStorageGetPath(&j->storage, where, sizeof where, id)) ||
		R_FAILED(fsOpenFileSystem(&fs, FsFileSystemType_ContentMeta, where)))
		return 0;
	if (R_SUCCEEDED(fsFsOpenDirectory(&fs, "/", FsDirOpenMode_ReadFiles, &dir))) {
		static FsDirectoryEntry e;
		s64 got = 0;
		while (!size && R_SUCCEEDED(fsDirRead(&dir, &got, 1, &e)) && got == 1) {
			if (!nsp_ends(e.name, ".cnmt") || e.file_size > CNMT_MAX)
				continue;
			static char path[FS_MAX_PATH];
			snprintf(path, sizeof path, "/%.700s", e.name);
			FsFile f;
			u64 read = 0;
			if (R_SUCCEEDED(fsFsOpenFile(&fs, path, FsOpenMode_Read, &f))) {
				if (R_SUCCEEDED(fsFileRead(&f, 0, out, (u64)e.file_size, FsReadOption_None, &read)) && read == (u64)e.file_size)
					size = (size_t)read;
				fsFileClose(&f);
			}
		}
		fsDirClose(&dir);
	}
	fsFsClose(&fs);
	return size;
}

// Os tickets que vêm no .nsp vão para o sistema do mesmo jeito que o instalador dele faz.
static bool import_tickets(Job *j, const NspFile *files, int count)
{
	bool ok = true;
	Service es;
	for (int i = 0; ok && i < count; i++) {
		if (!nsp_ends(files[i].name, ".tik"))
			continue;
		char cert[sizeof files[i].name + 2];
		snprintf(cert, sizeof cert, "%.*s.cert", (int)strlen(files[i].name) - 4, files[i].name);
		int k = 0;
		while (k < count && strcasecmp(files[k].name, cert))
			k++;
		static u8 tik[0x1000], chain[0x1000];
		ok = k < count && files[i].size <= sizeof tik && files[k].size <= sizeof chain && !fseeko(j->in, (off_t)files[i].at, SEEK_SET) &&
			fread(tik, 1, files[i].size, j->in) == files[i].size && !fseeko(j->in, (off_t)files[k].at, SEEK_SET) &&
			fread(chain, 1, files[k].size, j->in) == files[k].size && R_SUCCEEDED(smGetService(&es, "es"));
		if (ok) {
			ok = R_SUCCEEDED(serviceDispatch(&es, 1,
				.buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In, SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
				.buffers = { { tik, files[i].size }, { chain, files[k].size } }));
			serviceClose(&es);
		}
	}
	return ok;
}

typedef struct {
	NcmContentMetaKey key;
	u8 storage_id, pad[7];
} Record;

// Põe o título na lista do console: todas as partes dele que estão no cartão e na memória.
bool instala_registro(u64 app)
{
	static Record records[512];
	static NcmContentMetaKey keys[256];
	int n = 0;
	static const NcmStorageId places[] = { NcmStorageId_SdCard, NcmStorageId_BuiltInUser };
	for (int p = 0; p < 2; p++) {
		NcmContentMetaDatabase db;
		if (R_FAILED(ncmOpenContentMetaDatabase(&db, places[p])))
			continue;
		s32 total = 0, got = 0;
		if (R_SUCCEEDED(ncmContentMetaDatabaseList(&db, &total, &got, keys, 256, NcmContentMetaType_Unknown, app, 0, UINT64_MAX, NcmContentInstallType_Full)))
			for (int i = 0; i < got && n < 512; i++)
				records[n++] = (Record){ .key = keys[i], .storage_id = (u8)places[p] };
		ncmContentMetaDatabaseClose(&db);
	}
	Service ns;
	if (!n || R_FAILED(nsGetApplicationManagerInterface(&ns)))
		return false;
	serviceDispatchIn(&ns, 27, app); // DeleteApplicationRecord: só o registro, para gravar a lista nova
	const struct {
		u8 event, pad[7];
		u64 app;
	} in = { .event = 3, .app = app }; // 3: instalado
	const Result r = serviceDispatchIn(&ns, 16, in, .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
		.buffers = { { records, (size_t)n * sizeof *records } });
	serviceClose(&ns);
	xsdk_log_write("instalar: registro %016llX com %d partes deu %x", (unsigned long long)app, n, r);
	return R_SUCCEEDED(r);
}

// Um título: a ficha, os conteúdos dela, a entrada no banco e o registro.
static const char *install_title(Job *j, const NspFile *files, int count, const NspFile *meta)
{
	NcmContentId meta_id;
	if (!nsp_id(meta->name, meta_id.c))
		return "Este .nsp tem um nome de conteúdo que não entendo";
	const char *why = put(j, meta, &meta_id, NULL);
	if (why)
		return why;
	static u8 c[CNMT_MAX], data[CNMT_MAX];
	const size_t n = read_cnmt(j, &meta_id, c);
	if (!cnmt_ok(c, n))
		return "Não consegui ler a ficha deste .nsp";
	const u64 title = le64(c);
	const u32 version = le32(c + 8);
	const u8 type = c[0xC];
	const size_t ext = le16(c + 0xE), contents = le16(c + 0x10), metas = le16(c + 0x12);
	const u8 *list = c + CNMT_HEADER + ext;

	NcmContentMetaHeader *head = (NcmContentMetaHeader *)data;
	size_t at = sizeof *head;
	memcpy(data + at, c + CNMT_HEADER, ext);
	at += ext;
	NcmContentInfo own = { .content_id = meta_id, .size_low = (u32)meta->size, .size_high = (u8)(meta->size >> 32), .content_type = NcmContentType_Meta };
	memcpy(data + at, &own, sizeof own);
	at += sizeof own;
	int stored = 1;
	for (size_t i = 0; i < contents; i++) {
		const u8 *one = list + i * CNMT_CONTENT;
		NcmContentInfo info;
		memcpy(&info, one + SHA256_HASH_SIZE, sizeof info);
		if (info.content_type == NcmContentType_DeltaFragment) // pedaços de diferença: o console não precisa
			continue;
		int k = 0;
		u8 id[16];
		while (k < count && !(nsp_id(files[k].name, id) && !memcmp(id, info.content_id.c, 16)))
			k++;
		if (k == count || !(nsp_ends(files[k].name, ".nca") || nsp_ends(files[k].name, ".ncz")))
			return "Falta um conteúdo dentro do arquivo";
		why = put(j, &files[k], &info.content_id, one);
		if (why)
			return why;
		memcpy(data + at, &info, sizeof info);
		at += sizeof info;
		stored++;
	}
	const size_t rest = metas * CNMT_META + (type == NcmContentMetaType_Patch ? le32(c + CNMT_HEADER + 0xC) : 0);
	if (at + rest > sizeof data)
		return "A ficha deste .nsp é grande demais";
	memcpy(data + at, list + contents * CNMT_CONTENT, rest);
	at += rest;
	*head = (NcmContentMetaHeader){ .extended_header_size = (u16)ext, .content_count = (u16)stored, .content_meta_count = (u16)metas, .attributes = c[0x14] };

	if (!import_tickets(j, files, count))
		return "O sistema não aceitou o ticket deste .nsp";
	const NcmContentMetaKey key = { .id = title, .version = version, .type = type, .install_type = NcmContentInstallType_Full };
	if (R_FAILED(ncmContentMetaDatabaseSet(&j->db, &key, data, at)) || R_FAILED(ncmContentMetaDatabaseCommit(&j->db)))
		return "Não consegui registrar o conteúdo";
	j->added_count = 0; // a partir daqui o banco aponta para eles
	// de quem é: o próprio aplicativo, ou o que a atualização e o extra dizem na ficha
	const u64 app = type == NcmContentMetaType_Application ? title : le64(c + CNMT_HEADER);
	return instala_registro(app) ? NULL : "Gravou, mas não entrou na lista de jogos. Tente instalar de novo";
}

static const char *install(Job *j)
{
	static NspFile files[NSP_MAX];
	const int count = nsp_index(j->in, files);
	if (count < 0)
		return "Este arquivo não é um .nsp inteiro";
	int metas = 0;
	for (int i = 0; i < count; i++) {
		if (nsp_ends(files[i].name, ".nca") || nsp_ends(files[i].name, ".ncz"))
			j->total += files[i].size;
		metas += nsp_ends(files[i].name, ".cnmt.nca");
	}
	if (!metas)
		return "Este .nsp não tem nada para instalar";
	for (int i = 0; i < count; i++)
		if (nsp_ends(files[i].name, ".cnmt.nca")) {
			const char *why = install_title(j, files, count, &files[i]);
			if (why)
				return why;
		}
	return NULL;
}

static void *run(void *unused)
{
	(void)unused;
	WORK_SCOPE(ok);
	static Job j;
	memset(&j, 0, sizeof j);
	const char *why = "Não consegui abrir o arquivo";
	bool ncm = false, storage = false, db = false;
	if (ok) {
		j.in = strncasecmp(file, "http://", 7) ? fopen(file, "rb") : web_file(file);
		if (j.in)
			setvbuf(j.in, NULL, _IOFBF, 0x40000);
		j.part = malloc(PART);
	}
	if (j.in && j.part) {
		why = "O sistema não deixou instalar";
		ncm = R_SUCCEEDED(ncmInitialize());
		storage = ncm && R_SUCCEEDED(ncmOpenContentStorage(&j.storage, STORAGE));
		db = storage && R_SUCCEEDED(ncmOpenContentMetaDatabase(&j.db, STORAGE));
		if (db)
			why = install(&j);
	}
	for (int i = 0; why && i < j.added_count; i++)
		ncmContentStorageDelete(&j.storage, &j.added[i]);
	xsdk_log_write("instalar: %s", why ? why : "pronto");
	say("%s", why ? why : "Instalado. O jogo aparece na lista em instantes", 0);
	if (db)
		ncmContentMetaDatabaseClose(&j.db);
	if (storage)
		ncmContentStorageClose(&j.storage);
	if (ncm)
		ncmExit();
	if (j.in)
		fclose(j.in);
	free(j.part);
	busy = false;
	return NULL;
}

bool porte_arquivo_grande(const char *path, long long size)
{
	return R_SUCCEEDED(fsdevCreateFile(porte_caminho(path), (size_t)size, FsCreateOption_BigFile));
}

bool instala_ocupada(void)
{
	return busy;
}

bool instala_comecar(const char *path)
{
	if (busy)
		return false;
	busy = true;
	snprintf(file, sizeof file, "%s", path);
	xsdk_log_write("instalar: %s", path + (strlen(path) > 120 ? strlen(path) - 120 : 0));
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x20000);
	pthread_t thread;
	const bool ok = pthread_create(&thread, &attr, run, NULL) == 0;
	pthread_attr_destroy(&attr);
	if (ok)
		pthread_detach(thread);
	else
		busy = false;
	return ok;
}
