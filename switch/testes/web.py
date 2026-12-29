#!/usr/bin/env python3
"""Testa o leitor HTTP da dash (switch/web.h) contra dois servidores: um com Range e um sem (python -m http.server)."""
import functools, http.server, os, subprocess, sys, tempfile, threading
from pathlib import Path

AQUI = Path(__file__).resolve().parent


class Calado(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass


class ComRange(Calado):
    def do_GET(self):
        alcance, caminho = self.headers.get('Range'), self.translate_path(self.path)
        if not alcance or not os.path.isfile(caminho):
            return super().do_GET()
        data = Path(caminho).read_bytes()
        de = int(alcance.split('=')[1].split('-')[0])
        self.send_response(206)
        self.send_header('Content-Length', str(len(data) - de))
        self.send_header('Content-Range', f'bytes {de}-{len(data) - 1}/{len(data)}')
        self.end_headers()
        try:
            self.wfile.write(data[de:])
        except OSError:
            pass


with tempfile.TemporaryDirectory() as d:
    raiz = Path(d) / 'www'
    (raiz / 'dbz' / 'sub pasta').mkdir(parents=True)
    dados = bytes((i * 31 + (i >> 11)) & 255 for i in range(3_000_000))
    (raiz / 'dbz' / 'Jogo Um [v0] & cia.nsp').write_bytes(dados)
    (raiz / 'dbz' / 'dois.nsz').write_bytes(b'x')
    (raiz / 'dbz' / 'leia.txt').write_bytes(b'x')
    exe = Path(d) / 't'
    subprocess.run(['gcc', '-std=gnu17', '-D_GNU_SOURCE', '-Wall', '-g', '-fsanitize=address,undefined', str(AQUI / 'web.c'), '-o', str(exe)], check=True)
    for tipo in (ComRange, Calado):
        s = http.server.ThreadingHTTPServer(('127.0.0.1', 0), functools.partial(tipo, directory=str(raiz)))
        s.handle_error = lambda *a: None
        threading.Thread(target=s.serve_forever, daemon=True).start()
        r = subprocess.run([str(exe), f'http://127.0.0.1:{s.server_port}/dbz/'], timeout=60, env={**os.environ, **({'COM_RANGE': '1'} if tipo is ComRange else {})})
        s.shutdown()
        if r.returncode:
            sys.exit(f'falhou com {tipo.__name__}')
