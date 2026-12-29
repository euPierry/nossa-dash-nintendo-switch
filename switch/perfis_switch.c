#include "caminho.h"
#include "porte.h"
#include "perfis.h"
#include "sistema_switch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#define CHOSEN "game:\\perfil.txt"
enum { FACE_ROOM = 0x20000 };

static uint64_t short_id(AccountUid u)
{
	const uint64_t id = u.uid[0] ^ u.uid[1];
	return id ? id : u.uid[0];
}

static bool open_accounts(void)
{
	return R_SUCCEEDED(accountInitialize(AccountServiceType_System)) || R_SUCCEEDED(accountInitialize(AccountServiceType_Application));
}

static int users_of(AccountUid users[ACC_USER_LIST_SIZE])
{
	s32 count = 0;
	return R_SUCCEEDED(accountListAllUsers(users, ACC_USER_LIST_SIZE, &count)) ? count : 0;
}

// Com o serviço aberto. O escolhido pela pessoa; sem escolha, o único que houver.
static bool chosen_uid(AccountUid *out)
{
	AccountUid users[ACC_USER_LIST_SIZE];
	const int n = users_of(users);
	unsigned long long id = 0;
	FILE *f = fopen(CHOSEN, "rb");
	const bool said = f && fscanf(f, "%llx", &id) == 1;
	if (f)
		fclose(f);
	for (int i = 0; said && i < n; i++)
		if (short_id(users[i]) == id) {
			*out = users[i];
			return true;
		}
	if (n == 1) {
		*out = users[0];
		return true;
	}
	return false;
}

bool perfis_uid_escolhido(AccountUid *out)
{
	if (!open_accounts())
		return false;
	const bool ok = chosen_uid(out);
	accountExit();
	return ok;
}

uint64_t perfis_escolhido(void)
{
	AccountUid u;
	return perfis_uid_escolhido(&u) ? short_id(u) : 0;
}

void perfis_escolhe(uint64_t id)
{
	FILE *f = id ? fopen(CHOSEN, "wb") : NULL;
	if (f) {
		fprintf(f, "%llx\n", (unsigned long long)id);
		fclose(f);
	} else if (!id) {
		remove(CHOSEN);
	}
}

int perfis_lista(Perfil out[PERFIS_MAX])
{
	if (!open_accounts())
		return 0;
	AccountUid users[ACC_USER_LIST_SIZE];
	const int n = users_of(users);
	int made = 0;
	for (int i = 0; i < n && made < PERFIS_MAX; i++) {
		AccountProfile profile;
		AccountProfileBase base = { 0 };
		if (R_FAILED(accountGetProfile(&profile, users[i])))
			continue;
		Perfil *p = &out[made];
		*p = (Perfil){ .id = short_id(users[i]) };
		if (R_SUCCEEDED(accountProfileGet(&profile, NULL, &base)))
			snprintf(p->name, sizeof p->name, "%.*s", (int)sizeof base.nickname, base.nickname);
		if (!p->name[0])
			snprintf(p->name, sizeof p->name, "Usuário %d", made + 1);
		u32 size = 0;
		p->face = malloc(FACE_ROOM);
		if (p->face && R_SUCCEEDED(accountProfileLoadImage(&profile, p->face, FACE_ROOM, &size)) && size && size <= FACE_ROOM) {
			p->face_size = size;
		} else {
			free(p->face);
			p->face = NULL;
		}
		accountProfileClose(&profile);
		made++;
	}
	accountExit();
	return made;
}

bool perfis_janela(int which, uint64_t id)
{
	if (!open_accounts())
		return false;
	AccountUid users[ACC_USER_LIST_SIZE], who = { 0 };
	const int n = users_of(users);
	for (int i = 0; i < n; i++)
		if (short_id(users[i]) == id)
			who = users[i];
	Result r = MAKERESULT(Module_Libnx, LibnxError_NotFound);
	if (which == PERFIS_CRIAR) {
		r = pselShowUserCreator();
	} else if (accountUidIsValid(&who)) {
		if (which == PERFIS_NOME)
			r = pselShowUserNicknameEditor(who);
		else if (which == PERFIS_FOTO)
			r = pselShowUserIconEditor(who);
		else
			r = friendsLaShowMyProfileForHomeMenu(who);
	}
	accountExit();
	if (R_FAILED(r))
		xsdk_log_write("perfis: a janela %d deu %x", which, r);
	casa_voltou_da_janela();
	// fechar no B não é erro
	return R_SUCCEEDED(r) || R_MODULE(r) == 124;
}
