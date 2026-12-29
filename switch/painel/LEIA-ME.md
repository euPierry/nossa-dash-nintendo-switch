# Painel dentro do jogo

Abre por cima do jogo, na lateral: segurar HOME por 0,8 s (ainda não testado no console) ou
ZL + ZR + direcional para baixo. Muda o desempenho (sys-clk, só valores oficiais), os quadros por
segundo (SaltyNX), a resolução (ReverseNX-RT, que vem no SaltyNX) e a nitidez (precisa do NX-FSR).

Compilar: `python3 preparar.py && make` (devkitA64 e libnx). Sai `ovlmenu.ovl`, que vai em
`/switch/.overlays/` do cartão.

No cartão, junto: nx-ovlloader 2.0.4, SaltyNX 2.1.4 e sys-clk 2.0.2, das versões oficiais de cada um.
Nada grava na NAND; para desfazer, apagar as pastas que eles criaram.

Usa libultrahand (GPL-2.0). O código deste painel segue a mesma licença.
