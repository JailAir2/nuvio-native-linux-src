#!/usr/bin/env python3
"""Insere chaves novas em idioma_tab.h na posicao ordenada por bytes UTF-8.

Uso: python3 tools/idiomas-add.py 'chave=English' 'outra=Other' ...
Depois rode: python3 tools/idiomas.py --sincronizar
"""
import re
import sys

SRC = "src/idioma_tab.h"
LINHA = re.compile(r'^  \{ "((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)" \},$')


def main(pares):
    linhas = open(SRC, encoding="utf-8").read().splitlines()
    for par in pares:
        chave, en = par.split("=", 1)
        nova = '  { "%s", "%s" },' % (chave, en)
        if any(l.startswith('  { "%s"' % chave) for l in linhas):
            print("ja existe:", chave)
            continue
        alvo = chave.encode("utf-8")
        pos = None
        for i, l in enumerate(linhas):
            m = LINHA.match(l)
            if not m:
                continue
            if m.group(1).encode("utf-8") > alvo:
                pos = i
                break
        if pos is None:
            print("sem posicao:", chave)
            continue
        linhas.insert(pos, nova)
        print("ok:", chave)
    open(SRC, "w", encoding="utf-8").write("\n".join(linhas) + "\n")


if __name__ == "__main__":
    main(sys.argv[1:])
