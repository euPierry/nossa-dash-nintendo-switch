#ifndef ENSAIO_H
#define ENSAIO_H
#include <stdbool.h>
#include <stdint.h>

bool ensaio_foto(const char *path);       // o que está na tela agora, jogo ou dash, em JPEG
bool ensaio_aperta(uint64_t buttons);     // HiddbgNpadButton_*
// "<id do jogo> [segundos]": abre, HOME, volta ao jogo, HOME e fecha. Devolve a resposta do FTP.
const char *ensaio_jogo(const char *what);
#endif
