#include "refract.h"
#include "ajustes.h"
#include "dados.h"
#include "js.h"
#include "rede.h"
#include "vistoep.h"
#include "progresso.h"
#include "reacao.h"
#include "salvos.h"
#include "catalogo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <ctype.h>

extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

#define RF_API "https://getrefract.app"
#define RF_KEY_MAX 240
#define RF_INTERVALO_S 120
#define RF_ID_MAX 128

static char chave[RF_KEY_MAX];
static char erro[160];
static int carregado, ocupado, jaFezFull;
static unsigned long geracao = 1;
static time_t ultimoInicio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static volatile int importando;

typedef struct { char key[RF_KEY_MAX]; unsigned long ger; } RefJob;

int refract_importando(void) { return __atomic_load_n(&importando, __ATOMIC_ACQUIRE); }

static int chaveOk(const char *s) {
  if (!s || strncmp(s, "rfk_", 4) || strlen(s) < 12 || strlen(s) >= RF_KEY_MAX) return 0;
  for (; *s; s++) if ((unsigned char)*s <= 32 || (unsigned char)*s >= 127) return 0;
  return 1;
}

int refract_ativo(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = chave[0] != 0;
  pthread_mutex_unlock(&trava);
  return v;
}

const char *refract_mascarada(void) {
  static char m[32];
  size_t n;
  pthread_mutex_lock(&trava);
  n = strlen(chave);
  if (!n) snprintf(m, sizeof m, "Not set");
  else snprintf(m, sizeof m, "connected ...%.4s", n > 4 ? chave + n - 4 : "");
  pthread_mutex_unlock(&trava);
  return m;
}

const char *refract_erro(void) {
  static char e[160];
  pthread_mutex_lock(&trava);
  snprintf(e, sizeof e, "%s", erro);
  pthread_mutex_unlock(&trava);
  return e;
}

// Depth-1 field in JSON object [ini,fim). Returns raw value bounds.
static int campo(const char *ini, const char *fim, const char *ch, const char **vi, const char **vf) {
  const char *p = ini;
  size_t n = strlen(ch);
  int prof = 0;
  if (!p) return 0;
  if (!fim) fim = p + strlen(p);
  while (p < fim && *p != '{') p++;
  for (; p < fim && *p; p++) {
    if (*p == '"') {
      const char *a = p + 1, *q = a;
      while (q < fim && *q && *q != '"') q += (*q == '\\' && q[1]) ? 2 : 1;
      if (prof == 1 && (size_t)(q - a) == n && !strncmp(a, ch, n)) {
        const char *v = q + 1;
        while (v < fim && (unsigned char)*v <= ' ') v++;
        if (v < fim && *v == ':') {
          for (v++; v < fim && (unsigned char)*v <= ' '; v++) ;
          *vi = v;
          if (*v == '{' || *v == '[') *vf = js_fim(v);
          else if (*v == '"') {
            const char *r = v + 1;
            while (r < fim && *r && *r != '"') r += (*r == '\\' && r[1]) ? 2 : 1;
            *vf = r < fim ? r + 1 : fim;
          } else {
            const char *r = v;
            while (r < fim && *r != ',' && *r != '}' && *r != ']') r++;
            *vf = r;
          }
          return *vf > *vi;
        }
      }
      if (q >= fim || !*q) break;
      p = q;
      continue;
    }
    if (*p == '{' || *p == '[') prof++;
    else if ((*p == '}' || *p == ']') && --prof == 0) break;
  }
  return 0;
}

static int texto(const char *ini, const char *fim, const char *ch, char *dst, size_t n) {
  const char *a, *b;
  if (!campo(ini, fim, ch, &a, &b) || *a != '"') return 0;
  return js_cadeia(a, dst, n);
}

static long long numero(const char *ini, const char *fim, const char *ch, long long def) {
  const char *a, *b;
  if (!campo(ini, fim, ch, &a, &b)) return def;
  return strtoll(a, NULL, 10);
}

static double numeroD(const char *ini, const char *fim, const char *ch, double def) {
  const char *a, *b;
  if (!campo(ini, fim, ch, &a, &b)) return def;
  return strtod(a, NULL);
}

static const char *obj(const char *ini, const char *fim, const char *ch, const char **of) {
  const char *a, *b;
  if (!campo(ini, fim, ch, &a, &b) || *a != '{') return NULL;
  *of = b;
  return a;
}

static char *rf_req(const char *key, const char *metodo, const char *caminho,
                    const char *corpo, const char *idem, int *st) {
  char url[1024], cabAuth[RF_KEY_MAX + 32], cabIdem[160];
  const char *h[6];
  int nh = 0, ok;
  RedePedido p;
  RedeResposta r;
  char *out = NULL;
  if (st) *st = 0;
  if (!key || !key[0]) return NULL;
  if (caminho[0] == '/') snprintf(url, sizeof url, "%s%s", RF_API, caminho);
  else snprintf(url, sizeof url, "%s", caminho);
  snprintf(cabAuth, sizeof cabAuth, "Authorization: Bearer %s", key);
  h[nh++] = "Accept: application/json";
  h[nh++] = cabAuth;
  if (corpo) h[nh++] = "Content-Type: application/json";
  if (idem && idem[0]) { snprintf(cabIdem, sizeof cabIdem, "Idempotency-Key: %s", idem); h[nh++] = cabIdem; }
  h[nh] = NULL;
  memset(&p, 0, sizeof p);
  memset(&r, 0, sizeof r);
  p.metodo = metodo;
  p.url = url;
  p.cabecalhos = h;
  p.corpo = corpo;
  p.n_corpo = corpo ? strlen(corpo) : 0;
  p.prazo_ms = 25000;
  p.seguir = 1;
  p.max_bytes = 8u * 1024u * 1024u;
  ok = rede_pedir(&p, &r);
  if (st) *st = (ok && r.erro == REDE_OK) ? r.status : 0;
  if (ok && r.erro == REDE_OK && r.corpo && r.n_corpo) {
    out = (char *)malloc(r.n_corpo + 1);
    if (out) { memcpy(out, r.corpo, r.n_corpo); out[r.n_corpo] = 0; }
  }
  rede_resposta_limpar(&r);
  return out;
}

static char *rf_get(const char *key, const char *caminho, int *st) {
  return rf_req(key, "GET", caminho, NULL, NULL, st);
}

static char *rf_send(const char *key, const char *metodo, const char *caminho,
                     const char *corpo, const char *idem, int *st) {
  return rf_req(key, metodo, caminho, corpo, idem, st);
}

char *refract_baixar_json(const char *caminho, int *st) {
  char k[RF_KEY_MAX];
  pthread_mutex_lock(&trava);
  snprintf(k, sizeof k, "%s", chave);
  pthread_mutex_unlock(&trava);
  return rf_get(k, caminho, st);
}

char *refract_enviar_json(const char *metodo, const char *caminho, const char *corpo,
                          const char *idem, int *st) {
  char k[RF_KEY_MAX];
  pthread_mutex_lock(&trava);
  snprintf(k, sizeof k, "%s", chave);
  pthread_mutex_unlock(&trava);
  return rf_send(k, metodo, caminho, corpo, idem, st);
}

// ---- Refract id cache (IMDb -> ids.refract) --------------------------------
typedef struct { char imdb[32], tipo[8], id[RF_ID_MAX]; } RfId;
static RfId idsCache[512];
static int nIds;
static pthread_mutex_t idTrava = PTHREAD_MUTEX_INITIALIZER;

static int cache_id(const char *imdb, const char *tipo, char *out, size_t n) {
  int i, achou = 0;
  pthread_mutex_lock(&idTrava);
  for (i = 0; i < nIds; i++)
    if (!strcmp(idsCache[i].imdb, imdb) && !strcmp(idsCache[i].tipo, tipo)) {
      snprintf(out, n, "%s", idsCache[i].id); achou = 1; break;
    }
  pthread_mutex_unlock(&idTrava);
  return achou;
}

static void guardar_id(const char *imdb, const char *tipo, const char *id) {
  pthread_mutex_lock(&idTrava);
  if (nIds < (int)(sizeof idsCache / sizeof idsCache[0])) {
    RfId *r = &idsCache[nIds++];
    snprintf(r->imdb, sizeof r->imdb, "%s", imdb);
    snprintf(r->tipo, sizeof r->tipo, "%s", tipo);
    snprintf(r->id, sizeof r->id, "%s", id);
  }
  pthread_mutex_unlock(&idTrava);
}

static int resolver_id(const char *key, const char *imdb, const char *tipo,
                       char *out, size_t n) {
  char url[256], *c;
  const char *root, *fim, *p, *io, *ifim;
  int st = 0;
  if (!imdb || strncmp(imdb, "tt", 2) || !tipo || !tipo[0]) return 0;
  if (cache_id(imdb, tipo, out, n)) return 1;
  snprintf(url, sizeof url, "/v1/search/imdb/%s?type=%s", imdb, tipo);
  c = rf_get(key, url, &st);
  if (!c) return 0;
  root = c; while (*root && *root != '{') root++;
  fim = js_fim(root);
  p = js_array(root, fim, "data");
  if (p) {
    const char *pf = js_fim(p);
    if ((io = obj(p, pf, "ids", &ifim)) && texto(io, ifim, "refract", out, n) && out[0]) {
      guardar_id(imdb, tipo, out);
      free(c);
      return 1;
    }
  }
  free(c);
  return 0;
}

// ---- Refract watchlist -> Nuvio Saved --------------------------------------
typedef struct { char imdb[32], tipo[8], titulo[160], meta[96]; } RfSalvo;
#define RF_SALVOS_MAX 1000
static RfSalvo rfSalvos[RF_SALVOS_MAX];
static int nRfSalvos;

static void rf_salvos_gravar(void) {
  char *buf = (char *)malloc((size_t)nRfSalvos * 320 + 64);
  size_t k = 0;
  int i;
  if (!buf) return;
  for (i = 0; i < nRfSalvos; i++)
    k += (size_t)snprintf(buf + k, (size_t)nRfSalvos * 320 + 64 - k, "%s\t%s\t%s\t%s\n",
                          rfSalvos[i].imdb, rfSalvos[i].tipo, rfSalvos[i].titulo, rfSalvos[i].meta);
  dados_gravar("refract-saved.txt", buf);
  free(buf);
}

static void rf_salvos_ler(void) {
  char *b = dados_ler("refract-saved.txt");
  char *linha, *fim;
  nRfSalvos = 0;
  if (!b) return;
  for (linha = b; *linha && nRfSalvos < RF_SALVOS_MAX; linha = fim) {
    char *c[4]; int q = 0; char *s;
    fim = strchr(linha, '\n');
    if (fim) *fim++ = 0; else fim = linha + strlen(linha);
    if (!linha[0]) continue;
    c[q++] = linha;
    for (s = linha; *s && q < 4; s++) if (*s == '\t') { *s = 0; c[q++] = s + 1; }
    if (q < 4 || !c[0][0]) continue;
    { RfSalvo *r = &rfSalvos[nRfSalvos++];
      snprintf(r->imdb, sizeof r->imdb, "%s", c[0]);
      snprintf(r->tipo, sizeof r->tipo, "%s", c[1]);
      snprintf(r->titulo, sizeof r->titulo, "%s", c[2]);
      snprintf(r->meta, sizeof r->meta, "%s", c[3]); }
  }
  free(b);
}

static int rf_salvo_achado(const RfSalvo *v, int n, const char *imdb) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(v[i].imdb, imdb)) return i;
  return -1;
}

static void rf_salvo_por_item(const char *p, const char *pf, RfSalvo *r) {
  const char *io, *ifim, *ii, *iif;
  char tipo[16] = "", imdb[32] = "", titulo[160] = "";
  long long ano = 0;
  memset(r, 0, sizeof *r);
  if (!(io = obj(p, pf, "ids", &ifim))) return;
  if (!texto(io, ifim, "imdb", imdb, sizeof imdb) || strncmp(imdb, "tt", 2)) return;
  texto(p, pf, "type", tipo, sizeof tipo);
  texto(p, pf, "title", titulo, sizeof titulo);
  ano = numero(p, pf, "year", 0);
  snprintf(r->imdb, sizeof r->imdb, "%s", imdb);
  snprintf(r->tipo, sizeof r->tipo, "%s", !strcmp(tipo, "show") ? "series" : "movie");
  snprintf(r->titulo, sizeof r->titulo, "%s", titulo[0] ? titulo : imdb);
  if (ano > 1800) snprintf(r->meta, sizeof r->meta, "%lld", ano);
  (void)ii; (void)iif;
}

static void rf_salvo_aplicar(const RfSalvo *r, int salvo) {
  CatItem ci;
  memset(&ci, 0, sizeof ci);
  snprintf(ci.imdb, sizeof ci.imdb, "%s", r->imdb);
  snprintf(ci.tipo, sizeof ci.tipo, "%s", r->tipo);
  snprintf(ci.titulo, sizeof ci.titulo, "%s", r->titulo);
  snprintf(ci.meta, sizeof ci.meta, "%s", r->meta);
  salvos_definir(&ci, salvo);
}

static int rf_importar_watchlist(const char *key, int *st) {
  char url[512];
  int pag, total = 0;
  RfSalvo novos[RF_SALVOS_MAX];
  int nNovos = 0;
  RfSalvo antigos[RF_SALVOS_MAX];
  int nAntigos;
  rf_salvos_ler();
  nAntigos = nRfSalvos;
  memcpy(antigos, rfSalvos, sizeof(RfSalvo) * (size_t)nAntigos);
  snprintf(url, sizeof url, "/v1/watchlist?limit=200");
  for (pag = 0; pag < 40; pag++) {
    char *c = rf_get(key, url, st);
    const char *root, *fim, *p;
    char nxt[400] = "";
    int mais = 0;
    if (!c) return 0;
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) {
      RfSalvo r;
      rf_salvo_por_item(p, js_fim(p), &r);
      if (!r.imdb[0] || rf_salvo_achado(novos, nNovos, r.imdb) >= 0) continue;
      if (nNovos < RF_SALVOS_MAX) novos[nNovos++] = r;
      total++;
    }
    { const char *a, *b;
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      texto(root, fim, "next_cursor", nxt, sizeof nxt);
    }
    free(c);
    if (!mais || !nxt[0]) break;
    snprintf(url, sizeof url, "/v1/watchlist?limit=200&cursor=%s", nxt);
  }
  __atomic_store_n(&importando, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < nAntigos; i++)
    if (rf_salvo_achado(novos, nNovos, antigos[i].imdb) < 0) rf_salvo_aplicar(&antigos[i], 0);
  for (int i = 0; i < nNovos; i++)
    if (rf_salvo_achado(antigos, nAntigos, novos[i].imdb) < 0) rf_salvo_aplicar(&novos[i], 1);
  __atomic_store_n(&importando, 0, __ATOMIC_RELEASE);
  memcpy(rfSalvos, novos, sizeof(RfSalvo) * (size_t)nNovos);
  nRfSalvos = nNovos;
  rf_salvos_gravar();
  printf("[refract] watchlist: %d items\n", total);
  fflush(stdout);
  return 1;
}

static long long tempoDe(const char *ini, const char *fim) {
  const char *a, *b;
  char ts[64] = "";
  if (!campo(ini, fim, "watched_at", &a, &b) || *a != '{') return 0;
  if (!texto(a, b, "local", ts, sizeof ts)) return 0;
  return js_ms_iso(ts);
}

static int lerEpisodios(const char *key, int *st) {
  char url[512];
  int pag, total = 0;
  snprintf(url, sizeof url, "/v1/history/episodes?limit=200");
  for (pag = 0; pag < 200; pag++) {
    char *c = rf_get(key, url, st);
    const char *root, *fim, *p;
    char nxt[400] = "";
    int mais = 0;
    if (!c) return 0;
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) {
      const char *pf = js_fim(p), *so, *sf, *ii, *iif, *eo, *ef;
      char imdb[40] = "";
      long long season, ep, ms;
      if (!(so = obj(p, pf, "show", &sf))) continue;
      if (!(ii = obj(so, sf, "ids", &iif))) continue;
      if (!texto(ii, iif, "imdb", imdb, sizeof imdb)) continue;
      if (strncmp(imdb, "tt", 2) || !(eo = obj(p, pf, "episode", &ef))) continue;
      season = numero(eo, ef, "season", -1);
      ep = numero(eo, ef, "number", -1);
      if (season < 0 || ep < 0) continue;
      ms = tempoDe(p, pf);
      vistoep_fonte(imdb, (int)season, (int)ep, 1, ms, NULL);
      total++;
    }
    { const char *a, *b;
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      texto(root, fim, "next_cursor", nxt, sizeof nxt);
    }
    free(c);
    if (!mais || !nxt[0]) break;
    snprintf(url, sizeof url, "/v1/history/episodes?limit=200&cursor=%s", nxt);
  }
  printf("[refract] watched episodes: %d\n", total);
  fflush(stdout);
  return 1;
}

static int lerFilmes(const char *key, int *st) {
  char url[512];
  int pag, total = 0;
  snprintf(url, sizeof url, "/v1/history/movies?limit=200");
  for (pag = 0; pag < 100; pag++) {
    char *c = rf_get(key, url, st);
    const char *root, *fim, *p;
    char nxt[400] = "";
    int mais = 0;
    if (!c) return 0;
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) {
      const char *pf = js_fim(p), *mo, *mf, *ii, *iif;
      char imdb[40] = "";
      if (!(mo = obj(p, pf, "movie", &mf))) continue;
      if (!(ii = obj(mo, mf, "ids", &iif))) continue;
      if (!texto(ii, iif, "imdb", imdb, sizeof imdb)) continue;
      if (strncmp(imdb, "tt", 2)) continue;
      cat_historico_definir_id(imdb, "movie", 1);
      total++;
    }
    { const char *a, *b;
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      texto(root, fim, "next_cursor", nxt, sizeof nxt);
    }
    free(c);
    if (!mais || !nxt[0]) break;
    snprintf(url, sizeof url, "/v1/history/movies?limit=200&cursor=%s", nxt);
  }
  printf("[refract] watched movies: %d plays\n", total);
  fflush(stdout);
  return 1;
}

static int lerProgresso(const char *key, int *st) {
  char url[512];
  int pag, total = 0;
  snprintf(url, sizeof url, "/v1/progress?limit=200");
  for (pag = 0; pag < 40; pag++) {
    char *c = rf_get(key, url, st);
    const char *root, *fim, *p;
    char nxt[400] = "";
    int mais = 0;
    if (!c) return 0;
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) {
      const char *pf = js_fim(p), *wo, *wf, *ii, *iif, *eo, *ef;
      char tipo[16] = "", imdb[40] = "", ts[64] = "";
      long long se = 0, ep = 0;
      double pos, dur;
      ProgRegistro r;
      texto(p, pf, "type", tipo, sizeof tipo);
      if (!strcmp(tipo, "movie")) {
        if (!(wo = obj(p, pf, "movie", &wf))) continue;
      } else if (!strcmp(tipo, "episode")) {
        if (!(wo = obj(p, pf, "show", &wf))) continue;
        if ((eo = obj(p, pf, "episode", &ef))) {
          se = numero(eo, ef, "season", 0);
          ep = numero(eo, ef, "number", 0);
        }
      } else continue;
      if (!(ii = obj(wo, wf, "ids", &iif))) continue;
      if (!texto(ii, iif, "imdb", imdb, sizeof imdb) || strncmp(imdb, "tt", 2)) continue;
      pos = numeroD(p, pf, "position_seconds", -1);
      dur = numeroD(p, pf, "duration_seconds", -1);
      if (pos < 0 || dur <= 1) continue;
      texto(p, pf, "updated_at", ts, sizeof ts);
      memset(&r, 0, sizeof r);
      r.perfil = 0;
      prog_chave(r.chave, sizeof r.chave, imdb, (int)se, (int)ep);
      snprintf(r.contentId, sizeof r.contentId, "%s", imdb);
      snprintf(r.tipo, sizeof r.tipo, "%s", !strcmp(tipo, "movie") ? "movie" : "series");
      r.temporada = (int)se; r.episodio = (int)ep;
      r.posSeg = pos; r.durSeg = dur;
      r.lastWatchedMs = ts[0] ? js_ms_iso(ts) : 0;
      r.pendente = 0; r.tocou = -1;
      if (prog_aplicar_remoto(&r)) total++;
    }
    { const char *a, *b;
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      texto(root, fim, "next_cursor", nxt, sizeof nxt);
    }
    free(c);
    if (!mais || !nxt[0]) break;
    snprintf(url, sizeof url, "/v1/progress?limit=200&cursor=%s", nxt);
  }
  printf("[refract] progress: %d applied\n", total);
  fflush(stdout);
  return 1;
}

static int resolver_tmdb_show(const char *key, long long tmdb, char *out, size_t n) {
  char chaveId[32], url[256], *c;
  const char *root, *fim, *p, *io, *ifim;
  int st = 0;
  if (tmdb <= 0) return 0;
  snprintf(chaveId, sizeof chaveId, "tmdb:%lld", tmdb);
  if (cache_id(chaveId, "show", out, n)) return 1;
  snprintf(url, sizeof url, "/v1/search/tmdb/%lld?type=show", tmdb);
  c = rf_get(key, url, &st);
  if (!c) return 0;
  root = c; while (*root && *root != '{') root++;
  fim = js_fim(root);
  p = js_array(root, fim, "data");
  if (p) {
    const char *pf = js_fim(p);
    if ((io = obj(p, pf, "ids", &ifim)) && texto(io, ifim, "imdb", out, n) && out[0]) {
      guardar_id(chaveId, "show", out);
      free(c);
      return 1;
    }
  }
  free(c);
  return 0;
}

static int lerNotas(const char *key, int *st) {
  char url[512];
  int pag, total = 0;
  snprintf(url, sizeof url, "/v1/ratings?limit=200");
  for (pag = 0; pag < 40; pag++) {
    char *c = rf_get(key, url, st);
    const char *root, *fim, *p;
    char nxt[400] = "";
    int mais = 0;
    if (!c) return 0;
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) {
      const char *pf = js_fim(p), *wo, *wf, *io, *ifim, *eo, *ef;
      char target[16] = "", imdb[40] = "";
      long long val = numero(p, pf, "value", 0);
      if (val < 1 || val > 10) continue;
      texto(p, pf, "target", target, sizeof target);
      if (!strcmp(target, "episode")) {
        long long tmdb = 0, se = 0, ep = 0;
        if (!(eo = obj(p, pf, "episode", &ef))) continue;
        tmdb = numero(eo, ef, "show_tmdb_id", 0);
        se = numero(eo, ef, "season", 0);
        ep = numero(eo, ef, "number", 0);
        if (!resolver_tmdb_show(key, tmdb, imdb, sizeof imdb)) continue;
        snprintf(imdb + strlen(imdb), sizeof imdb - strlen(imdb), ":%lld:%lld", se, ep);
      } else {
        if (!(wo = obj(p, pf, "work", &wf))) continue;
        if (!(io = obj(wo, wf, "ids", &ifim))) continue;
        if (!texto(io, ifim, "imdb", imdb, sizeof imdb) || strncmp(imdb, "tt", 2)) continue;
      }
      reacao_nota_importar(imdb, (int)val);
      total++;
    }
    { const char *a, *b;
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      texto(root, fim, "next_cursor", nxt, sizeof nxt);
    }
    free(c);
    if (!mais || !nxt[0]) break;
    snprintf(url, sizeof url, "/v1/ratings?limit=200&cursor=%s", nxt);
  }
  printf("[refract] ratings: %d applied\n", total);
  fflush(stdout);
  return 1;
}

static int lerRewatches(const char *key, int *st) {
  char url[512];
  int pag, total = 0;
  snprintf(url, sizeof url, "/v1/history/rewatches?limit=200");
  for (pag = 0; pag < 20; pag++) {
    char *c = rf_get(key, url, st);
    const char *root, *fim, *p;
    char nxt[400] = "";
    int mais = 0;
    if (!c) return 0;
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) total++;
    { const char *a, *b;
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      texto(root, fim, "next_cursor", nxt, sizeof nxt);
    }
    free(c);
    if (!mais || !nxt[0]) break;
    snprintf(url, sizeof url, "/v1/history/rewatches?limit=200&cursor=%s", nxt);
  }
  printf("[refract] rewatches: %d\n", total);
  fflush(stdout);
  return 1;
}

static int lerStats(const char *key, int *st) {
  char *c = rf_get(key, "/v1/stats", st);
  if (!c) return 0;
  { const char *root = c; while (*root && *root != '{') root++;
    const char *fim = js_fim(root), *wo, *wf;
    long long mins = 0;
    if ((wo = obj(root, fim, "watch_time", &wf))) mins = numero(wo, wf, "total_minutes", 0);
    printf("[refract] stats: %lld minutes watched\n", mins); }
  fflush(stdout);
  free(c);
  return 1;
}

static int lerMe(const char *key, int *st) {
  char *c = rf_get(key, "/v1/me", st);
  char nome[80] = "";
  if (!c) return 0;
  { const char *root = c; while (*root && *root != '{') root++;
    texto(root, js_fim(root), "display_name", nome, sizeof nome); }
  printf("[refract] member: %s\n", nome[0] ? nome : "(no name)");
  fflush(stdout);
  free(c);
  return 1;
}

static int lerFavoritos(const char *key, int *st) {
  char url[512];
  int pag, total = 0;
  snprintf(url, sizeof url, "/v1/favorites?limit=200");
  for (pag = 0; pag < 20; pag++) {
    char *c = rf_get(key, url, st);
    const char *root, *fim, *p;
    char nxt[400] = "";
    int mais = 0;
    if (!c) return 0;
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) total++;
    { const char *a, *b;
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      texto(root, fim, "next_cursor", nxt, sizeof nxt);
    }
    free(c);
    if (!mais || !nxt[0]) break;
    snprintf(url, sizeof url, "/v1/favorites?limit=200&cursor=%s", nxt);
  }
  printf("[refract] favorites: %d\n", total);
  fflush(stdout);
  return 1;
}

static int lerUpNext(const char *key, int *st) {
  char *c = rf_get(key, "/v1/up-next?limit=50", st);
  int total = 0;
  if (!c) return 0;
  { const char *root = c; while (*root && *root != '{') root++;
    const char *fim = js_fim(root), *p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) total++; }
  printf("[refract] up next: %d shows\n", total);
  fflush(stdout);
  free(c);
  return 1;
}

static int lerCalendario(const char *key, int *st) {
  char *c = rf_get(key, "/v1/calendar?days=31", st);
  int total = 0;
  if (!c) return 0;
  { const char *root = c; while (*root && *root != '{') root++;
    const char *fim = js_fim(root), *p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) total++; }
  printf("[refract] calendar: %d episodes\n", total);
  fflush(stdout);
  free(c);
  return 1;
}

static void rf_salvo_mudar(const RfSalvo *r, int add) {
  int i;
  if (!r || !r->imdb[0]) return;
  i = rf_salvo_achado(rfSalvos, nRfSalvos, r->imdb);
  if (add) {
    if (i < 0 && nRfSalvos < RF_SALVOS_MAX) rfSalvos[nRfSalvos++] = *r;
    if (i < 0) { __atomic_store_n(&importando, 1, __ATOMIC_RELEASE); rf_salvo_aplicar(r, 1); __atomic_store_n(&importando, 0, __ATOMIC_RELEASE); }
  } else {
    if (i >= 0) {
      RfSalvo old = rfSalvos[i];
      memmove(&rfSalvos[i], &rfSalvos[i + 1], sizeof(RfSalvo) * (size_t)(nRfSalvos - i - 1));
      nRfSalvos--;
      __atomic_store_n(&importando, 1, __ATOMIC_RELEASE); rf_salvo_aplicar(&old, 0); __atomic_store_n(&importando, 0, __ATOMIC_RELEASE);
    }
  }
  rf_salvos_gravar();
}

static void aplicarMudanca(const char *key, const char *p, const char *pf) {
  char tipo[32] = "", acao[16] = "", imdb[40] = "";
  const char *a, *b, *oo, *of, *eo, *ef, *so, *sf;
  long long ms;
  if (!texto(p, pf, "type", tipo, sizeof tipo) || !texto(p, pf, "action", acao, sizeof acao)) return;
  if (!strcmp(tipo, "episode_watch")) {
    if (!(so = obj(p, pf, "show", &sf)) || !texto(so, sf, "imdb", imdb, sizeof imdb)) return;
    if (strncmp(imdb, "tt", 2) || !(eo = obj(p, pf, "episode", &ef))) return;
    { long long se = numero(eo, ef, "season", -1), ep = numero(eo, ef, "number", -1);
      if (se < 0 || ep < 0) return;
      if (!strcmp(acao, "delete")) {
        char ts[64] = "";
        if (texto(p, pf, "changed_at", ts, sizeof ts)) ms = js_ms_iso(ts); else ms = 0;
        vistoep_fonte(imdb, (int)se, (int)ep, 0, ms, NULL);
      } else {
        ms = 0;
        if ((oo = obj(p, pf, "item", &of))) ms = tempoDe(oo, of);
        if (!ms) { char ts[64] = ""; if (texto(p, pf, "changed_at", ts, sizeof ts)) ms = js_ms_iso(ts); }
        vistoep_fonte(imdb, (int)se, (int)ep, 1, ms, NULL);
      }
    }
  } else if (!strcmp(tipo, "movie_play")) {
    if (!(so = obj(p, pf, "movie", &sf)) || !texto(so, sf, "imdb", imdb, sizeof imdb)) return;
    if (strncmp(imdb, "tt", 2)) return;
    if (!strcmp(acao, "delete")) cat_historico_definir_id(imdb, "movie", 0);
    else cat_historico_definir_id(imdb, "movie", 1);
  } else if (!strcmp(tipo, "library_item")) {
    RfSalvo r;
    memset(&r, 0, sizeof r);
    if (!strcmp(acao, "delete")) {
      if ((so = obj(p, pf, "ids", &sf)) && texto(so, sf, "imdb", imdb, sizeof imdb)) {
        int i = rf_salvo_achado(rfSalvos, nRfSalvos, imdb);
        if (i >= 0) rf_salvo_mudar(&rfSalvos[i], 0);
      }
    } else if ((oo = obj(p, pf, "item", &of))) {
      char status[24] = "";
      rf_salvo_por_item(oo, of, &r);
      texto(oo, of, "status", status, sizeof status);
      if (r.imdb[0]) rf_salvo_mudar(&r, !strcmp(status, "planned"));
    }
  } else if (!strcmp(tipo, "rating")) {
    char target[16] = "";
    long long val = numero(p, pf, "value", 0);
    if (val < 1 || val > 10) return;
    texto(p, pf, "target", target, sizeof target);
    if (!strcmp(target, "episode")) {
      long long tmdb = 0, se = 0, ep = 0;
      if (!(eo = obj(p, pf, "episode", &ef))) return;
      tmdb = numero(eo, ef, "show_tmdb_id", 0);
      se = numero(eo, ef, "season", 0);
      ep = numero(eo, ef, "number", 0);
      if (!resolver_tmdb_show(key, tmdb, imdb, sizeof imdb)) return;
      snprintf(imdb + strlen(imdb), sizeof imdb - strlen(imdb), ":%lld:%lld", se, ep);
    } else {
      if (!(so = obj(p, pf, "ids", &sf)) || !texto(so, sf, "imdb", imdb, sizeof imdb)) return;
      if (strncmp(imdb, "tt", 2)) return;
    }
    if (!strcmp(acao, "delete")) reacao_nota_importar(imdb, 0);
    else reacao_nota_importar(imdb, (int)val);
  }
  (void)a; (void)b;
}

static int pegarHead(const char *key, char *out, size_t n, int *st) {
  char *c = rf_get(key, "/v1/changes/head", st);
  const char *root, *fim;
  if (!c) return 0;
  root = c; while (*root && *root != '{') root++;
  fim = js_fim(root);
  { int ok = texto(root, fim, "cursor", out, n); free(c); return ok; }
}

static void fioSync(void *u) {
  RefJob *j = (RefJob *)u;
  char cur[400] = "", *cf;
  int st = 0, ok = 1, full = 0, pag;
  pthread_mutex_lock(&trava);
  full = !jaFezFull;
  pthread_mutex_unlock(&trava);
  cf = dados_ler("refract-cursor.txt");
  if (cf) {
    size_t n = strlen(cf);
    while (n && (cf[n-1] == '\n' || cf[n-1] == '\r' || cf[n-1] == ' ')) cf[--n] = 0;
    snprintf(cur, sizeof cur, "%.399s", cf);
    free(cf);
  }
  __atomic_store_n(&importando, 1, __ATOMIC_RELEASE);
  if (full || !cur[0]) {
    int req = 1;
    if (!pegarHead(j->key, cur, sizeof cur, &st)) { ok = 0; goto fim; }
    if (!lerEpisodios(j->key, &st)) req = 0;
    if (!lerFilmes(j->key, &st)) req = 0;
    lerMe(j->key, &st);
    lerProgresso(j->key, &st);
    lerNotas(j->key, &st);
    lerRewatches(j->key, &st);
    lerStats(j->key, &st);
    lerUpNext(j->key, &st);
    lerCalendario(j->key, &st);
    lerFavoritos(j->key, &st);
    rf_importar_watchlist(j->key, &st);
    if (!req) { ok = 0; goto fim; }
    dados_gravar("refract-cursor.txt", cur);
    pthread_mutex_lock(&trava);
    if (j->ger == geracao) jaFezFull = 1;
    pthread_mutex_unlock(&trava);
  }
  for (pag = 0; pag < 40 && ok; pag++) {
    char url[768], *c = NULL;
    const char *root, *fim, *p;
    char nxt[400] = "";
    int mais = 0;
    snprintf(url, sizeof url, "/v1/changes?cursor=%s&limit=500", cur);
    c = rf_get(j->key, url, &st);
    if (!c) { ok = 0; break; }
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) aplicarMudanca(j->key, p, js_fim(p));
    { const char *a, *b;
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      texto(root, fim, "next_cursor", nxt, sizeof nxt);
    }
    free(c);
    if (nxt[0] && strcmp(nxt, cur)) {
      snprintf(cur, sizeof cur, "%s", nxt);
      dados_gravar("refract-cursor.txt", cur);
    }
    if (!mais) break;
  }
fim:
  __atomic_store_n(&importando, 0, __ATOMIC_RELEASE);
  if (st == 401 || st == 403) ok = 0;
  pthread_mutex_lock(&trava);
  if (j->ger == geracao) {
    if (ok) erro[0] = 0;
    else if (st) snprintf(erro, sizeof erro, "HTTP %d", st);
    else snprintf(erro, sizeof erro, "network error");
  }
  ocupado = 0;
  pthread_mutex_unlock(&trava);
  free(j);
  if (!ok) { printf("[refract] sync failed: %s\n", st ? "HTTP error" : "network"); fflush(stdout); }
  else { printf("[refract] sync ok\n"); fflush(stdout); }
}

static void iniciarSync(void) {
  RefJob *j;
  pthread_t th;
  pthread_mutex_lock(&trava);
  if (!chave[0] || ocupado) { pthread_mutex_unlock(&trava); return; }
  ocupado = 1;
  j = (RefJob *)calloc(1, sizeof *j);
  if (!j) { ocupado = 0; pthread_mutex_unlock(&trava); return; }
  snprintf(j->key, sizeof j->key, "%s", chave);
  j->ger = geracao;
  ultimoInicio = time(NULL);
  pthread_mutex_unlock(&trava);
  if (pthread_create(&th, NULL, (void *(*)(void *))fioSync, j) == 0) pthread_detach(th);
  else { pthread_mutex_lock(&trava); ocupado = 0; pthread_mutex_unlock(&trava); free(j); }
}

void refract_passo(unsigned agoraMs) {
  (void)agoraMs;
  if (!carregado) {
    char *t = dados_ler("refract.txt");
    pthread_mutex_lock(&trava);
    carregado = 1;
    chave[0] = 0;
    if (t) {
      size_t n = strlen(t);
      while (n && ((unsigned char)t[n-1] <= 32)) t[--n] = 0;
      if (chaveOk(t)) snprintf(chave, sizeof chave, "%s", t);
    }
    pthread_mutex_unlock(&trava);
    free(t);
  }
  if (!refract_ativo()) return;
  if (!ocupado && time(NULL) - ultimoInicio >= RF_INTERVALO_S) iniciarSync();
}

void refract_definir_chave(const char *txt) {
  char buf[RF_KEY_MAX];
  size_t n = 0;
  if (txt) while (*txt && (unsigned char)*txt <= 32) txt++;
  if (txt) while (txt[n] && n + 1 < sizeof buf) { buf[n] = txt[n]; n++; }
  buf[n] = 0;
  while (n && (unsigned char)buf[n-1] <= 32) buf[--n] = 0;
  if (!buf[0]) {
    dados_apagar("refract.txt");
    dados_apagar("refract-cursor.txt");
    pthread_mutex_lock(&trava);
    chave[0] = 0; erro[0] = 0; carregado = 1; jaFezFull = 0; ++geracao; ultimoInicio = 0;
    pthread_mutex_unlock(&trava);
    return;
  }
  if (!chaveOk(buf)) {
    pthread_mutex_lock(&trava);
    snprintf(erro, sizeof erro, "Key must start with rfk_");
    pthread_mutex_unlock(&trava);
    return;
  }
  dados_gravar("refract.txt", buf);
  dados_apagar("refract-cursor.txt");
  pthread_mutex_lock(&trava);
  snprintf(chave, sizeof chave, "%s", buf);
  erro[0] = 0; carregado = 1; jaFezFull = 0; ++geracao; ultimoInicio = 0;
  pthread_mutex_unlock(&trava);
  iniciarSync();
}

void refract_esquecer(void) {
  dados_apagar("refract.txt");
  dados_apagar("refract-cursor.txt");
  pthread_mutex_lock(&trava);
  chave[0] = 0; erro[0] = 0; carregado = 1; jaFezFull = 0; ++geracao; ultimoInicio = 0;
  pthread_mutex_unlock(&trava);
}

// ---- write-back hooks ------------------------------------------------------
static void rf_copiar_chave(char *dst, size_t n) {
  pthread_mutex_lock(&trava);
  snprintf(dst, n, "%s", chave);
  pthread_mutex_unlock(&trava);
}

static void rf_idem(char *dst, size_t n) {
  static unsigned long seq;
  unsigned long s = __atomic_add_fetch(&seq, 1, __ATOMIC_RELAXED);
  snprintf(dst, n, "nuvio-%lld-%lu", (long long)time(NULL), s);
}

static void rf_sem_ep(const char *imdb, char *dst, size_t n) {
  const char *p = imdb ? strchr(imdb, ':') : NULL;
  if (p && isdigit((unsigned char)p[1])) {
    const char *q = strchr(p + 1, ':');
    if (q && isdigit((unsigned char)q[1])) {
      size_t k = (size_t)(p - imdb);
      if (k >= n) k = n - 1;
      memcpy(dst, imdb, k); dst[k] = 0; return;
    }
  }
  snprintf(dst, n, "%s", imdb ? imdb : "");
}

static int rf_ok(int st) { return st >= 200 && st < 300; }

int refract_empurrar_episodios(const char *imdb, const VistoPar *pares, int n, int visto) {
  char key[RF_KEY_MAX], rid[RF_ID_MAX], base[40], path[256], idem[96];
  int i, ok = 1;
  if (!refract_ativo() || refract_importando() || !imdb || !pares || n < 1) return 0;
  rf_copiar_chave(key, sizeof key);
  rf_sem_ep(imdb, base, sizeof base);
  if (!resolver_id(key, base, "show", rid, sizeof rid)) return 0;
  for (i = 0; i < n; i++) {
    int st = 0;
    char *r;
    snprintf(path, sizeof path, "/v1/history/episodes/%s/%d/%d", rid,
             (int)pares[i].temporada, (int)pares[i].episodio);
    rf_idem(idem, sizeof idem);
    r = rf_send(key, visto ? "PUT" : "DELETE", path, visto ? "{}" : NULL, idem, &st);
    free(r);
    if (!rf_ok(st)) ok = 0;
  }
  return ok;
}

int refract_empurrar_titulo(const char *imdb, const char *tipo, int visto) {
  char key[RF_KEY_MAX], rid[RF_ID_MAX], base[40], path[256], idem[96], body[256];
  int st = 0, ok = 1;
  char *r;
  if (!refract_ativo() || refract_importando() || !imdb || !imdb[0]) return 0;
  rf_copiar_chave(key, sizeof key);
  rf_sem_ep(imdb, base, sizeof base);
  if (tipo && (!strcmp(tipo, "series") || !strcmp(tipo, "show"))) {
    if (visto) {
      printf("[refract] whole-series mark is not sent; mark episodes instead\n");
      fflush(stdout);
      return 1;
    }
    if (!resolver_id(key, base, "show", rid, sizeof rid)) return 0;
    for (int pag = 0; pag < 200; pag++) {
      char url[512], nxt[400] = "";
      snprintf(url, sizeof url, "/v1/history/episodes?limit=200");
      if (pag > 0) snprintf(url, sizeof url, "/v1/history/episodes?limit=200&cursor=%s", nxt);
      r = rf_get(key, url, &st);
      if (!r) return 0;
      { const char *root = r; while (*root && *root != '{') root++;
        const char *fim = js_fim(root), *p = js_array(root, fim, "data");
        int mais = 0;
        for (; p; p = js_prox(js_fim(p))) {
          const char *pf = js_fim(p), *so, *sf, *ii, *iif, *eo, *ef;
          char showImdb[40] = "";
          long long se, ep;
          if (!(so = obj(p, pf, "show", &sf)) || !(ii = obj(so, sf, "ids", &iif))) continue;
          if (!texto(ii, iif, "imdb", showImdb, sizeof showImdb) || strcmp(showImdb, base)) continue;
          if (!(eo = obj(p, pf, "episode", &ef))) continue;
          se = numero(eo, ef, "season", -1); ep = numero(eo, ef, "number", -1);
          if (se < 0 || ep < 0) continue;
          snprintf(path, sizeof path, "/v1/history/episodes/%s/%lld/%lld", rid, se, ep);
          { char *d = rf_send(key, "DELETE", path, NULL, NULL, &st); free(d); }
        }
        { const char *a, *b; if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
          texto(root, fim, "next_cursor", nxt, sizeof nxt); }
        free(r);
        if (!mais || !nxt[0]) break;
      }
    }
    return 1;
  }
  if (!resolver_id(key, base, "movie", rid, sizeof rid)) return 0;
  if (visto) {
    snprintf(body, sizeof body, "{\"movie_id\":\"%s\"}", rid);
    rf_idem(idem, sizeof idem);
    r = rf_send(key, "POST", "/v1/history/movies", body, idem, &st);
    free(r);
    return rf_ok(st);
  }
  for (int pag = 0; pag < 60; pag++) {
    char url[512], nxt[400] = "";
    snprintf(url, sizeof url, "/v1/history/movies?limit=200");
    if (pag > 0) snprintf(url, sizeof url, "/v1/history/movies?limit=200&cursor=%s", nxt);
    r = rf_get(key, url, &st);
    if (!r) return 0;
    { const char *root = r; while (*root && *root != '{') root++;
      const char *fim = js_fim(root), *p = js_array(root, fim, "data");
      int mais = 0;
      for (; p; p = js_prox(js_fim(p))) {
        const char *pf = js_fim(p), *mo, *mf, *ii, *iif;
        char playId[96] = "", movieImdb[40] = "";
        if (!(mo = obj(p, pf, "movie", &mf)) || !(ii = obj(mo, mf, "ids", &iif))) continue;
        if (!texto(ii, iif, "imdb", movieImdb, sizeof movieImdb) || strcmp(movieImdb, base)) continue;
        if (!texto(p, pf, "id", playId, sizeof playId)) continue;
        snprintf(path, sizeof path, "/v1/history/movies/%s", playId);
        { char *d = rf_send(key, "DELETE", path, NULL, NULL, &st); free(d); }
        ok = 1;
      }
      { const char *a, *b; if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
        texto(root, fim, "next_cursor", nxt, sizeof nxt); }
      free(r);
      if (!mais || !nxt[0]) break;
    }
  }
  return ok;
}

static int progresso_enviar_agora(const char *imdb, int temporada, int episodio,
                                  double posSeg, double durSeg) {
  char key[RF_KEY_MAX], rid[RF_ID_MAX], base[40], path[256], body[256];
  int st = 0, ok;
  char *r;
  if (!refract_ativo() || refract_importando() || !imdb || !imdb[0]) return 0;
  if (durSeg <= 1 || posSeg < 0) return 0;
  rf_copiar_chave(key, sizeof key);
  rf_sem_ep(imdb, base, sizeof base);
  if (temporada > 0 && episodio > 0) {
    if (!resolver_id(key, base, "show", rid, sizeof rid)) return 0;
    snprintf(path, sizeof path, "/v1/progress/episodes/%s/%d/%d", rid, temporada, episodio);
  } else {
    if (!resolver_id(key, base, "movie", rid, sizeof rid)) return 0;
    snprintf(path, sizeof path, "/v1/progress/movies/%s", rid);
  }
  if (posSeg <= 0.5 || posSeg >= durSeg * 0.9) {
    r = rf_send(key, "DELETE", path, NULL, NULL, &st);
    free(r);
    return rf_ok(st) || st == 404;
  }
  snprintf(body, sizeof body,
           "{\"position_seconds\":%.0f,\"duration_seconds\":%.0f,\"state\":\"stopped\"}",
           posSeg, durSeg);
  r = rf_send(key, "PUT", path, body, NULL, &st);
  free(r);
  ok = rf_ok(st);
  return ok;
}

// Progress saves run every 30 s during playback. Send them from a worker so the
// draw loop never waits on the network (a slow reply froze the picture).
typedef struct {
  char imdb[40];
  int temporada, episodio;
  double posSeg, durSeg;
} RfProgresso;
#define RF_PROG_FILA 16
static pthread_mutex_t progTrava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t progAcorda = PTHREAD_COND_INITIALIZER;
static struct { RfProgresso it[RF_PROG_FILA]; int ini, n; } progFila;
static int progIniciado;

static void *progFio(void *u) {
  (void)u;
  for (;;) {
    RfProgresso p;
    pthread_mutex_lock(&progTrava);
    while (!progFila.n) pthread_cond_wait(&progAcorda, &progTrava);
    p = progFila.it[progFila.ini];
    progFila.ini = (progFila.ini + 1) % RF_PROG_FILA;
    progFila.n--;
    pthread_mutex_unlock(&progTrava);
    progresso_enviar_agora(p.imdb, p.temporada, p.episodio, p.posSeg, p.durSeg);
  }
  return NULL;
}

int refract_empurrar_progresso(const char *imdb, int temporada, int episodio,
                               double posSeg, double durSeg) {
  RfProgresso p;
  pthread_t t;
  int i;
  if (!refract_ativo() || refract_importando() || !imdb || !imdb[0]) return 0;
  if (durSeg <= 1 || posSeg < 0) return 0;
  memset(&p, 0, sizeof p);
  snprintf(p.imdb, sizeof p.imdb, "%s", imdb);
  p.temporada = temporada;
  p.episodio = episodio;
  p.posSeg = posSeg;
  p.durSeg = durSeg;
  pthread_mutex_lock(&progTrava);
  if (!progIniciado) {
    progIniciado = 1;
    if (pthread_create(&t, NULL, progFio, NULL) == 0) pthread_detach(t);
  }
  // Same title still waiting: keep only the newest position.
  for (i = 0; i < progFila.n; i++)
    if (!strcmp(progFila.it[(progFila.ini + i) % RF_PROG_FILA].imdb, p.imdb) &&
        progFila.it[(progFila.ini + i) % RF_PROG_FILA].temporada == p.temporada &&
        progFila.it[(progFila.ini + i) % RF_PROG_FILA].episodio == p.episodio) {
      progFila.it[(progFila.ini + i) % RF_PROG_FILA] = p;
      pthread_mutex_unlock(&progTrava);
      return 1;
    }
  if (progFila.n >= RF_PROG_FILA) {
    progFila.ini = (progFila.ini + 1) % RF_PROG_FILA;
    progFila.n--;
  }
  progFila.it[(progFila.ini + progFila.n) % RF_PROG_FILA] = p;
  progFila.n++;
  pthread_cond_signal(&progAcorda);
  pthread_mutex_unlock(&progTrava);
  return 1;
}

int refract_empurrar_nota(const char *imdb, const char *tipo, int nota) {
  char key[RF_KEY_MAX], rid[RF_ID_MAX], base[40], path[256], body[128];
  int st = 0, se = 0, ep = 0, ok;
  const char *c1;
  char *r;
  if (!refract_ativo() || refract_importando() || !imdb || !imdb[0]) return 0;
  rf_copiar_chave(key, sizeof key);
  c1 = strchr(imdb, ':');
  if (c1 && isdigit((unsigned char)c1[1])) {
    const char *c2 = strchr(c1 + 1, ':');
    if (c2 && isdigit((unsigned char)c2[1])) {
      se = atoi(c1 + 1); ep = atoi(c2 + 1);
    }
  }
  rf_sem_ep(imdb, base, sizeof base);
  if (se > 0 && ep > 0) {
    if (!resolver_id(key, base, "show", rid, sizeof rid)) return 0;
    snprintf(path, sizeof path, "/v1/ratings/episodes/%s/%d/%d", rid, se, ep);
  } else if (tipo && (!strcmp(tipo, "series") || !strcmp(tipo, "show"))) {
    if (!resolver_id(key, base, "show", rid, sizeof rid)) return 0;
    snprintf(path, sizeof path, "/v1/ratings/shows/%s", rid);
  } else {
    if (!resolver_id(key, base, "movie", rid, sizeof rid)) return 0;
    snprintf(path, sizeof path, "/v1/ratings/movies/%s", rid);
  }
  if (nota < 1) {
    r = rf_send(key, "DELETE", path, NULL, NULL, &st);
    free(r);
    return rf_ok(st) || st == 404;
  }
  snprintf(body, sizeof body, "{\"value\":%d}", nota > 10 ? 10 : nota);
  r = rf_send(key, "PUT", path, body, NULL, &st);
  free(r);
  ok = rf_ok(st);
  return ok;
}

int refract_empurrar_lista(const char *imdb, const char *tipo, int salvo) {
  char key[RF_KEY_MAX], rid[RF_ID_MAX], base[40], path[256];
  int st = 0;
  char *r;
  if (!refract_ativo() || refract_importando() || !imdb || !imdb[0]) return 0;
  rf_copiar_chave(key, sizeof key);
  rf_sem_ep(imdb, base, sizeof base);
  if (!resolver_id(key, base, (tipo && (!strcmp(tipo, "series") || !strcmp(tipo, "show"))) ? "show" : "movie",
                   rid, sizeof rid)) return 0;
  snprintf(path, sizeof path, "/v1/watchlist/%s", rid);
  r = rf_send(key, salvo ? "PUT" : "DELETE", path, NULL, NULL, &st);
  free(r);
  return rf_ok(st) || (!salvo && st == 404);
}
