#!/usr/bin/env python3
"""Usa a dash só com o dedo, no PC, em cada estilo: escolhe e abre um jogo, arrasta as listas, vai à Loja e às Configurações.
uso: toque.py <pasta das fotos> [estilo...]"""
import os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image
import rodar

# um jogo que não é o escolhido, e onde ele fica depois do primeiro toque
VIZINHO = {'tahoe': ((142, 500), (300, 200)), 'steamos': ((760, 230), (300, 230)), 'ps5': ((436, 130), (320, 150)), 'xbox-series': ((350, 410), (150, 410)),
           'switch-2': ((500, 310), (210, 310)), 'catalogo': ((480, 480), (200, 480)), 'xbox-360': ((474, 530), (474, 530)), 'paineis': ((730, 300), (400, 300)),
           'estante': ((970, 450), (600, 450))}
VOLTA = {'xbox-360': 130, 'paineis': 100}  # a seta ao lado do nome da Loja
UM_TOQUE = ('xbox-360', 'switch-2', 'tahoe')
MENU_X = {'steamos': 150, 'catalogo': 150, 'xbox-360': 150, 'paineis': 150, 'estante': 150, 'ps5': 1100}


class Roteiro:
    def __init__(self, estilo):
        self.linhas, self.q, self.estilo, self.n = [], 260, estilo, 0

    def toca(self, x, y, espera=40):
        self.linhas += [f'{self.q + i} toque {x} {y}' for i in range(4)]
        self.q += 4 + espera

    def arrasta(self, x, y, x2, y2, espera=90):
        self.linhas += [f'{self.q + i} toque {x + (x2 - x) * i / 14:.0f} {y + (y2 - y) * i / 14:.0f}' for i in range(15)]
        self.q += 15 + espera

    def segura(self, x, y):
        self.linhas += [f'{self.q + i} toque {x} {y}' for i in range(45)]
        self.q += 85

    def aperta(self, tecla, espera=50):
        self.linhas.append(f'{self.q} {tecla}')
        self.q += espera

    def foto(self, nome):
        self.n += 1
        self.linhas.append(f'{self.q} foto {self.estilo}-{self.n:02d}-{nome}.ppm')
        self.q += 5


def roteiro(estilo):
    r = Roteiro(estilo)
    outro, depois = VIZINHO[estilo]
    # nestes, um toque já abre; nos outros o primeiro escolhe e o segundo abre
    r.toca(*outro); r.foto('escolheu')
    if estilo not in UM_TOQUE:
        r.toca(*depois)
    r.foto('abriu')
    r.segura(*depois); r.foto('segurou'); r.aperta('2000')
    r.arrasta(outro[0] + 250, outro[1], outro[0] - 100, outro[1]); r.foto('arrastou')
    if estilo == 'xbox-360':
        r.toca(200, 105); r.toca(200, 220)
    else:
        r.aperta('0200')
        if estilo in ('paineis', 'estante'):
            r.aperta('0200'); r.aperta('0200')
    r.foto('biblioteca')
    if estilo == 'xbox-360':
        r.arrasta(900, 300, 300, 300, 150)
    else:
        r.arrasta(700, 550, 700, 200, 150)
    r.foto('correu'); r.toca(700, 400); r.foto('tocou')
    r.aperta('0020'); r.foto('menu'); r.toca(MENU_X.get(estilo, 640), 260, 250); r.foto('loja')
    r.arrasta(900, 350, 900, 200, 60); r.foto('grade')
    r.toca(145, 177 if estilo == 'xbox-360' else 133)
    for x in (240, 320, 480):
        r.toca(x, 265, 12)
    r.foto('teclado'); r.toca(60, 690); r.foto('fechou')
    r.arrasta(900, 600, 900, 250, 150); r.toca(900, 400); r.foto('item')
    r.toca(900, 400); r.foto('pagina'); r.toca(VOLTA.get(estilo, 60), 40); r.foto('voltou')
    r.toca(VOLTA.get(estilo, 60), 30); r.foto('saiu'); r.aperta('0020'); r.toca(MENU_X.get(estilo, 640), 585, 60); r.foto('ajustes')
    r.toca(190, 300); r.foto('secao'); r.toca(900, 250); r.foto('linha')
    r.linhas.append(f'{r.q} fim')
    return r.linhas


def roda(t, dash, saida, e, estilo):
    casa = t / estilo / 'casa'
    pasta = casa / 'nossa-dash'
    linhas = []
    for i in range(60):
        (pasta / 'jogos' / f'{i:016X}').mkdir(parents=True)
        rodar.capa(i % 8).save(pasta / 'jogos' / f'{i:016X}' / 'cover.jpg', quality=92)
        linhas.append(f'J {i:016X}|{rodar.JOGOS[i % 8]} {i // 8 + 1}')
    linhas.append('P hdd:\\switch\\arquivos.nro|Arquivos do SD')
    (casa / 'jogos.txt').write_text('\n'.join(linhas) + '\n')
    (pasta / 'primeira-vez.txt').write_text('feito\n')
    (pasta / 'dados.txt').write_text(f'E {e}\nI 1FF\nK 0\n')
    (casa / 'roteiro.txt').write_text('\n'.join(roteiro(estilo)) + '\n')
    r = subprocess.run([str(dash)], cwd=t / estilo, env={**os.environ, 'PORTE_ROTEIRO': 'casa/roteiro.txt', 'ASAN_OPTIONS': 'detect_leaks=0'},
                       capture_output=True, text=True, timeout=100)
    erros = [l for l in r.stderr.splitlines() if 'runtime error' in l or 'ERROR' in l]
    abertos = [l for l in r.stderr.splitlines() if 'abriria' in l]
    # o jogo do começo e, onde a grade abre com um toque, o da biblioteca depois de correr a lista
    bom = r.returncode == 0 and not erros and len(abertos) == (1 if estilo in ('paineis', 'estante') else 2)
    print(estilo, 'ok' if bom else 'FALHOU', abertos)
    if r.returncode or erros:
        print(r.stderr[-3000:])
    for f in (t / estilo).glob('*.ppm'):
        Image.open(f).save(saida / (f.stem + '.png'))
    return bom


def main():
    saida = Path(sys.argv[1]).resolve()
    saida.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        dash = rodar.compila(t)
        if 'PORTE_SERVIDOR' not in os.environ:
            rodar.monta_loja(t / 'servidor')
            os.environ['PORTE_SERVIDOR'] = str(t / 'servidor')
        with ThreadPoolExecutor(os.cpu_count()) as p:
            certos = list(p.map(lambda x: roda(t, dash, saida, *x), ((e, x) for e, x in enumerate(rodar.ESTILOS) if x in (sys.argv[2:] or rodar.ESTILOS))))
    sys.exit(not all(certos))


if __name__ == '__main__':
    main()
