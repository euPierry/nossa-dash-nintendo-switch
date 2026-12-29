# Menu rápido

Entra no lugar do menu do sistema (overlayDisp): `atmosphere/contents/010000000000100C/exefs.nsp`.
Segurar HOME abre o menu; segurar o botão de desligar abre Energia. Registro em `nossa-menu/registro.txt`.

Se não ficar de pé 20 s em duas partidas seguidas, ele se renomeia para `exefs.nsp.desligado` e reinicia,
voltando o menu do sistema. À mão: apague a pasta `atmosphere/contents/010000000000100C` do cartão.

O mostrador de desempenho (FPS, clocks, temperatura, bateria) liga na última linha do menu.
As cores seguem o tema em uso na dash. `previa.cpp` desenha tudo no computador.

Não refeito do menu original: avisos (notificações, bateria fraca) e outras telas do sistema.
