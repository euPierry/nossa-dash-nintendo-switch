#!/usr/bin/env python3
"""Baixa a libultrahand (GPL-2.0) numa versao fixa e liga o "segurar HOME abre o painel"."""
import pathlib, subprocess
VERSAO = "8ddea3eb2c5950c6fdd77d82a0294f016a145ce1"
aqui = pathlib.Path(__file__).resolve().parent
lib = aqui / "lib" / "libultrahand"
def git(*a): subprocess.run(["git", "-C", str(lib), *a], check=True)
if not (lib / ".git").exists():
    lib.mkdir(parents=True, exist_ok=True)
    git("init", "-q")
    git("remote", "add", "origin", "https://github.com/ppkantorski/libultrahand")
    git("fetch", "-q", "--depth", "1", "origin", VERSAO)
git("checkout", "-q", "-f", VERSAO)
tesla = lib / "libtesla" / "include" / "tesla.hpp"
texto = tesla.read_text()
marca = "                    // Check main launch combo first (highest priority)\n"
assert texto.count(marca) == 1, "a libultrahand mudou: nao achei onde ligar o HOME"
home = """                    // Nossa Dash: HOME segurado abre o painel
                    {
                        static bool ligado = false, feito = false;
                        static u64 desde = 0;
                        if (!ligado) { (void)hidsysActivateHomeButton(); ligado = true; }
                        HidHomeButtonState hb{};
                        if (hidGetHomeButtonStates(&hb, 1) == 1 && hb.buttons != 0) {
                            if (!desde) desde = nowNs;
                            else if (!feito && nowNs - desde >= 800000000ULL) {
                                feito = true;
                                if (!shData->overlayOpen) {
                                    reopenRequested.store(true, std::memory_order_release);
                                    eventFire(&shData->comboEvent);
                                    mainComboHasTriggered.store(true, std::memory_order_release);
                                }
                            }
                        } else { desde = 0; feito = false; }
                    }

"""
tesla.write_text(texto.replace(marca, home + marca))
print("libultrahand pronta")
