// Os saves do console: listar, guardar no cartão e restaurar.
#ifndef SAVES_H
#define SAVES_H
#include <stdbool.h>
#include <stdint.h>

enum { SAVES_MAX = 256, BACKUPS_MAX = 64 };
typedef struct {
	uint64_t app, user[2], size; // user zerado: o save é do console, não de um perfil
	char game[64], who[40];
} SaveItem;
typedef struct {
	char name[96]; // "2026-12-29 19.20.05 fulano"
} SaveBackup;

// Demoram: chamar fora da thread da tela.
int saves_listar(SaveItem *out, int max);
int saves_backups(const SaveItem *save, SaveBackup *out, int max); // o mais novo primeiro
const char *saves_guardar(const SaveItem *save);                   // NULL se deu certo, ou o motivo
const char *saves_restaurar(const SaveItem *save, const char *backup);
#endif
