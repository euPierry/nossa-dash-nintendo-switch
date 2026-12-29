#ifndef SISTEMA_SWITCH_H
#define SISTEMA_SWITCH_H
#include <stdbool.h>
#include <switch.h>

// Para as tarefas em segundo plano e espera cada thread terminar. Chamar antes de sair.
void porte_encerra(void);
// Uma frase para a pessoa, mostrada no próximo quadro.
void porte_avisa(const char *text);
// instala_switch.c: um .nsp do cartão, em segundo plano
bool instala_comecar(const char *path); // false: já há uma instalação
const char *instala_aviso(void);        // o que contar na tela, ou NULL
// Chamar a cada quadro.
void porte_acordado(void);

// O que o sistema sabe de um jogo da lista dele; 0 se não respondeu. Os números são os que o uLaunch descobriu.
// JOGO_ABRE só aparece quando os arquivos do jogo estão mesmo aqui (visto num console: 12 jogos da lista sem nada instalado).
enum { JOGO_CARTUCHO = 1 << 6, JOGO_CARTUCHO_DENTRO = 1 << 7, JOGO_ABRE = 1 << 8 };
u32 jogo_estado(u64 id);

// casa_switch.c: a dash no lugar do menu HOME
bool casa_ativa(void);
void casa_partida(PadState *pad);
void casa_quadro(void);
void casa_jogo(u64 id);
void casa_programa(const char *path); // um .nro, direto
void casa_controles(void);
void casa_voltou_da_janela(void); // uma janela do sistema fechou: o que foi apertado nela não vale mais
bool perfis_uid_escolhido(AccountUid *out); // perfis_switch.c: quem a pessoa escolheu para jogar
bool casa_energia(bool restart);
// cheio_switch.c: o desvio que dá a memória toda a um .nro
bool cheio_prepara(u64 host);
void cheio_desfaz(void);
void cheio_limpa(void);
// para as outras threads
bool casa_jogando(void);   // há um jogo aberto, na frente ou em pausa
bool casa_na_frente(void); // o jogo está na frente
bool casa_hospedando(void); // um .nro aberto com a memória toda
bool casa_janela(void);    // um homebrew ou outra janela por cima da dash
void casa_pede_home(void);
void casa_pede_fim(void);  // fecha o jogo
#endif
