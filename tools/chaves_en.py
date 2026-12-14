#!/usr/bin/env python3
"""Gera nomes em ingles para as chaves de ajustes.txt (v2.28).

Regra: chave sem nenhuma palavra portuguesa fica como esta. Chave com palavra
portuguesa vira camelCase em ingles. Escreve CHAVE[] e CHAVE_VELHA[].

Uso: python3 tools/chaves_en.py [--secas]
"""
import re
import sys

sys.path.insert(0, "tools")
from traduzir import PALAVRAS  # noqa: E402

# Palavra portuguesa -> palavra inglesa que o dicionario nao cobre.
EXTRA = {
    "qualidade": "quality", "legenda": "subtitle", "legendas": "subtitles",
    "idioma": "language", "lingua": "language", "tela": "screen",
    "cheia": "full", "local": "local", "ver": "view", "cor": "color",
    "cores": "colors", "da": "of", "de": "of", "do": "of", "das": "of", "dos": "of",
    "borda": "border", "foco": "focus", "cartaz": "poster", "cartazes": "posters",
    "animacoes": "animations", "resolucao": "resolution", "ui": "ui",
    "texturas": "textures", "envio": "send", "auto": "auto", "destino": "destination",
    "salvos": "saved", "pais": "country", "logo": "logo", "veu": "veil",
    "trailer": "trailer", "aspecto": "aspect", "epg": "epg", "repor": "reset",
    "fonte": "source", "fontes": "sources", "tamanho": "size", "escala": "scale",
    "video": "video", "audio": "audio", "sombra": "shadow", "vidro": "glass",
    "fundo": "background", "fileira": "row", "fileiras": "rows", "inicio": "home",
    "busca": "search", "perfil": "profile", "conta": "account", "aviso": "notice",
    "avisos": "notices", "tempo": "time", "hora": "time", "data": "date",
    "noite": "night", "dia": "day", "modo": "mode", "estilo": "style",
    "largura": "width", "altura": "height", "opacidade": "opacity",
    "velocidade": "speed", "limite": "limit", "memoria": "memory",
    "disco": "disk", "rede": "network", "motor": "engine", "p2p": "p2p",
    "tracker": "tracker", "trackers": "trackers", "dht": "dht",
    "pausa": "pause", "ao": "on", "vivo": "live", "proximo": "next",
    "proximos": "next", "anterior": "previous", "ultimo": "last",
    "primeiro": "first", "todos": "all", "todas": "all", "mostrar": "show",
    "esconder": "hide", "ativar": "enable", "desativar": "disable",
    "ligado": "on", "desligado": "off", "sim": "yes", "nao": "no",
    "nome": "name", "texto": "text", "nota": "rating", "notas": "ratings",
    "genero": "genre", "ano": "year", "duracao": "duration", "titulo": "title",
    "sinopse": "overview", "capa": "cover", "arte": "art", "imagem": "image",
    "imagens": "images",     "icone": "icon", "tema": "theme", "fonte_ui": "interfaceSource",
    "explorar": "explore", "guia": "guide", "agenda": "schedule",
    "efeitos": "effects", "prov": "preview", "so": "only",
    "tomates": "tomatoes", "audiencia": "audience", "contorno": "outline",
    "destaque": "hero", "concluido": "completed", "transicao": "transition",
    "selos": "labels", "selo": "badge", "coloridos": "colored",
    "relogio": "clock", "fita": "strip", "saida": "output",
    "reacao": "reaction", "medidor": "meter", "desempenho": "performance",
    "fosco": "frost", "opac": "opacity", "secundaria": "secondary",
    "avancadas": "advanced", "enquetes": "polls", "enquete": "poll",
    "esmaecer": "fade", "brilho": "brightness", "manter": "keep",
    "descanso": "rest", "forcada": "forced", "classif": "rating",
    "espaco": "spacing", "titulos": "titles", "proporcao": "aspect",
    "retido": "retained", "origem": "origin", "tambem": "also",
    "hist": "history", "social": "social", "uso": "usage",
    "tocar": "play", "conferindo": "checking", "aquecer": "warm",
    "conferir": "check", "varias": "many", "preparar": "prepare",
    "layout": "layout", "menu": "menu", "col": "column",
    "forma": "shape", "legenda2": "subtitle2", "seekr": "seekr", "tpk": "tpk",
}

PT = set()

MAPA = {}
for k, v in PALAVRAS.items():
    if re.fullmatch(r"[a-z]+", k):
        en = re.sub(r"[^a-z0-9]", "", v.lower())
        MAPA[k] = en
        if en and en != k:
            PT.add(k)


def palavras(chave):
    return re.findall(r"[A-Z]?[a-z0-9]+|[A-Z]+(?![a-z])|[0-9]+", chave)


def traduz(p):
    lw = p.lower()
    if lw in EXTRA:
        return EXTRA[lw]
    if lw in MAPA:
        return MAPA[lw]
    return None


def novo_nome(chave):
    ps = palavras(chave)
    if not any(p.lower() in PT or p.lower() in EXTRA for p in ps):
        return chave, []           # ja e ingles
    saida, falta = [], []
    for p in ps:
        t = traduz(p)
        if t is None:
            falta.append(p)
            t = p.lower()
        saida.append(t)
    nome = saida[0].lower() + "".join(w.capitalize() for w in saida[1:])
    return nome, falta


def principal(secas=False):
    src = open("src/ajustes.c", encoding="utf-8").read()
    ini = src.index("static const char *CHAVE[] = {")
    fim = src.index("};", ini)
    bloco = src[ini:fim]
    chaves = re.findall(r'"((?:[^"\\]|\\.)*)"', bloco)
    novas, antigas, faltando = [], [], []
    usados = set(chaves)
    for c in chaves:
        if c.startswith("-"):
            novas.append(c)
            antigas.append(None)
            continue
        n, falta = novo_nome(c)
        if falta:
            faltando.append((c, falta))
        if n != c:
            base = n
            k = 2
            while n in usados and n != c:
                n = base + str(k)
                k += 1
            usados.add(n)
        novas.append(n)
        antigas.append(None if n == c else c)
    print("chaves:", len(chaves), "renomeadas:", sum(1 for a in antigas if a))
    for c, f in faltando:
        print("  palavra sem traducao em", c, ":", " ".join(f))
    if secas:
        for old, new in zip(chaves, novas):
            if old != new:
                print("  %s -> %s" % (old, new))
        return
    linhas = ["static const char *CHAVE[] = {"]
    linhas += ['  "%s",' % n for n in novas]
    linhas.append("};")
    linhas.append("// Nome antigo (v2.28): o leitor aceita os dois, o gravador escreve so")
    linhas.append("// o novo. NULL quando a chave ja era ingles.")
    linhas.append("static const char *CHAVE_VELHA[] = {")
    linhas += ['  %s,' % ("NULL" if a is None else '"%s"' % a) for a in antigas]
    linhas.append("};")
    src = src[:ini] + "\n".join(linhas) + "\n" + src[fim + 2:]
    open("src/ajustes.c", "w", encoding="utf-8").write(src)
    print("gravado")


if __name__ == "__main__":
    principal("--secas" in sys.argv)
