// A tela de toque. Cada tela diz, enquanto desenha, onde estão as partes que respondem ao dedo e o que muda quando tocam nelas;
// o toque muda a escolha e, se for o caso, aperta o botão que já fazia aquilo no controle. Incluído por main.c.

// um valor para gravar numa variável da dash: a escolha da tela
typedef struct {
	void *at;
	int to;
	uint8_t size;
} TouchSet;

#define SET(v, value) (TouchSet){ &(v), (int)(value), sizeof(v) }

enum {
	T_NOW = 0,
	T_TWICE = 1,  // o primeiro toque só escolhe; o segundo abre. Segurar o dedo abre os detalhes
	T_DOWN = 2,   // lista ou grade que corre de cima para baixo
	T_ACROSS = 4, // a que corre para os lados
	T_SLIDE = 8,  // barra: a metade tocada diminui ou aumenta, e arrastar também
	T_STILL = 16, // não arrasta: um toque torto continua valendo, como nas teclas
	T_FOCUS = 32, // fileira parada no escolhido: arrastar por cima dela leva o foco para lá
};

enum { MAX_ZONES = 400, MAX_SETS = 4, TOUCH_ARROWS = 15 };

typedef struct {
	float x0, y0, x1, y1, w, h; // a parte que aparece, e o tamanho inteiro
	uint16_t press, flags;
	int count;
	TouchSet set[MAX_SETS];
} TouchZone;

static TouchZone zones[MAX_ZONES];
static int zone_count;
static bool touch_pages; // nesta tela, arrastar para o lado troca de aba

// pedidos que main.c atende logo depois do toque
static int want_area = -1, want_go = -1, want_style = -1;

static void touch_add(float x, float y, float w, float h, int flags, uint16_t press, const TouchSet *set)
{
	float seen[4];
	ui_seen(seen);
	TouchZone z = { .x0 = x < seen[0] ? seen[0] : x, .y0 = y < seen[1] ? seen[1] : y, .x1 = x + w > seen[2] ? seen[2] : x + w,
		.y1 = y + h > seen[3] ? seen[3] : y + h, .w = w, .h = h, .press = press, .flags = (uint16_t)flags };
	if (z.x1 - z.x0 < 8 || z.y1 - z.y0 < 8 || zone_count >= MAX_ZONES)
		return;
	while (z.count < MAX_SETS && set[z.count].at) {
		z.set[z.count] = set[z.count];
		z.count++;
	}
	zones[zone_count++] = z;
}

#define touch(x, y, w, h, flags, press, ...) touch_add(x, y, w, h, flags, press, (const TouchSet[]){ __VA_ARGS__ __VA_OPT__(,) { 0 } })

static void touch_reset(void)
{
	zone_count = 0;
	touch_pages = false;
}

// Um painel por cima da tela: nada do que está atrás responde. Tocar fora aperta outside; dentro, só o que vier depois.
static void touch_over(float x, float y, float w, float h, uint16_t outside)
{
	touch_reset();
	touch(0, 0, 1280, 720, T_NOW, outside);
	touch(x, y, w, h, T_NOW, 0);
}

// A dica de um botão no rodapé também é o botão. "LB RB" são dois, um em cada metade.
static void touch_key(float x, float cy, float w, const char *button)
{
	static const struct {
		const char *name;
		uint16_t press;
	} known[] = { { "A", INPUT_GAMEPAD_A }, { "B", INPUT_GAMEPAD_B }, { "X", INPUT_GAMEPAD_X }, { "Y", INPUT_GAMEPAD_Y }, { "START", INPUT_GAMEPAD_START },
		{ "BACK", INPUT_GAMEPAD_BACK }, { "LB", INPUT_GAMEPAD_LEFT_SHOULDER }, { "RB", INPUT_GAMEPAD_RIGHT_SHOULDER }, { "BAIXO", INPUT_GAMEPAD_DPAD_DOWN },
		{ "DIREITA", INPUT_GAMEPAD_DPAD_RIGHT }, { "ESQUERDA", INPUT_GAMEPAD_DPAD_LEFT } };
	const float x0 = x - 10, y = cy - 24, wide_one = w + 20, h = 48;
	if (!strcmp(button, "LB RB")) {
		touch(x0, y, wide_one / 2, h, T_NOW, INPUT_GAMEPAD_LEFT_SHOULDER);
		touch(x0 + wide_one / 2, y, wide_one / 2, h, T_NOW, INPUT_GAMEPAD_RIGHT_SHOULDER);
	}
	for (size_t i = 0; i < sizeof known / sizeof *known; i++)
		if (!strcmp(button, known[i].name))
			touch(x0, y, wide_one, h, T_NOW, known[i].press);
}

// ---- o dedo ----

static bool touch_matches(const TouchZone *z)
{
	for (int i = 0; i < z->count; i++)
		if (memcmp(z->set[i].at, &z->set[i].to, z->set[i].size))
			return false;
	return true;
}

static void touch_apply(const TouchZone *z)
{
	if (!touch_matches(z))
		confirm = -1;
	for (int i = 0; i < z->count; i++)
		memcpy(z->set[i].at, &z->set[i].to, z->set[i].size);
}

static const TouchZone *touch_at(float x, float y)
{
	for (int i = zone_count - 1; i >= 0; i--)
		if (x >= zones[i].x0 && x < zones[i].x1 && y >= zones[i].y0 && y < zones[i].y1)
			return &zones[i];
	return NULL;
}

// Numa lista a seta anda a partir do escolhido, que pode estar do outro lado da tela: antes ele pula para a beirada que vai correr.
static void touch_edge(const TouchZone *from, uint16_t arrow, float x, float y)
{
	const bool down = from->flags & T_DOWN;
	const int way = arrow & (INPUT_GAMEPAD_DPAD_DOWN | INPUT_GAMEPAD_DPAD_RIGHT) ? 1 : -1;
	const TouchZone *best = NULL;
	float score = 0;
	for (int i = 0; i < zone_count; i++) {
		const TouchZone *z = &zones[i];
		if (!z->count || z->flags != from->flags || z->set[z->count - 1].at != from->set[from->count - 1].at)
			continue;
		// só quem aparece quase inteiro
		if ((z->x1 - z->x0) < z->w * 0.6f || (z->y1 - z->y0) < z->h * 0.6f)
			continue;
		const float off = down ? (z->x0 + z->x1) / 2 - x : (z->y0 + z->y1) / 2 - y;
		const float s = (down ? z->y0 : z->x0) * way * 100 - (off < 0 ? -off : off);
		if (!best || s > score) {
			best = z;
			score = s;
		}
	}
	if (best)
		touch_apply(best);
}

static bool touch_dragged; // as setas deste quadro vieram do dedo

// O que o dedo ainda não virou em seta: a lista anda junto com ele por esse tanto, sem esperar o próximo passo.
static float pull;
static int pull_axis;
static const void *pull_of; // a escolha que a lista arrastada muda

static float touch_pull(int axis, const void *of)
{
	return axis == pull_axis && of == pull_of ? pull : 0;
}

// Onde desenhar uma lista que quer chegar a want: base é a posição dela sem o dedo, que o desenho guarda entre os quadros.
static float glide(float *base, float want, float ease, int axis, const void *of)
{
	const bool held = axis == pull_axis && of == pull_of;
	*base += (want - *base) * (held && pull ? 1 : ease);
	if (*base - want < 0.5f && want - *base < 0.5f)
		*base = want;
	return *base - touch_pull(axis, of);
}

// O dedo está em cima de uma parte que responde: ela acende na hora, antes de qualquer coisa acontecer.
static TouchZone held_zone;
static bool held;

static void touch_glow(void)
{
	if (!held)
		return;
	const float r = STYLE == STYLE_BLOCKS ? 6 : STYLE == STYLE_SWITCH || STYLE == STYLE_TAHOE || STYLE == STYLE_PANELS ? 18 : 9;
	const uint32_t c = STYLE == STYLE_SWITCH ? 0x2400A5C8 : 0x30FFFFFF;
	ui_round(held_zone.x0, held_zone.y0, held_zone.x1 - held_zone.x0, held_zone.y1 - held_zone.y0, r, c, c);
}

// Onde a grade inteira está à vista, um toque já abre. Onde o toque mostra alguma coisa antes (a caixa que sai da estante,
// o painel que abre, o destaque que acompanha a fileira), o primeiro escolhe e o segundo abre.
static bool touch_one_tap(const TouchZone *z)
{
	if (touch_one_tap_screen() || STYLE == STYLE_BLOCKS || STYLE == STYLE_SWITCH || STYLE == STYLE_TAHOE)
		return true;
	return (z->flags & T_DOWN) && STYLE != STYLE_PANELS && STYLE != STYLE_SHELF;
}

// A escolha que arrastar esta parte muda.
static void *touch_var(const TouchZone *z)
{
	if (!z->count)
		return NULL;
	void *at = z->set[z->count - 1].at;
	return at == (void *)touch_focus_zone() ? (void *)touch_focus_item() : at;
}

// De um item ao outro na lista: a menor distância entre os vizinhos do mesmo tamanho.
static float touch_pitch(const TouchZone *from, int axis)
{
	float best = 0;
	for (int i = 0; i < zone_count; i++) {
		const TouchZone *z = &zones[i];
		if (z->flags != from->flags || touch_var(z) != touch_var(from))
			continue;
		for (int j = 0; j < zone_count; j++) {
			const TouchZone *o = &zones[j];
			if (o->flags != z->flags || touch_var(o) != touch_var(z) || o->w != z->w || o->h != z->h)
				continue;
			const float d = axis == 1 ? o->x0 - z->x0 : o->y0 - z->y0;
			// quem está cortado pela beirada daria uma distância errada
			if (d > 30 && (axis == 1 ? o->x1 - o->x0 >= o->w - 1 && z->x1 - z->x0 >= z->w - 1 : o->y1 - o->y0 >= o->h - 1 && z->y1 - z->y0 >= z->h - 1) &&
				(!best || d < best))
				best = d;
		}
	}
	return best;
}

static int touch_value(const TouchZone *z)
{
	const void *at = touch_var(z);
	int v = 0;
	if (at)
		memcpy(&v, at, z->set[z->count - 1].size);
	return v;
}

// Uma vez por quadro, antes da entrada: devolve os botões que o dedo apertou.
static uint16_t touch_frame(void)
{
	enum { SLACK = 12, HOLD = 28 };
	static bool down, done, dragging;
	static TouchZone at;
	static bool on_zone;
	static float x0, y0, last_x, last_y, moved, speed;
	static int frames, axis; // axis: 1 para os lados, 2 para cima e para baixo
	static bool loose;       // o escolhido mudou por arrastar, não por alguém tocar nele
	static uint16_t went;    // a última seta, para saber quando ele muda de direção
	static float pitch;      // o passo da lista arrastada
	static bool stuck;       // chegou na ponta: a lista só estica
	static int sent_value;   // a escolha na hora da última seta, para saber se ela andou
	static bool sent;

	touch_dragged = false;
	float x = 0, y = 0;
	const bool finger = porte_toque(&x, &y);
	if (finger)
		ui_finger(&x, &y);
	// a seta do quadro passado não mudou nada: a lista acabou para aquele lado
	if (sent) {
		sent = false;
		if (touch_value(&at) == sent_value) {
			stuck = true;
			speed = 0;
			moved = went & (INPUT_GAMEPAD_DPAD_RIGHT | INPUT_GAMEPAD_DPAD_DOWN) ? -pitch * 0.6f : pitch * 0.6f;
		}
	}
	// solto, o que sobrou assenta sozinho
	if (!finger && !speed) {
		pull *= 0.65f;
		if (pull < 1 && pull > -1)
			pull = 0;
	}
	if (finger && !down) {
		down = true;
		// encostar numa lista que ainda corre só a segura
		const bool caught = speed != 0;
		dragging = stuck = false;
		done = caught;
		frames = axis = 0;
		moved = speed = pitch = 0;
		went = 0;
		pull = 0;
		x0 = last_x = x;
		y0 = last_y = y;
		const TouchZone *z = touch_at(x, y);
		on_zone = z != NULL;
		if (z)
			at = *z;
		held = z && !caught && (z->press || z->count) && z->w < 1000;
		held_zone = z ? *z : (TouchZone){ 0 };
		return 0;
	}
	const bool lists = on_zone && (at.flags & (T_DOWN | T_ACROSS));
	const bool row = on_zone && (at.flags & T_FOCUS) && at.w < 500; // fileira de capas
	if (!finger || dragging || done)
		held = false;
	if (!finger && down) {
		down = false;
		if (dragging) {
			if (!(lists || (row && axis == 1)) || stuck || (speed < 6 && speed > -6))
				speed = 0;
		} else {
			speed = 0;
			if (done || !on_zone || last_x < at.x0 - 20 || last_x > at.x1 + 20 || last_y < at.y0 - 20 || last_y > at.y1 + 20)
				return 0;
			const bool once = touch_one_tap(&at), same = touch_matches(&at) && !loose;
			loose = false;
			touch_apply(&at);
			if (at.flags & T_SLIDE)
				return last_x < (at.x0 + at.x1) / 2 ? INPUT_GAMEPAD_DPAD_LEFT : INPUT_GAMEPAD_DPAD_RIGHT;
			return at.flags & T_TWICE && !same && !once ? 0 : at.press;
		}
	}
	if (!finger && !speed)
		return 0;
	if (finger) {
		frames++;
		const float dx = x - x0, dy = y - y0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
		if (!dragging && !done && !(on_zone && (at.flags & T_STILL)) && (ax > SLACK || ay > SLACK)) {
			dragging = true;
			axis = ax > ay ? 1 : 2;
			last_x = x;
			last_y = y;
		}
		if (!dragging) {
			last_x = x;
			last_y = y;
			if (!done && on_zone && frames > HOLD && (at.flags & T_TWICE) && (at.press & INPUT_GAMEPAD_A)) {
				done = true;
				touch_apply(&at);
				return INPUT_GAMEPAD_Y;
			}
			return 0;
		}
		const float by = axis == 1 ? x - last_x : y - last_y;
		speed = speed * 0.5f + by * 0.5f;
		moved += by;
		last_x = x;
		last_y = y;
	} else {
		speed *= 0.95f;
		if (speed < 2 && speed > -2)
			speed = 0;
		moved += speed;
	}

	if (on_zone && (at.flags & T_SLIDE) && axis == 1) {
		if (moved > -12 && moved < 12)
			return 0;
		touch_apply(&at);
		const bool more = moved > 0;
		moved += more ? -12 : 12;
		return more ? INPUT_GAMEPAD_DPAD_RIGHT : INPUT_GAMEPAD_DPAD_LEFT;
	}
	if (touch_pages) {
		// uma aba por gesto
		if (done || axis != 1 || (moved < 60 && moved > -60))
			return 0;
		done = true;
		return moved < 0 ? INPUT_GAMEPAD_RIGHT_SHOULDER : INPUT_GAMEPAD_LEFT_SHOULDER;
	}
	// uma lista só corre no sentido dela
	if (lists && !(at.flags & (axis == 1 ? T_ACROSS : T_DOWN)))
		return 0;
	const bool follows = (lists && (at.flags & (axis == 1 ? T_ACROSS : T_DOWN))) || (row && axis == 1);
	if (!pitch) {
		float step = !on_zone || at.w > 1000 || (axis == 2 && at.h > 600) ? 120 : axis == 1 ? at.w : at.h;
		if (follows && touch_pitch(&at, axis))
			step = touch_pitch(&at, axis);
		pitch = step < 44 ? 44 : step > 320 ? 320 : step;
	}
	if (follows) {
		pull_axis = axis;
		pull_of = touch_var(&at);
		pull = stuck ? moved * 0.25f : moved;
		// voltou para o outro lado: a ponta ficou para trás
		if (stuck && moved * (went & (INPUT_GAMEPAD_DPAD_RIGHT | INPUT_GAMEPAD_DPAD_DOWN) ? -1 : 1) < 0)
			stuck = false;
		if (stuck)
			return 0;
	}
	const float need = pitch * 0.6f;
	if (moved < need && moved > -need)
		return 0;
	// o conteúdo segue o dedo: puxar para a esquerda mostra o que está à direita
	const uint16_t arrow = axis == 1 ? moved < 0 ? INPUT_GAMEPAD_DPAD_RIGHT : INPUT_GAMEPAD_DPAD_LEFT : moved < 0 ? INPUT_GAMEPAD_DPAD_DOWN : INPUT_GAMEPAD_DPAD_UP;
	moved += moved < 0 ? pitch : -pitch;
	if (arrow != went) {
		loose = lists;
		if (lists)
			touch_edge(&at, arrow, x0, y0);
		else if (on_zone && (at.flags & T_FOCUS) && at.count)
			memcpy(at.set[0].at, &at.set[0].to, at.set[0].size);
	}
	went = arrow;
	touch_dragged = true;
	if (follows) {
		pull = moved;
		sent = true;
		sent_value = touch_value(&at);
	}
	return arrow;
}
