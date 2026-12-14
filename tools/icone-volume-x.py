#!/usr/bin/env python3
"""Rasteriza o volume-x do Lucide em aj_volume-x.png (128x128, branco no alfa).

O tools/icones-lucide.sh precisa de sips (macOS); este faz o mesmo desenho sem
nada alem do python3 — mesma grade 24, mesmo traco 2, mesma caixa de ~108 px —
para o icone de mudo da pilula de volume (v2.25).
Desenho: o alto-falante do volume-2 (poligono) e o X do volume-x (dois tracos
com ponta redonda).
"""
import math
import struct
import sys
import zlib

ESCALA = 512.0 / 24.0
SS = 2  # amostras por eixo em cada pixel da imagem 512

# volume-2: M11 4.702 ... a forma fechada, aproximada pelos vertices da curva
FALANTE = [(11.0, 4.7), (6.4, 8.0), (3.0, 8.0), (3.0, 16.0), (6.4, 16.0), (11.0, 19.3)]
TRACOS = [((16.0, 9.0), (22.0, 15.0)), ((16.0, 15.0), (22.0, 9.0))]
MEIO_TRACO = 1.0  # stroke-width 2 na grade 24


def dist_seg(px, py, a, b):
    ax, ay = a
    bx, by = b
    dx, dy = bx - ax, by - ay
    t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)
    t = 0.0 if t < 0.0 else 1.0 if t > 1.0 else t
    ex, ey = ax + t * dx - px, ay + t * dy - py
    return math.hypot(ex, ey)


def cobertura(x, y):
    # x, y na grade 24. O conjunto e de TRACO: o alto-falante e o contorno
    # fechado do volume-2 (nao a forma cheia), com a mesma largura 2 do resto.
    n = len(FALANTE)
    for i in range(n):
        if dist_seg(x, y, FALANTE[i], FALANTE[(i + 1) % n]) <= MEIO_TRACO:
            return 1.0
    for a, b in TRACOS:
        if dist_seg(x, y, a, b) <= MEIO_TRACO:
            return 1.0
    return 0.0


def main(destino):
    n = 512
    alfa512 = bytearray(n * n)
    passo = 1.0 / (ESCALA * SS)
    for j in range(n):
        for i in range(n):
            soma = 0.0
            for sj in range(SS):
                y = (j + (sj + 0.5) / SS) / ESCALA
                for si in range(SS):
                    x = (i + (si + 0.5) / SS) / ESCALA
                    soma += cobertura(x, y)
            alfa512[j * n + i] = int(255.0 * soma / (SS * SS) + 0.5)
    # 128x128 por caixa: a borda do traco sai com alfa limpo (como no script).
    m = 128
    blob = bytearray()
    for j in range(m):
        blob.append(0)
        for i in range(m):
            s = 0
            for jj in range(4):
                for ii in range(4):
                    s += alfa512[(j * 4 + jj) * n + i * 4 + ii]
            a = int(s / 16 + 0.5)
            blob += bytes((255, 255, 255, a))

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", m, m, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(blob), 9))
    png += chunk(b"IEND", b"")
    open(destino, "wb").write(png)
    print("ok", destino)


if __name__ == "__main__":
    main(sys.argv[1])
