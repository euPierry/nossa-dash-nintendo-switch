// Quem controla a ventoinha. Em Automática não toca em nada: é o sistema. Nos outros modos, tira o controle dele (tc)
// e gira conforme a temperatura. Antes de o console dormir, e se a leitura falhar, devolve o controle ao sistema.
namespace ventoinha {

VentEscolha escolha = {VENT_AUTOMATICA, 50};
volatile bool olhando;           // a tela da ventoinha está aberta
volatile bool pronta;            // o sistema deixou: serviços abertos
volatile float girando, pele;    // para mostrar
bool minha;                      // só a thread mexe
bool gravar;
Mutex tranca;
FanController motor;
PscPmModule energia;
Thread fio;

void escolher(int modo, int manual) {
    if (!pronta) return;
    mutexLock(&tranca);
    escolha = {modo, manual};
    gravar = true;
    mutexUnlock(&tranca);
}
void devolver() {
    if (!minha) return;
    const Result rc = tcEnableFanControl();
    anota("ventoinha: com o sistema %x", rc);
    if (R_SUCCEEDED(rc)) minha = false;
}
// a escolha feita na dash chega por este arquivo
void arquivo(bool& visto) {
    mutexLock(&tranca);
    const bool grava = gravar;
    const VentEscolha e = escolha;
    gravar = false;
    mutexUnlock(&tranca);
    if (grava) {
        if (FILE* f = fopen("sdmc:/" VENT_ARQUIVO, "w")) { vent_gravar(f, e); fclose(f); }
        fsdevCommitDevice("sdmc");
        anota("ventoinha: modo %d, manual %d", e.modo, e.manual);
        return;
    }
    static int espera;
    if (espera-- > 0) return;
    espera = 1;
    u64 jogo;
    if (visto && R_SUCCEEDED(pmdmntGetApplicationProcessId(&jogo))) return;   // com jogo aberto, não lê o cartão
    if (FILE* f = fopen("sdmc:/" VENT_ARQUIVO, "r")) {
        VentEscolha nova = e;
        const bool ok = vent_ler(f, &nova);
        fclose(f);
        mutexLock(&tranca);
        if (ok && !gravar) escolha = nova;
        mutexUnlock(&tranca);
    } else {
        gravar = true;   // também é como a dash sabe que o controle existe
    }
    visto = true;
}
void girar(Service* relogio, bool temRelogio) {
    mutexLock(&tranca);
    const VentEscolha e = escolha;
    mutexUnlock(&tranca);
    const bool automatica = e.modo == VENT_AUTOMATICA;
    if (automatica) devolver();
    if (automatica && !olhando) return;
    s32 mili = 0;
    const Result rc = tcGetSkinTemperatureMilliC(&mili);
    if (R_FAILED(rc) || mili < 1000 || mili > 120000) { devolver(); return; }
    pele = mili / 1000.f;
    float agora = girando;
    if (automatica) {
        if (R_SUCCEEDED(fanControllerGetRotationSpeedLevel(&motor, &agora))) girando = agora;
        return;
    }
    float chip = 0;
    struct { u8 ligado; u64 programa; u32 perfil, freqs[3], reais[3], forcadas[3], temps[3]; s32 energia[2]; u32 ram[2]; } r;
    if (temRelogio && R_SUCCEEDED(serviceDispatchOut(relogio, 2, r))) chip = r.temps[0] / 1000.f;
    bool doSistema = true;
    if (!minha) fanControllerGetRotationSpeedLevel(&motor, &agora);
    if (R_FAILED(tcIsFanControlEnabled(&doSistema)) || doSistema) {
        const Result t = tcDisableFanControl();
        if (!minha) anota("ventoinha: com a dash %x, pele %d, chip %d", t, (int)pele, (int)chip);
        minha = true;
        if (R_FAILED(t)) { devolver(); return; }
    }
    const float v = vent_passo(agora, vent_nivel(e, pele, chip, agora));
    if (R_FAILED(fanControllerSetRotationSpeedLevel(&motor, v))) devolver();
    else girando = v;
    // uma linha no registro alguns segundos depois de cada troca, com a velocidade que o sistema diz ter
    static VentEscolha anotada = {-1, 0};
    static int calma;
    if (anotada.modo != e.modo || anotada.manual != e.manual) { anotada = e; calma = 8; }
    else if (calma > 0 && --calma == 0) {
        float lida = -1;
        fanControllerGetRotationSpeedLevel(&motor, &lida);
        anota("ventoinha: modo %d, pedi %d%%, lida %d%%, pele %d, chip %d", e.modo, (int)(v * 100 + .5f), (int)(lida * 100 + .5f), (int)pele, (int)chip);
    }
}
void volta(void*) {
    Service relogio;
    bool temRelogio = false, dormindo = false;
    bool visto = false;
    int tentar = 0;
    for (;;) {
        // acorda a cada segundo ou quando o console vai dormir
        if (R_SUCCEEDED(eventWait(&energia.event, 1000000000ull))) {
            PscPmState estado;
            u32 bandeiras;
            if (R_SUCCEEDED(pscPmModuleGetRequest(&energia, &estado, &bandeiras))) {
                dormindo = estado != PscPmState_Awake && estado != PscPmState_ReadyAwaken;
                if (dormindo) devolver();
                pscPmModuleAcknowledge(&energia, estado);
            }
            continue;
        }
        if (dormindo) continue;
        // procurar o sys-clk registra o nome dele por um instante: só depois que ele já teve tempo de subir
        if (!temRelogio && tentar < 40 && ++tentar > 30) {
            Handle h;
            if (R_FAILED(smRegisterService(&h, smEncodeName("sys:clk"), false, 1))) temRelogio = R_SUCCEEDED(smGetService(&relogio, "sys:clk"));
            else { svcCloseHandle(h); smUnregisterService(smEncodeName("sys:clk")); }
        }
        arquivo(visto);
        girar(&relogio, temRelogio);
    }
}
// sem o aviso de que o console vai dormir não controla: já houve travamento ao dormir em outros programas do tipo
void ligar() {
    Result rc = tcInitialize();
    if (R_SUCCEEDED(rc)) rc = fanInitialize();
    if (R_SUCCEEDED(rc)) rc = fanOpenController(&motor, 0x3D000001);
    if (R_SUCCEEDED(rc)) rc = pscmInitialize();
    const u32 antes[] = {PscPmModuleId_Fan, PscPmModuleId_Tc, PscPmModuleId_Fs};
    if (R_SUCCEEDED(rc)) rc = pscmGetPmModule(&energia, (PscPmModuleId)125, antes, 3, true);
    if (R_SUCCEEDED(rc)) rc = threadCreate(&fio, volta, nullptr, nullptr, 0x8000, 45, -2);
    if (R_SUCCEEDED(rc)) rc = threadStart(&fio);
    pronta = R_SUCCEEDED(rc);
    anota("ventoinha %x", rc);
}

}  // namespace ventoinha
