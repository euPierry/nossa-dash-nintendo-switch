// A Loja: o catálogo de programas livres da Homebrew App Store (fortheusers.org), os ícones, e o que já está neste console.
// Quem baixa e instala é package.c.
#ifndef PORTS_H
#define PORTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PORTS_MAX = 640 };
enum { PORT_GAME, PORT_EMULATOR, PORT_APP };

typedef struct {
	char id[40], name[48], phrase[176];
	const char *group; // onde fica dentro da aba dele, como "Mais baixados"
	char author[52], licence[32], version[32], updated[12];
	char program[128]; // a partir da raiz do cartão, com /
	char md5[33], sha256[65];
	uint32_t size, open_size; // em KB
	uint32_t downloads;
	int kind;
} Port;

// NEW: não está aqui. BROKEN: a instalação parou no meio. DONE: pronto para abrir.
enum { PORT_NEW, PORT_BROKEN, PORT_DONE };

// Chamar uma vez por quadro na thread da tela. seen: a loja está aberta, então vale procurar lista, ícones e arquivos.
// true quando a lista mudou e as posições de antes não valem mais.
bool ports_frame(bool seen);
void ports_start(void); // lê a lista guardada, para mostrar itens dela fora da loja; sem internet
void ports_look(void); // olha o cartão de novo já
bool ports_looked(void); // já olhou o cartão ao menos uma vez
bool ports_failed(void); // a lista não veio da internet

int ports_count(void);
const Port *port_at(int i);
int port_state(int i);
bool port_old(int i);     // instalado pela loja numa versão que não é a da lista
bool port_by_hand(int i); // está no console, mas não foi a loja que pôs: ela não remove
bool port_has_art(int i); // o ícone já está no cartão? Perguntar por um que falta põe ele na fila para baixar.
void port_art(int i, char *out, size_t size); // caminho para cover_get
void port_program(int i, char *out, size_t size);
// Começam já ou entram na fila, que anda sozinha em ports_frame. false: ficou esperando a vez.
bool port_install(int i);
bool port_remove(int i); // passa na frente dos downloads que esperam
int port_place(int i);    // o lugar na fila, a partir de 1; 0 se não está nela
bool port_leaving(int i); // o que ele espera na fila é a vez de ser removido
void port_unqueue(int i);
int ports_waiting(void); // quantos esperam
bool ports_retry(void); // depois de PACKAGE_FAILED: true se o item voltou para o fim da fila para mais uma tentativa
int port_working(void);   // o item que está baixando ou saindo, ou -1
bool ports_space(float *free_gb, float *total_gb); // do cartão; false se ainda não sabe

#endif
