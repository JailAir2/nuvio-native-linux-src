#include "addonevent.h"
#include "addons.h"
#include "addonurl.h"
#include "js.h"
#include "perfis.h"
#include "rede.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define AE_FILA_MAX 128
#define AE_LOTE_MAX 100

// Value of `chave` at depth 1 inside [ini, fim), so nested resource fields do
// not shadow the manifest root.
static const char *raiz(const char *ini, const char *fim, const char *chave) {
  size_t kl = strlen(chave);
  int prof = 0;
  const char *p;
  if (!ini) return NULL;
  if (!fim) fim = ini + strlen(ini);
  for (p = ini; p < fim; p++) {
    if (*p == '"') {
      const char *a = p + 1, *q = a;
      while (q < fim && *q != '"') { if (*q == '\\' && q + 1 < fim) q++; q++; }
      if (prof == 1 && (size_t)(q - a) == kl && !strncmp(a, chave, kl)) {
        const char *v = q + 1;
        while (v < fim && isspace((unsigned char)*v)) v++;
        if (v < fim && *v == ':') {
          for (v++; v < fim && isspace((unsigned char)*v); v++) ;
          return v < fim ? v : NULL;
        }
      }
      p = q;
    } else if (*p == '{' || *p == '[') prof++;
    else if (*p == '}' || *p == ']') prof--;
  }
  return NULL;
}

static void strings(const char *v, void (*cb)(const char *, void *), void *u) {
  const char *fim, *p;
  if (!v || *v != '[' || !(fim = js_fim(v))) return;
  for (p = v + 1; p < fim; p++) {
    if (*p == '"') {
      char s[AE_PREF_TAM];
      size_t k = 0;
      for (p++; p < fim && *p != '"'; p++) {
        if (*p == '\\' && p + 1 < fim) p++;
        if (k + 1 < sizeof s) s[k++] = *p;
      }
      s[k] = 0;
      if (k) cb(s, u);
    }
  }
}

static void cbTipo(const char *s, void *u) {
  AeRecurso *r = u;
  size_t o = strlen(r->tipos), l = strlen(s), i;
  if (!o) { r->tipos[0] = '|'; o = 1; }
  if (o + l + 2 > sizeof r->tipos) return;
  for (i = 0; i < l; i++) r->tipos[o + i] = (char)tolower((unsigned char)s[i]);
  r->tipos[o + l] = '|'; r->tipos[o + l + 1] = 0;
}

static void cbPref(const char *s, void *u) {
  AeRecurso *r = u;
  if (r->nPref < AE_PREF_MAX) snprintf(r->pref[r->nPref++], AE_PREF_TAM, "%s", s);
}

static void recursoLer(const char *corpo, const char *ini, const char *fim,
                       AeRecurso *r) {
  const char *tp = ini ? raiz(ini, fim, "types") : NULL;
  const char *pf = ini ? raiz(ini, fim, "idPrefixes") : NULL;
  memset(r, 0, sizeof *r);
  r->ativo = 1;
  if (!tp) tp = raiz(corpo, NULL, "types");
  if (!pf) pf = raiz(corpo, NULL, "idPrefixes");
  strings(tp, cbTipo, r);
  strings(pf, cbPref, r);
}

void ae_decl_ler(const char *corpo, AddonEventosDecl *d) {
  const char *res, *fimR, *e;
  if (!d) return;
  memset(d, 0, sizeof *d);
  if (!corpo) return;
  res = raiz(corpo, NULL, "resources");
  if (!res || *res != '[' || !(fimR = js_fim(res))) return;
  for (e = res + 1; e < fimR; ) {
    while (e < fimR && (isspace((unsigned char)*e) || *e == ',')) e++;
    if (e >= fimR) break;
    if (*e == '{') {
      const char *fe = js_fim(e);
      char nome[24] = "";
      if (!fe) break;
      js_texto_raiz_em(e, fe, "name", nome, sizeof nome);
      if (!strcasecmp(nome, "player")) recursoLer(corpo, e, fe, &d->player);
      else if (!strcasecmp(nome, "library")) recursoLer(corpo, e, fe, &d->library);
      e = fe + 1;
    } else if (*e == '"') {
      char nome[24] = "";
      size_t k = 0;
      for (e++; e < fimR && *e != '"'; e++) {
        if (*e == '\\' && e + 1 < fimR) e++;
        if (k + 1 < sizeof nome) nome[k++] = *e;
      }
      nome[k] = 0;
      if (!strcasecmp(nome, "player")) recursoLer(corpo, NULL, NULL, &d->player);
      else if (!strcasecmp(nome, "library")) recursoLer(corpo, NULL, NULL, &d->library);
      e++;
    } else e++;
  }
}

static int aceita(const AeRecurso *r, const char *tipo, const char *id) {
  int k;
  if (!r || !r->ativo || !tipo || !tipo[0] || !id || !id[0]) return 0;
  if (r->tipos[0]) {
    char marca[40];
    snprintf(marca, sizeof marca, "|%s|", tipo);
    for (k = 0; marca[k]; k++) marca[k] = (char)tolower((unsigned char)marca[k]);
    if (!strstr(r->tipos, marca)) return 0;
  }
  if (r->nPref > 0) {
    for (k = 0; k < r->nPref; k++) {
      size_t l = strlen(r->pref[k]);
      if (l && !strncmp(id, r->pref[k], l)) return 1;
    }
    return 0;
  }
  return 1;
}

int ae_player_aceita(const AddonEventosDecl *d, const char *tipo, const char *videoId) {
  return d && aceita(&d->player, tipo, videoId);
}

int ae_library_aceita(const AddonEventosDecl *d, const char *tipo, const char *id) {
  return d && aceita(&d->library, tipo, id);
}

static int limpo(const char *s) {
  if (!s || !s[0]) return 0;
  for (; *s; s++) if ((unsigned char)*s < 0x20 || (unsigned char)*s == 0x7f) return 0;
  return 1;
}

static int pessoal(const char *id) {
  return !strncasecmp(id, "jf:", 3) || !strncasecmp(id, "em:", 3) ||
         !strncasecmp(id, "px:", 3) || !strncasecmp(id, "jellyfin:", 9) ||
         !strncasecmp(id, "emby:", 5) || !strncasecmp(id, "plex:", 5);
}

// Percent-encode one path or query value; every reserved byte is encoded.
static int segmento(char *o, size_t n, size_t *k, const char *s) {
  static const char HEX[] = "0123456789ABCDEF";
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || strchr("-._~", c)) {
      if (*k + 1 >= n) return 0;
      o[(*k)++] = (char)c;
    } else {
      if (*k + 3 >= n) return 0;
      o[(*k)++] = '%'; o[(*k)++] = HEX[c >> 4]; o[(*k)++] = HEX[c & 15];
    }
  }
  return 1;
}

static int app(char *o, size_t n, size_t *k, const char *s) {
  size_t l = strlen(s);
  if (*k + l >= n) return 0;
  memcpy(o + *k, s, l);
  *k += l;
  o[*k] = 0;
  return 1;
}

static int montarPlayer(char *out, size_t n, const char *base, const char *tipo,
                        const char *id, const char *acao, long long posMs,
                        long long durMs) {
  char caminho[NV_ADDON_PEDIDO_MAX];
  char cauda[160];
  size_t k = 0;
  int w;
  if (!base || !base[0] || !limpo(tipo) || !limpo(id) || !limpo(acao)) return 0;
  if (posMs < 0) posMs = 0;
  if (durMs < 0) durMs = 0;
  caminho[0] = 0;
  if (!app(caminho, sizeof caminho, &k, "/player/") ||
      !segmento(caminho, sizeof caminho, &k, tipo) ||
      !app(caminho, sizeof caminho, &k, "/") ||
      !segmento(caminho, sizeof caminho, &k, id) ||
      !app(caminho, sizeof caminho, &k, "/")) return 0;
  w = snprintf(cauda, sizeof cauda, "action=%s&currentTime=%lld&duration=%lld.json",
               acao, posMs, durMs);
  if (w < 0 || (size_t)w >= sizeof cauda) return 0;
  if (!app(caminho, sizeof caminho, &k, cauda)) return 0;
  w = nv_addon_url(out, n, base, "%s", caminho);
  return w > 0 && out && out[0];
}

static int montarLibrary(char *out, size_t n, const char *base, const char *tipo,
                         const char *id, const char *acao, const char *videoIds) {
  char caminho[NV_ADDON_PEDIDO_MAX];
  size_t k = 0;
  int w;
  if (!base || !base[0] || !limpo(tipo) || !limpo(id) || !limpo(acao)) return 0;
  caminho[0] = 0;
  if (!app(caminho, sizeof caminho, &k, "/library/") ||
      !segmento(caminho, sizeof caminho, &k, tipo) ||
      !app(caminho, sizeof caminho, &k, "/") ||
      !segmento(caminho, sizeof caminho, &k, id) ||
      !app(caminho, sizeof caminho, &k, "/action=") ||
      !app(caminho, sizeof caminho, &k, acao)) return 0;
  if (videoIds && videoIds[0]) {
    if (!app(caminho, sizeof caminho, &k, "&videoId=") ||
        !segmento(caminho, sizeof caminho, &k, videoIds)) return 0;
  }
  if (!app(caminho, sizeof caminho, &k, ".json")) return 0;
  w = nv_addon_url(out, n, base, "%s", caminho);
  return w > 0 && out && out[0];
}

typedef struct {
  char nome[64];
  char recurso[12];
  char acao[24];
  char url[NV_ADDON_PEDIDO_MAX];
} AeItem;

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t acorda = PTHREAD_COND_INITIALIZER;
static struct { AeItem it[AE_FILA_MAX]; int ini, n; } fila;
static int iniciado;

static void enviar(const AeItem *it) {
  RedePedido p;
  RedeResposta r;
  int ok, st;
  memset(&p, 0, sizeof p);
  memset(&r, 0, sizeof r);
  p.metodo = "GET";
  p.url = it->url;
  p.prazo_ms = 10000;
  p.seguir = 1;
  p.max_bytes = 65536;
  ok = rede_pedir(&p, &r);
  st = r.status;
  if (ok && r.erro == REDE_OK && st >= 200 && st < 300)
    printf("[tracking] %s: %s %s ok\n", it->nome, it->recurso, it->acao);
  else
    printf("[tracking] %s: %s %s failed (status %d, erro %d)\n",
           it->nome, it->recurso, it->acao, st, (int)r.erro);
  fflush(stdout);
  rede_resposta_limpar(&r);
}

static void *fio(void *u) {
  (void)u;
  for (;;) {
    AeItem it;
    pthread_mutex_lock(&trava);
    while (!fila.n) pthread_cond_wait(&acorda, &trava);
    it = fila.it[fila.ini];
    fila.ini = (fila.ini + 1) % AE_FILA_MAX;
    fila.n--;
    pthread_mutex_unlock(&trava);
    enviar(&it);
  }
  return NULL;
}

static void enfileirar(const char *nome, const char *recurso, const char *acao,
                       const char *url) {
  AeItem it;
  pthread_t t;
  if (!url || !url[0]) return;
  memset(&it, 0, sizeof it);
  snprintf(it.nome, sizeof it.nome, "%s", nome && nome[0] ? nome : "Addon");
  snprintf(it.recurso, sizeof it.recurso, "%s", recurso);
  snprintf(it.acao, sizeof it.acao, "%s", acao);
  snprintf(it.url, sizeof it.url, "%s", url);
  pthread_mutex_lock(&trava);
  if (!iniciado) {
    iniciado = 1;
    if (pthread_create(&t, NULL, fio, NULL) == 0) pthread_detach(t);
  }
  if (fila.n >= AE_FILA_MAX) {
    fila.ini = (fila.ini + 1) % AE_FILA_MAX;
    fila.n--;
  }
  fila.it[(fila.ini + fila.n) % AE_FILA_MAX] = it;
  fila.n++;
  pthread_cond_signal(&acorda);
  pthread_mutex_unlock(&trava);
}

void ae_iniciar(void) {}

static int acaoPlayerOk(const char *a) {
  return a && (!strcmp(a, "start") || !strcmp(a, "pause") || !strcmp(a, "stop"));
}
static int acaoLibraryOk(const char *a) {
  return a && (!strcmp(a, "libraryAdd") || !strcmp(a, "libraryRemove") ||
               !strcmp(a, "watched") || !strcmp(a, "unwatched"));
}

void ae_player_evento(const char *tipo, const char *id, const char *acao,
                      long long posMs, long long durMs) {
  int i, n;
  if (!limpo(tipo) || !limpo(id) || !acaoPlayerOk(acao) || pessoal(id)) return;
  if (perfis_ativo() != perfis_ativo_addons()) return;
  addons_lista_travar();
  n = addons_n();
  addons_lista_destravar();
  for (i = 0; i < n; i++) {
    AddonEventosDecl decl;
    char base[NV_ADDON_URL_MAX], nome[64], url[NV_ADDON_PEDIDO_MAX];
    int tem;
    addons_lista_travar();
    tem = addons_tracking(i, &decl);
    if (tem) {
      const char *b = addons_base(i), *nm = addons_nome(i);
      snprintf(base, sizeof base, "%s", b ? b : "");
      snprintf(nome, sizeof nome, "%s", nm ? nm : "Addon");
    }
    addons_lista_destravar();
    if (!tem || !base[0] || !ae_player_aceita(&decl, tipo, id)) continue;
    if (!montarPlayer(url, sizeof url, base, tipo, id, acao, posMs, durMs)) continue;
    enfileirar(nome, "player", acao, url);
  }
}

void ae_library_evento(const char *tipo, const char *id, const char *acao,
                       const char *videoIds) {
  int i, n;
  if (!limpo(tipo) || !limpo(id) || !acaoLibraryOk(acao) || pessoal(id)) return;
  if (videoIds && !limpo(videoIds)) return;
  if (perfis_ativo() != perfis_ativo_addons()) return;
  addons_lista_travar();
  n = addons_n();
  addons_lista_destravar();
  for (i = 0; i < n; i++) {
    AddonEventosDecl decl;
    char base[NV_ADDON_URL_MAX], nome[64], url[NV_ADDON_PEDIDO_MAX];
    int tem;
    addons_lista_travar();
    tem = addons_tracking(i, &decl);
    if (tem) {
      const char *b = addons_base(i), *nm = addons_nome(i);
      snprintf(base, sizeof base, "%s", b ? b : "");
      snprintf(nome, sizeof nome, "%s", nm ? nm : "Addon");
    }
    addons_lista_destravar();
    if (!tem || !base[0] || !ae_library_aceita(&decl, tipo, id)) continue;
    if (!montarLibrary(url, sizeof url, base, tipo, id, acao, videoIds)) continue;
    enfileirar(nome, "library", acao, url);
  }
}

void ae_library_episodios(const char *tipo, const char *id, const char *acao,
                          const char *const *videos, int n) {
  int i;
  if (!videos || n < 1) return;
  for (i = 0; i < n; i += AE_LOTE_MAX) {
    char lista[AE_LOTE_MAX * 128];
    size_t k = 0;
    int j, fim = i + AE_LOTE_MAX < n ? i + AE_LOTE_MAX : n;
    lista[0] = 0;
    for (j = i; j < fim; j++) {
      const char *v = videos[j];
      size_t l;
      if (!v || !v[0]) continue;
      l = strlen(v);
      if (k && k + 1 < sizeof lista) lista[k++] = ',';
      if (k + l >= sizeof lista) { lista[k] = 0; break; }
      memcpy(lista + k, v, l);
      k += l;
      lista[k] = 0;
    }
    if (lista[0]) ae_library_evento(tipo, id, acao, lista);
  }
}
