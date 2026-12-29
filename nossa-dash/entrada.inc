// A entrada no jogo: uma por estilo. Roda enquanto o jogo já está carregando, então não soma tempo nenhum.
// Incluído por main.c.

static uint32_t screen_w, screen_h;

static float entra(float t) { return t <= 0 ? 0 : t >= 1 ? 1 : 1 - (1 - t) * (1 - t) * (1 - t); }
static uint32_t com_alfa(uint32_t c, float a) { return (c & 0xFFFFFF) | (uint32_t)((a < 0 ? 0 : a > 1 ? 1 : a) * 255) << 24; }

static void entrada_capa(const Cover *c, float cx, float cy, float w, float h, float radius, float a)
{
	const float x = cx - w / 2, y = cy - h / 2;
	ui_shadow(x, y, w, h, radius, 40, com_alfa(0xFF000000, a * 0.5f));
	if (c)
		fill_image(&c->texture, (float)c->width / c->height, c->boxart, x, y, w, h, radius, com_alfa(WHITE, a));
	else
		ui_round(x, y, w, h, radius, com_alfa(wearing.card, a), com_alfa(wearing.panel, a));
}

// t de 0 a 1
static void entrada_quadro(float t, const Cover *c, const char *nome)
{
	const float e = entra(t / 0.7f), fim = entra((t - 0.55f) / 0.45f);
	const uint32_t acc = wearing.accent;
	ui_rect(0, 0, 1280, 720, com_alfa(0xFF000000, entra(t / 0.35f) * 0.92f));
	switch (STYLE) {
	case STYLE_TAHOE: // um cartão de vidro que cresce
		ui_gradient(0, 0, 1280, 720, com_alfa(wearing.bg, e), com_alfa(wearing.panel, e));
		ui_round(640 - 170 - 60 * e, 360 - 190 - 40 * e, 340 + 120 * e, 380 + 80 * e, 44, 0x66FFFFFF, 0x33FFFFFF);
		entrada_capa(c, 640, 340, 220 + 60 * e, 220 + 60 * e, 34, 1);
		break;
	case STYLE_PS5: // a arte ocupa a tela e escurece
		entrada_capa(c, 640, 360, 300 + 1100 * e, 300 + 640 * e, 24 * (1 - e), 1);
		ui_gradient(0, 360, 1280, 360, 0x00000000, 0xF0000000);
		ui_rect(0, 0, 1280, 720, com_alfa(0xFF000000, fim * 0.55f));
		break;
	case STYLE_XBOX: // a capa vem para a frente sobre o verde
		ui_glow(640, 360, 300 + 500 * e, 200 + 340 * e, com_alfa(acc, 0.55f));
		entrada_capa(c, 640, 330, 240 + 120 * e, 240 + 120 * e, 8, 1);
		break;
	case STYLE_SWITCH: { // um pulo e a tela clareia
		const float pulo = t < 0.3f ? entra(t / 0.3f) * 0.14f : 0.14f - 0.1f * entra((t - 0.3f) / 0.4f);
		ui_rect(0, 0, 1280, 720, com_alfa(wearing.bg, e));
		entrada_capa(c, 640, 330, 260 * (1 + pulo), 260 * (1 + pulo), 30, 1);
		ui_ring(640 - 130 * (1 + pulo), 330 - 130 * (1 + pulo), 260 * (1 + pulo), 260 * (1 + pulo), 30, 6 + 20 * e, 4, com_alfa(acc, 1 - fim));
		break;
	}
	case STYLE_CATALOG: // faixa que varre da esquerda
		ui_hgradient(0, 0, 1400 * e, 720, wearing.bg, wearing.panel);
		ui_rect(1400 * e - 8, 0, 8, 720, acc);
		entrada_capa(c, -200 + 840 * e, 330, 280, 280, 12, 1);
		break;
	case STYLE_BLOCKS: { // o bloco vira, como no painel do 360, e enche a tela
		const float vira = t < 0.3f ? 1 - t / 0.3f : entra((t - 0.3f) / 0.4f);
		const float cresce = entra((t - 0.3f) / 0.45f);
		const float w = (280 + 1000 * cresce) * (t < 0.3f ? vira : 0.15f + 0.85f * vira), h = 280 + 440 * cresce;
		ui_rect(640 - w / 2, 360 - h / 2, w, h, t < 0.3f ? wearing.card : acc);
		if (t < 0.3f)
			entrada_capa(c, 640, 360, w, 280, 0, 1);
		else
			entrada_capa(c, 640, 330, 260 * vira, 260, 0, 1);
		break;
	}
	case STYLE_PANELS: // o painel abre para os lados
		entrada_capa(c, 640, 360, 220 + 1060 * e, 720, 0, 1);
		ui_rect(640 - (110 + 530 * e) - 6, 0, 6, 720, acc);
		ui_rect(640 + (110 + 530 * e), 0, 6, 720, acc);
		ui_gradient(0, 420, 1280, 300, 0x00000000, 0xE8000000);
		break;
	case STYLE_SHELF: { // o disco sai da caixa e gira
		const float sai = entra((t - 0.15f) / 0.45f), giro = t * 26;
		const float dx = 500 + 250 * sai;
		ui_circle(dx + 40, 330, 260, 0xFFD8DCE0);
		ui_circle(dx + 40, 330, 250, 0xFFAEB6BE);
		ui_circle(dx + 40, 330, 70, wearing.bg);
		for (int i = 0; i < 3; i++) {
			const float a = giro + i * 2.094f;
			ui_circle(dx + 40 + cosf(a) * 80, 330 + sinf(a) * 80, 16, com_alfa(acc, 0.9f));
		}
		entrada_capa(c, 640 - 110 * sai, 330, 270, 270, 6, 1);
		break;
	}
	default: // SteamOS: cresce no centro, com a barra de carregar
		entrada_capa(c, 640, 320, 220 + 100 * e, 220 + 100 * e, 10, 1);
		ui_round(440, 540, 400, 6, 3, 0x33FFFFFF, 0x33FFFFFF);
		ui_round(440, 540, 40 + 360 * t, 6, 3, acc, acc);
		break;
	}
	const uint32_t tinta = STYLE == STYLE_TAHOE || STYLE == STYLE_SWITCH ? wearing.text : WHITE;
	centered(640, 590, UI_HEAD, com_alfa(tinta, e), 900, nome);
	// três pontos enquanto o jogo não desenha
	for (int i = 0; i < 3; i++) {
		const float a = 0.25f + 0.75f * fabsf(sinf(t * 7 - i * 0.7f));
		ui_circle(616 + i * 24, 650, 10, com_alfa(tinta, a * e));
	}
}

void porte_entrada(uint64_t id)
{
	char path[64];
	snprintf(path, sizeof path, "nx:\\%016llX\\jogo", (unsigned long long)id);
	const char *nome = "";
	for (int i = 0; i < count; i++)
		if (same_path(items[i].path, path))
			nome = items[i].name;
	enum { QUADROS = 54 }; // 0,9 s
	for (int f = 1; f <= QUADROS; f++) {
		uint32_t address;
		if (!NT_SUCCESS(xsdk_present_begin(&address, 5000)))
			return;
		covers_frame();
		xsdk_gpu_set_target(screen_w, screen_h);
		ui_begin();
		draw();
		entrada_quadro((float)f / QUADROS, cover_get(path), nome);
		ui_end();
		xsdk_gpu_resolve(address, screen_w, screen_h, BG);
		xsdk_present_end();
	}
}
