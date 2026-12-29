#!/usr/bin/env python3
"""A Loja contra uma loja inventada: o que entra na lista, instalar, atualizar, remover e o que ela recusa. uso: loja.py"""
import hashlib, io, json, os, subprocess, tempfile, zipfile
from pathlib import Path
from rodar import compila


def pacote(arquivos, manifesto=''):
    b = io.BytesIO()
    with zipfile.ZipFile(b, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('manifest.install', manifesto)
        z.writestr('info.json', '{}')
        for nome, dados in arquivos.items():
            z.writestr(nome, dados, zipfile.ZIP_STORED if nome.endswith('.cru') else zipfile.ZIP_DEFLATED)
    return b.getvalue()


def item(nome, **k):
    return {'name': nome, 'title': nome.title(), 'author': 'Alguém', 'category': 'game', 'version': '1', 'license': 'MIT', 'description': 'Uma "frase"\ncom / barra e ação \\ 😀',
            'binary': f'/switch/{nome}/{nome}.nro', 'updated': '01/12/2026', 'filesize': 1, 'extracted': 2, 'app_dls': 5, 'md5': '0' * 32, 'url': 'n/a', 'details': '\\n', **k}


def main():
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        prog = compila(t, 'loja', ['ports.c', 'package.c', 'work.c'], ['comum.c', 'ausente.c', 'testes/loja_pc.c'])
        casa, loja = t / 'casa', t / 'servidor'
        (casa / 'nossa-dash').mkdir(parents=True)
        (casa / 'switch').mkdir()
        (loja / 'zips').mkdir(parents=True)

        def roda(*a):
            r = subprocess.run([str(prog), *a], cwd=t, env={**os.environ, 'PORTE_SERVIDOR': str(loja), 'ASAN_OPTIONS': 'detect_leaks=0'}, capture_output=True, text=True, timeout=60)
            assert r.returncode == 0 and 'runtime error' not in r.stderr, r.stdout + r.stderr[-3000:]
            return r.stdout.splitlines()

        def publica(itens):
            lista = []
            for i in itens:
                dados = i.pop('dados', None)
                if dados is not None:
                    (loja / 'zips' / (i['name'] + '.zip')).write_bytes(dados)
                    i.setdefault('certo', True)
                    if i['certo']:
                        i['md5'] = hashlib.md5(dados).hexdigest()
                i.pop('certo', None)
                lista.append(i)
            (loja / 'repo.json').write_text(json.dumps({'packages': lista}))

        grande = os.urandom(700_000) + b'a' * 900_000
        lua = {'switch/lua/lua.nro': grande, 'switch/lua/som/á é.ogg': b'som', 'switch/lua/ajustes.ini': b'novo', 'dados-lua/fase.cru': grande, 'switch/lua/vazio': b''}
        um = pacote(lua, 'U: switch/lua/lua.nro\nG: switch/lua/ajustes.ini\n')
        estragado = bytearray(pacote({'switch/ruim/ruim.nro': grande}))
        estragado[400_000] ^= 255
        outros = [
            item('torto', dados=um, certo=False, app_dls=1),
            item('ruim', dados=bytes(estragado)),
            item('sistema', dados=pacote({'switch/sistema/sistema.nro': b'x', 'Atmosphere/contents/0100000000001000/exefs.nsp': b'x'})),
            item('fuga', dados=pacote({'switch/fuga/fuga.nro': b'x', 'switch/../../fora': b'x'})),
            item('pagina', dados=b'<!DOCTYPE html>'),
            item('sem', dados=pacote({'switch/outro.nro': b'x'})),
            item('hbmenu'), item('avancado', category='advanced'), item('raiz', binary='/raiz.nro'), item('nada', binary='none'), item('../mau'),
            item('mau', binary='/switch/../nossa-dash/x.nro'),
        ]
        publica([item('lua', dados=um, app_dls=900, author='A' * 80, description='é' * 300)] + [dict(o) for o in outros])
        lista = [l.split('|') for l in roda('lista')]
        assert [l[0] for l in lista][0] == 'lua' and {l[0] for l in lista} == {'lua', 'torto', 'ruim', 'sistema', 'fuga', 'pagina', 'sem'}, lista
        assert lista[0][6] == 'é' * 87 and lista[0][7] == 'A' * 51, lista[0]
        assert lista[1][6] == 'Uma "frase" com / barra e ação \\', lista[1]

        # os ajustes da pessoa ficam, com ou sem a loja
        (casa / 'switch/lua').mkdir()
        (casa / 'switch/lua/ajustes.ini').write_text('meu')
        assert roda('estado', 'lua', 'instala', 'lua', 'estado', 'lua') == ['estado 0', 'instalado', 'estado 2']
        for nome, dados in lua.items():
            assert (casa / nome).read_bytes() == (b'meu' if nome.endswith('.ini') else dados), nome
        assert not (casa / 'manifest.install').exists() and not (casa / 'nossa-dash/loja/baixando.tmp').exists()

        dois = pacote({'switch/lua/lua.nro': b'dois', 'switch/lua/novo': b'n'})
        publica([item('lua', dados=dois, version='2')] + [dict(o) for o in outros])
        assert roda('estado', 'lua', 'instala', 'lua', 'estado', 'lua') == ['estado 2 velho', 'instalado', 'estado 2']
        assert (casa / 'switch/lua/lua.nro').read_bytes() == b'dois' and not (casa / 'switch/lua/som/á é.ogg').exists()
        assert roda('remove', 'lua', 'estado', 'lua') == ['removido, sobrou', 'estado 0']
        assert [p.name for p in (casa / 'switch/lua').iterdir() if p.is_file()] == ['ajustes.ini']

        # o que não presta não deixa nada para trás
        antes = sorted(p.relative_to(casa) for p in casa.rglob('*'))
        for nome in ('torto', 'ruim', 'sistema', 'fuga', 'pagina', 'sem'):
            r = roda('instala', nome, 'estado', nome)
            print(nome + ':', r[0])
            assert r[0] != 'instalado' and r[1] == 'estado 0', r
        assert sorted(p.relative_to(casa) for p in casa.rglob('*')) == antes and not (t / 'fora').exists()

        (casa / 'switch/sem').mkdir()
        (casa / 'switch/sem/sem.nro').write_bytes(b'x')
        assert roda('estado', 'sem') == ['estado 2 a mao']
        # sem internet vale a lista guardada
        (loja / 'repo.json').unlink()
        assert len(roda('lista')) == 7
    print('loja ok')


if __name__ == '__main__':
    main()
