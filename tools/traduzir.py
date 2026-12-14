#!/usr/bin/env python3
"""Traduz o texto dos logs e das frases da tela de portugues para ingles.

Uso:
  python3 tools/traduzir.py --logs        (reescreve os printf/logs de src/*.c)
  python3 tools/traduzir.py --secas       (mostra o que ficaria em portugues)

Regras: os especificadores de formato (%s, %d, %.1f...) ficam intactos e na
mesma ordem; so o texto muda. As frases longas do dicionario sao aplicadas
primeiro (maior primeiro), depois as palavras.
"""
import re
import sys
import glob

# Frases inteiras (longest match primeiro).
FRASES = {
    "sem sinal de abertura": "no opening signal",
    "escolha manual nao abriu": "manual choice did not open",
    "nao abriu": "did not open",
    "sem pares": "no peers",
    "proxima fonte": "next source",
    "erro de fonte": "source error",
    "fonte falhou": "source failed",
    "tentando a proxima": "trying the next one",
    "nao respondeu": "did not answer",
    "sem resposta": "no answer",
    "com o player aberto": "with the player open",
    "de volta": "back",
    "copia da abertura": "opening copy",
    "saiu do catalogo": "left the catalog",
    "saiu de": "moved from",
    "progresso local ignorado": "local progress ignored",
    "progresso parcial ignorado": "partial progress ignored",
    "sem copia do tipo": "no copy of type",
    "sessao pausada pronta para retomar": "paused session ready to resume",
    "sem limite": "no limit",
    "pulando para a proxima": "skipping to the next",
    "uma vez no inicio": "once at the start",
    "sem proximo episodio": "no next episode",
    "lista com": "list with",
    "creditos": "credits",
    "comecam em": "start at",
    "sobram": "left",
    "janela": "window",
    "duracao suspeita": "suspicious duration",
    "pipeline diz": "pipeline says",
    "catalogo diz": "catalog says",
    "sem marcador o cartao nao sobe": "without a marker the card stays down",
    "estimativa sem marcador": "estimate without marker",
    "antes do fim": "before the end",
    "chegou depois": "arrived late",
    "pedindo de novo por": "asking again by",
    "pronto em": "ready in",
    "desde a abertura": "since the open",
    "retomada": "resume",
    "saida para a ilha": "exit to the island",
    "pausa": "pause",
    "a abertura nao aplicou o ponto salvo": "the open did not apply the saved point",
    "seek depois do pronto": "seek after ready",
    "tocando em": "playing at",
    "abriu": "opened",
    "depois da imagem": "after the picture",
    "derrubado": "taken down",
    "a guia zerou com o painel no ar": "the tab went to zero with the panel up",
    "fonte de addon pelo": "add-on source through",
    "recuo para a busca": "back to the search",
    "preparada ao abrir": "prepared on open",
    "o Play esperou por ela e abriu": "Play waited for it and it opened",
    "preparo": "prepare",
    "nao renova sozinho": "does not renew by itself",
    "o Play renova": "Play renews",
    "aberta antes do veredito e descartada": "opened before the verdict and dropped",
    "erro do player antes do veredito": "player error before the verdict",
    "torrent sem pares em": "torrent with no peers in",
    "fonte falhou com": "source failed with",
    "livres": "free",
    "sem nova tentativa": "no new attempt",
    "canal no ar foi para o preview, sem recarregar": "live channel went to the preview, without reloading",
    "sem arte no pacote": "no art in the package",
    "a home so aparece depois do primeiro sync": "Home only appears after the first sync",
    "a fonte voltou a entregar": "the source is delivering again",
    "tirando o erro da tela": "clearing the error from the screen",
    "home do perfil": "profile home",
    "terminado e sem proximo": "finished and no next one",
    "abrindo so a pagina": "opening the page only",
    "lista nao chegou a tempo": "the list did not arrive in time",
    "fica so a pagina": "only the page stays",
    "gravando em": "writing to",
    "nenhuma pasta gravavel": "no writable folder",
    "sessao e ajustes nao vao sobreviver": "session and settings will not survive",
    "ao proximo arranque": "to the next start",
    "renomeado": "renamed",
    "recusou": "refused",
    "sem espaco": "no space",
    "falhou": "failed",
    "usando o cartaz normal": "using the normal poster",
    "falhas seguidas": "failures in a row",
    "provedor em pausa por": "provider paused for",
    "de": "of",
    "do": "of the",
    "da": "of the",
    "dos": "of the",
    "das": "of the",
    "no": "in the",
    "na": "in the",
    "nos": "in the",
    "nas": "in the",
    "pelo": "by the",
    "pela": "by the",
    "em": "in",
    "com": "with",
    "sem": "without",
    "para": "to",
    "por": "by",
    "que": "that",
    "e": "and",
    "ou": "or",
    "se": "if",
    "ao": "to the",
    "aos": "to the",
    "um": "one",
    "uma": "one",
    "os": "the",
    "as": "the",
    "o": "the",
    "a": "the",
    "nao": "not",
    "ja": "already",
    "mais": "more",
    "menos": "less",
    "so": "only",
    "tambem": "also",
    "ainda": "still",
    "agora": "now",
    "depois": "after",
    "antes": "before",
    "desde": "since",
    "ate": "until",
    "entre": "between",
    "sobre": "about",
    "como": "as",
    "quando": "when",
    "onde": "where",
    "porque": "because",
    "mas": "but",
    "muito": "very",
    "pouco": "little",
    "outro": "other",
    "outra": "other",
    "outros": "other",
    "outras": "other",
    "mesmo": "same",
    "cada": "each",
    "todo": "all",
    "toda": "all",
    "todos": "all",
    "todas": "all",
    "nada": "nothing",
    "nenhum": "no",
    "nenhuma": "no",
    "aqui": "here",
    "ali": "there",
    "isso": "that",
    "este": "this",
    "esta": "this",
    "esse": "this",
    "essa": "this",
    "aquele": "that",
    "ela": "it",
    "ele": "it",
    "eu": "I",
}

# Vocabulario: palavra em portugues -> ingles.
PALAVRAS = {
    # substantivos
    "fonte": "source", "fontes": "sources", "arquivo": "file", "arquivos": "files",
    "lista": "list", "listas": "lists", "perfil": "profile", "perfis": "profiles",
    "conta": "account", "contas": "accounts", "rede": "network", "ajustes": "settings",
    "ajuste": "setting", "addon": "add-on", "addons": "add-ons",
    "faixa": "track", "faixas": "tracks", "legenda": "subtitle", "legendas": "subtitles",
    "video": "video", "tela": "screen", "telas": "screens", "audio": "audio",
    "texto": "text", "textos": "texts", "servidor": "server", "servidores": "servers",
    "resposta": "answer", "episodios": "episodes", "episodio": "episode",
    "fileiras": "rows", "fileira": "row", "pedido": "request", "pedidos": "requests",
    "trailer": "trailer", "trailers": "trailers", "erro": "error", "erros": "errors",
    "ordem": "order", "busca": "search", "memoria": "memory", "arte": "art",
    "canal": "channel", "canais": "channels", "disco": "disk", "atualizacao": "update",
    "quadro": "frame", "quadros": "frames", "migracao": "migration", "chave": "key",
    "chaves": "keys", "extras": "extras", "fluxo": "stream", "fluxos": "streams",
    "titulo": "title", "titulos": "titles", "conexao": "connection", "guia": "guide",
    "idioma": "language", "idiomas": "languages", "arranque": "startup", "fundo": "background",
    "elenco": "cast", "progresso": "progress", "corpo": "body", "torrent": "torrent",
    "torrents": "torrents", "motor": "engine", "modo": "mode", "link": "link",
    "blocos": "blocks", "bloco": "block", "fim": "end", "contexto": "context",
    "recorte": "crop", "sonda": "probe", "capitulos": "chapters", "tentativa": "attempt",
    "cabecalho": "header", "linhas": "lines", "linha": "line", "grade": "grid",
    "resto": "rest", "sistema": "system", "orcamento": "budget", "ficha": "card",
    "escolha": "choice", "segmento": "segment", "catalogos": "catalogs",
    "catalogo": "catalog", "vazao": "throughput", "abertura": "opening",
    "copia": "copy", "posplay": "post-play", "trecho": "range", "pagina": "page",
    "pasta": "folder", "pastas": "folders", "dados": "data", "pacote": "package",
    "vidro": "glass", "perfis": "profiles", "playlist": "playlist",
    "mapa": "map", "conversao": "conversion", "programas": "programs",
    "teclado": "keyboard", "avisos": "notices", "jornal": "journal",
    "aparelho": "device", "itens": "items", "item": "item", "creditos": "credits",
    "cartaz": "poster", "cor": "color", "ciclo": "cycle", "candidata": "candidate",
    "prazo": "deadline", "alvos": "targets", "alvo": "target", "medida": "measure",
    "reserva": "reserve", "provedor": "provider", "reconexao": "reconnect",
    "microfone": "microphone", "varredura": "scan", "marca": "mark",
    "tipo": "type", "imagem": "image", "imagens": "images", "nome": "name",
    "nomes": "names", "tamanho": "size", "codigo": "code", "vinculo": "link",
    "som": "sound", "metadados": "metadata", "nuvem": "cloud", "container": "container",
    "indice": "index", "estado": "state", "detalhe": "detail", "nenhum": "no",
    "leitura": "read", "lancamento": "release", "bloco": "block", "janela": "window",
    "teto": "ceiling", "sessao": "session", "sessoes": "sessions", "novo": "new",
    "nova": "new", "antigo": "old", "antiga": "old", "original": "original",
    "principal": "main", "direto": "direct", "remoto": "remote", "local": "local",
    "completo": "complete", "incompleto": "incomplete", "incompleta": "incomplete",
    "vazia": "empty", "vazio": "empty", "cheia": "full", "cheio": "full",
    "seguro": "safe", "utilizavel": "usable", "esperado": "expected",
    "anterior": "previous", "proximo": "next", "proxima": "next",
    "primeiro": "first", "primeira": "first", "ultimo": "last", "ultima": "last",
    "mesmo": "same", "unica": "single", "principal": "main",
    # verbos (3a pessoa)
    "falhou": "failed", "falharam": "failed", "falha": "fails", "falhas": "failures",
    "abriu": "opened", "abrir": "open", "abrindo": "opening", "abre": "opens",
    "saiu": "left", "sair": "exit", "sai": "exits", "fica": "stays", "ficam": "stay",
    "veio": "came", "vem": "comes", "volta": "returns", "voltar": "return",
    "volto": "return", "toca": "plays", "tocou": "played", "tocando": "playing",
    "pede": "asks", "pediu": "asked", "pedindo": "asking", "pedido": "request",
    "tenta": "tries", "tentou": "tried", "tentando": "trying", "mostra": "shows",
    "mostrou": "showed", "mudou": "changed", "muda": "changes", "cresce": "grows",
    "cresceu": "grew", "sobe": "rises", "desce": "falls", "zerou": "went to zero",
    "terminou": "finished", "terminado": "finished", "comecou": "started",
    "comeca": "starts", "comecam": "start", "chegou": "arrived", "chega": "arrives",
    "chegaram": "arrived", "espera": "waits", "esperando": "waiting",
    "esperou": "waited", "resolveu": "resolved", "responde": "answers",
    "respondeu": "answered", "recebeu": "received", "recebe": "receives",
    "envia": "sends", "enviou": "sent", "usando": "using", "usa": "uses",
    "usou": "used", "grava": "writes", "gravou": "wrote", "gravando": "writing",
    "le": "reads", "leu": "read", "apaga": "deletes", "apagou": "deleted",
    "marcado": "marked", "marcada": "marked", "marcou": "marked",
    "guardada": "kept", "guardado": "kept", "mantido": "kept", "mantem": "keeps",
    "descartado": "dropped", "descartada": "dropped", "descartadas": "dropped",
    "recusou": "refused", "recusado": "refused", "ignorado": "ignored",
    "ignorada": "ignored", "aceito": "accepted", "aceita": "accepted",
    "movido": "moved", "removido": "removed", "criado": "created",
    "atualizado": "updated", "atualizada": "updated", "aplicado": "applied",
    "aplicada": "applied", "aplicar": "apply", "aplicou": "applied",
    "convertido": "converted", "reabrindo": "reopening", "adiada": "postponed",
    "colhidos": "collected", "nomeados": "named", "anexadas": "attached",
    "pronta": "ready", "pronto": "ready", "prontos": "ready",
    "pendentes": "pending", "pendente": "pending", "faltam": "missing",
    "faltando": "missing", "sobram": "left", "sobrando": "left",
    "disponivel": "available", "indisponivel": "unavailable",
    "desligado": "off", "ligado": "on", "ligada": "on", "ativo": "active",
    "ativa": "active", "inativo": "inactive", "inativa": "inactive",
    "ausente": "missing", "presente": "present", "visto": "seen",
    "assistido": "watched", "assistindo": "watching", "vistos": "seen",
    "salvos": "saved", "salvo": "saved", "salva": "saves", "salvar": "save",
    # adjetivos e adverbios
    "nao": "not", "sim": "yes", "lento": "slow", "lenta": "slow",
    "rapido": "fast", "rapida": "fast", "grande": "large", "pequeno": "small",
    "pequena": "small", "melhor": "best", "pior": "worst", "alto": "high",
    "baixo": "low", "acima": "above", "abaixo": "below", "dentro": "inside",
    "fora": "outside", "depois": "after", "antes": "before", "cedo": "early",
    "tarde": "late", "novamente": "again", "junto": "together",
    "separado": "separate", "proprio": "own", "propria": "own",
    "automatico": "automatic", "automatica": "automatic", "manual": "manual",
    "atual": "current", "recente": "recent", "real": "real",
    "posicao": "position", "pos": "after", "pre": "pre",
    # tecnologia / marcas que ficam
    "trakt": "Trakt", "simkl": "Simkl", "tmdb": "TMDB", "imdb": "IMDb",
    "nuvio": "Nuvio", "debrid": "debrid", "torbox": "TorBox",
    "premiumize": "Premiumize", "hdr": "HDR", "dv": "DV", "dts": "DTS",
    "mkv": "MKV", "p2p": "P2P", "xtream": "Xtream", "epg": "EPG",
    "libcurl": "libcurl", "libwebp": "libwebp", "sdl": "SDL", "gl": "GL",
    "gpu": "GPU", "ram": "RAM", "fbo": "FBO", "webp": "WebP", "gif": "GIF",
    "proxy-ts": "proxy-ts", "livetv-diag": "livetv-diag",
    "p2p-motor": "p2p-engine", "dts-tpk": "dts-tpk", "mkvass": "mkvass",
    "tex": "tex", "tex_cache": "tex-cache", "addon": "add-on",
    "curl": "curl", "sync": "sync", "android": "Android", "linux": "Linux",
    "hero": "hero", "blob": "blob", "mdblist": "MDBList", "cinemeta": "Cinemeta",
    "gpu-nivel": "gpu-level", "legsync": "legsync", "sidecar": "sidecar",
    "ice": "ice", "push": "push", "login": "login", "frost": "frost",
    "zoom": "zoom", "range": "range", "host": "host", "id": "id",
    "url": "url", "txt": "txt", "b": "b", "t": "t", "ar": "ar", "n": "n",
}


PROTEGIDO = re.compile(r'(\[[^\]]*\]|https?://\S+)')

# Segunda passada: formas que sobraram do primeiro vocabulario.
PALAVRAS.update({
    "tem": "has", "ha": "there is", "de": "of", "da": "of the", "do": "of the",
    "continuar": "continue", "neste": "in this", "nesta": "in this", "desta": "of this",
    "deste": "of this", "aberto": "open", "aberta": "open", "manifesto": "manifest",
    "fio": "thread", "seguir": "follow", "troca": "swap", "vez": "time",
    "credencial": "credential", "plano": "plan", "montagem": "mount", "nota": "note",
    "inicio": "start", "seguidos": "in a row", "seguidas": "in a row", "externo": "external",
    "envio": "upload", "escolhido": "chosen", "escolhida": "chosen", "motivo": "reason",
    "reproducao": "playback", "aviso": "notice", "livre": "free", "trava": "lock",
    "gravado": "written", "gravada": "written", "recusada": "refused", "remontagem": "rebuild",
    "botao": "button", "prova": "proof", "pode": "can", "evento": "event", "eventos": "events",
    "curso": "running", "resolucao": "resolution", "padrao": "default", "saida": "exit",
    "limite": "limit", "snapshot": "snapshot", "montar": "build", "montou": "built",
    "mantendo": "keeping", "mantida": "kept", "mantidas": "kept", "mantidos": "kept",
    "utilizaveis": "usable", "utilizavel": "usable", "vindos": "coming", "vindo": "coming",
    "desligados": "off", "desligado": "off", "desligada": "off", "repetidos": "repeated",
    "repetidas": "repeated", "ficou": "stayed", "ficaram": "stayed", "maximo": "maximum",
    "minimo": "minimum", "esquecida": "forgotten", "esquecido": "forgotten",
    "apagada": "deleted", "apagado": "deleted", "recebida": "received", "recebidas": "received",
    "avisou": "warned", "candidatos": "candidates", "cortadas": "cut", "cortada": "cut",
    "incompativel": "incompatible", "indisponivel": "unavailable", "lista": "list",
    "esquecimento": "forgetting", "chegada": "arrival", "trocou": "swapped",
    "escolher": "choose", "escolhe": "chooses", "escolhido": "chosen",
    "guardar": "keep", "guarda": "keeps", "carregar": "load", "carrega": "loads",
    "carregado": "loaded", "carregada": "loaded", "pausou": "paused", "pausado": "paused",
    "retomou": "resumed", "voltou": "returned", "continuou": "continued",
    "perdeu": "lost", "perdido": "lost", "perdida": "lost", "achou": "found",
    "encontrou": "found", "encontrado": "found", "colocou": "put", "colocado": "placed",
    "tirou": "removed", "tirado": "removed", "entrou": "entered", "entrar": "enter",
    "deixou": "left", "deixa": "leaves", "correu": "ran", "corre": "runs",
    "passou": "passed", "passa": "passes", "parou": "stopped", "para": "to",
    "subiu": "rose", "desceu": "fell", "caiu": "fell", "cai": "falls",
    "mostrando": "showing", "mostrada": "shown", "mostrado": "shown",
    "lendo": "reading", "lido": "read", "lida": "read", "escreveu": "wrote",
    "cabe": "fits", "cabem": "fit", "coube": "fit", "passar": "pass",
    "precisa": "needs", "precisou": "needed", "precisa": "needs",
    "podia": "could", "deveria": "should", "deve": "must", "devem": "must",
    "sao": "are", "sera": "will be", "era": "was", "eram": "were", "foi": "was",
    "foram": "were", "esta": "is", "estao": "are", "estava": "was", "estavam": "were",
    "tem": "has", "tinha": "had", "ter": "have", "temos": "have", "tempo": "time",
    "hora": "time", "horas": "hours", "minuto": "minute", "minutos": "minutes",
    "segundo": "second", "segundos": "seconds", "dia": "day", "dias": "days",
})

# Terceira passada: o que sobrou depois das duas primeiras.
PALAVRAS.update({
    "pre-busca": "pre-search", "duracao": "duration", "baixado": "downloaded",
    "baixada": "downloaded", "baixando": "downloading", "baixa": "downloads",
    "formato": "format", "biblioteca": "library", "nivel": "level", "tabela": "table",
    "parado": "stopped", "parada": "stopped", "exportada": "exported", "exportado": "exported",
    "historico": "history", "filmes": "movies", "filme": "movie", "series": "series",
    "esquema": "scheme", "endereco": "address", "oferecidas": "offered", "oferecida": "offered",
    "oferecidos": "offered", "indisponiveis": "unavailable", "indisponivel": "unavailable",
    "recebidas": "received", "recebidos": "received", "descartadas": "dropped",
    "descartado": "dropped", "cortadas": "cut", "cortados": "cut", "cortada": "cut",
    "musica": "music", "album": "album", "ator": "actor", "atriz": "actor",
    "temporada": "season", "temporadas": "seasons", "episodio": "episode",
    "recomendados": "recommended", "recomendado": "recommended", "lancado": "released",
    "legendado": "subtitled", "dublado": "dubbed", "original": "original",
    "plataforma": "platform", "dispositivo": "device", "aparelhos": "devices",
    "notificacao": "notification", "notificacoes": "notifications",
    "mensagem": "message", "mensagens": "messages", "ficheiro": "file",
    "capa": "cover", "fundo": "background", "letreiro": "caption",
    "tamanhos": "sizes", "velocidade": "speed", "largura": "width", "altura": "height",
    "intervalo": "interval", "duracao": "duration", "restante": "remaining",
    "restantes": "remaining", "proxima": "next", "anterior": "previous",
    "ultimo": "last", "ultima": "last", "primeiro": "first", "primeira": "first",
    "segunda": "second", "terceira": "third", "quart": "quarter",
    "parede": "wall", "som": "sound", "volume": "volume", "mudo": "muted",
    "silencio": "silence", "espera": "wait", "atraso": "delay", "avancar": "advance",
    "voltar": "back", "pausar": "pause", "retomar": "resume", "parar": "stop",
    "sequencia": "sequence", "tentativas": "attempts", "resultados": "results",
    "resultado": "result", "erros": "errors", "pedacos": "pieces", "peca": "piece",
    "pedaco": "piece", "pecas": "pieces", "blocos": "blocks", "tamanho": "size",
})


def traduzir(texto):
    # Tags entre colchetes e URLs ficam exatamente como estao: o dono procura
    # por elas no log.
    guardados = []
    def guarda(m):
        guardados.append(m.group(0))
        return "\x00%d\x00" % (len(guardados) - 1)
    t = PROTEGIDO.sub(guarda, texto)
    # 1) frases, da maior para a menor
    for pt, en in sorted(FRASES.items(), key=lambda x: -len(x[0])):
        # limite de palavra nas pontas, sem tocar nos %s
        padrao = re.compile(r'(?<![\w%])' + re.escape(pt) + r'(?![\w%])', re.IGNORECASE)
        t = padrao.sub(en, t)
    # 2) palavras restantes, preservando maiuscula inicial
    def troca(m):
        w = m.group(0)
        en = PALAVRAS.get(w.lower())
        if not en:
            return w
        if w[0].isupper():
            return en[0].upper() + en[1:]
        return en
    t = re.sub(r"[A-Za-zÀ-ÿ][A-Za-zÀ-ÿ'’-]*", troca, t)
    for i, g in enumerate(guardados):
        t = t.replace("\x00%d\x00" % i, g)
    return t


# Palavras que nao precisam de traducao: nomes, siglas e termos do log.
TECH = set("""
ms mb kb gb mib http https url urls id ids ip ptr pc tv hdr dv sdr mkv mp4 webm
m3u8 hls dash pts dts ac3 eac3 aac opus flac srt ass vtt utf utf8 gl gpu ram cpu
fbo webp gif png jpg jpeg avif sdl api json xml html css js php curl libcurl libwebp
torrent torrents magnet infohash dht pex upnp natpmp lsd debrid torbox premiumize
realdebrid alldebrid trakt simkl tmdb imdb nuvio addon addons plugin plugins
player codec decoder bitrate fps kbps mbps buffer cache seek playlist proxy ts
p2p engine motor-motor sidebar hero blob mdblist cinemeta xtream epg iptv tpk
dv7 mkvass legsync sidecar uid uid inst lo hi ok n b t c d f g h j k l m p q r s u v w x y z
""".split()) or {w for w in """"""}


def faltam():
    """Palavras que ainda saem em portugues, por frequencia."""
    import collections
    pat = re.compile(r'printf\(\s*"((?:[^"\\]|\\.)*)"')
    conta = collections.Counter()
    ACENTO = re.compile(r'[ãõáéíóúâêôàçÃÕÁÉÍÓÚÂÊÔÀÇ]')
    for f in sorted(glob.glob("src/*.c")):
        for m in pat.finditer(open(f, encoding="utf-8", errors="replace").read()):
            texto = m.group(1)
            guardados = []
            def guarda(mm):
                guardados.append(mm.group(0))
                return " "
            visivel = PROTEGIDO.sub(guarda, texto)
            novo = traduzir(texto)
            visivel = PROTEGIDO.sub(guarda, novo)
            for w in re.findall(r"[A-Za-zÀ-ÿ][A-Za-zÀ-ÿ'’-]*", visivel):
                lw = w.lower()
                if lw in PALAVRAS or lw in TECH:
                    continue
                if len(lw) < 2:
                    continue
                conta[lw] += 1
    print(" ".join("%s:%d" % (w, c) for w, c in conta.most_common()))


def principal():
    alvos = sys.argv[1:]
    if "--faltam" in alvos:
        faltam()
        return
    if not alvos:
        alvos = ["--logs"]
    pat = re.compile(r'printf\(\s*"((?:[^"\\]|\\.)*)"')
    total = 0
    for f in sorted(glob.glob("src/*.c")):
        src = open(f, encoding="utf-8").read()
        mudou = []
        def sub(m):
            nonlocal total
            s = m.group(1)
            novo = traduzir(s)
            if novo != s:
                total += 1
                mudou.append((s, novo))
            return 'printf("' + novo + '"'
        novo_src = pat.sub(sub, src)
        if mudou and "--secas" not in alvos:
            open(f, "w", encoding="utf-8").write(novo_src)
        if "--secas" in alvos:
            for a, b in mudou:
                print("%s\n  de: %s\n  para: %s" % (f, a, b))
    print("linhas de log traduzidas:", total)


if __name__ == "__main__":
    principal()
