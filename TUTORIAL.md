# Como instalar e usar a Nossa Dash no Nintendo Switch

A Nossa Dash entra no lugar do menu HOME do Switch. Ela não desbloqueia nada: o Switch já precisa estar desbloqueado.

**Versão de teste.** Só foi usada em um Switch: modelo V1, sistema 23.5.0, Atmosphère 1.12.3, na NAND separada (emuMMC).

## O que precisa

- Switch desbloqueado com Atmosphère.
- NAND separada (emuMMC). Não use na NAND oficial: é nela que ficam a conta, a eShop e o jogo online.
- Um cartão SD que você possa abrir no computador.

## Instalar

1. Baixe o `NossaDash-Switch.zip` na [última versão](https://github.com/euPierry/nossa-dash-nintendo-switch/releases/latest).
2. Com o Switch desligado, ponha o cartão no computador e **extraia o zip na raiz do cartão**, aceitando juntar as pastas.
3. Devolva o cartão e ligue na emuMMC. A dash já abre no lugar do menu HOME, com o menu rápido.

Não precisa baixar mais nada. A pasta `atmosphere` do zip não é o Atmosphère: é só onde o Switch procura a dash, o menu
rápido e a lista que bloqueia os servidores da Nintendo na emuMMC. Se você já usa outro menu HOME (como o uLaunch) ou já
tem um `atmosphere/hosts/emummc.txt` seu, guarde uma cópia antes: o zip grava por cima.

## Usar

| Para | Faça |
| --- | --- |
| Abrir um jogo ou programa | Escolha e aperte **A**, ou toque nele |
| Voltar para a dash | Aperte **HOME**. O jogo fica em pausa |
| Fechar o jogo em pausa | Aperte **−** duas vezes na tela inicial. O que não foi salvo se perde |
| Baixar homebrews | Aba **Loja** |
| Trocar o visual | **Configurações > Aparência** |
| Perfis | **Configurações > Perfis**. São os usuários locais do console, sem conta da Nintendo |
| Wi-Fi | **Configurações > Rede e FTP > Escolher Wi-Fi e senha** (reinicia no menu original) |
| Parear controles | **Configurações > Controles** |

O rodapé de cada tela mostra os botões que valem nela.

## Passar arquivos pela rede (FTP)

Em **Configurações > Rede e FTP** aparecem o endereço do Switch, o usuário e a senha, que é sorteada em cada console.
No computador, abra um programa de FTP (como o FileZilla), porta **2121**, sem criptografia. Use só na rede de casa.
O FTP desliga enquanto um jogo está na tela. Para trocar a senha, edite `nossa-dash/ftp.cfg` e abra a dash de novo.

**Arquivos de mais de 4 GB:** pode mandar normalmente. Num cartão FAT32 a dash divide o arquivo sozinha, do jeito que o
próprio Switch faz. No Switch ele aparece como um arquivo só; no computador, com o cartão na mão, aparece como uma pasta
com as partes `00`, `01`... Não mexa nas partes.

## Problema conhecido: o console pode congelar em envio grande

Passando um arquivo grande pelo FTP (a partir de uns 3 GB), o console **já congelou por completo**, sem responder a nada.
**Ainda não está resolvido.** Se acontecer, segure o botão de energia por 12 segundos, ligue de novo e reenvie o arquivo.
Para arquivos grandes, o mais seguro é copiar direto no cartão pelo computador.

## Menu rápido

Segurar **HOME** abre o menu no estilo da dash, com brilho, volume, desempenho na tela e fechar jogo.
É a parte mais arriscada: ele substitui um pedaço do sistema, só foi testado no sistema 23.5.0 e uma versão antiga já
travou o console. Se não ficar de pé em duas partidas seguidas, ele se desliga sozinho. Não mostra as notificações nem o
aviso de bateria fraca do menu original.

- **Tirar:** apague a pasta `atmosphere/contents/010000000000100C` e reinicie.
- **Mudar o relógio do processador:** já vem no zip, com o [sys-clk](https://github.com/retronx-team/sys-clk) 2.0.2.
- **FPS e resolução na tela:** precisam do SaltyNX, que não vai no zip porque o projeto não publica uma licença que deixe
  redistribuir. Baixe o zip na [página de versões dele](https://github.com/masagrator/SaltyNX/releases) e extraia na raiz
  do cartão, como fez com a dash.

## Ventoinha

No menu rápido, em **Ventoinha** (aperte **A** para abrir), ou na dash, em **Configurações > Console > Ventoinha**. A escolha
vale também depois de reiniciar.

| Modo | O que faz |
| --- | --- |
| Automática | O sistema controla, como de fábrica |
| Silenciosa | Fica parada até 45 °C e gira pouco depois disso |
| Fria | Gira mais cedo e mais forte |
| Máxima | Sempre em 100% |
| Velocidade manual | De 20% a 100% |

Em todos os modos, se o console esquentar demais, ela acelera sozinha e chega a 100% em 57 °C. Precisa do menu rápido.

## Voltar ao menu original

- Pela dash: **Configurações > Console > Menu da Nintendo**.
- Segurando **L** logo que o console ligar.
- Se a dash falhar três vezes seguidas ao ligar, o menu original volta sozinho.
- Pelo computador: apague `atmosphere/contents/0100000000001000/exefs.nsp` do cartão. Em um sistema muito diferente do
  testado a dash pode nem abrir, e esse é o caminho.

## Remover a dash do cartão

Desligue o Switch, ponha o cartão no computador e apague:

1. `atmosphere/contents/0100000000001000` (a dash no lugar do menu HOME).
2. `atmosphere/contents/010000000000100C` (o menu rápido).
3. `atmosphere/contents/0100000000001042` e `atmosphere/contents/010000000000100B` (o que abre os homebrews; a dash cria
   essas pastas ao usar).
4. `atmosphere/contents/00FF0000636C6BFF` e `config/sys-clk` (o sys-clk). Se você já usava o sys-clk antes, deixe.
5. `switch/nossa-dash.nro`, a pasta `nossa-dash` e a pasta `nossa-menu`.

Se dentro de alguma dessas pastas do item 1 ou 3 houver um `exefs-antes.nsp`, era o que estava lá antes da dash: em vez de
apagar a pasta, apague o `exefs.nsp` e renomeie o `exefs-antes.nsp` para `exefs.nsp`.

Não apague a pasta `atmosphere` inteira: é o seu desbloqueio. O `atmosphere/hosts/emummc.txt` pode ficar; ele continua
bloqueando os servidores da Nintendo na emuMMC, e sem ele o console volta a falar com eles, com risco de banimento.

## Se algo der errado

O que aconteceu fica em `nossa-dash/registro.txt` (e o menu rápido em `nossa-menu/registro.txt`).
Se o console travar, desligue segurando o botão de energia e tire o que acabou de instalar.

O arquivo `atmosphere/hosts/emummc.txt` bloqueia os servidores da Nintendo só na emuMMC.

A Loja mostra o catálogo de homebrews do fortheusers, feito por outras pessoas. Os jogos que pedem os arquivos originais
só funcionam com a sua própria cópia.

Este projeto não tem ligação com a Nintendo, Sony, Microsoft, Valve ou Apple.
