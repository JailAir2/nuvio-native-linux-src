#include "refract.h"
#include "ajustes.h"
#include "dados.h"
#include "js.h"
#include "rede.h"
#include "vistoep.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>

extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

#define RF_API "https://getrefract.app"
#define RF_KEY_MAX 240
#define RF_INTERVALO_S 120

static char chave[RF_KEY_MAX];
static char erro[160];
static int carregado, ocupado, jaFezFull;
static unsigned long geracao = 1;
static time_t ultimoInicio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

typedef struct { char key[RF_KEY_MAX]; unsigned long ger; } RefJob;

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

static const char *obj(const char *ini, const char *fim, const char *ch, const char **of) {
  const char *a, *b;
  if (!campo(ini, fim, ch, &a, &b) || *a != '{') return NULL;
  *of = b;
  return a;
}

static char *baixar(const char *key, const char *url, int *st) {
  char cab[RF_KEY_MAX + 32];
  const char *h[3];
  snprintf(cab, sizeof cab, "Authorization: Bearer %s", key);
  h[0] = "Accept: application/json";
  h[1] = cab;
  h[2] = NULL;
  return rede_baixar_st(url, 25, h, st);
}

static int corpo(const char *key, const char *url, char **out, int *st) {
  *out = baixar(key, url, st);
  if (!*out) { if (!*st) *st = -1; return 0; }
  if (*st < 200 || *st >= 300) return 0;
  return 1;
}

static long long tempoDe(const char *ini, const char *fim) {
  const char *oi, *of, *a, *b;
  char ts[64] = "";
  if (!obj(ini, fim, "watched_at", &of)) return 0;
  oi = ini;
  // obj() returned pointer through campo; call again to get the start.
  if (!campo(ini, fim, "watched_at", &a, &b) || *a != '{') return 0;
  oi = a; of = b;
  if (!texto(oi, of, "local", ts, sizeof ts)) return 0;
  return js_ms_iso(ts);
}

static int lerEpisodios(const char *key, int *st) {
  char url[512];
  char cur[400] = "";
  int pag, total = 0;
  snprintf(url, sizeof url, "%s/v1/history/episodes?limit=200", RF_API);
  for (pag = 0; pag < 60; pag++) {
    char *c = NULL;
    const char *root, *fim, *p;
    if (!corpo(key, url, &c, st)) { free(c); return 0; }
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
    { const char *a, *b; int mais = 0; char nxt[400] = "";
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      if (!mais) { free(c); break; }
      if (!texto(root, fim, "next_cursor", nxt, sizeof nxt)) { free(c); break; }
      snprintf(cur, sizeof cur, "%s", nxt);
      snprintf(url, sizeof url, "%s/v1/history/episodes?limit=200&cursor=%s", RF_API, cur);
    }
    free(c);
  }
  printf("[refract] watched episodes: %d\n", total);
  fflush(stdout);
  return 1;
}

static int lerFilmes(const char *key, int *st) {
  char url[512];
  int pag, total = 0;
  snprintf(url, sizeof url, "%s/v1/history/movies?limit=200", RF_API);
  for (pag = 0; pag < 60; pag++) {
    char *c = NULL;
    const char *root, *fim, *p;
    if (!corpo(key, url, &c, st)) { free(c); return 0; }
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
    { const char *a, *b; int mais = 0; char nxt[400] = "";
      if (campo(root, fim, "has_more", &a, &b) && *a == 't') mais = 1;
      if (!mais) { free(c); break; }
      if (!texto(root, fim, "next_cursor", nxt, sizeof nxt)) { free(c); break; }
      snprintf(url, sizeof url, "%s/v1/history/movies?limit=200&cursor=%s", RF_API, nxt);
    }
    free(c);
  }
  printf("[refract] watched movies: %d plays\n", total);
  fflush(stdout);
  return 1;
}

static void aplicarMudanca(const char *p, const char *pf) {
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
  }
  (void)a; (void)b; (void)oo; (void)of;
}

static int pegarHead(const char *key, char *out, size_t n, int *st) {
  char url[256], *c = NULL;
  const char *root, *fim;
  snprintf(url, sizeof url, "%s/v1/changes/head", RF_API);
  if (!corpo(key, url, &c, st)) { free(c); return 0; }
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
  if (full || !cur[0]) {
    if (!pegarHead(j->key, cur, sizeof cur, &st)) { ok = 0; goto fim; }
    if (!lerEpisodios(j->key, &st) || !lerFilmes(j->key, &st)) { ok = 0; goto fim; }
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
    snprintf(url, sizeof url, "%s/v1/changes?cursor=%s&limit=500", RF_API, cur);
    if (!corpo(j->key, url, &c, &st)) { ok = 0; free(c); break; }
    root = c; while (*root && *root != '{') root++;
    fim = js_fim(root);
    p = js_array(root, fim, "data");
    for (; p; p = js_prox(js_fim(p))) aplicarMudanca(p, js_fim(p));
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
