# Nossa Dash Nintendo Switch

A Nossa Dash no lugar do menu HOME de um Switch desbloqueado com Atmosphère, com nove visuais, Loja de homebrews,
perfis do console, FTP e controle por toque.

**[Baixar a última versão](https://github.com/euPierry/nossa-dash-nintendo-switch/releases/latest)** · **[Como instalar e usar](TUTORIAL.md)** · **[Como remover](TUTORIAL.md#remover-a-dash-do-cartão)**

Versão de teste: só foi usada em um Switch (V1, sistema 23.5.0, Atmosphère 1.12.3, emuMMC).

![Os nove visuais, com jogos inventados](docs/imagens/temas.jpg)

## O que tem

- Abre ao ligar, no lugar do menu HOME, e volta ao original quando quiser
- Jogos instalados e homebrews num lugar só, com pausa e botão de fechar
- Bateria, carregando e relógio em todos os visuais
- Loja com o catálogo de homebrews do fortheusers
- FTP do cartão inteiro, para mandar arquivos pela rede
- Menu rápido ao segurar HOME
- Modos da ventoinha: automática, silenciosa, fria, máxima e velocidade manual
- Instalação em um passo: extrair o zip no cartão

**Problema conhecido:** o console já congelou durante envios grandes pelo FTP. Ainda não está resolvido ([detalhes](TUTORIAL.md)).

## O que ainda falta

Configurar Wi-Fi, álbum, gerenciar saves e programas, data e hora, idioma, ajustes de TV e controle dos pais.
Para isso, por enquanto, use o menu original.

## Pastas

- `nossa-dash/`: as telas e os visuais. Saiu do projeto da Nossa Dash do Xbox 360 e daqui em diante segue o caminho do Switch.
- `switch/`: a parte do console. Como compilar e testar está em [switch/LEIA-ME.md](switch/LEIA-ME.md).
- `tools/`: monta o pacote para o cartão e as imagens dos visuais.

Os temas para baixar ainda vêm do projeto do Xbox 360.

Licença MIT ([LICENSE](LICENSE)); o que veio de outros projetos está em [LICENCAS.txt](LICENCAS.txt) e
[switch/LICENCAS-SWITCH.txt](switch/LICENCAS-SWITCH.txt). Este projeto não tem ligação com a Nintendo.
