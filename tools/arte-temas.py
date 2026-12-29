#!/usr/bin/env python3
"""Refaz as imagens dos temas (nossa-dash/arte) com as telas desenhadas no PC, que só têm jogos inventados.
Uso: python3 switch/testes/rodar.py telas && python3 tools/arte-temas.py telas"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw

telas = Path(sys.argv[1])
arte = Path(__file__).resolve().parent.parent / "nossa-dash" / "arte"
# nome da imagem: (nome da tela, cor do fundo)
temas = {
    "tahoe": ("tahoe", (28, 92, 178)), "steamos": ("steamos", (24, 58, 100)), "ps5": ("ps5", (32, 44, 104)),
    "xbox": ("xbox-series", (20, 92, 62)), "switch2": ("switch-2", (150, 34, 40)), "catalogo": ("catalogo", (118, 28, 34)),
    "xbox360": ("xbox-360", (52, 112, 30)), "paineis": ("paineis", (78, 38, 128)), "estante": ("estante", (150, 78, 26)),
}

def fundo(cor, w, h):
    base = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(base)
    for y in range(h):
        k = 1.25 - 0.9 * y / h
        d.line([(0, y), (w, y)], fill=tuple(min(255, int(c * k)) for c in cor))
    return base

def cola(base, tela, largura, x, y):
    im = tela.resize((largura, largura * 9 // 16), Image.LANCZOS).convert("RGBA")
    mask = Image.new("L", im.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, *im.size), largura // 40, fill=255)
    base.paste(im, (x, y), mask)

def salva(im, nome):
    im.save(arte / nome, quality=86, optimize=True, subsampling=2, progressive=False)

for nome, (tela_nome, cor) in temas.items():
    tela = Image.open(telas / f"{tela_nome}-inicio.png").convert("RGB")
    salva(tela.resize((400, 225), Image.LANCZOS), f"tema_{nome}.jpg")
    loja = fundo(cor, 960, 540)
    cola(loja, tela, 760, 100, 56)
    salva(loja, f"loja_{nome}.jpg")
    capa = fundo(cor, 288, 384)
    cola(capa, tela, 440, 24, 56)
    salva(capa, f"capa_{nome}.jpg")
