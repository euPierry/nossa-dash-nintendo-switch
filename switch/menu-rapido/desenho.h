// O desenho do menu e do mostrador, sem nada do Switch: o previa.cpp usa o mesmo no computador.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

namespace desenho {

constexpr int L = 448, A = 720;
inline uint16_t* px;
inline int passo;               // em pontos
inline stbtt_fontinfo fonte;

enum Item { REPOUSO, AUTO, BRILHO, VOLUME, AVIAO, DESEMPENHO, QUADROS, RESOLUCAO, MOSTRADOR, REINICIAR, DESLIGAR, FECHAR_JOGO,
            VENTOINHA, V_AUTOMATICA, V_SILENCIOSA, V_FRIA, V_MAXIMA, V_MANUAL };   // os V_ na ordem dos modos em ventoinha.h
inline const char* const NOMES[] = {"Modo de repouso", "Brilho automático", "Brilho", "Volume", "Modo avião",
                                    "Desempenho", "Limite de FPS", "Resolução", "Mostrador na tela", "Reiniciar", "Desligar", "Fechar jogo",
                                    "Ventoinha", "Automática", "Silenciosa", "Fria", "Máxima", "Velocidade manual"};

// as cores do tema da dash, 0xAARRGGBB, na ordem do Theme dela
struct Tema { uint32_t fundo, texto, fraco, cartao, linha, destaque, painel; };

struct Linha {
    Item item;
    char valor[32];
    float barra = -1;      // 0..1 nos ajustes de arrastar
    int chave = -1;        // 0 ou 1 nos de ligar e desligar
    int passos = 0, passo = 0;   // nos de escolher entre opções
};
struct Cena {
    Tema tema;
    const char* titulo;
    const char* sair = "Fechar";     // o que o B faz
    const char* grupo = "CONSOLE";   // o nome em cima da primeira linha
    char hora[8], resumo[64];
    int bateria = -1;
    Linha linhas[12];
    int n = 0, escolhido = 0;
};
struct Medidas {
    int fps = -1;
    int cpu = -1, gpu = -1, ram = -1, temp = -1, bateria = -1;   // MHz, °C, %
};

struct Cor { int r, g, b, a; };                      // 0..15
inline Cor cor(uint32_t c, int a = -1) {
    auto q = [](uint32_t v) { return (int)(((v & 255) * 15 + 127) / 255); };   // arredonda para não tingir os cinzas
    return {q(c >> 16), q(c >> 8), q(c), a < 0 ? q(c >> 24) : a};
}
// escreve por cima; a cobertura vai de 0 a 1
inline void ponto(int x, int y, Cor c, float cobre = 1) {
    if (x < 0 || y < 0 || x >= L || y >= A || cobre <= 0) return;
    const float s = (cobre > 1 ? 1 : cobre) * c.a / 15.f;
    uint16_t* p = px + y * passo + x;
    const int fr = *p & 15, fg = *p >> 4 & 15, fb = *p >> 8 & 15, fa = *p >> 12;
    const float fundo = fa / 15.f * (1 - s), total = s + fundo;
    if (total <= 0) return;
    const int r = (int)((c.r * s + fr * fundo) / total + .5f), g = (int)((c.g * s + fg * fundo) / total + .5f),
              b = (int)((c.b * s + fb * fundo) / total + .5f), a = (int)(total * 15 + .5f);
    *p = r | g << 4 | b << 8 | a << 12;
}
inline float cobre(float d) { return d > .5f ? 0 : d < -.5f ? 1 : .5f - d; }   // d: distância até a borda, negativa dentro

inline void caixa(float x, float y, float w, float h, Cor c, float raio = 0) {
    for (int j = (int)y; j < y + h; j++)
        for (int i = (int)x; i < x + w; i++) {
            const float cx = i + .5f, cy = j + .5f;
            const float dx = fmaxf(fmaxf(x + raio - cx, cx - (x + w - raio)), 0);
            const float dy = fmaxf(fmaxf(y + raio - cy, cy - (y + h - raio)), 0);
            ponto(i, j, c, raio > 0 ? cobre(sqrtf(dx * dx + dy * dy) - raio) : 1);
        }
}
// traço de ponta redonda; com a == b é um círculo
inline void traco(float ax, float ay, float bx, float by, float esp, Cor c) {
    const float r = esp / 2, vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
    for (int j = (int)(fminf(ay, by) - r - 1); j <= fmaxf(ay, by) + r + 1; j++)
        for (int i = (int)(fminf(ax, bx) - r - 1); i <= fmaxf(ax, bx) + r + 1; i++) {
            const float qx = i + .5f - ax, qy = j + .5f - ay;
            float t = l2 > 0 ? (qx * vx + qy * vy) / l2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            const float dx = qx - vx * t, dy = qy - vy * t;
            ponto(i, j, c, cobre(sqrtf(dx * dx + dy * dy) - r));
        }
}
inline void disco(float x, float y, float r, Cor c) { traco(x, y, x, y, r * 2, c); }
// arco em graus, 0 à direita, horário
inline void arco(float x, float y, float r, float esp, float de, float ate, Cor c) {
    float ax = 0, ay = 0;
    for (int k = 0; k <= 24; k++) {
        const float g = (de + (ate - de) * k / 24) * 3.14159265f / 180;
        const float bx = x + r * cosf(g), by = y + r * sinf(g);
        if (k) traco(ax, ay, bx, by, esp, c);
        ax = bx; ay = by;
    }
}

inline int letra(const char*& s) {
    unsigned char c = *s++;
    if (c < 128) return c;
    int n = c >= 0xE0 ? 2 : 1, v = c & (n == 2 ? 15 : 31);
    while (n-- && *s) v = v << 6 | (*s++ & 63);
    return v;
}
inline float largura(int tam, const char* s) {
    const float e = stbtt_ScaleForPixelHeight(&fonte, tam * 1.25f);
    float w = 0;
    while (*s) {
        int av, lsb;
        stbtt_GetCodepointHMetrics(&fonte, letra(s), &av, &lsb);
        w += av * e;
    }
    return w;
}
inline void texto(float x, float y, int tam, Cor cor_, const char* s) {
    const float e = stbtt_ScaleForPixelHeight(&fonte, tam * 1.25f);
    static unsigned char mapa[96 * 96];
    while (*s) {
        const int c = letra(s);
        int av, lsb, x0, y0, x1, y1;
        stbtt_GetCodepointHMetrics(&fonte, c, &av, &lsb);
        stbtt_GetCodepointBitmapBox(&fonte, c, e, e, &x0, &y0, &x1, &y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w > 0 && h > 0 && w <= 96 && h <= 96) {
            stbtt_MakeCodepointBitmap(&fonte, mapa, w, h, w, e, e, c);
            for (int j = 0; j < h; j++)
                for (int i = 0; i < w; i++) ponto((int)(x + .5f) + x0 + i, (int)y + y0 + j, cor_, mapa[j * w + i] / 255.f);
        }
        x += av * e;
    }
}
inline void texto_direita(float x, float y, int tam, Cor c, const char* s) { texto(x - largura(tam, s), y, tam, c, s); }

// ícones de 22 pontos, centrados em x, y
inline void icone(Item it, float x, float y, Cor c, Cor fundo) {
    auto sol = [&](float r) {
        disco(x, y, r, c);
        for (int k = 0; k < 8; k++) {
            const float g = k * 3.14159265f / 4;
            traco(x + cosf(g) * 8, y + sinf(g) * 8, x + cosf(g) * 10.5f, y + sinf(g) * 10.5f, 2.2f, c);
        }
    };
    switch (it) {
        case REPOUSO:   // lua: um disco com um pedaço tirado
            for (int j = -11; j <= 11; j++)
                for (int i = -11; i <= 11; i++) {
                    const float a = sqrtf((i) * (float)i + j * (float)j) - 9.5f;
                    const float b = 8.5f - sqrtf((i - 6.f) * (i - 6.f) + (j + 4.f) * (j + 4.f));
                    ponto((int)x + i, (int)y + j, c, cobre(fmaxf(a, b)));
                }
            break;
        case AUTO: sol(4.5f); texto(x - 3.5f, y + 4, 9, fundo, "A"); break;
        case BRILHO: sol(5); break;
        case VOLUME:
            caixa(x - 10, y - 4, 6, 8, c, 1);
            for (int i = 0; i < 7; i++) traco(x - 5 + i, y - 3.5f - i * .9f, x - 5 + i, y + 3.5f + i * .9f, 1.5f, c);
            arco(x + 2, y, 5, 2, -50, 50, c);
            arco(x + 2, y, 9, 2, -50, 50, c);
            break;
        case AVIAO:
            traco(x, y - 9, x, y + 8, 3.4f, c);
            traco(x, y - 2, x - 10, y + 3, 2.8f, c);
            traco(x, y - 2, x + 10, y + 3, 2.8f, c);
            traco(x, y + 6, x - 4.5f, y + 10, 2.2f, c);
            traco(x, y + 6, x + 4.5f, y + 10, 2.2f, c);
            break;
        case DESEMPENHO:
            traco(x + 3, y - 10, x - 5, y + 1.5f, 3, c);
            traco(x - 5, y + 1.5f, x + 4, y - .5f, 3, c);
            traco(x + 4, y - .5f, x - 3, y + 10, 3, c);
            break;
        case QUADROS:
            arco(x, y + 2, 9.5f, 2.4f, 160, 380, c);
            traco(x, y + 2, x + 5, y - 4, 2.4f, c);
            disco(x, y + 2, 2.5f, c);
            break;
        case RESOLUCAO:
            caixa(x - 11, y - 8, 22, 15, c, 3);
            caixa(x - 9, y - 6, 18, 11, fundo, 1);
            traco(x - 5, y + 10, x + 5, y + 10, 2.4f, c);
            break;
        case MOSTRADOR:
            traco(x - 7, y + 8, x - 7, y + 1, 4, c);
            traco(x, y + 8, x, y - 8, 4, c);
            traco(x + 7, y + 8, x + 7, y - 3, 4, c);
            break;
        case FECHAR_JOGO:
            arco(x, y, 9, 2.2f, 0, 360, c);
            traco(x - 3.5f, y - 3.5f, x + 3.5f, y + 3.5f, 2.4f, c);
            traco(x + 3.5f, y - 3.5f, x - 3.5f, y + 3.5f, 2.4f, c);
            break;
        case VENTOINHA: case V_AUTOMATICA: case V_SILENCIOSA: case V_FRIA: case V_MAXIMA: case V_MANUAL:
            for (int k = 0; k < 3; k++) {   // três pás curvas em volta do eixo
                const float g = k * 2.0944f - 1.57f;
                traco(x + cosf(g) * 4, y + sinf(g) * 4, x + cosf(g + .35f) * 7.5f, y + sinf(g + .35f) * 7.5f, 5.5f, c);
            }
            disco(x, y, 4, fundo);
            disco(x, y, 2.5f, c);
            break;
        case REINICIAR:
            arco(x, y, 8, 2.4f, -30, 270, c);
            traco(x, y - 8, x - 4, y - 11, 2.4f, c);
            traco(x, y - 8, x - 4, y - 4.5f, 2.4f, c);
            break;
        case DESLIGAR:
            arco(x, y + 1, 8.5f, 2.4f, -60, 240, c);
            traco(x, y - 10, x, y, 2.6f, c);
            break;
    }
}

inline void pilha(float x, float y, int carga, Cor c) {
    caixa(x, y, 28, 14, c, 3);
    caixa(x + 2, y + 2, 24, 10, {0, 0, 0, 12}, 2);
    caixa(x + 4, y + 4, 20 * carga / 100.f, 6, c, 1);
    caixa(x + 29, y + 4, 3, 6, c, 1);
}

constexpr int TOPO = 92, VAO = 4, GRUPO = 22;
inline int altura(const Cena& c) { return c.n > 10 ? 45 : c.n > 9 ? 50 : 56; }
// onde começa cada linha; o grupo "Jogo" abre um espaço antes do Desempenho
inline int topo_da_linha(const Cena& cena, int k) {
    int y = TOPO;
    for (int i = 0; i <= k; i++) {
        if (cena.linhas[i].item == DESEMPENHO || (i == 0 && cena.n > 3)) y += GRUPO;
        if (i < k) y += altura(cena) + VAO;
    }
    return y;
}

inline void botao(float x, float y, const char* nome, Cor bola, Cor letra_) {
    disco(x, y, 11, bola);
    texto(x - largura(13, nome) / 2, y + 5.5f, 13, letra_, nome);
}

inline void menu(const Cena& s) {
    const Tema& t = s.tema;
    const int ALT = altura(s), SOBE = ALT < 50 ? 3 : 0;   // em linha baixa, o nome e a barra sobem
    const Cor fundo = cor(t.fundo, 15), painel = cor(t.painel, 15), cartao = cor(t.cartao), claro = cor(t.texto, 15),
              fraco = cor(t.fraco), destaque = cor(t.destaque, 15), branco{15, 15, 15, 15}, linha = cor(t.linha);
    caixa(0, 0, L, A, fundo);
    caixa(0, 0, L, 80, painel);
    caixa(0, 0, 4, A, destaque);
    caixa(0, 78, L, 2, destaque);
    texto(24, 40, 27, claro, s.titulo);
    texto(24, 66, 14, fraco, s.resumo);
    texto_direita(L - 20, 38, 22, claro, s.hora);
    if (s.bateria >= 0) {
        char b[16];
        snprintf(b, sizeof b, "%d%%", s.bateria);
        pilha(L - 52, 54, s.bateria, fraco);
        texto_direita(L - 60, 66, 14, fraco, b);
    }
    for (int k = 0; k < s.n; k++) {
        const Linha& l = s.linhas[k];
        const int y = topo_da_linha(s, k);
        if ((k == 0 && s.n > 3) || l.item == DESEMPENHO) texto(20, y - 7, 13, fraco, l.item == DESEMPENHO ? "JOGO" : s.grupo);
        const bool meu = k == s.escolhido;
        const Cor tinta = meu ? branco : claro, apagada = meu ? branco : fraco;
        caixa(14, y, L - 28, ALT, meu ? destaque : cartao, 8);
        icone(l.item, 40, y + ALT / 2.f, tinta, meu ? destaque : cor(t.cartao, 15));
        if (l.barra >= 0) {
            texto(68, y + 24 - SOBE, 17, tinta, NOMES[l.item]);
            texto_direita(L - 28, y + 24 - SOBE, 16, apagada, l.valor);
            const float w = L - 96, cheio = w * (l.barra > 1 ? 1 : l.barra);
            caixa(68, y + 37 - SOBE, w, 6, meu ? Cor{0, 0, 0, 7} : linha.a > 5 ? linha : Cor{8, 8, 8, 6}, 3);
            if (cheio > 1) caixa(68, y + 37 - SOBE, cheio, 6, meu ? branco : destaque, 3);
            disco(68 + cheio, y + 40 - SOBE, meu ? 8 : 6, branco);
        } else if (l.chave >= 0) {
            texto(68, y + ALT / 2 + 6, 17, tinta, NOMES[l.item]);
            const float x = L - 76, cy = y + ALT / 2.f;
            caixa(x, cy - 12, 48, 24, l.chave ? (meu ? branco : destaque) : Cor{6, 6, 6, 12}, 12);
            disco(x + (l.chave ? 36 : 12), cy, 9, l.chave && meu ? destaque : branco);
        } else if (l.passos > 0) {
            texto(68, y + 24 - SOBE, 17, tinta, NOMES[l.item]);
            texto_direita(L - 28, y + 24 - SOBE, 16, apagada, l.valor);
            const float w = (L - 96 - (l.passos - 1) * 4.f) / l.passos;
            for (int i = 0; i < l.passos; i++)
                caixa(68 + i * (w + 4), y + 37 - SOBE, w, 6, i == l.passo ? (meu ? branco : destaque) : (meu ? Cor{0, 0, 0, 7} : Cor{8, 8, 8, 6}), 3);
        } else {
            texto(68, y + ALT / 2 + 6, 17, tinta, NOMES[l.item]);
            texto_direita(L - 28, y + ALT / 2 + 6, 15, apagada, l.valor);
        }
    }
    const float base = A - 22;
    const Cor bola = claro, dentro = cor(t.fundo, 15);
    botao(32, base, "B", bola, dentro);
    texto(50, base + 6, 15, fraco, s.sair);
    botao(132, base, "A", bola, dentro);
    texto(150, base + 6, 15, fraco, "Escolher");
    botao(250, base, "<", bola, dentro);
    botao(274, base, ">", bola, dentro);
    texto(292, base + 6, 15, fraco, "Ajustar");
}

inline void barra_volume(const Tema& t, float quanto, const char* valor) {
    const Cor claro = cor(t.texto, 15), destaque = cor(t.destaque, 15);
    caixa(24, 24, L - 48, 72, cor(t.painel, 14), 12);
    icone(VOLUME, 54, 60, claro, cor(t.painel, 15));
    texto(82, 54, 16, claro, "Volume");
    texto_direita(L - 44, 54, 16, claro, valor);
    caixa(82, 68, L - 126, 8, {8, 8, 8, 7}, 4);
    if (quanto > 0) caixa(82, 68, (L - 126) * quanto, 8, destaque, 4);
}

// a faixa do desempenho, no canto de cima
inline void mostrador(const Tema& t, const Medidas& m) {
    const Cor destaque = cor(t.destaque, 15), claro{15, 15, 15, 15}, fraco{11, 11, 11, 15};
    char s[24];
    caixa(10, 10, 420, 52, {0, 0, 0, 11}, 10);
    caixa(10, 18, 4, 36, destaque, 2);
    snprintf(s, sizeof s, m.fps >= 0 ? "%d" : "--", m.fps);
    texto(24, 45, 28, claro, s);
    texto(28 + largura(28, s), 45, 12, fraco, "FPS");
    const struct { const char* nome; int v; const char* un; int x; } c[] = {
        {"CPU", m.cpu, "", 112}, {"GPU", m.gpu, "", 174}, {"RAM", m.ram, "", 236}, {"TEMP", m.temp, "°", 306}, {"BAT", m.bateria, "%", 368}};
    for (const auto& i : c) {
        texto(i.x, 29, 11, fraco, i.nome);
        if (i.v >= 0) snprintf(s, sizeof s, "%d%s", i.v, i.un);
        else snprintf(s, sizeof s, "--");
        texto(i.x, 51, 18, claro, s);
    }
}

}  // namespace desenho
