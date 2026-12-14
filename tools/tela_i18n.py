#!/usr/bin/env python3
"""Passa as frases da tela pela tabela de idiomas (v2.27).

Acha literais com portugues que vao direto para uma funcao de desenho (txt_*,
caixaAlta, chipFolha, rostoIdioma, plrui_*, teDica, tePhone*, etc.) e os troca
por i18n("..."). Depois grava as entradas em ingles em src/idioma_tab.h.

Uso: python3 tools/tela_i18n.py [--secas]
"""
import glob
import re
import sys

sys.path.insert(0, "tools")
from traduzir import traduzir  # noqa: E402

FUNCOES = (
    "txt_linha", "txt_linha_corta", "txt_bloco", "txt_desenhar", "txt_desenhar_alpha",
    "caixaAlta", "chipFolha", "rostoIdioma", "plrui_", "teDica", "tePhone",
    "botaoRotulo", "rotulo", "linhaCom", "desenharAviso",
)
SEMPRE = (
    r"\b(?:strcmp|strncmp|strcasecmp|strstr|switch|case)\b",
)
ACENTO = re.compile(r"[ãõáéíóúâêôàçÃÕÁÉÍÓÚÂÊÔÀÇ]")
PT = re.compile(
    r"\b(não|sem|com|para|pelo|pela|dos|das|uma|que|foi|em|de|do|da|os|as|um|"
    r"mais|todos|todas|voce|você|sua|seu|esta|este|nesta|neste|ao|aos)\b", re.I)
LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')


def eh_portugues(s):
    if not s or len(s) < 2:
        return False
    if "%" in s:                       # formatos do log, nao sao da tela
        return False
    return bool(ACENTO.search(s) or PT.search(s))


def principal(secas=False):
    total = 0
    frases = set()
    for f in sorted(glob.glob("src/*.c")):
        linhas = open(f, encoding="utf-8").read().splitlines(keepends=True)
        mudou = False
        for i, linha in enumerate(linhas):
            if not any(fn in linha for fn in FUNCOES):
                continue
            if any(re.search(p, linha) for p in SEMPRE):
                continue
            if "i18n(" in linha:
                continue
            if linha.lstrip().startswith(("//", "/*", "*")):
                continue
            def sub(m):
                nonlocal total
                s = m.group(1)
                if not eh_portugues(s):
                    return m.group(0)
                total += 1
                frases.add(s)
                return 'i18n("%s")' % s
            nova = LIT.sub(sub, linha)
            if nova != linha:
                linhas[i] = nova
                mudou = True
        if mudou and not secas:
            open(f, "w", encoding="utf-8").write("".join(linhas))
    print("literais de tela passados por i18n:", total)
    print("frases distintas:", len(frases))
    if secas:
        for s in sorted(frases)[:40]:
            print("  ", s)
    else:
        with open("/tmp/frases_tela.txt", "w", encoding="utf-8") as out:
            for s in sorted(frases):
                out.write(s + "\n")
        print("lista em /tmp/frases_tela.txt")


if __name__ == "__main__":
    principal("--secas" in sys.argv)
