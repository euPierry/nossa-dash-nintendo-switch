# Nossa Dash no Switch

Os mesmos arquivos de `../nossa-dash` compilados para o Switch. O que era do Xbox está refeito aqui, com os mesmos nomes de função.

São dois programas com o mesmo código: `nossa-dash.nro` abre como homebrew, e `menu.nsp` entra no lugar do menu HOME
(`atmosphere/contents/0100000000001000/exefs.nsp`). Quem faz a troca é a própria dash, em Configurações > Inicialização > Abrir ao ligar.

Num Switch V1 (sistema 23.5.0, Atmosphère 1.12.3) a dash já abriu como homebrew, listou os jogos e recebeu arquivos por FTP. No lugar do menu
HOME ela também já ligou. Abrir um jogo e o botão HOME, na dash e no jogo, também funcionam. Abrir um homebrew e sair dele com HOME, também. Dormir **ainda não foi conferido**. O que aconteceu fica em `nossa-dash/registro.txt`, no cartão.

| Arquivo | O que faz |
| --- | --- |
| `inc/` | O pedaço do xsdk que a dash usa e os caminhos (`game:` = `sdmc:/nossa-dash`, `hdd:` = o cartão, `nx:` = os jogos instalados) |
| `tela_switch.c`, `shaders/` | O desenho na placa de vídeo, com o deko3d |
| `sistema_switch.c` | Controle, jogos, abrir, desligar, registro e threads |
| `casa_switch.c`, `casa_inicio.c`, `menu.json` | O menu HOME: jogos, perfis, saves, botão HOME, dormir e a volta ao menu original |
| `abridor/` | O que abre os `.nro`. Entra no lugar da janela da eShop, que tem dois números: `0100000000001042` nos sistemas novos (visto no 23.5) e `010000000000100B` nos antigos. A dash instala os dois |
| `ensaio.c` | Testes de longe: foto da tela, botão HOME e abrir um jogo pelo FTP |
| `rede.c` | Esperas do FTP que não prendem o serviço de rede do console |
| `comum.c` | Caminhos e os textos que falavam do Xbox |
| `ausente.c` | O que ainda falta |
| `testes/` | Desenha as telas e usa o FTP no PC, com jogos inventados |

## Compilar

Com o devkitPro (`switch-dev`, `deko3d`, `uam` e `switch-mbedtls`): `make`. Sem ele, o GitHub compila a cada envio.

## Ver as telas no PC

`python3 testes/rodar.py telas` (precisa de gcc e Pillow). `testes/toque.py telas` usa a dash só com o dedo, e `testes/loja.py` baixa e instala de uma loja inventada.
`rodar.py` e `toque.py` aceitam os nomes dos estilos no fim, para testar só alguns.

## Dormir

Com a dash na frente o console não dorme sozinho: a tela só escurece, e o FTP continua respondendo. O botão de energia, a bateria no fim e um jogo aberto parado continuam fazendo dormir.

## Toque

Cada tela diz onde estão as partes que respondem ao dedo enquanto se desenha, com `touch(...)`. A conta está em `../nossa-dash/toque.inc`.
Encostar acende o que está embaixo do dedo. Arrastar leva a lista junto, com impulso ao soltar; encostar numa lista correndo só a segura. Segurar abre os detalhes, e os botões do rodapé também são tocáveis.

Quantos toques abrem um jogo depende do tema (`touch_one_tap`): um no Xbox 360, no Switch 2, no Tahoe, nas grades e na Loja; dois onde o primeiro mostra alguma coisa (as fileiras de PS5, Xbox Series, SteamOS e Catálogo, os Painéis e a Estante).

## FTP

É o `../nossa-dash/ftp.c`, na porta 2121. Aqui ele mostra o cartão inteiro, aceita nomes compridos e renomeia. Na primeira vez a dash cria
`nossa-dash/ftp.cfg` com uma senha sorteada, que aparece em Configurações > Rede e FTP. Sem criptografia: é para a rede de casa.
Para testar no PC: `python3 testes/ftp.py`.

## Testar no console

Siga o [LEIA-ME.txt](LEIA-ME.txt), que vai junto no pacote.

O menu original volta de quatro jeitos: pela dash, segurando L ao ligar, sozinho depois de três partidas em que a tela não ficou cinco
segundos de pé, ou apagando o `exefs.nsp` pelo PC.

## Testar de longe, pelo FTP

Com a dash no lugar do menu HOME, estes comandos chegam pelo FTP (`SITE ...`), com o mesmo usuário e senha. O código está em `ensaio.c`.

| Comando | O que faz |
| --- | --- |
| `SITE RUN menu.nsp` | Põe o `nossa-dash/menu.nsp` enviado no lugar e reinicia o console. Recusa se houver um jogo aberto |
| `SITE SHOT` | Foto do que está na tela em `nossa-dash/tela.jpg` |
| `SITE KEY 1000` | Aperta um botão na dash (os números são os do Xbox 360) |
| `SITE HOME` | Aperta o HOME de verdade, com um controle de mentira |
| `SITE GAME <id> <segundos>` | Abre o jogo, sai e volta com HOME e fecha. Fotos em `ensaio-*.jpg`; o resultado fica no `registro.txt` |
| `SITE NRO <segundos> <caminho>` | Abre um homebrew do cartão e sai com HOME. Fotos em `ensaio-1.jpg` e `ensaio-2.jpg` |
| `SITE TOUCH x y` | Toca na tela (1280x720). `x y ms` segura e `x y x2 y2` arrasta |
| `SITE GAMES` | O que o sistema sabe de cada jogo, em `nossa-dash/jogos.txt` |

## Atualização pela internet

Nada é publicado sozinho. Uma versão só sai quando alguém roda o fluxo "publicar" no GitHub e escreve o número dela. A dash lê o lançamento mais
novo deste projeto: cada programa procura a sua folha (`atualizar-nro.txt`, `atualizar-menu.txt`), confere o SHA-256 e troca a si mesmo.

## O que falta

- Configurar o Wi-Fi sem passar pelo menu original.
- Chat e os perfis do Switch.
- Dormir e acordar ainda não foram testados.
