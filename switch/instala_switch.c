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

// para a barra: a porcentagem, ou -1 sem instalação
static volatile int progress;

int instala_progresso(void)
{
	return busy ? progress : -1;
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
	// por arquivo do índice: a soma dele, se esta instalação o gravou e se algum título ficou com ele
	u8 sums[NSP_MAX][SHA256_HASH_SIZE];
	bool added[NSP_MAX], had[NSP_MAX], used[NSP_MAX];
	int logged;
	bool whole; // o servidor não entrega pedaços do arquivo
} Job;

// tickets e certificados, guardados quando a leitura passa por eles
enum { TICKETS = 16, TICKET_MAX = 0x1000 };
static struct {
	u8 data[TICKET_MAX];
	size_t size;
	int file;
} kept[TICKETS];
static int kept_count;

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

// Grava o conteúdo do arquivo i e confere com o nome dele, que é o começo da soma do .nca.
static const char *put(Job *j, const NspFile *files, int i)
{
	static Ncz ncz;
	const NspFile *from = &files[i];
	NcmContentId id;
	if (!nsp_id(from->name, id.c))
		return "Este arquivo tem um nome de conteúdo que não entendo";
	const u64 before = j->done;
	bool have = false;
	if (R_SUCCEEDED(ncmContentStorageHas(&j->storage, &have, &id)) && have) {
		j->had[i] = true;
		j->done += from->size;
		return NULL;
	}
	const bool packed = nsp_ends(from->name, ".ncz");
	u64 size = from->size;
	if (packed) {
		if (!ncz_open(&ncz, j->in, from->at, from->size, ncz_crypt)) {
			ncz_close(&ncz);
			return "Não consegui ler este conteúdo comprimido (.ncz)";
		}
		size = ncz.size;
	}
	const char *why = NULL;
	NcmPlaceHolderId hold;
	if (R_FAILED(ncmContentStorageGeneratePlaceHolderId(&j->storage, &hold)) || (!packed && fseeko(j->in, (off_t)from->at, SEEK_SET)))
		why = "Não consegui começar a gravar";
	else if (R_FAILED(ncmContentStorageCreatePlaceHolder(&j->storage, &id, &hold, (s64)size)))
		why = "Não há espaço no cartão";
	if (why) {
		if (packed)
			ncz_close(&ncz);
		return why;
	}
	Sha256Context sha;
	sha256ContextCreate(&sha);
	for (u64 at = 0; !why && at < size;) {
		const size_t n = size - at < PART ? (size_t)(size - at) : PART;
		if (work_closing())
			why = "A instalação parou porque a dash ia sair";
		else if ((packed ? ncz_read(&ncz, j->part, n) : fread(j->part, 1, n, j->in)) != n)
			why = "Não consegui ler o arquivo";
		else if (R_FAILED(ncmContentStorageWritePlaceHolder(&j->storage, &hold, at, j->part, n)))
			why = "Não consegui gravar. Veja o espaço no cartão";
		else {
			sha256ContextUpdate(&sha, j->part, n);
			at += n;
			j->done = before + (u64)((double)from->size * at / size);
			progress = (int)(j->done * 100 / (j->total ? j->total : 1));
			if (progress >= j->logged + 5) {
				j->logged = progress;
				xsdk_log_write("instalar: %d%%", j->logged);
			}
		}
	}
	if (packed)
		ncz_close(&ncz);
	sha256ContextGetHash(&sha, j->sums[i]);
	if (!why && memcmp(j->sums[i], id.c, sizeof id.c))
		why = "O arquivo está corrompido: a conferência não bateu";
	if (!why && R_FAILED(ncmContentStorageRegister(&j->storage, &id, &hold)))
		why = "O sistema não aceitou o conteúdo";
	if (why)
		ncmContentStorageDeletePlaceHolder(&j->storage, &hold);
	else
		j->added[i] = true;
	return why;
}

// A ficha vem cifrada dentro do próprio conteúdo; quem abre é o sistema.
static size_t read_cnmt(Job *j, const NcmContentId *id, u8 *out)
{
	static char where[FS_MAX_PATH];
	FsFileSystem fs;
	FsDir dir;
	size_t size = 0;
	Result r = ncmContentStorageGetPath(&j->storage, where, sizeof where, id);
	u64 program = 0;
	if (R_SUCCEEDED(r) && hosversionAtLeast(17, 0, 0)) // do 17 em diante o sistema quer saber de quem é o conteúdo
		r = ncmContentStorageGetProgramId(&j->storage, &program, id, FsContentAttributes_All);
	if (R_SUCCEEDED(r))
		r = fsOpenFileSystemWithId(&fs, program, FsFileSystemType_ContentMeta, where, FsContentAttributes_All);
	if (R_FAILED(r)) {
		xsdk_log_write("instalar: abrir a ficha deu %x (%s)", r, where);
		return 0;
	}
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
static bool import_tickets(const NspFile *files)
{
	bool ok = true;
	Service es;
	for (int i = 0; ok && i < kept_count; i++) {
		const char *name = files[kept[i].file].name;
		if (!nsp_ends(name, ".tik"))
			continue;
		char cert[128];
		snprintf(cert, sizeof cert, "%.*s.cert", (int)strlen(name) - 4, name);
		int k = 0;
		while (k < kept_count && strcasecmp(files[kept[k].file].name, cert))
			k++;
		ok = k < kept_count && R_SUCCEEDED(smGetService(&es, "es"));
		if (ok) {
			ok = R_SUCCEEDED(serviceDispatch(&es, 1,
				.buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In, SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
				.buffers = { { kept[i].data, kept[i].size }, { kept[k].data, kept[k].size } }));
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

// Um título: a ficha (já gravada), os conteúdos dela, a entrada no banco e o registro.
static const char *install_title(Job *j, const NspFile *files, int count, int meta)
{
	NcmContentId meta_id;
	nsp_id(files[meta].name, meta_id.c);
	static u8 c[CNMT_MAX], data[CNMT_MAX];
	const size_t n = read_cnmt(j, &meta_id, c);
	if (!cnmt_ok(c, n))
		return "Não consegui ler a ficha deste arquivo";
	const u64 title = le64(c);
	const u32 version = le32(c + 8);
	const u8 type = c[0xC];
	const size_t ext = le16(c + 0xE), contents = le16(c + 0x10), metas = le16(c + 0x12);
	const u8 *list = c + CNMT_HEADER + ext;

	NcmContentMetaHeader *head = (NcmContentMetaHeader *)data;
	size_t at = sizeof *head;
	memcpy(data + at, c + CNMT_HEADER, ext);
	at += ext;
	NcmContentInfo own = { .content_id = meta_id, .size_low = (u32)files[meta].size, .size_high = (u8)(files[meta].size >> 32), .content_type = NcmContentType_Meta };
	memcpy(data + at, &own, sizeof own);
	at += sizeof own;
	int stored = 1;
	static int mine[NSP_MAX];
	int mine_count = 0;
	mine[mine_count++] = meta;
	for (size_t i = 0; i < contents; i++) {
		const u8 *one = list + i * CNMT_CONTENT;
		NcmContentInfo info;
		memcpy(&info, one + SHA256_HASH_SIZE, sizeof info);
		if (info.content_type == NcmContentType_DeltaFragment) // pedaços de diferença: o console não precisa
			continue;
		int k = 0;
		u8 id[16];
		while (k < count && !((nsp_ends(files[k].name, ".nca") || nsp_ends(files[k].name, ".ncz")) && nsp_id(files[k].name, id) &&
			!memcmp(id, info.content_id.c, 16)))
			k++;
		if (k == count)
			return "Falta um conteúdo dentro do arquivo";
		if (!j->had[k] && memcmp(j->sums[k], one, SHA256_HASH_SIZE))
			return "O arquivo está corrompido: a conferência não bateu";
		mine[mine_count++] = k;
		memcpy(data + at, &info, sizeof info);
		at += sizeof info;
		stored++;
	}
	const size_t rest = metas * CNMT_META + (type == NcmContentMetaType_Patch ? le32(c + CNMT_HEADER + 0xC) : 0);
	if (at + rest > sizeof data)
		return "A ficha deste arquivo é grande demais";
	memcpy(data + at, list + contents * CNMT_CONTENT, rest);
	at += rest;
	*head = (NcmContentMetaHeader){ .extended_header_size = (u16)ext, .content_count = (u16)stored, .content_meta_count = (u16)metas, .attributes = c[0x14] };

	if (!import_tickets(files))
		return "O sistema não aceitou o ticket deste arquivo";
	const NcmContentMetaKey key = { .id = title, .version = version, .type = type, .install_type = NcmContentInstallType_Full };
	if (R_FAILED(ncmContentMetaDatabaseSet(&j->db, &key, data, at)) || R_FAILED(ncmContentMetaDatabaseCommit(&j->db)))
		return "Não consegui registrar o conteúdo";
	for (int i = 0; i < mine_count; i++) // a partir daqui o banco aponta para eles
		j->used[mine[i]] = true;
	// de quem é: o próprio aplicativo, ou o que a atualização e o extra dizem na ficha
	const u64 app = type == NcmContentMetaType_Application ? title : le64(c + CNMT_HEADER);
	return instala_registro(app) ? NULL : "Gravou, mas não entrou na lista de jogos. Tente instalar de novo";
}

static const NspFile *ordering;
static int by_position(const void *a, const void *b)
{
	const u64 x = ordering[*(const int *)a].at, y = ordering[*(const int *)b].at;
	return x < y ? -1 : x > y;
}

// Uma passada só, do começo ao fim: num servidor que não entrega pedaços, voltar atrás seria baixar tudo de novo.
static const char *install(Job *j, const NspFile *files, int count)
{
	static int order[NSP_MAX];
	int metas = 0;
	kept_count = 0;
	for (int i = 0; i < count; i++) {
		order[i] = i;
		if (nsp_ends(files[i].name, ".nca") || nsp_ends(files[i].name, ".ncz"))
			j->total += files[i].size;
		metas += nsp_ends(files[i].name, ".cnmt.nca");
	}
	if (!metas)
		return "Este arquivo não tem nada para instalar";
	// A ficha primeiro, quando o servidor entrega pedaços: se o console não abrir, se sabe antes de baixar o jogo.
	if (!j->whole)
		for (int i = 0; i < count; i++)
			if (nsp_ends(files[i].name, ".cnmt.nca")) {
				const char *why = put(j, files, i);
				if (why)
					return why;
				NcmContentId id;
				nsp_id(files[i].name, id.c);
				static u8 c[CNMT_MAX];
				if (!cnmt_ok(c, read_cnmt(j, &id, c)))
					return "O console não abriu a ficha deste arquivo (o código está no registro)";
			}
	ordering = files;
	qsort(order, (size_t)count, sizeof *order, by_position);
	for (int o = 0; o < count; o++) {
		const int i = order[o];
		if (j->added[i])
			continue; // a ficha, já gravada
		if (nsp_ends(files[i].name, ".nca") || nsp_ends(files[i].name, ".ncz")) {
			const char *why = put(j, files, i);
			if (why)
				return why;
		} else if ((nsp_ends(files[i].name, ".tik") || nsp_ends(files[i].name, ".cert")) && kept_count < TICKETS) {
			if (files[i].size > TICKET_MAX || fseeko(j->in, (off_t)files[i].at, SEEK_SET) ||
				fread(kept[kept_count].data, 1, files[i].size, j->in) != files[i].size)
				return "Não consegui ler o ticket";
			kept[kept_count].size = files[i].size;
			kept[kept_count++].file = i;
		}
	}
	for (int i = 0; i < count; i++)
		if (nsp_ends(files[i].name, ".cnmt.nca")) {
			const char *why = install_title(j, files, count, i);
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
		j.whole = j.in && !strncasecmp(file, "http://", 7) && !web_ranges(file);
	}
	if (j.in && j.part) {
		why = "O sistema não deixou instalar";
		ncm = R_SUCCEEDED(ncmInitialize());
		storage = ncm && R_SUCCEEDED(ncmOpenContentStorage(&j.storage, STORAGE));
		db = storage && R_SUCCEEDED(ncmOpenContentMetaDatabase(&j.db, STORAGE));
		if (db) {
			static NspFile files[NSP_MAX];
			// restos de uma instalação que foi interrompida
			ncmContentStorageCleanupAllPlaceHolder(&j.storage);
			say("%s", "Abrindo o arquivo...", 0);
			const int count = nsp_index(j.in, files);
			why = count < 0 ? "Este arquivo não é um .nsp inteiro" : install(&j, files, count);
			// o que foi gravado e nenhum título usa: diferenças, sobras ou uma instalação que parou
			for (int i = 0; i < count; i++) {
				NcmContentId id;
				if (j.added[i] && !j.used[i] && nsp_id(files[i].name, id.c))
					ncmContentStorageDelete(&j.storage, &id);
			}
		}
	}
	xsdk_log_write("instalar: %s%s", why ? why : "pronto", web_no_range ? " (servidor sem Range)" : "");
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

// Ensaio (SITE FICHA): abre as fichas do que já está instalado, pelo mesmo caminho da instalação. Só lê.
const char *instala_ensaio_ficha(void)
{
	static Job j;
	static u8 c[CNMT_MAX];
	static NcmContentMetaKey keys[64];
	static char out[64];
	static const NcmStorageId places[] = { NcmStorageId_SdCard, NcmStorageId_BuiltInUser };
	int tried = 0, good = 0;
	if (busy || R_FAILED(ncmInitialize()))
		return "451 ocupado";
	for (int p = 0; p < 2; p++) {
		if (R_FAILED(ncmOpenContentStorage(&j.storage, places[p])))
			continue;
		if (R_SUCCEEDED(ncmOpenContentMetaDatabase(&j.db, places[p]))) {
			s32 total = 0, got = 0;
			if (R_SUCCEEDED(ncmContentMetaDatabaseList(&j.db, &total, &got, keys, 64, NcmContentMetaType_Unknown, 0, 0, UINT64_MAX, NcmContentInstallType_Full)))
				for (int i = 0; i < got && tried < 8; i++) {
					NcmContentId id;
					if (keys[i].type < NcmContentMetaType_Application ||
						R_FAILED(ncmContentMetaDatabaseGetContentIdByType(&j.db, &id, &keys[i], NcmContentType_Meta)))
						continue;
					const size_t n = read_cnmt(&j, &id, c);
					const bool ok = cnmt_ok(c, n);
					tried++;
					good += ok;
					xsdk_log_write("ficha: %016llX tipo %x leu %d bytes, %s", (unsigned long long)keys[i].id, keys[i].type, (int)n, ok ? "ok" : "FALHOU");
				}
			ncmContentMetaDatabaseClose(&j.db);
		}
		ncmContentStorageClose(&j.storage);
	}
	ncmExit();
	snprintf(out, sizeof out, "200 %d de %d fichas", good, tried);
	return out;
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
	progress = 0;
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
