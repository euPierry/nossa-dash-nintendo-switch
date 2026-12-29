// O menu rapido da Nossa Dash: entra no lugar do menu do sistema (overlayDisp, 010000000000100C),
// o que abre ao segurar HOME ou o botao de desligar.
// Se ele nao conseguir ficar de pe duas vezes seguidas, tira a si mesmo do cartao e reinicia.
#include <switch.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"
#include "SaltyNX.h"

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

// ---------------------------------------------------------------- tela
constexpr int L = 448, A = 720;
ViDisplay tela;
ViLayer camada;
NWindow janela;
Framebuffer quadro;
u16* px;
u32 passo;                  // em pontos
stbtt_fontinfo fonte;

Result pilha(u32 qual) {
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
        for (u32 q : pilhas) pilha(q);
        rc = viSetLayerSize(&camada, L * 3 / 2, A * 3 / 2);
    }
    if (R_SUCCEEDED(rc)) rc = viSetLayerPosition(&camada, 1920 - L * 3 / 2, 0);
    if (R_SUCCEEDED(rc)) rc = nwindowCreateFromLayer(&janela, &camada);
    if (R_SUCCEEDED(rc)) rc = framebufferCreate(&quadro, &janela, L, A, PIXEL_FORMAT_RGBA_4444, 2);
    if (R_SUCCEEDED(rc)) rc = framebufferMakeLinear(&quadro);
    return rc;
}

// cor 0xRGBA de 4 bits; mistura pela opacidade a (0..15)
inline void ponto(int x, int y, u16 cor, int a) {
    if (x < 0 || y < 0 || x >= L || y >= A || a <= 0) return;
    u16* p = px + y * passo + x;
    if (a >= 15) { *p = cor; return; }
    u16 f = *p, r = 0;
    for (int d = 0; d < 16; d += 4) {
        int c = (cor >> d) & 15, b = (f >> d) & 15;
        int v = d == 12 ? b + (15 - b) * a / 15 : b + (c - b) * a / 15;
        r |= v << d;
    }
    *p = r;
}
constexpr u16 rgba(int r, int g, int b, int a) { return r | g << 4 | b << 8 | a << 12; }
void caixa(int x, int y, int w, int h, u16 cor, int raio = 0) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int dx = i < raio ? raio - i : (i >= w - raio ? i - (w - raio - 1) : 0);
            int dy = j < raio ? raio - j : (j >= h - raio ? j - (h - raio - 1) : 0);
            if (dx * dx + dy * dy > raio * raio) continue;
            ponto(x + i, y + j, cor, 15);
        }
}
int letra(const char*& s) {
    unsigned char c = *s++;
    if (c < 128) return c;
    int n = c >= 0xE0 ? 2 : 1, v = c & (n == 2 ? 15 : 31);
    while (n-- && *s) v = v << 6 | (*s++ & 63);
    return v;
}
void texto(int x, int y, int tam, u16 cor, const char* s) {
    const float e = stbtt_ScaleForPixelHeight(&fonte, tam * 1.25f);
    static u8 mapa[96 * 96];
    float cx = x;
    while (*s) {
        const int c = letra(s);
        int av, lsb, x0, y0, x1, y1;
        stbtt_GetCodepointHMetrics(&fonte, c, &av, &lsb);
        stbtt_GetCodepointBitmapBox(&fonte, c, e, e, &x0, &y0, &x1, &y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w > 0 && h > 0 && w <= 96 && h <= 96) {
            stbtt_MakeCodepointBitmap(&fonte, mapa, w, h, w, e, e, c);
            for (int j = 0; j < h; j++)
                for (int i = 0; i < w; i++) ponto((int)cx + x0 + i, y + y0 + j, cor, mapa[j * w + i] >> 4);
        }
        cx += av * e;
    }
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

enum Item { REPOUSO, AUTO, BRILHO, VOLUME, AVIAO, DESEMPENHO, QUADROS, RESOLUCAO, REINICIAR, DESLIGAR };
const Item MENU[] = {REPOUSO, AUTO, BRILHO, VOLUME, AVIAO, DESEMPENHO, QUADROS, RESOLUCAO};
const Item ENERGIA[] = {REPOUSO, REINICIAR, DESLIGAR};
const char* const NOMES[] = {"Modo de repouso", "Brilho automático", "Brilho", "Volume", "Modo avião",
                             "Desempenho", "Quadros por segundo", "Resolução", "Reiniciar", "Desligar"};

enum { FECHADO, RAPIDO, DE_ENERGIA, SO_VOLUME } aberto = FECHADO;
int escolhido = 0;

const Item* lista(int& n) {
    if (aberto == DE_ENERGIA) { n = 3; return ENERGIA; }
    n = 8; return MENU;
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
        default: break;
    }
}
void fechar();
void mudar(Item i, int d, bool confirmar) {
    atualizar();
    switch (i) {
        case REPOUSO: if (confirmar) { fechar(); anota("repouso %x", appletStartSleepSequence(true)); } break;
        case REINICIAR: if (confirmar) { fechar(); anota("reiniciar %x", appletStartRebootSequenceForOverlay()); } break;
        case DESLIGAR: if (confirmar) { fechar(); anota("desligar %x", appletStartShutdownSequenceForOverlay()); } break;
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

constexpr int TOPO = 96, ALT = 64, VAO = 8;
const u16 FUNDO = rgba(1, 1, 1, 15), CARTAO = rgba(3, 3, 3, 15), MARCA = rgba(5, 11, 2, 15),
          CLARO = rgba(15, 15, 15, 15), APAGADO = rgba(9, 9, 9, 15);

void desenhar() {
    u32 bytes = 0;
    u16* fb = (u16*)framebufferBegin(&quadro, &bytes);
    px = fb;
    passo = bytes / 2;
    memset(fb, 0, bytes * A);
    if (aberto == SO_VOLUME) {
        char t[16];
        caixa(24, 24, L - 48, 76, FUNDO, 14);
        texto(44, 56, 20, APAGADO, "Volume");
        valor(VOLUME, t, sizeof t);
        texto(L - 110, 56, 22, CLARO, t);
        caixa(44, 72, L - 88, 12, CARTAO, 6);
        if (volumeMax && volume > 0) caixa(44, 72, (L - 88) * volume / volumeMax, 12, MARCA, 6);
    } else if (aberto != FECHADO) {
        char t[64];
        caixa(0, 0, L, A, FUNDO);
        caixa(0, 0, 6, A, MARCA);
        texto(24, 50, 28, CLARO, aberto == DE_ENERGIA ? "Energia" : "Nossa Dash");
        if (temBateria) { snprintf(t, sizeof t, "%u%%", (unsigned)bateria); texto(L - 80, 50, 20, APAGADO, t); }
        if (aberto == RAPIDO && relogiosOk) {
            snprintf(t, sizeof t, "CPU %u  GPU %u  %u°C", relogios.reais[0] / MHZ, relogios.reais[1] / MHZ, relogios.temps[0] / 1000);
            texto(24, 80, 15, APAGADO, t);
        }
        int n;
        const Item* itens = lista(n);
        for (int k = 0; k < n; k++) {
            const int y = TOPO + k * (ALT + VAO);
            if (k == escolhido) caixa(17, y - 3, L - 34, ALT + 6, MARCA, 13);
            caixa(20, y, L - 40, ALT, CARTAO, 10);
            texto(36, y + 39, 19, CLARO, NOMES[itens[k]]);
            valor(itens[k], t, sizeof t);
            texto(L - 160, y + 39, 18, APAGADO, t);
        }
        texto(24, A - 20, 17, APAGADO, "B Fechar     A Escolher");
    }
    framebufferEnd(&quadro);
}

void abrir(int qual) {
    const bool pegar = qual == RAPIDO || qual == DE_ENERGIA;
    procura();
    if (pegar && aberto != RAPIDO && aberto != DE_ENERGIA) {
        const Result rc = appletBeginToWatchShortHomeButtonMessage();   // o controle passa para o menu
        anota("abrir %d, home %x", qual, rc);
        controle(true);
        escolhido = 0;
    }
    aberto = (decltype(aberto))qual;
    atualizar();
}
void fechar() {
    if (aberto == RAPIDO || aberto == DE_ENERGIA) {
        controle(false);
        appletEndToWatchShortHomeButtonMessage();
    }
    aberto = FECHADO;
}

}  // namespace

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
    if (R_FAILED(rc)) { fsdevCommitDevice("sdmc"); diagAbortWithResult(rc); }
    PlFontData f;
    if (R_FAILED(plInitialize(PlServiceType_User)) || R_FAILED(plGetSharedFontByType(&f, PlSharedFontType_Standard)) ||
        !stbtt_InitFont(&fonte, (const unsigned char*)f.address, 0))
        diagAbortWithResult(MAKERESULT(420, 1));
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
    fechar();
    desenhar();

    const u64 inicio = armGetSystemTick();
    bool firme = false, tocava = false;
    s32 volumeVisto = -1;
    u64 ultima = 0, somVisto = 0;

    for (;;) {
        u32 aviso;
        bool mexeu = false;
        while (R_SUCCEEDED(appletGetMessage(&aviso))) {
            anota("aviso %u", (unsigned)aviso);
            if (aviso == 21) { if (aberto == RAPIDO) fechar(); else abrir(RAPIDO); }         // HOME segurado
            else if (aviso == 23) abrir(DE_ENERGIA);                                        // desligar segurado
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
        if (aberto == RAPIDO || aberto == DE_ENERGIA) {
            padUpdate(&pad);
            const u64 b = padGetButtonsDown(&pad);
            int n;
            const Item* itens = lista(n);
            if (b & HidNpadButton_AnyUp) { escolhido = (escolhido + n - 1) % n; mexeu = true; }
            if (b & HidNpadButton_AnyDown) { escolhido = (escolhido + 1) % n; mexeu = true; }
            if (b & HidNpadButton_AnyLeft) { mudar(itens[escolhido], -1, false); mexeu = true; }
            if (b & HidNpadButton_AnyRight) { mudar(itens[escolhido], 1, false); mexeu = true; }
            if (b & HidNpadButton_A) { mudar(itens[escolhido], 1, true); mexeu = true; }
            if (b & HidNpadButton_B) { fechar(); mexeu = true; }
            HidTouchScreenState t = {};
            const bool toca = hidGetTouchScreenStates(&t, 1) && t.count > 0;
            if (toca && !tocava && aberto != FECHADO) {
                const int x = (int)t.touches[0].x - (1280 - L), y = t.touches[0].y;
                if (x < 0) fechar();
                else
                    for (int k = 0; k < n; k++) {
                        const int topo = TOPO + k * (ALT + VAO);
                        if (y >= topo && y < topo + ALT) { escolhido = k; mudar(itens[k], x < L / 2 ? -1 : 1, true); break; }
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
        if (mexeu) desenhar();
        svcSleepThread(aberto == FECHADO ? 50000000 : 16000000);
    }
}
