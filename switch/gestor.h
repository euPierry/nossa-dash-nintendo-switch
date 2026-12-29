// Os jogos instalados no console: o que cada um ocupa, e apagar o jogo ou só a atualização e os extras.
#ifndef GESTOR_H
#define GESTOR_H
#include <stdbool.h>
#include <stdint.h>

enum { GESTOR_MAX = 512 };
typedef struct {
	uint64_t id;
	char name[64], version[16];
	uint64_t size;          // jogo, atualização e extras
	bool update, card, sd;  // tem atualização; é de cartucho; ocupa o cartão SD
	bool files;             // os arquivos estão aqui (senão é só o nome na lista do console)
	int extras;             // quantos conteúdos extras (DLC)
} GestorJogo;

// Demora: chamar fora da thread da tela. Devolve quantos leu.
int gestor_listar(GestorJogo *out, int max);
// NULL se deu certo, ou o motivo. Nenhum dos dois apaga o save.
const char *gestor_apagar(uint64_t id);
const char *gestor_apagar_extras(uint64_t id); // só a atualização e os extras
#endif
