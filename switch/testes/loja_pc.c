// A Loja sem a tela: lê a lista, instala, atualiza e remove. Os comandos vêm por argumento: "lista", "instala <id>", "remove <id>", "estado <id>".
#include "caminho.h"
#include "porte.h"
#include "../nossa-dash/package.h"
#include "../nossa-dash/ports.h"

#include <stdlib.h>
#include <time.h>

const char *const porte_raiz = "casa";
void xsdk_log_write(const char *format, ...)
{
	va_list a;
	va_start(a, format);
	vfprintf(stderr, format, a);
	va_end(a);
	fputc('\n', stderr);
}

static void frames(int n)
{
	for (int i = 0; i < n; i++) {
		ports_frame(true);
		nanosleep(&(struct timespec){ .tv_nsec = 5000000 }, NULL);
	}
}

static int find(const char *id)
{
	for (int i = 0; i < ports_count(); i++)
		if (!strcmp(port_at(i)->id, id))
			return i;
	printf("%s: nao esta na lista\n", id);
	exit(1);
}

static void look(void)
{
	frames(30);
	ports_look();
	frames(60);
}

int main(int count, char **arg)
{
	for (int i = 0; i < 600 && !ports_count(); i++)
		frames(1);
	look();
	for (int k = 1; k < count; k++) {
		if (!strcmp(arg[k], "lista")) {
			for (int i = 0; i < ports_count(); i++) {
				const Port *p = port_at(i);
				printf("%s|%s|%d|%s|%s|%s|%s|%s\n", p->id, p->name, p->kind, p->group, p->program, p->licence, p->phrase, p->author);
			}
			continue;
		}
		const char *what = arg[k++];
		const int i = find(arg[k]);
		if (!strcmp(what, "estado")) {
			printf("estado %d%s%s\n", port_state(i), port_old(i) ? " velho" : "", port_by_hand(i) ? " a mao" : "");
			continue;
		}
		if (!strcmp(what, "instala"))
			port_install(i);
		else
			port_remove(i);
		do
			frames(1);
		while (package_busy());
		const int state = package_state();
		printf("%s\n", state == PACKAGE_READY ? "instalado" : state == PACKAGE_REMOVED ? package_left_over() ? "removido, sobrou" : "removido" : package_error());
		package_seen();
		look();
	}
	return 0;
}
