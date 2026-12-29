// Os usuários do Switch: a lista com nome e foto, quem vai jogar, e as janelas do sistema para criar e mudar.
// São usuários do console, sem conta da Nintendo.
#ifndef PERFIS_H
#define PERFIS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PERFIS_MAX = 8 };

typedef struct {
	uint64_t id;    // número curto do usuário, nunca 0
	char name[40];
	uint8_t *face;  // JPEG, de quem recebe; NULL sem foto
	size_t face_size;
} Perfil;

int perfis_lista(Perfil out[PERFIS_MAX]);
uint64_t perfis_escolhido(void);  // 0: o jogo pergunta quem joga
void perfis_escolhe(uint64_t id); // 0: passar a perguntar

enum { PERFIS_CRIAR, PERFIS_NOME, PERFIS_FOTO, PERFIS_PAGINA };
// Abre a janela do próprio sistema e só volta quando ela fecha. id vale para todas menos CRIAR. false: não abriu.
bool perfis_janela(int which, uint64_t id);

#endif
