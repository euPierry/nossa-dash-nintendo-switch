// Partes da dash que ainda não foram trazidas para o Switch: cópia de disco e chat.
// Respondem como se não houvesse conexão.
#include "../nossa-dash/chat.h"
#include "../nossa-dash/community.h"
#include "../nossa-dash/transfer.h"
#include "../nossa-dash/update.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NOT_YET "Ainda não disponível no Switch"

void transfer_disc(void) {}
void transfer_cancel(void) {}
bool transfer_busy(void) { return false; }
const char *transfer_status(void) { return "O Switch não tem leitor de disco"; }
float transfer_progress(void) { return -1; }
bool transfer_speed(float *mb, int *minutes) { (void)mb; (void)minutes; return false; }
bool transfer_changed(void) { return false; }

#ifndef __SWITCH__ // no console é a de verdade, ../nossa-dash/update.c
void update_check(const char *running) { (void)running; }
void update_install(void) {}
int update_state(void) { return UPDATE_IDLE; }
const char *update_version(void) { return ""; }
const char *update_error(void) { return NOT_YET; }
float update_progress(void) { return 0; }
void update_watch(const char *running) { (void)running; }
void update_cancel(void) {}
bool update_cancelling(void) { return false; }
void update_repair(void) {}
const char *update_program(void) { return ""; }
// Nos testes a internet é uma pasta: https://lugar/a/b vira $PORTE_SERVIDOR/a/b.
static FILE *served(const char *address)
{
	const char *folder = getenv("PORTE_SERVIDOR"), *path = strstr(address, "://");
	char full[600];
	path = path ? strchr(path + 3, '/') : NULL;
	if (!folder || !path)
		return NULL;
	snprintf(full, sizeof full, "%s%s", folder, path);
	return fopen(full, "rb");
}
int update_get(const char *address, uint8_t *to, size_t room)
{
	FILE *f = served(address);
	if (!f)
		return -1;
	const size_t n = fread(to, 1, room, f);
	const bool whole = fgetc(f) == EOF;
	fclose(f);
	return whole && n ? (int)n : -1;
}
int update_pull(const char *address, uint32_t most, uint32_t *size, UpdateSink put, void *context, const volatile bool *stop)
{
	FILE *f = served(address);
	uint8_t part[5000];
	size_t n;
	*size = 0;
	if (!f)
		return -1;
	bool ok = true;
	while (ok && (n = fread(part, 1, sizeof part, f)) > 0) {
		ok = !*stop && *size + n <= most && put(context, part, n);
		*size += (uint32_t)n;
	}
	fclose(f);
	return ok ? (int)*size : -1;
}
int update_stream(const char *address, uint32_t size, UpdateSink put, void *context, const volatile bool *stop)
{
	uint32_t got;
	return update_pull(address, size, &got, put, context, stop) == (int)size ? (int)size : -1;
}
const char *update_why(int result) { (void)result; return NOT_YET; }
#endif

void chat_start(const char *host, int port, const char *nick, const char *lobby) { (void)host; (void)port; (void)nick; (void)lobby; }
void chat_stop(void) {}
int chat_state(void) { return CHAT_OFF; }
const char *chat_error(void) { return NOT_YET; }
const char *chat_nick(void) { return ""; }
const char *chat_lobby(void) { return ""; }
uint32_t chat_version(void) { return 0; }
void chat_join(const char *room, const char *key) { (void)room; (void)key; }
void chat_part(const char *room) { (void)room; }
void chat_say(const char *target, const char *text) { (void)target; (void)text; }
void chat_topic(const char *room, const char *topic) { (void)room; (void)topic; }
void chat_list_rooms(void) {}
void chat_party(const char *room, const char *key) { (void)room; (void)key; }
void chat_invite(const char *nick, const char *room, const char *key) { (void)nick; (void)room; (void)key; }
int chat_lines(const char *room, ChatLine *out, int max) { (void)room; (void)out; (void)max; return 0; }
int chat_rooms(ChatRoom *out, int max) { (void)out; (void)max; return 0; }
int chat_people(const char *room, char (*out)[CHAT_NICK], int max) { (void)room; (void)out; (void)max; return 0; }
int chat_joined(char (*out)[CHAT_NAME], int max) { (void)out; (void)max; return 0; }
bool chat_take_invite(ChatInvite *out) { (void)out; return false; }
int chat_talks(ChatTalk *out, int max) { (void)out; (void)max; return 0; }
void chat_seen(const char *nick) { (void)nick; }
bool chat_take_message(char out[CHAT_NICK]) { (void)out; return false; }
int chat_friends(ChatFriend *out, int max) { (void)out; (void)max; return 0; }
bool chat_is_friend(const char *nick) { (void)nick; return false; }
void chat_friend(const char *nick, bool add) { (void)nick; (void)add; }
bool chat_is_blocked(const char *nick) { (void)nick; return false; }
void chat_block(const char *nick, bool block) { (void)nick; (void)block; }
