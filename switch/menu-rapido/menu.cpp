// O menu rapido da Nossa Dash: entra no lugar do menu do sistema (overlayDisp, 010000000000100C),
// o que abre ao segurar HOME ou o botao de desligar.
// Se ele nao conseguir ficar de pe duas vezes seguidas, tira a si mesmo do cartao e reinicia.
#include <switch.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <stdlib.h>
#include "desenho.h"
#include "SaltyNX.h"
#include "../ventoinha.h"

extern "C" {
u32 __nx_applet_type = AppletType_OverlayApplet;
size_t __nx_heap_size = 0x600000;
u32 __nx_fs_num_sessions = 1;
u32 __nx_nv_transfermem_size = 0x15000;
extern u64 __nx_vi_layer_id;
}

#define PASTA "sdmc:/nossa-menu"
#define PROPRIO "sdmc:/atmosphere/contents/010000000000100C/exefs.nsp"

namespace {
using namespace desenho;

// ---------------------------------------------------------------- registro e volta automatica
void anota(const char* fmt, ...) {
    static int linhas = 0;
    if (linhas > 400) return;
    linhas++;
    FILE* f = fopen(PASTA "/registro.txt", "a");
    if (!f) return;
    va_list a;
    va_start(a, fmt);
    fprintf(f, "%8.2f ", armTicksToNs(armGetSystemTick()) / 1e9);
    vfprintf(f, fmt, a);
    va_end(a);
    fputc('\n', f);
    fclose(f);
}
void tentativas(int n) {
    FILE* f = fopen(PASTA "/tentativas", "w");
    if (f) { fprintf(f, "%d\n", n); fclose(f); }
    fsdevCommitDevice("sdmc");
}
void voltaSeFalhou() {
    mkdir(PASTA, 0777);
    int n = 0;
    FILE* f = fopen(PASTA "/tentativas", "r");
    if (f) { if (fscanf(f, "%d", &n) != 1) n = 0; fclose(f); }
    if (n >= 2) {
        anota("nao ficou de pe %d vezes: voltando ao menu do sistema", n);
        tentativas(0);
        remove(PROPRIO ".desligado");
        if (rename(PROPRIO, PROPRIO ".desligado") != 0) remove(PROPRIO);
        fsdevCommitDevice("sdmc");
        if (R_SUCCEEDED(spsmInitialize())) spsmShutdown(true);
        return;
    }
    tentativas(n + 1);
}

#include "ventoinha.inc"

// ---------------------------------------------------------------- tela
ViDisplay tela;
ViLayer camada;
NWindow janela;
Framebuffer quadro;

Result naPilha(u32 qual) {
    const struct { u32 pilha; u64 camada; } in = {qual, camada.layer_id};
    return serviceDispatchIn(viGetSession_IManagerDisplayService(), 6000, in);
}
Result abreTela() {
    Result rc = viInitialize(ViServiceType_Manager);
    if (R_SUCCEEDED(rc)) rc = viOpenDefaultDisplay(&tela);
    if (R_SUCCEEDED(rc)) rc = viCreateManagedLayer(&tela, (ViLayerFlags)0, appletGetAppletResourceUserId(), &__nx_vi_layer_id);
    if (R_SUCCEEDED(rc)) rc = viCreateLayer(&tela, &camada);
    if (R_SUCCEEDED(rc)) rc = viSetLayerScalingMode(&camada, ViScalingMode_FitToLayer);
    if (R_SUCCEEDED(rc)) {
        s32 z = 0;
        if (R_FAILED(viGetZOrderCountMax(&tela, &z)) || z <= 0) z = 255;
        rc = viSetLayerZ(&camada, z);
    }
    if (R_SUCCEEDED(rc)) {
        const u32 pilhas[] = {0, 2, 3, 4};               // normal, captura, gravacao, outras
        for (u32 q : pilhas) naPilha(q);
        rc = viSetLayerSize(&camada, L * 3 / 2, A * 3 / 2);
    }
    if (R_SUCCEEDED(rc)) viSetLayerPosition(&camada, 0, 0);   // a camada nunca sai da tela
    if (R_SUCCEEDED(rc)) rc = nwindowCreateFromLayer(&janela, &camada);
    if (R_SUCCEEDED(rc)) rc = framebufferCreate(&quadro, &janela, L, A, PIXEL_FORMAT_RGBA_4444, 2);
    if (R_SUCCEEDED(rc)) rc = framebufferMakeLinear(&quadro);
    return rc;
}

// ---------------------------------------------------------------- o que o menu muda
struct Relogios {
    u8 ligado; u64 programa; u32 perfil;
    u32 freqs[3], reais[3], forcadas[3], temps[3];
    s32 energia[2]; u32 cargaRam[2];
};
struct __attribute__((packed)) BlocoFps {
    u32 magia; u8 fps; float media; bool ativo; u8 trava, modo, semSync, remendo, api;
    u32 marcas[10];
    u8 buffers, querBuffers, usaBuffers, querUsaBuffers, sync;
    u8 resto[96];
    u8 forcaHz, naoForca60, suspende, hz;
    float leitura;
    u8 travaNaTv;
};
static_assert(offsetof(BlocoFps, travaNaTv) == 164);
struct __attribute__((packed)) BlocoModo { u32 magia; bool naTv, padrao, ativo; u8 res; bool usouDdr; };

Service sysclk;
bool temSysclk, temSalty, temJogo, temBrilho, temVolume, temRede, temBateria;
SharedMemory memoria;
uintptr_t base;
BlocoFps* fps;
BlocoModo* modo;
Relogios relogios;
bool relogiosOk, brilhoAuto, aviao;
float brilho;
AudioTarget saida;
s32 volume, volumeMax = 15;
u32 bateria;

bool servicoExiste(const char* nome) {
    Handle h;
    if (R_FAILED(smRegisterService(&h, smEncodeName(nome), false, 1))) return true;
    svcCloseHandle(h);
    smUnregisterService(smEncodeName(nome));
    return false;
}
// os programas que sobem junto podem ainda nao estar prontos: procura de novo a cada abertura
void procura() {
    if (!temSysclk && servicoExiste("sys:clk")) temSysclk = R_SUCCEEDED(smGetService(&sysclk, "sys:clk"));
    if (!temSalty) {
        Handle h;
        if (R_SUCCEEDED(svcConnectToNamedPort(&h, "InjectServ"))) { svcCloseHandle(h); temSalty = true; }
    }
    if (temSalty && !base && R_SUCCEEDED(SaltySD_Connect())) {
        Handle h = INVALID_HANDLE;
        const Result rc = SaltySD_GetSharedMemoryHandle(&h);
        SaltySD_Term();
        if (R_SUCCEEDED(rc)) {
            shmemLoadRemote(&memoria, h, 0x1000, Perm_Rw);
            if (R_SUCCEEDED(shmemMap(&memoria))) base = (uintptr_t)shmemGetAddr(&memoria);
        }
    }
}
void* achar(u32 magia, size_t tamanho) {
    for (size_t o = 0; base && o + tamanho <= 0x1000; o += 4)
        if (*(volatile u32*)(base + o) == magia) return (void*)(base + o);
    return nullptr;
}
void atualizar() {
    u64 pid = 0;
    temJogo = R_SUCCEEDED(pmdmntGetApplicationProcessId(&pid));
    fps = temJogo ? (BlocoFps*)achar(0x465053, sizeof(BlocoFps)) : nullptr;
    modo = temJogo ? (BlocoModo*)achar(0x5452584E, sizeof(BlocoModo)) : nullptr;
    relogiosOk = temSysclk && R_SUCCEEDED(serviceDispatchOut(&sysclk, 2, relogios));
    if (temBrilho) { lblGetCurrentBrightnessSetting(&brilho); lblIsAutoBrightnessControlEnabled(&brilhoAuto); }
    if (temVolume && R_SUCCEEDED(audctlGetActiveOutputTarget(&saida))) audctlGetTargetVolume(&volume, saida);
    bool ligada = true;
    if (temRede && R_SUCCEEDED(nifmIsWirelessCommunicationEnabled(&ligada))) aviao = !ligada;
    if (temBateria) psmGetBatteryChargePercentage(&bateria);
}

constexpr u32 MHZ = 1000000;
struct Perfil { const char* nome; u32 cpu, gpu, ram; };
const Perfil PERFIS[] = {
    {"Original", 0, 0, 0},
    {"Equilibrado", 1224 * MHZ, 0, 1600 * MHZ},
    {"Turbo", 1581 * MHZ, 460800000, 1600 * MHZ},
    {"Máximo", 1785 * MHZ, 768 * MHZ, 1600 * MHZ},
};
const int TRAVAS[] = {0, 30, 40, 60};
int perfilAtual() {
    for (int i = 0; i < 4; i++)
        if (relogios.forcadas[0] == PERFIS[i].cpu && relogios.forcadas[1] == PERFIS[i].gpu && relogios.forcadas[2] == PERFIS[i].ram) return i;
    return 0;
}
Result deixaControle(bool pode, u64 quem) {   // hid:sys 503, para outro programa
    const struct { u8 pode; u64 quem; } in = {pode, quem};
    return serviceDispatchIn(hidsysGetServiceSession(), 503, in);
}
// enquanto o menu esta aberto, o controle e so dele: o jogo e a dash nao recebem
void controle(bool meu) {
    u64 jogo = 0, dash = 0;
    if (R_FAILED(pmdmntGetApplicationProcessId(&jogo))) jogo = 0;
    if (R_SUCCEEDED(pmdmntGetProcessId(&dash, 0x0100000000001000ull)) && dash) deixaControle(!meu, dash);
    if (jogo) deixaControle(!meu, jogo);
    deixaControle(true, appletGetAppletResourceUserId());
}

// a dash é quem abre e fecha jogos: o pedido vai pelo canal geral (100 = fechar, só nosso)
void pedeFecharJogo() {
    AppletStorage s;
    const u32 m[4] = {0x534D4153, 1, 100, 0};
    if (R_SUCCEEDED(appletCreateStorage(&s, sizeof m))) {
        appletStorageWrite(&s, 0, m, sizeof m);
        anota("fechar jogo %x", appletPushToGeneralChannel(&s));
    }
}

enum { FECHADO, RAPIDO, DE_ENERGIA, DE_VENTOINHA, SO_VOLUME } aberto = FECHADO;
bool menuAberto() { return aberto == RAPIDO || aberto == DE_ENERGIA || aberto == DE_VENTOINHA; }
int escolhido = 0;

const Item MENU[] = {REPOUSO, AUTO, BRILHO, VOLUME, AVIAO, VENTOINHA, DESEMPENHO, QUADROS, RESOLUCAO, MOSTRADOR, FECHAR_JOGO};  // o último só com jogo
bool confirmaFechar;
const Item ENERGIA[] = {REPOUSO, REINICIAR, DESLIGAR};
const Item DA_VENTOINHA[] = {V_AUTOMATICA, V_SILENCIOSA, V_FRIA, V_MAXIMA, V_MANUAL};
constexpr int LUGAR_VENTOINHA = 5;   // em MENU
bool mostra;            // o mostrador de desempenho, com o menu fechado

const Item* lista(int& n) {
    if (aberto == DE_ENERGIA) { n = 3; return ENERGIA; }
    if (aberto == DE_VENTOINHA) { n = VENT_MODOS; return DA_VENTOINHA; }
    n = temJogo ? 11 : 10; return MENU;
}
void lerAjustes() {
    FILE* f = fopen(PASTA "/ajustes", "r");
    int v = 0;
    if (f) { if (fscanf(f, "mostrador %d", &v) != 1) v = 0; fclose(f); }
    mostra = v == 1;
}
void gravarAjustes() {
    FILE* f = fopen(PASTA "/ajustes", "w");
    if (f) { fprintf(f, "mostrador %d\n", mostra); fclose(f); }
    fsdevCommitDevice("sdmc");
}

// as cores que a dash esta usando: o estilo (linha E do dados.txt) ou o tema da comunidade (linha S)
const Tema ESTILOS[] = {
    {0xFF4FA9E8, 0xFF10243A, 0xFF2F4A66, 0x66FFFFFF, 0x1A102438, 0xFF0A78FF, 0xFFE4F2FC},
    {0xFF0E141B, 0xFFFFFFFF, 0xFFB8BCBF, 0xFF23262E, 0x14FFFFFF, 0xFF1A9FFF, 0xFF171D25},
    {0xFF070A12, 0xFFFFFFFF, 0xB0FFFFFF, 0x24FFFFFF, 0x26FFFFFF, 0xFF2F7BFF, 0xFF141A28},
    {0xFF101010, 0xFFFFFFFF, 0xB0FFFFFF, 0xFF2B2B2B, 0x1FFFFFFF, 0xFF107C10, 0xFF1A1A1A},
    {0xFFECECEE, 0xFF2D2D30, 0xFF6D7075, 0xFFFFFFFF, 0x402D2D30, 0xFF00A5C8, 0xFFF7F7F8},
    {0xFF0E141B, 0xFFFFFFFF, 0xFFB8BCBF, 0xFF23262E, 0x14FFFFFF, 0xFF1A9FFF, 0xFF171D25},
    {0xFF1C2124, 0xFFFFFFFF, 0xFFC3C9CC, 0xFF30383C, 0x1AFFFFFF, 0xFF1FA32A, 0xFF242A2E},
    {0xFF101216, 0xFFFFFFFF, 0xFFC2C5CB, 0xFF22252B, 0x1AFFFFFF, 0xFF3D8BFF, 0xFF181B20},
    {0xFF23292E, 0xFFFFFFFF, 0xFFC9CED2, 0xFF3A4248, 0x1FFFFFFF, 0xFFC3126F, 0xFF2D343A},
};
Tema tema = ESTILOS[1];
void lerTema() {
    int estilo = 1;
    char skin[32] = "", l[300];
    if (FILE* f = fopen("sdmc:/nossa-dash/dados.txt", "r")) {
        while (fgets(l, sizeof l, f)) {
            l[strcspn(l, "\r\n")] = 0;
            if (l[0] == 'E' && l[1] == ' ' && l[2] >= '0' && l[2] <= '8') estilo = l[2] - '0';
            else if (l[0] == 'S' && l[1] == ' ') snprintf(skin, sizeof skin, "%.31s", l + 2);
        }
        fclose(f);
    }
    tema = ESTILOS[estilo];
    if (!*skin) return;
    if (FILE* f = fopen("sdmc:/nossa-dash/temas/meus.txt", "r")) {
        bool este = false;
        while (fgets(l, sizeof l, f)) {
            l[strcspn(l, "\r\n")] = 0;
            if (!strncmp(l, "id ", 3)) este = !strcmp(l + 3, skin);
            else if (este && !strncmp(l, "cores ", 6)) {
                u32 c[7];
                if (sscanf(l + 6, "%x %x %x %x %x %x %x", &c[0], &c[1], &c[2], &c[3], &c[4], &c[5], &c[6]) == 7)
                    tema = {c[0], c[1], c[2], c[3], c[4], c[5], c[6]};
            }
        }
        fclose(f);
    }
}
void valor(Item i, char* t, size_t n) {
    *t = 0;
    switch (i) {
        case AUTO: snprintf(t, n, temBrilho ? (brilhoAuto ? "Ligado" : "Desligado") : "--"); break;
        case BRILHO: if (temBrilho) snprintf(t, n, "%d%%", (int)(brilho * 100 + .5f)); else snprintf(t, n, "--"); break;
        case VOLUME: if (temVolume) snprintf(t, n, "%d%%", volumeMax ? (int)(volume * 100 / volumeMax) : 0); else snprintf(t, n, "--"); break;
        case AVIAO: snprintf(t, n, temRede ? (aviao ? "Ligado" : "Desligado") : "--"); break;
        case DESEMPENHO: snprintf(t, n, relogiosOk ? PERFIS[perfilAtual()].nome : "--"); break;
        case QUADROS:
            if (!temJogo) snprintf(t, n, "sem jogo");
            else if (!fps) snprintf(t, n, "--");
            else if (!fps->trava) snprintf(t, n, "Original");
            else snprintf(t, n, "%d", fps->trava);
            break;
        case RESOLUCAO:
            if (!temJogo) snprintf(t, n, "sem jogo");
            else if (!modo) snprintf(t, n, "--");
            else snprintf(t, n, modo->padrao ? "Do console" : (modo->naTv ? "Modo TV" : "Portátil"));
            break;
        case VENTOINHA: {
            const VentEscolha e = ventoinha::escolha;
            if (!ventoinha::pronta) snprintf(t, n, "--");
            else if (e.modo == VENT_MANUAL) snprintf(t, n, "Manual %d%%", e.manual);
            else snprintf(t, n, "%s", VENT_NOMES[e.modo]);
            break;
        }
        case V_AUTOMATICA: case V_SILENCIOSA: case V_FRIA: case V_MAXIMA:
            snprintf(t, n, "%s", !ventoinha::pronta ? "--" : ventoinha::escolha.modo == i - V_AUTOMATICA ? "Em uso" : "");
            break;
        case V_MANUAL:
            snprintf(t, n, ventoinha::escolha.modo == VENT_MANUAL ? "Em uso · %d%%" : "%d%%", ventoinha::escolha.manual);
            break;
        case FECHAR_JOGO: snprintf(t, n, "%s", confirmaFechar ? "Perde o não salvo: A" : ""); break;
        default: break;
    }
}
void fechar();
void mudar(Item i, int d, bool confirmar, bool soUsa = false) {
    atualizar();
    if (i != FECHAR_JOGO) confirmaFechar = false;
    switch (i) {
        case FECHAR_JOGO:
            if (!confirmar) break;
            if (confirmaFechar) { confirmaFechar = false; fechar(); pedeFecharJogo(); }
            else confirmaFechar = true;
            break;
        case VENTOINHA:
            if (confirmar) { aberto = DE_VENTOINHA; escolhido = ventoinha::escolha.modo; }
            else ventoinha::escolher((ventoinha::escolha.modo + d + VENT_MODOS) % VENT_MODOS, ventoinha::escolha.manual);
            break;
        case V_AUTOMATICA: case V_SILENCIOSA: case V_FRIA: case V_MAXIMA:
            if (confirmar) ventoinha::escolher(i - V_AUTOMATICA, ventoinha::escolha.manual);
            break;
        case V_MANUAL: {   // A usa a velocidade marcada; para os lados, muda e já usa
            const int v = ventoinha::escolha.manual + (soUsa ? 0 : d * 10);
            ventoinha::escolher(VENT_MANUAL, v < VENT_MENOR ? VENT_MENOR : v > VENT_MAIOR ? VENT_MAIOR : v);
            break;
        }
        case REPOUSO: if (confirmar) { fechar(); ventoinha::ceder(); anota("repouso %x", appletStartSleepSequence(true)); } break;
        case REINICIAR: if (confirmar) { fechar(); tentativas(0); // desligar por aqui não é falha
            anota("reiniciar %x", appletStartRebootSequenceForOverlay()); } break;
        case DESLIGAR: if (confirmar) { fechar(); tentativas(0); anota("desligar %x", appletStartShutdownSequenceForOverlay()); } break;
        case AUTO:
            if (temBrilho) { if (brilhoAuto) lblDisableAutoBrightnessControl(); else lblEnableAutoBrightnessControl(); }
            break;
        case BRILHO:
            if (temBrilho) { float v = brilho + d * .1f; lblSetCurrentBrightnessSetting(v < 0 ? 0 : v > 1 ? 1 : v); }
            break;
        case VOLUME:
            if (temVolume) { s32 v = volume + d; audctlSetTargetVolume(saida, v < 0 ? 0 : v > volumeMax ? volumeMax : v); }
            break;
        case AVIAO: if (temRede) nifmSetWirelessCommunicationEnabled(aviao); break;
        case DESEMPENHO:
            if (relogiosOk) {
                const Perfil& p = PERFIS[(perfilAtual() + d + 4) % 4];
                const u32 hz[3] = {p.cpu, p.gpu, p.ram};
                for (u32 m = 0; m < 3; m++) {
                    struct { u32 modulo, hz; } a{m, hz[m]};
                    serviceDispatchIn(&sysclk, 8, a);
                }
            }
            break;
        case QUADROS:
            if (fps) {
                int j = 0;
                for (int k = 0; k < 4; k++) if (fps->trava == TRAVAS[k]) j = k;
                fps->trava = fps->travaNaTv = TRAVAS[(j + d + 4) % 4];
            }
            break;
        case MOSTRADOR: mostra = !mostra; gravarAjustes(); break;
        case RESOLUCAO:
            if (modo) {
                int j = modo->padrao ? 0 : (modo->naTv ? 1 : 2);
                j = (j + d + 3) % 3;
                modo->naTv = j == 1;
                modo->padrao = j == 0;
            }
            break;
    }
    atualizar();
}

void preencher(Cena& s) {
    s.tema = tema;
    s.titulo = aberto == DE_ENERGIA ? "Energia" : aberto == DE_VENTOINHA ? "Ventoinha" : "Nossa Dash";
    s.sair = aberto == DE_VENTOINHA ? "Voltar" : "Fechar";
    s.grupo = aberto == DE_VENTOINHA ? "MODO" : "CONSOLE";
    const time_t agora = time(nullptr);
    if (const struct tm* t = localtime(&agora)) strftime(s.hora, sizeof s.hora, "%H:%M", t);
    else s.hora[0] = 0;
    if (aberto == DE_VENTOINHA) {
        if (!ventoinha::pronta) snprintf(s.resumo, sizeof s.resumo, "O sistema não deixou controlar");
        else snprintf(s.resumo, sizeof s.resumo, "Girando a %d%% · %d°C", (int)(ventoinha::girando * 100 + .5f), (int)ventoinha::pele);
    } else if (relogiosOk)
        snprintf(s.resumo, sizeof s.resumo, "CPU %u · GPU %u MHz · %u°C", (unsigned)(relogios.reais[0] / MHZ),
                 (unsigned)(relogios.reais[1] / MHZ), (unsigned)(relogios.temps[0] / 1000));
    else snprintf(s.resumo, sizeof s.resumo, "Menu rápido");
    s.bateria = temBateria ? (int)bateria : -1;
    s.escolhido = escolhido;
    const Item* itens = lista(s.n);
    for (int k = 0; k < s.n; k++) {
        Linha& l = s.linhas[k];
        l = Linha{};
        l.item = itens[k];
        valor(l.item, l.valor, sizeof l.valor);
        if (l.item == AUTO && temBrilho) l.chave = brilhoAuto;
        if (l.item == AVIAO && temRede) l.chave = aviao;
        if (l.item == MOSTRADOR) l.chave = mostra;
        if (l.item == BRILHO && temBrilho) l.barra = brilho;
        if (l.item == VOLUME && temVolume && volumeMax) l.barra = (float)volume / volumeMax;
        if (l.item == VENTOINHA && ventoinha::pronta) { l.passos = VENT_MODOS; l.passo = ventoinha::escolha.modo; }
        if (l.item == V_MANUAL) l.barra = (ventoinha::escolha.manual - VENT_MENOR) / (float)(VENT_MAIOR - VENT_MENOR);
        if (l.item == DESEMPENHO && relogiosOk) { l.passos = 4; l.passo = perfilAtual(); }
        if (l.item == QUADROS && fps) {
            l.passos = 4;
            for (int i = 0; i < 4; i++) if (fps->trava == TRAVAS[i]) l.passo = i;
        }
        if (l.item == RESOLUCAO && modo) { l.passos = 3; l.passo = modo->padrao ? 0 : (modo->naTv ? 1 : 2); }
    }
}
Medidas medidas() {
    Medidas m;
    if (fps) m.fps = fps->fps;
    if (relogiosOk) {
        m.cpu = relogios.reais[0] / MHZ;
        m.gpu = relogios.reais[1] / MHZ;
        m.ram = relogios.reais[2] / MHZ;
        m.temp = relogios.temps[0] / 1000;
    }
    if (temBateria) m.bateria = bateria;
    return m;
}

// a camada vai para onde o desenho precisa: o menu na direita, o mostrador no canto esquerdo
constexpr int DIREITA = 1920 - L * 3 / 2;
bool temTela;
int posicao;
void mover(int x) {
    if (x != posicao && R_SUCCEEDED(viSetLayerPosition(&camada, x, 0))) posicao = x;
}
void desenhar() {
    if (!temTela) return;
    u32 bytes = 0;
    px = (u16*)framebufferBegin(&quadro, &bytes);
    passo = bytes / 2;
    memset(px, 0, bytes * A);
    if (aberto == SO_VOLUME) {
        char t[16];
        valor(VOLUME, t, sizeof t);
        barra_volume(tema, volumeMax ? (float)volume / volumeMax : 0, t);
    } else if (aberto != FECHADO) {
        static Cena s;
        preencher(s);
        menu(s);
    } else if (mostra) {
        mostrador(tema, medidas());
    }
    framebufferEnd(&quadro);
    mover(aberto == FECHADO ? 0 : DIREITA);
}
void abrir(int qual) {
    const bool pegar = qual == RAPIDO || qual == DE_ENERGIA;
    const bool estava = menuAberto();
    procura();
    lerTema();
    if (pegar && !estava) {
        const Result rc = appletBeginToWatchShortHomeButtonMessage();   // o controle passa para o menu
        anota("abrir %d, home %x", qual, rc);
        controle(true);
        escolhido = 0;
        confirmaFechar = false;
    }
    aberto = (decltype(aberto))qual;
    atualizar();
    desenhar();
}
void fechar() {
    if (menuAberto()) {
        controle(false);
        appletEndToWatchShortHomeButtonMessage();
    }
    aberto = FECHADO;
}

}  // namespace

extern "C" void __libnx_init_time(void);

// a volta automatica vem antes de tudo que pode travar ou abortar
extern "C" void __appInit(void) {
    if (R_FAILED(smInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM));
    if (R_FAILED(fsInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_FS));
    fsdevMountSdmc();
    voltaSeFalhou();
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        setsysExit();
    }
    if (R_SUCCEEDED(timeInitialize())) __libnx_init_time();
    anota("ligando o applet");
    Result rc = appletInitialize();
    if (R_FAILED(rc)) { anota("applet %x", rc); diagAbortWithResult(rc); }
    rc = hidInitialize();
    if (R_FAILED(rc)) { anota("hid %x", rc); diagAbortWithResult(rc); }
}

int main() {
    anota("comecou");
    Result rc = abreTela();
    anota("tela %x", rc);
    PlFontData f;
    temTela = R_SUCCEEDED(rc) && R_SUCCEEDED(plInitialize(PlServiceType_User)) &&
              R_SUCCEEDED(plGetSharedFontByType(&f, PlSharedFontType_Standard)) &&
              stbtt_InitFont(&fonte, (const unsigned char*)f.address, 0);
    if (!temTela) anota("sem tela: o menu fica parado, mas o console segue");
    hidInitializeTouchScreen();
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeAny(&pad);
    pmdmntInitialize();
    anota("hidsys %x", hidsysInitialize());
    temBrilho = R_SUCCEEDED(lblInitialize());
    temVolume = R_SUCCEEDED(audctlInitialize()) && R_SUCCEEDED(audctlGetActiveOutputTarget(&saida));
    if (temVolume) audctlGetTargetVolumeMax(&volumeMax);
    temRede = R_SUCCEEDED(nifmInitialize(NifmServiceType_Admin));
    temBateria = R_SUCCEEDED(psmInitialize());
    anota("brilho %d volume %d rede %d", temBrilho, temVolume, temRede);
    lerAjustes();
    lerTema();
    ventoinha::ligar();
    fechar();
    desenhar();

    const u64 inicio = armGetSystemTick();
    bool firme = false, tocava = false;
    s32 volumeVisto = -1;
    u64 ultima = 0, somVisto = 0, medido = 0;

    for (;;) {
        u32 aviso;
        bool mexeu = false;
        while (R_SUCCEEDED(appletGetMessage(&aviso))) {
            anota("aviso %u", (unsigned)aviso);
            if (aviso == 21 && temTela) { if (aberto == RAPIDO || aberto == DE_VENTOINHA) fechar(); else abrir(RAPIDO); }         // HOME segurado
            else if (aviso == 23 && temTela) abrir(DE_ENERGIA);                                        // desligar segurado
            else if (aviso == 20 || aviso == 22) fechar();                                  // HOME ou desligar, toque curto
            else appletProcessMessage(aviso);
            mexeu = true;
        }
        const u64 agora = armTicksToNs(armGetSystemTick());
        if (!firme && armTicksToNs(armGetSystemTick() - inicio) > 20000000000ull) {
            firme = true;
            tentativas(0);
            anota("de pe");
        }
        if (menuAberto()) {
            padUpdate(&pad);
            const u64 b = padGetButtonsDown(&pad);
            int n;
            const Item* itens = lista(n);
            if (b & HidNpadButton_AnyUp) { escolhido = (escolhido + n - 1) % n; mexeu = true; }
            if (b & HidNpadButton_AnyDown) { escolhido = (escolhido + 1) % n; mexeu = true; }
            if (b & HidNpadButton_AnyLeft) { mudar(itens[escolhido], -1, false); mexeu = true; }
            if (b & HidNpadButton_AnyRight) { mudar(itens[escolhido], 1, false); mexeu = true; }
            if (b & HidNpadButton_A) { mudar(itens[escolhido], 1, true, true); mexeu = true; }
            if (b & HidNpadButton_B) {
                if (aberto == DE_VENTOINHA) { aberto = RAPIDO; escolhido = LUGAR_VENTOINHA; }   // volta uma tela
                else fechar();
                mexeu = true;
            }
            HidTouchScreenState t = {};
            const bool toca = hidGetTouchScreenStates(&t, 1) && t.count > 0;
            if (toca && !tocava && aberto != FECHADO) {
                const int x = (int)t.touches[0].x - (1280 - L), y = t.touches[0].y;
                static Cena s;
                preencher(s);
                if (x < 0) fechar();
                else
                    for (int k = 0; k < n; k++) {
                        const int topo = topo_da_linha(s, k);
                        if (y >= topo && y < topo + altura(s)) { escolhido = k; mudar(itens[k], x < L / 2 ? -1 : 1, true); break; }
                    }
                mexeu = true;
            }
            tocava = toca;
        }
        // a barra de volume, quando o volume muda com o menu fechado
        if (temVolume && agora - ultima > 100000000ull) {
            ultima = agora;
            if (R_SUCCEEDED(audctlGetActiveOutputTarget(&saida)) && R_SUCCEEDED(audctlGetTargetVolume(&volume, saida))) {
                if (volumeVisto >= 0 && volume != volumeVisto && (aberto == FECHADO || aberto == SO_VOLUME)) {
                    aberto = SO_VOLUME;
                    somVisto = agora;
                    mexeu = true;
                }
                volumeVisto = volume;
            }
        }
        if (aberto == SO_VOLUME && agora - somVisto > 1500000000ull) { aberto = FECHADO; mexeu = true; }
        // com o menu aberto ou o mostrador ligado, os numeros se atualizam sozinhos
        const bool precisa = menuAberto() || (aberto == FECHADO && mostra);
        if (precisa && agora - medido > 500000000ull) {
            medido = agora;
            procura();
            atualizar();
            mexeu = true;
        }
        ventoinha::olhando = aberto == DE_VENTOINHA;
        if (mexeu) desenhar();
        svcSleepThread(aberto == FECHADO ? 50000000 : 16000000);
    }
}
