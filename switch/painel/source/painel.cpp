// Painel da Nossa Dash: abre por cima do jogo, na lateral.
// So mexe no que ja esta instalado no cartao: sys-clk (velocidades), SaltyNX (FPS),
// ReverseNX-RT (resolucao) e NX-FSR (nitidez). O que faltar aparece como "falta instalar".
#define NDEBUG
#define STBTT_STATIC
#define TESLA_INIT_IMPL
#include <exception_wrap.hpp>
#include <tesla.hpp>
#include "SaltyNX.h"
#include "fsr_shared.h"

namespace {

// ------------------------------------------------------------------ sys-clk (sys:clk, API 4)
struct Relogios {
    u8 ligado; u64 programa; u32 perfil;
    u32 freqs[3], reais[3], forcadas[3], temps[3];
    s32 energia[2]; u32 cargaRam[2];
};
Service sysclk{};
bool temSysclk = false;

bool servicoExiste(const char* nome) {
    Handle h;
    if (R_FAILED(smRegisterService(&h, smEncodeName(nome), false, 1))) return true;
    svcCloseHandle(h);
    smUnregisterService(smEncodeName(nome));
    return false;
}
void forcar(u32 modulo, u32 hz) {
    struct { u32 modulo, hz; } a{modulo, hz};
    if (temSysclk) serviceDispatchIn(&sysclk, 8, a);
}
bool lerRelogios(Relogios& r) {
    return temSysclk && R_SUCCEEDED(serviceDispatchOut(&sysclk, 2, r));
}

// ------------------------------------------------------------------ SaltyNX
struct __attribute__((packed)) BlocoFps {
    u32 magia; u8 fps; float media; bool ativo; u8 trava, modo, semSync, remendo, api;
    u32 marcas[10];
    u8 buffers, querBuffers, usaBuffers, querUsaBuffers, sync;
    u8 resto[96];               // resolucoes vistas pelo jogo (2 x 8 x 6 bytes)
    u8 forcaHz, naoForca60, suspende, hz;
    float leitura;
    u8 travaNaTv;
};
static_assert(offsetof(BlocoFps, travaNaTv) == 164);
struct __attribute__((packed)) BlocoModo {
    u32 magia; bool naTv, padrao, ativo; u8 res; bool usouDdr;
};

bool temSalty = false;
SharedMemory memoria{};
uintptr_t base = 0;
BlocoFps* fps = nullptr;
BlocoModo* modo = nullptr;
volatile FsrSharedBlock* nitidez = nullptr;

bool saltyRodando() {
    Handle h;
    for (int i = 0; i < 20; i++) {
        if (R_SUCCEEDED(svcConnectToNamedPort(&h, "InjectServ"))) { svcCloseHandle(h); return true; }
        svcSleepThread(1000000);
    }
    return false;
}
void abrirMemoria() {
    if (!temSalty || base || R_FAILED(SaltySD_Connect())) return;
    Handle h = INVALID_HANDLE;
    Result rc = SaltySD_GetSharedMemoryHandle(&h);
    SaltySD_Term();
    if (R_FAILED(rc)) return;
    shmemLoadRemote(&memoria, h, 0x1000, Perm_Rw);
    if (R_SUCCEEDED(shmemMap(&memoria))) base = (uintptr_t)shmemGetAddr(&memoria);
}
void* achar(u32 magia, size_t tamanho) {
    for (size_t o = 0; base && o + tamanho <= 0x1000; o += 4)
        if (*(volatile u32*)(base + o) == magia) return (void*)(base + o);
    return nullptr;
}

// ------------------------------------------------------------------ o que o painel mostra
bool temJogo = false;
u64 jogo = 0;
Relogios relogios{};
bool relogiosOk = false;
u32 bateria = 0;
bool temBrilho = false, temVolume = false;
float brilho = 0;           // 0..1
AudioTarget saida;
s32 volume = 0, volumeMin = 0, volumeMax = 15;

void atualizar() {
    u64 pid = 0;
    jogo = 0;
    temJogo = R_SUCCEEDED(pmdmntGetApplicationProcessId(&pid)) && R_SUCCEEDED(pmdmntGetProgramId(&jogo, pid));
    abrirMemoria();
    fps = nullptr; modo = nullptr; nitidez = nullptr;
    if (temJogo) {
        fps = (BlocoFps*)achar(0x465053, sizeof(BlocoFps));
        modo = (BlocoModo*)achar(0x5452584E, sizeof(BlocoModo));
        auto* n = (volatile FsrSharedBlock*)achar(FSR_SHARED_MAGIC, sizeof(FsrSharedBlock));
        if (n && n->titleIdLow == (u32)jogo && n->titleIdHigh == (u32)(jogo >> 32)) nitidez = n;
    }
    relogiosOk = lerRelogios(relogios);
    psmGetBatteryChargePercentage(&bateria);
    if (temBrilho) lblGetCurrentBrightnessSetting(&brilho);
    if (temVolume && R_SUCCEEDED(audctlGetActiveOutputTarget(&saida))) audctlGetTargetVolume(&volume, saida);
}

// ------------------------------------------------------------------ linhas
constexpr u32 MHZ = 1000000;
struct Perfil { const char* nome; u32 cpu, gpu, ram; };
const Perfil PERFIS[] = {   // 0 = deixa como o jogo pede
    {"Original", 0, 0, 0},
    {"Equilibrado", 1224 * MHZ, 0, 1600 * MHZ},
    {"Turbo", 1581 * MHZ, 460800000, 1600 * MHZ},
    {"Máximo", 1785 * MHZ, 768 * MHZ, 1600 * MHZ},
};
const int TRAVAS[] = {0, 30, 40, 60};

enum { BRILHO, VOLUME, DESEMPENHO, QUADROS, RESOLUCAO, NITIDEZ, LINHAS };
const char* const NOMES[LINHAS] = {"Brilho", "Volume", "Desempenho", "Quadros por segundo", "Resolução", "Nitidez"};
int escolhida = 0;

int perfilAtual() {
    for (int i = 0; i < 4; i++)
        if (relogios.forcadas[0] == PERFIS[i].cpu && relogios.forcadas[1] == PERFIS[i].gpu &&
            relogios.forcadas[2] == PERFIS[i].ram) return i;
    return -1;
}
// Por que a linha nao pode ser mudada agora (nullptr = pode)
const char* porque(int linha) {
    if (linha == BRILHO) return temBrilho ? nullptr : "indisponível";
    if (linha == VOLUME) return temVolume ? nullptr : "indisponível";
    if (linha == DESEMPENHO) return relogiosOk ? nullptr : "falta instalar";
    if (!temSalty) return "falta instalar";
    if (!temJogo) return "abra um jogo";
    if (linha == QUADROS) return fps ? nullptr : "reabra o jogo";
    if (linha == RESOLUCAO) return modo ? nullptr : "falta instalar";
    return nitidez ? nullptr : "falta instalar";
}
std::string valor(int linha) {
    if (const char* p = porque(linha)) return p;
    char t[32];
    switch (linha) {
        case BRILHO:
            snprintf(t, sizeof t, "%d%%", (int)(brilho * 100 + 0.5f));
            return t;
        case VOLUME:
            snprintf(t, sizeof t, "%d%%", volumeMax > volumeMin ? (int)((volume - volumeMin) * 100 / (volumeMax - volumeMin)) : 0);
            return t;
        case DESEMPENHO: { int i = perfilAtual(); return i < 0 ? "Outro" : PERFIS[i].nome; }
        case QUADROS:
            if (!fps->trava) return "Original";
            snprintf(t, sizeof t, "%d", fps->trava);
            return t;
        case RESOLUCAO: return modo->padrao ? "Do console" : (modo->naTv ? "Modo TV" : "Portátil");
        default:
            if (!nitidez->enabled || !nitidez->sharpness) return "Desligada";
            snprintf(t, sizeof t, "%u%%", (unsigned)(nitidez->sharpness / 10));
            return t;
    }
}
void mudar(int linha, int passo) {
    atualizar();
    if (porque(linha)) return;
    switch (linha) {
        case BRILHO: {
            float v = brilho + passo * 0.1f;
            v = v < 0 ? 0 : (v > 1 ? 1 : v);
            lblSetCurrentBrightnessSetting(v);
            break;
        }
        case VOLUME: {
            s32 v = volume + passo;
            v = v < volumeMin ? volumeMin : (v > volumeMax ? volumeMax : v);
            audctlSetTargetVolume(saida, v);
            break;
        }
        case DESEMPENHO: {
            int i = perfilAtual();
            i = i < 0 ? 0 : (i + passo + 4) % 4;
            forcar(0, PERFIS[i].cpu); forcar(1, PERFIS[i].gpu); forcar(2, PERFIS[i].ram);
            break;
        }
        case QUADROS: {
            int i = 0;
            for (int j = 0; j < 4; j++) if (fps->trava == TRAVAS[j]) i = j;
            i = (i + passo + 4) % 4;
            fps->trava = TRAVAS[i];
            fps->travaNaTv = TRAVAS[i];
            break;
        }
        case RESOLUCAO: {
            int i = modo->padrao ? 0 : (modo->naTv ? 1 : 2);
            i = (i + passo + 3) % 3;
            modo->naTv = i == 1;
            modo->padrao = i == 0;
            break;
        }
        default: {
            int i = nitidez->enabled ? (int)(nitidez->sharpness + 125) / 250 : 0;
            i = (i + passo + 5) % 5;
            nitidez->sharpness = i * 250;
            nitidez->enabled = i != 0;
            break;
        }
    }
    atualizar();
}

// ------------------------------------------------------------------ desenho
const tsl::Color FUNDO(1, 1, 1, 15), CARTAO(3, 3, 3, 15), MARCA(5, 11, 2, 15),
    CLARO(15, 15, 15, 15), APAGADO(9, 9, 9, 15);
constexpr s32 TOPO = 180, ALTURA = 72, VAO = 8;

void desenhar(tsl::gfx::Renderer* r, s32 x, s32 y, s32 w, s32 h) {
    (void)x; (void)y; (void)w; (void)h;
    const s32 largura = tsl::cfg::FramebufferWidth, altura = tsl::cfg::FramebufferHeight;
    char t[96];
    r->drawRect(0, 0, largura, altura, FUNDO);
    r->drawRect(0, 0, largura, 6, MARCA);
    r->drawString("Nossa Dash", false, 24, 54, 32, CLARO);
    snprintf(t, sizeof t, "Bateria %u%%", (unsigned)bateria);
    r->drawString(t, false, largura - 160, 52, 20, APAGADO);

    if (fps && fps->ativo) snprintf(t, sizeof t, "%.0f", fps->media);
    else snprintf(t, sizeof t, "--");
    r->drawString(t, false, 24, 132, 60, MARCA);
    r->drawString("quadros por segundo", false, 24, 160, 18, APAGADO);
    if (relogiosOk) {
        snprintf(t, sizeof t, "CPU %u  GPU %u  RAM %u", relogios.reais[0] / MHZ, relogios.reais[1] / MHZ, relogios.reais[2] / MHZ);
        r->drawString(t, false, 186, 108, 18, CLARO);
        snprintf(t, sizeof t, "Chip %u°C  Placa %u°C", relogios.temps[0] / 1000, relogios.temps[1] / 1000);
        r->drawString(t, false, 186, 136, 18, APAGADO);
    }

    for (int i = 0; i < LINHAS; i++) {
        const s32 topo = TOPO + i * (ALTURA + VAO);
        if (i == escolhida) r->drawRoundedRect(13, topo - 3, largura - 26, ALTURA + 6, 14, MARCA);
        r->drawRoundedRect(16, topo, largura - 32, ALTURA, 12, CARTAO);
        r->drawString(NOMES[i], false, 34, topo + 26, 17, APAGADO);
        const bool pode = !porque(i);
        r->drawString(valor(i), false, 34, topo + 58, 24, pode ? CLARO : APAGADO);
        if (pode && i == escolhida) r->drawString("\uE0ED \uE0EE", false, largura - 108, topo + 56, 22, CLARO);
    }
    r->drawString("\uE0E1 Fechar", false, 24, altura - 24, 22, CLARO);
}

class Tela : public tsl::Gui {
    u64 ultima = 0;
    bool tocava = false;
public:
    tsl::elm::Element* createUI() override {
        atualizar();
        return new tsl::elm::CustomDrawer(desenhar);
    }
    void update() override {
        const u64 agora = armTicksToNs(armGetSystemTick());
        if (agora - ultima > 500000000ULL) { ultima = agora; atualizar(); }
    }
    bool handleInput(u64 baixou, u64, const HidTouchState& toque, HidAnalogStickState, HidAnalogStickState) override {
        const bool tocando = toque.x || toque.y;
        if (tocando && !tocava) {
            const s32 tx = (s32)toque.x - (ult::useRightAlignment ? 1280 - (s32)tsl::cfg::FramebufferWidth : 0);
            const s32 ty = toque.y;
            if (tx >= 0 && tx < (s32)tsl::cfg::FramebufferWidth) {
                for (int i = 0; i < LINHAS; i++) {
                    const s32 topo = TOPO + i * (ALTURA + VAO);
                    if (ty >= topo && ty < topo + ALTURA) { escolhida = i; mudar(i, tx < (s32)tsl::cfg::FramebufferWidth / 2 ? -1 : 1); }
                }
                if (ty > (s32)tsl::cfg::FramebufferHeight - 60) tsl::Overlay::get()->hide();
            }
        }
        tocava = tocando;
        if (baixou & HidNpadButton_B) { tsl::Overlay::get()->hide(); return true; }
        if (baixou & HidNpadButton_AnyUp) escolhida = (escolhida + LINHAS - 1) % LINHAS;
        if (baixou & HidNpadButton_AnyDown) escolhida = (escolhida + 1) % LINHAS;
        if (baixou & (HidNpadButton_AnyRight | HidNpadButton_A)) mudar(escolhida, 1);
        if (baixou & HidNpadButton_AnyLeft) mudar(escolhida, -1);
        return true;
    }
};

class Painel : public tsl::Overlay {
public:
    void initServices() override {
        fsdevMountSdmc();
        pmdmntInitialize();
        psmInitialize();
        temSysclk = servicoExiste("sys:clk") && R_SUCCEEDED(smGetService(&sysclk, "sys:clk"));
        temSalty = saltyRodando();
        temBrilho = R_SUCCEEDED(lblInitialize());
        temVolume = R_SUCCEEDED(audctlInitialize()) && R_SUCCEEDED(audctlGetActiveOutputTarget(&saida));
        if (temVolume) { audctlGetTargetVolumeMin(&volumeMin); audctlGetTargetVolumeMax(&volumeMax); }
    }
    void exitServices() override {
        if (base) shmemClose(&memoria);
        base = 0;
        if (temSysclk) serviceClose(&sysclk);
        audctlExit();
        lblExit();
        psmExit();
        pmdmntExit();
    }
    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<Tela>(); }
};

}  // namespace

int main(int argc, char** argv) {
    return tsl::loop<Painel, tsl::impl::LaunchFlags::None>(argc, argv);
}
