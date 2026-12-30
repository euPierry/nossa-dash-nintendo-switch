// As regras da ventoinha: gcc -Wall switch/testes/ventoinha.c -o t && ./t
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include "../ventoinha.h"

int main(void)
{
	for (int modo = VENT_SILENCIOSA; modo < VENT_MODOS; modo++)
		for (int manual = VENT_MENOR; manual <= VENT_MAIOR; manual += 10) {
			const VentEscolha e = { modo, manual };
			float antes = 0;
			for (float t = 0; t < 100; t += .25f) {
				const float v = vent_nivel(e, t, 0, 0);
				assert(v >= 0 && v <= 1 && (v == 0 || v >= .2f) && v >= antes); // nunca gira menos por esquentar
				antes = v;
				// de 53 graus em diante, pelo menos o que o sistema gira na TV: 60% em 53 e 100% em 58
				const float sistema = t < 53 ? 0 : t < 58 ? .6f + .4f * (t - 53) / 5 : 1;
				assert(v >= sistema - .001f);
			}
			assert(vent_nivel(e, 57, 0, 0) == 1 && vent_nivel(e, 30, 85, 0) == 1);
			if (modo == VENT_MANUAL)
				assert(vent_nivel(e, 30, 50, 0) == manual / 100.f);
		}
	const VentEscolha s = { VENT_SILENCIOSA, 50 };
	assert(vent_nivel(s, 43.5f, 0, 0) == 0 && vent_nivel(s, 43.5f, 0, .2f) == .2f && vent_nivel(s, 41, 0, .2f) == 0);
	assert(vent_nivel((VentEscolha){ VENT_MAXIMA, 50 }, 20, 0, 0) == 1);
	// da parada ao máximo em poucos segundos, e na volta chega a parar
	float v = 0;
	int n = 0;
	for (; v < 1; n++) v = vent_passo(v, 1);
	assert(n <= 4);
	for (n = 0; v > 0; n++) { const float a = v; v = vent_passo(v, 0); assert(v < a && (v == 0 || v >= .2f)); }
	assert(n <= 25);
	// o arquivo: volta igual, e o que não presta é recusado
	const char *const textos[] = { "4 70\n", "9 70\n", "1 5\n", "", "oi" };
	for (int i = 0; i < 5; i++) {
		FILE *f = tmpfile();
		fputs(textos[i], f);
		rewind(f);
		VentEscolha e = { 0, 50 };
		assert(vent_ler(f, &e) == (i == 0));
		assert(i ? e.modo == 0 && e.manual == 50 : e.modo == VENT_MANUAL && e.manual == 70);
		fclose(f);
	}
	puts("ventoinha ok");
}
