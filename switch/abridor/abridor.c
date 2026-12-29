// Abre um .nro direto pela dash, sem passar pelo menu de homebrew. Roda como miniaplicativo do sistema, no lugar da eShop,
// que no lado desbloqueado não funciona. A dash escreve em nossa-dash/abrir.txt o que abrir; ao fechar, volta para ela.
// O que cada .nro espera receber está em switchbrew.org/wiki/Homebrew_ABI.
#include <stdio.h>
#include <string.h>
#include <switch.h>

#define ASK "/nossa-dash/abrir.txt"
enum { PAGE = 0x1000, MAX_TEXT = 0x800 };

// Com NO_APLICATIVO ele roda no lugar de um jogo instalado e o programa fica com a memória de um jogo (casa_switch.c).
#ifdef NO_APLICATIVO
#define MY_TYPE AppletType_Application
#else
#define MY_TYPE AppletType_LibraryApplet
#endif

// o mínimo: a memória toda é do programa que vai abrir
u32 __nx_applet_type = MY_TYPE;
u32 __nx_applet_exit_mode = 1;
u32 __nx_fs_num_sessions = 1;
u32 __nx_fsdev_direntry_cache_size = 1;
bool __nx_fsdev_support_cwd = false;

static char path[MAX_TEXT], argv[MAX_TEXT], next_path[MAX_TEXT], next_argv[MAX_TEXT];
static u8 saved_tls[0x100];
static u8 *heap;
static u64 heap_size;
static Handle self;
static AccountUid user;
static Result last;

void __libnx_initheap(void)
{
	static char inner[0x8000];
	extern char *fake_heap_start, *fake_heap_end;
	fake_heap_start = inner;
	fake_heap_end = inner + sizeof inner;
}

void __appInit(void)
{
	if (R_FAILED(smInitialize()))
		svcExitProcess();
	if (R_SUCCEEDED(setsysInitialize())) {
		SetSysFirmwareVersion v;
		if (R_SUCCEEDED(setsysGetFirmwareVersion(&v)))
			hosversionSet(MAKEHOSVERSION(v.major, v.minor, v.micro));
		setsysExit();
	}
	if (R_FAILED(fsInitialize()))
		svcExitProcess();
	// o Atmosphère responde por esta função só dele
	u64 version;
	if (R_SUCCEEDED(splInitialize())) {
		if (R_SUCCEEDED(splGetConfig((SplConfigItem)65000, &version)))
			hosversionSet(hosversionGet() | BIT(31));
		splExit();
	}
}

void __appExit(void)
{
	fsExit();
	smExit();
}

// ---- o próprio processo ----

static void receive_self(void *arg)
{
	Handle session = (Handle)(uintptr_t)arg;
	void *base = armGetTls();
	hipcMakeRequestInline(base);
	s32 which = 0;
	if (R_SUCCEEDED(svcReplyAndReceive(&which, &session, 1, INVALID_HANDLE, UINT64_MAX))) {
		HipcParsedRequest r = hipcParseRequest(base);
		if (r.meta.num_copy_handles == 1)
			self = r.data.copy_handles[0];
	}
	svcCloseHandle(session);
}

// O núcleo só dá a um programa a chave dele mesmo por uma conversa: esta manda a chave para outra thread daqui.
static Result self_result;

static bool find_self(void)
{
	// o Atmosphère (Mesosphère) entrega direto; no lugar de um jogo a conversa abaixo não funciona
	u64 direct = 0;
	self_result = svcGetInfo(&direct, (InfoType)65001, INVALID_HANDLE, 0);
	if (R_SUCCEEDED(self_result) && direct) {
		self = (Handle)direct;
		return true;
	}
	static u8 stack[0x4000] __attribute__((aligned(PAGE)));
	Handle server, client;
	if (R_FAILED(svcCreateSession(&server, &client, 0, 0)))
		return false;
	Thread t;
	if (R_FAILED(threadCreate(&t, receive_self, (void *)(uintptr_t)server, stack, sizeof stack, 0x20, 0)) || R_FAILED(threadStart(&t)))
		return false;
	hipcMakeRequestInline(armGetTls(), .num_copy_handles = 1).copy_handles[0] = CUR_PROCESS_HANDLE;
	svcSendSyncRequest(client);
	svcCloseHandle(client);
	threadWaitForExit(&t);
	threadClose(&t);
	return self != INVALID_HANDLE;
}

// ---- ler e abrir ----

static bool open_file(FsFileSystem *sd, FsFile *f, const char *name)
{
	char full[FS_MAX_PATH] = "";
	strncpy(full, !strncmp(name, "sdmc:", 5) ? name + 5 : name, sizeof full - 1);
	return R_SUCCEEDED(fsFsOpenFile(sd, full, FsOpenMode_Read, f));
}

// Duas linhas: o arquivo e os argumentos.
static bool read_ask(FsFileSystem *sd)
{
	FsFile f;
	static char text[MAX_TEXT * 2];
	u64 got = 0;
	if (!open_file(sd, &f, ASK))
		return false;
	const Result r = fsFileRead(&f, 0, text, sizeof text - 1, FsReadOption_None, &got);
	fsFileClose(&f);
	// vale uma vez só
	fsFsDeleteFile(sd, ASK);
	if (R_FAILED(r))
		return false;
	text[got] = 0;
	char *second = strchr(text, '\n');
	if (!second)
		return false;
	*second++ = 0;
	second[strcspn(second, "\r\n")] = 0;
	if (strlen(text) >= sizeof path || strlen(second) >= sizeof argv)
		return false;
	strcpy(path, text);
	strcpy(argv, second);
	return path[0];
}

static u64 round_up(u64 n) { return (n + PAGE - 1) & ~(u64)(PAGE - 1); }

static bool read_program(FsFileSystem *sd, NroHeader *header)
{
	FsFile f;
	if (!open_file(sd, &f, path))
		return false;
	u64 got = 0;
	bool ok = R_SUCCEEDED(fsFileRead(&f, 0, heap, sizeof(NroStart) + sizeof *header, FsReadOption_None, &got)) && got == sizeof(NroStart) + sizeof *header;
	memcpy(header, heap + sizeof(NroStart), sizeof *header);
	const NroSegment *s = header->segments;
	ok = ok && header->magic == NROHEADER_MAGIC && header->size <= heap_size / 2 && round_up((u64)header->size + header->bss_size) < heap_size;
	// os três pedaços em ordem, inteiros e dentro do arquivo
	for (int i = 0; ok && i < 3; i++)
		ok = !(s[i].file_off & (PAGE - 1)) && !(s[i].size & (PAGE - 1)) && (u64)s[i].file_off + s[i].size <= header->size &&
			(!i || s[i].file_off >= s[i - 1].file_off + s[i - 1].size);
	ok = ok && R_SUCCEEDED(fsFileRead(&f, 0, heap, header->size, FsReadOption_None, &got)) && got == header->size;
	fsFileClose(&f);
	if (ok)
		memset(heap + header->size, 0, round_up((u64)header->size + header->bss_size) - header->size);
	return ok;
}

// Guarda tudo o que a dash do C espera achar igual, porque o programa sai de lá de dentro com exit().
u64 abridor_pilha;
Result abridor_entra(const void *config, u64 marker, void *entry);
__asm__(".section .text.abridor_entra, \"ax\", %progbits\n"
	".global abridor_entra\n.type abridor_entra, %function\n.align 2\n"
	"abridor_entra:\n"
	"	sub sp, sp, #0xA0\n"
	"	stp x29, x30, [sp, #0x00]\n	stp x19, x20, [sp, #0x10]\n	stp x21, x22, [sp, #0x20]\n	stp x23, x24, [sp, #0x30]\n"
	"	stp x25, x26, [sp, #0x40]\n	stp x27, x28, [sp, #0x50]\n"
	"	stp d8, d9, [sp, #0x60]\n	stp d10, d11, [sp, #0x70]\n	stp d12, d13, [sp, #0x80]\n	stp d14, d15, [sp, #0x90]\n"
	"	adrp x9, abridor_pilha\n	mov x10, sp\n	str x10, [x9, #:lo12:abridor_pilha]\n"
	"	blr x2\n"
	"	adrp x9, abridor_pilha\n	ldr x10, [x9, #:lo12:abridor_pilha]\n	mov sp, x10\n"
	"	ldp x29, x30, [sp, #0x00]\n	ldp x19, x20, [sp, #0x10]\n	ldp x21, x22, [sp, #0x20]\n	ldp x23, x24, [sp, #0x30]\n"
	"	ldp x25, x26, [sp, #0x40]\n	ldp x27, x28, [sp, #0x50]\n"
	"	ldp d8, d9, [sp, #0x60]\n	ldp d10, d11, [sp, #0x70]\n	ldp d12, d13, [sp, #0x80]\n	ldp d14, d15, [sp, #0x90]\n"
	"	add sp, sp, #0xA0\n	ret\n"
	".size abridor_entra, .-abridor_entra\n.previous\n");

static Result run_program(FsFileSystem *sd)
{
	NroHeader header;
	if (!read_program(sd, &header))
		return MAKERESULT(Module_HomebrewLoader, 1);
	const NroSegment *s = header.segments;
	const u64 all = round_up((u64)header.size + header.bss_size), rw = all - s[2].file_off;
	virtmemLock();
	u8 *code = virtmemFindCodeMemory(all, 0);
	Result r = code ? svcMapProcessCodeMemory(self, (u64)code, (u64)heap, all) : MAKERESULT(Module_HomebrewLoader, 2);
	virtmemUnlock();
	if (R_FAILED(r))
		return r;
	r = svcSetProcessMemoryPermission(self, (u64)code + s[0].file_off, s[0].size, Perm_R | Perm_X);
	if (R_SUCCEEDED(r))
		r = svcSetProcessMemoryPermission(self, (u64)code + s[1].file_off, s[1].size, Perm_R);
	if (R_SUCCEEDED(r))
		r = svcSetProcessMemoryPermission(self, (u64)code + s[2].file_off, rw, Perm_Rw);
	if (R_FAILED(r))
		return r;

	static const char about[] = "abridor da Nossa Dash";
	next_path[0] = next_argv[0] = 0;
	const ConfigEntry config[] = {
		{ EntryType_MainThreadHandle, 0, { envGetMainThreadHandle(), 0 } },
		{ EntryType_ProcessHandle, 0, { self, 0 } },
		{ EntryType_AppletType, 0, { MY_TYPE, 0 } },
		{ EntryType_OverrideHeap, EntryFlag_IsMandatory, { (u64)heap + all, heap_size - all } },
		{ EntryType_Argv, 0, { 0, (u64)argv } },
		{ EntryType_NextLoadPath, 0, { (u64)next_path, (u64)next_argv } },
		{ EntryType_LastLoadResult, 0, { last, 0 } },
		{ EntryType_SyscallAvailableHint, 0, { UINT64_MAX, UINT64_MAX } },
		{ EntryType_SyscallAvailableHint2, 0, { 0, 0 } },
		{ EntryType_RandomSeed, 0, { randomGet64(), randomGet64() } },
		{ EntryType_UserIdStorage, 0, { (u64)&user, 0 } },
		{ EntryType_HosVersion, 0, { hosversionGet(), hosversionIsAtmosphere() ? 0x41544d4f53504852ull : 0 } },
		{ EntryType_EndOfList, 0, { (u64)about, sizeof about } },
	};
#ifdef NO_APLICATIVO
	// No lugar de um jogo o processo pode ter poucas sessões abertas: o programa precisa das que estas ocupam.
	fsFsClose(sd);
	fsExit();
	smExit();
#endif
	armDCacheFlush(code, all);
	armICacheInvalidate(code, all);
	memcpy(saved_tls, (u8 *)armGetTls() + 0x100, sizeof saved_tls);
	r = abridor_entra(config, UINT64_MAX, code);
	memcpy((u8 *)armGetTls() + 0x100, saved_tls, sizeof saved_tls);
#ifdef NO_APLICATIVO
	if (R_FAILED(smInitialize()) || R_FAILED(fsInitialize()) || R_FAILED(fsOpenSdCardFileSystem(sd)))
		svcExitProcess();
#endif
	svcUnmapProcessCodeMemory(self, (u64)code + s[0].file_off, (u64)heap + s[0].file_off, s[0].size);
	svcUnmapProcessCodeMemory(self, (u64)code + s[1].file_off, (u64)heap + s[1].file_off, s[1].size);
	svcUnmapProcessCodeMemory(self, (u64)code + s[2].file_off, (u64)heap + s[2].file_off, rw);
	return r;
}

static void write_result(FsFileSystem *sd, Result r, const char *how)
{
	char text[320];
	const int n = snprintf(text, sizeof text, "%x %s\n", r, how);
	const char *name = "/nossa-dash/abriu.txt";
	char full[FS_MAX_PATH] = "";
	strcpy(full, name);
	fsFsDeleteFile(sd, full);
	FsFile f;
	if (R_FAILED(fsFsCreateFile(sd, full, n, 0)) || R_FAILED(fsFsOpenFile(sd, full, FsOpenMode_Write, &f)))
		return;
	fsFileWrite(&f, 0, text, (u64)n, FsWriteOption_Flush);
	fsFileClose(&f);
}

int main(void)
{
	FsFileSystem sd;
	if (R_FAILED(fsOpenSdCardFileSystem(&sd)))
		return 0;
	Result r = MAKERESULT(Module_HomebrewLoader, 3);
	u64 total = 0, used = 0;
	svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
	void *at = NULL;
	if (total > used + 0x400000)
		heap_size = (total - used - 0x200000) & ~0x1FFFFFull;
	const bool asked = read_ask(&sd), mine = asked && find_self();
	Result heap_result = 0;
	bool ok = mine && heap_size;
	if (ok)
		ok = R_SUCCEEDED(heap_result = r = svcSetHeapSize(&at, heap_size));
	// o que der errado aqui só aparece no registro da dash
	static char how[240];
	snprintf(how, sizeof how, "pedido %d chave %d memoria %lu usada %lu monte %lu deu %x direto %x", asked, mine, total, used, heap_size, heap_result, self_result);
	heap = at;
#ifdef NO_APLICATIVO
	// se o programa sair sem voltar para cá, fica este recado
	write_result(&sd, r, how);
#endif
	// um programa pode pedir para abrir outro ao sair
	while (ok) {
		last = r = run_program(&sd);
		snprintf(how + strlen(how), sizeof how - strlen(how), " voltou %x proximo '%.40s'", r, next_path);
		ok = next_path[0];
		memcpy(path, next_path, sizeof path);
		memcpy(argv, next_argv, sizeof argv);
	}
	write_result(&sd, r, how);
	fsFsClose(&sd);
	// avisa o sistema que a janela acabou
	if (R_SUCCEEDED(appletInitialize()))
		appletExit();
	return 0;
}
