#!/usr/bin/env python3
"""Teste de texto da interface, rodado no build (build/make-appimage.sh).

Falha o build quando:
  1. src/idioma_tab.h nao esta em ordem estrita (ordem de strcmp dos bytes);
  2. uma frase de tela passada direto por i18n("...") no codigo nao tem
     linha em ingles na tabela mestra.

Uso: python3 tools/check_texto.py
"""
import glob
import re
import sys

sys.path.insert(0, "tools")
import idiomas  # noqa: E402

LIT = re.compile(r'i18n\(\s*"((?:[^"\\]|\\.)*)"\s*\)')


def main():
    erros = []
    mestra = idiomas.ler_mestra()

    # 1. ordem da tabela mestra, pelos bytes como o C le (strcmp)
    ant = None
    for n, pt, en in mestra:
        try:
            b = idiomas.decodificar(pt)
            b.decode("utf-8")
        except Exception:
            erros.append("idioma_tab.h:%d: chave invalida: %r" % (n, pt))
            continue
        if ant is not None and ant >= b:
            erros.append("idioma_tab.h:%d: fora de ordem (ou duplicada): %r" % (n, pt))
        ant = b

    # 2. toda frase de tela com i18n("...") tem linha em ingles na mestra
    chaves = {}
    for n, pt, en in mestra:
        try:
            k = idiomas.decodificar(pt).decode("utf-8", "surrogateescape")
        except Exception:
            continue
        chaves[k] = en
    total = 0
    for f in sorted(glob.glob("src/*.c")) + sorted(glob.glob("src/*.h")):
        s = open(f, encoding="utf-8").read()
        for m in LIT.finditer(s):
            total += 1
            raw = m.group(1)
            try:
                k = idiomas.decodificar(raw).decode("utf-8", "surrogateescape")
            except Exception:
                erros.append("%s: literal invalido: %r" % (f, raw))
                continue
            en = chaves.get(k)
            if en is None:
                erros.append("%s: sem linha em ingles: %r" % (f, k))
            elif not en.strip():
                erros.append("%s: linha em ingles vazia: %r" % (f, k))

    if erros:
        for e in erros[:80]:
            print("ERRO", e)
        if len(erros) > 80:
            print("... e mais", len(erros) - 80)
        print("texto: %d problema(s)" % len(erros))
        return 1
    print("texto: tabela em ordem (%d entradas), %d frases de tela com ingles" % (len(mestra), total))
    return 0


if __name__ == "__main__":
    sys.exit(main())
