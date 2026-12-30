// Desenha o menu e o mostrador no computador, para olhar antes de instalar: ./previa fonte.ttf saida.ppm [ventoinha]
#include "desenho.h"
using namespace desenho;
int main(int argc, char** argv) {
    static unsigned char ttf[4 << 20];
    FILE* f = fopen(argv[1], "rb");
    if (!f || !fread(ttf, 1, sizeof ttf, f) || !stbtt_InitFont(&fonte, ttf, 0)) return 1;
    fclose(f);
    const Tema t = {0xFF1C2124, 0xFFFFFFFF, 0xFFC3C9CC, 0xFF30383C, 0x1AFFFFFF, 0xFF1FA32A, 0xFF242A2E};
    static uint16_t q[2][L * A];
    passo = L;
    px = q[0];
    Cena s{};
    s.tema = t; s.titulo = "Nossa Dash"; s.bateria = 87; s.escolhido = 5; s.n = 11;
    strcpy(s.hora, "14:32");
    strcpy(s.resumo, "CPU 1020 MHz · GPU 460 MHz · 42°C");
    const Item it[] = {REPOUSO, AUTO, BRILHO, VOLUME, AVIAO, VENTOINHA, DESEMPENHO, QUADROS, RESOLUCAO, MOSTRADOR, FECHAR_JOGO};
    for (int k = 0; k < 11; k++) s.linhas[k].item = it[k];
    s.linhas[1].chave = 0; s.linhas[4].chave = 0; s.linhas[9].chave = 1;
    s.linhas[2].barra = .7f; strcpy(s.linhas[2].valor, "70%");
    s.linhas[3].barra = .4f; strcpy(s.linhas[3].valor, "40%");
    s.linhas[5].passos = 5; s.linhas[5].passo = 1; strcpy(s.linhas[5].valor, "Silenciosa");
    s.linhas[6].passos = 4; s.linhas[6].passo = 1; strcpy(s.linhas[6].valor, "Equilibrado");
    s.linhas[7].passos = 4; strcpy(s.linhas[7].valor, "Original");
    s.linhas[8].passos = 3; strcpy(s.linhas[8].valor, "Do console");
    if (argc > 3) {
        s.titulo = "Ventoinha"; s.grupo = "MODO"; s.sair = "Voltar"; s.escolhido = 1; s.n = 5;
        strcpy(s.resumo, "Girando a 30% · 47°C");
        for (int k = 0; k < 5; k++) { s.linhas[k] = Linha{}; s.linhas[k].item = (Item)(V_AUTOMATICA + k); }
        strcpy(s.linhas[1].valor, "Em uso");
        s.linhas[4].barra = .375f; strcpy(s.linhas[4].valor, "50%");
    }
    menu(s);
    px = q[1];
    mostrador(t, {30, 1224, 460, 1600, 44, 87});
    // o mostrador no canto esquerdo e o menu na direita, sobre um fundo de "jogo"
    FILE* o = fopen(argv[2], "wb");
    fprintf(o, "P6 1280 720 255\n");
    for (int y = 0; y < A; y++)
        for (int x = 0; x < 1280; x++) {
            int r = 40 + y / 6, g = 90 + x / 16, b = 120;
            const uint16_t v = x < L ? q[1][y * L + x] : x >= 1280 - L ? q[0][y * L + x - (1280 - L)] : 0;
            const int a = v >> 12;
            r += ((v & 15) * 17 - r) * a / 15;
            g += ((v >> 4 & 15) * 17 - g) * a / 15;
            b += ((v >> 8 & 15) * 17 - b) * a / 15;
            fputc(r, o); fputc(g, o); fputc(b, o);
        }
    fclose(o);
}
