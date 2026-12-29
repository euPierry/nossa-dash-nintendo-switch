// Pacotes da loja: baixa gravando no cartão aos poucos, confere, abre o zip a partir da raiz do cartão e anota o que pôs,
// para remover só isso depois. Um por vez.
#ifndef PACKAGE_H
#define PACKAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PACKAGE_IDLE, PACKAGE_LOADING, PACKAGE_OPENING, PACKAGE_READY, PACKAGE_REMOVING, PACKAGE_REMOVED, PACKAGE_FAILED, PACKAGE_CANCELLED };

typedef struct {
	char id[40];
	char url[256];
	char md5[33], sha256[65]; // sha256 vazio: a loja de origem não informa
	char program[128];        // tem de existir no fim, a partir da raiz do cartão, com /
	uint64_t size, open_size; // mais ou menos: só para conferir o espaço antes de baixar
	char version[32];
} Package;

bool package_install(const Package *package); // em segundo plano; false se já há um em andamento
void package_cancel(void);
int package_state(void);
bool package_busy(void);
float package_progress(void);     // 0 a 1
const char *package_error(void);  // por que falhou, já para mostrar
bool package_try_again(void);     // falhou pela internet: outra tentativa pode dar certo
void package_seen(void);          // volta para PACKAGE_IDLE quando a tela já contou como terminou

// Lê só o começo do caderno do item: rápido, mas não para todo quadro.
enum { PACKAGE_NONE, PACKAGE_BROKEN, PACKAGE_HERE }; // BROKEN: a instalação parou no meio
int package_look(const char *id, char *version, size_t size);
// Tira o que foi instalado e as pastas que ficarem vazias, em segundo plano. O que a pessoa copiou fica.
bool package_remove(const char *id);
bool package_left_over(void); // depois de PACKAGE_REMOVED: ficou algo da pessoa na pasta

#endif
