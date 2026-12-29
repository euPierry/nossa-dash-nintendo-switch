#!/bin/sh
set -e
cd "$(dirname "$0")/../.."
here=$PWD
d=$(mktemp -d)
gcc -std=gnu17 -D_GNU_SOURCE -Wall -Wno-unused-function -g -fsanitize=address,undefined \
	-include switch/inc/caminho.h -Iswitch/inc -Inossa-dash switch/testes/arquivos.c switch/comum.c -o "$d/t"
mkdir "$d/cartao"
cd "$d/cartao" && "$d/t"
rm -rf "$d"
