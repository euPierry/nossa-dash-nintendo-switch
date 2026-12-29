# Como instalar e usar a Nossa Dash no Nintendo Switch

A Nossa Dash entra no lugar do menu HOME do Switch. Ela não desbloqueia nada: o Switch já precisa estar desbloqueado.

**Versão de teste.** Só foi usada em um Switch: modelo V1, sistema 23.5.0, Atmosphère 1.12.3, na NAND separada (emuMMC).

## O que precisa

- Switch desbloqueado com Atmosphère.
- NAND separada (emuMMC). Não use na NAND oficial: é nela que ficam a conta, a eShop e o jogo online.
- Um cartão SD que você possa abrir no computador.

## Instalar

1. Baixe o `NossaDash-Switch.zip` na [última versão](https://github.com/euPierry/nossa-dash-nintendo-switch/releases/latest).
2. Antes de mexer, guarde uma cópia da pasta `atmosphere` do cartão.
3. Copie as pastas `switch`, `nossa-dash` e `atmosphere` do zip para a raiz do cartão. Aceite juntar com as que já existem.
   Se você já tem um `atmosphere/hosts/emummc.txt` seu, não troque: junte as linhas.
4. Ligue o Switch na emuMMC e abra o menu de homebrew (segure **R** enquanto abre um jogo).
5. Abra a **Nossa Dash** e veja se a tela e os seus jogos aparecem certos.
6. Vá em **Configurações > Inicialização** e ligue **Abrir ao ligar**. O Switch reinicia já na dash.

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

**Problema conhecido:** há um relato de o console congelar durante uma transferência grande. Ainda não repetimos a falha
(1 GB nos dois sentidos passou). Se acontecer, segure o botão de energia por 12 segundos, ligue de novo e reenvie o arquivo.
Para arquivos muito grandes, é mais seguro copiar direto no cartão pelo computador.

## Menu rápido (opcional)

Troca o menu que aparece ao **segurar HOME** por um no estilo da dash, com brilho, volume, desempenho na tela e fechar jogo.
É a parte mais arriscada: ele substitui um pedaço do sistema, e uma versão antiga já travou o console.
Ele não mostra as notificações nem o aviso de bateria fraca do menu original.

- **Instalar:** copie a pasta `atmosphere` de dentro de `opcional-menu-rapido` para a raiz do cartão e reinicie.
- **Tirar:** apague a pasta `atmosphere/contents/010000000000100C` e reinicie.
- Os ajustes de relógio e o FPS na tela só funcionam se você já tiver o sys-clk e o SaltyNX instalados.

## Voltar ao menu original

- Pela dash: **Configurações > Inicialização > Menu da Nintendo**.
- Segurando **L** logo que o console ligar.
- Se a dash falhar três vezes seguidas ao ligar, o menu original volta sozinho.
- Pelo computador: apague `atmosphere/contents/0100000000001000/exefs.nsp` do cartão.

## Se algo der errado

O que aconteceu fica em `nossa-dash/registro.txt` (e o menu rápido em `nossa-menu/registro.txt`).
Se o console travar, desligue segurando o botão de energia e tire o que acabou de instalar.

O arquivo `atmosphere/hosts/emummc.txt` bloqueia os servidores da Nintendo só na emuMMC.

A Loja mostra o catálogo de homebrews do fortheusers, feito por outras pessoas. Os jogos que pedem os arquivos originais
só funcionam com a sua própria cópia.

Este projeto não tem ligação com a Nintendo, Sony, Microsoft, Valve ou Apple.
