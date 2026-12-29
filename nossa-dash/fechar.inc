// O aviso de jogo em pausa na dash, com o botão de fechar. Incluído por main.c.

uint64_t casa_jogo_aberto(void); // casa_switch.c
void casa_pede_fim(void);

static int fechar_pedido; // quadros que ainda vale o segundo aperto

static const char *nome_do_jogo(uint64_t id)
{
	char path[64];
	snprintf(path, sizeof path, "nx:\\%016llX\\jogo", (unsigned long long)id);
	for (int i = 0; i < count; i++)
		if (same_path(items[i].path, path))
			return items[i].name;
	return id == 1 ? "Programa" : "Jogo";
}

static void draw_pausado(void)
{
	const uint64_t id = casa_jogo_aberto();
	if (!id || setup || (view != HOME && view != LIBRARY)) {
		fechar_pedido = 0;
		return;
	}
	if (fechar_pedido > 0)
		fechar_pedido--;
	char texto[128];
	snprintf(texto, sizeof texto, fechar_pedido ? "O que não foi salvo se perde. Aperte − de novo" : "%.40s em pausa   −  Fechar jogo",
		nome_do_jogo(id));
	const float w = ui_width(UI_BOLD, texto) + 44, x = 640 - w / 2, y = 14;
	ui_round(x, y, w, 42, 21, fechar_pedido ? 0xF0B3261E : 0xE0101418, fechar_pedido ? 0xF0B3261E : 0xE0101418);
	ui_border(x, y, w, 42, 21, 1, 0x50FFFFFF);
	centered(640, y + 10, UI_BOLD, WHITE, 0, texto);
	touch(x, y, w, 42, 0, INPUT_GAMEPAD_BACK);
}

// true: o botão era para o jogo em pausa
static bool input_pausado(uint16_t pressed)
{
	if (!(pressed & INPUT_GAMEPAD_BACK) || !casa_jogo_aberto() || (view != HOME && view != LIBRARY))
		return false;
	if (fechar_pedido) {
		fechar_pedido = 0;
		casa_pede_fim();
	} else
		fechar_pedido = 300; // uns cinco segundos
	return true;
}
