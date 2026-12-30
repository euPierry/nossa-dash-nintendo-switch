// Os modos da ventoinha: a conta de quanto girar e o arquivo com a escolha. Usado pelo menu rápido, que é quem
// controla a ventoinha, pela dash, que só grava a escolha, e pelo teste no computador (testes/ventoinha.c).
#pragma once
#include <stdbool.h>
#include <stdio.h>

#define VENT_ARQUIVO "nossa-menu/ventoinha" // no cartão: "modo velocidade"

enum { VENT_AUTOMATICA, VENT_SILENCIOSA, VENT_FRIA, VENT_MAXIMA, VENT_MANUAL, VENT_MODOS };
enum { VENT_MENOR = 20, VENT_MAIOR = 100 }; // abaixo de 20% ela não gira direito
static const char *const VENT_NOMES[VENT_MODOS] = { "Automática", "Silenciosa", "Fria", "Máxima", "Manual" };

typedef struct { int modo, manual; } VentEscolha;
typedef struct { float graus, nivel; } VentPonto;

static inline float vent_curva(const VentPonto *p, int n, float graus)
{
	if (graus <= p[0].graus)
		return p[0].nivel;
	for (int i = 1; i < n; i++)
		if (graus < p[i].graus)
			return p[i - 1].nivel + (p[i].nivel - p[i - 1].nivel) * (graus - p[i - 1].graus) / (p[i].graus - p[i - 1].graus);
	return p[n - 1].nivel;
}

// Quanto girar, de 0 a 1. pele: a temperatura que o próprio sistema usa. chip: a do processador, 0 se não der para ler.
// atual: quanto ela gira agora. Em qualquer modo a velocidade sobe sozinha no calor: ninguém desliga a proteção.
static inline float vent_nivel(VentEscolha e, float pele, float chip, float atual)
{
	static const VentPonto silenciosa[] = { { 42, 0 }, { 45, .2f }, { 52, .45f }, { 57, 1 } };
	static const VentPonto fria[] = { { 34, .3f }, { 40, .5f }, { 46, .8f }, { 50, 1 } };
	static const VentPonto calor_pele[] = { { 48, 0 }, { 50, .3f }, { 57, 1 } };
	static const VentPonto calor_chip[] = { { 72, 0 }, { 75, .4f }, { 85, 1 } };
	float v = e.modo == VENT_SILENCIOSA ? vent_curva(silenciosa, 4, pele)
		: e.modo == VENT_FRIA ? vent_curva(fria, 4, pele)
		: e.modo == VENT_MANUAL ? e.manual / 100.f : 1;
	const float a = vent_curva(calor_pele, 3, pele), b = vent_curva(calor_chip, 3, chip);
	v = a > v ? a : v;
	v = b > v ? b : v;
	if (v > 0 && v < .2f) // parada até 45 graus e, girando, só para abaixo de 42: não fica ligando e desligando
		v = atual >= .1f ? .2f : 0;
	return v > 1 ? 1 : v;
}

// Um passo na direção do alvo, a cada segundo: sobe rápido e desce devagar, para o barulho não ficar mudando.
static inline float vent_passo(float atual, float alvo)
{
	const float sobe = .25f, desce = .04f;
	if (alvo > 0 && atual < .2f)
		atual = .2f;
	if (alvo > atual)
		return alvo - atual > sobe ? atual + sobe : alvo;
	const float v = atual - alvo > desce ? atual - desce : alvo;
	return v < .2f && alvo <= 0 ? 0 : v;
}

static inline bool vent_ler(FILE *f, VentEscolha *e)
{
	int modo, manual;
	if (fscanf(f, "%d %d", &modo, &manual) != 2 || modo < 0 || modo >= VENT_MODOS || manual < VENT_MENOR || manual > VENT_MAIOR)
		return false;
	e->modo = modo;
	e->manual = manual;
	return true;
}
static inline void vent_gravar(FILE *f, VentEscolha e) { fprintf(f, "%d %d\n", e.modo, e.manual); }
