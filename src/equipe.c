#include "equipe.h"
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TMDB "https://api.themoviedb.org/3"
#define EQ_FOTO_W "w185"

typedef struct { char nome[64], papel[48], foto[512]; long tmdb; } EqItem;
static EqItem eq[EQUIPE_MAX];
static int nEq, carregando;
static long eqTitulo;
static char eqTipo[8], eqImdb[32];
static unsigned ger;
static int fioVivo;
static pthread_t fio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;


static void minuscula(const char *s, char *d, size_t cap) {
  size_t i = 0;
  for (; s && s[i] && i + 1 < cap; i++) d[i] = (char)((s[i] >= 'A' && s[i] <= 'Z') ? s[i] + 32 : s[i]);
  d[i] = 0;
}

static int rankJob(const char *job) {
  char j[64]; minuscula(job, j, sizeof j);
  if (!strcmp(j, "director") || !strcmp(j, "creator") || !strcmp(j, "co-director")) return 0;
  if (strstr(j, "writer") || strstr(j, "screenplay") || !strcmp(j, "story") || !strcmp(j, "teleplay")) return 1;
  if (strstr(j, "producer")) return 2;
  if (strstr(j, "composer") || strstr(j, "music")) return 3;
  if (!strcmp(j, "director of photography")) return 4;
  if (!strcmp(j, "editor")) return 5;
  if (strstr(j, "production design") || strstr(j, "costume design")) return 6;
  return 7;
}

static int jobInteressante(const char *job) {
  char j[64]; minuscula(job, j, sizeof j);
  if (!j[0]) return 0;
  if (!strcmp(j, "director") || !strcmp(j, "co-director") || !strcmp(j, "creator")) return 1;
  if (strstr(j, "writer") || strstr(j, "screenplay") || !strcmp(j, "story") || !strcmp(j, "teleplay")) return 1;
  if (strstr(j, "producer")) return 1;
  if (strstr(j, "composer") || strstr(j, "music")) return 1;
  if (!strcmp(j, "director of photography") || !strcmp(j, "editor")) return 1;
  if (strstr(j, "production design") || strstr(j, "costume design")) return 1;
  if (strstr(j, "visual effects") && strstr(j, "supervisor")) return 1;
  if (!strstr(j, "assistant") && !strstr(j, "associate") && (strstr(j, "director") || strstr(j, "screenplay"))) return 1;
  return 0;
}

static void ordenarEq(EqItem *a, int n) {
  int i, j;
  for (i = 1; i < n; i++) {
    EqItem t = a[i]; int rt = rankJob(t.papel);
    for (j = i; j > 0 && rankJob(a[j-1].papel) > rt; j--) a[j] = a[j-1];
    a[j] = t;
  }
}

static void *worker(void *arg) {
  (void)arg;
  for (;;) {
  char tipoC[8], imdbC[32], url[512], *corpo = NULL;
  long tid;
  unsigned minhaGer;
  pthread_mutex_lock(&trava);
  minhaGer = ger;
  snprintf(tipoC, sizeof tipoC, "%s", eqTipo);
  snprintf(imdbC, sizeof imdbC, "%s", eqImdb);
  tid = eqTitulo;
  pthread_mutex_unlock(&trava);
  const char *pe_tipo = tipoC;
  const char *pe_imdb = imdbC;
  const char *chave = desc_chave_tmdb();
  const char *tipo = !strcmp(pe_tipo, "tv") || !strcmp(pe_tipo, "series") ? "tv" : "movie";
  if (chave && chave[0]) {
    if (tid <= 0 && pe_imdb[0]) {
      snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, pe_imdb, chave);
      corpo = rede_baixar(url, 20);
      if (corpo) {
        const char *p = js_array(corpo, NULL, !strcmp(tipo, "tv") ? "tv_results" : "movie_results");
        if (p) tid = (long)js_num(p, js_fim(p), "id", 0);
        free(corpo); corpo = NULL;
      }
    }
    if (tid > 0) {
      snprintf(url, sizeof url, "%s/%s/%ld/credits?api_key=%s&language=en-US", TMDB, tipo, tid, chave);
      corpo = rede_baixar(url, 20);
    }
  }
  if (corpo) {
    EqItem ach[64]; int n = 0;
    const char *p = js_array(corpo, NULL, "crew");
    while (p && n < 64) {
      const char *f = js_fim(p);
      char job[64] = "", dep[64] = "", cam[128] = "", nome[64] = "";
      js_texto(p, f, "job", job, sizeof job);
      js_texto(p, f, "department", dep, sizeof dep);
      js_texto(p, f, "name", nome, sizeof nome);
      if (nome[0] && jobInteressante(job)) {
        int dup = 0;
        for (int i = 0; i < n; i++) if (!strcmp(ach[i].nome, nome)) { dup = 1; break; }
        if (!dup) {
          EqItem *e = &ach[n];
          memset(e, 0, sizeof *e);
          snprintf(e->nome, sizeof e->nome, "%s", nome);
          snprintf(e->papel, sizeof e->papel, "%s", job);
          if (js_texto(p, f, "profile_path", cam, sizeof cam) && cam[0] == '/')
            snprintf(e->foto, sizeof e->foto, "https://image.tmdb.org/t/p/" EQ_FOTO_W "%s", cam);
          e->tmdb = (long)js_num(p, f, "id", 0);
          n++;
        }
      }
      (void)dep;
      p = js_prox(f);
    }
    free(corpo);
    ordenarEq(ach, n);
    if (n > EQUIPE_MAX) n = EQUIPE_MAX;
    pthread_mutex_lock(&trava);
    if (minhaGer == ger) {
      for (int i = 0; i < n; i++) eq[i] = ach[i];
      nEq = n; carregando = 0;
    }
    pthread_mutex_unlock(&trava);
    printf("[equipe] %s %ld -> %d\n", tipo, tid, n); fflush(stdout);
  }
  pthread_mutex_lock(&trava);
  if (minhaGer == ger) { carregando = 0; fioVivo = 0; pthread_mutex_unlock(&trava); return NULL; }
  pthread_mutex_unlock(&trava);
  }
}

void equipe_limpar(void) {
  pthread_mutex_lock(&trava); ger++; nEq = 0; carregando = 0; eqTitulo = 0; pthread_mutex_unlock(&trava);
}
void equipe_pedir(const char *tipo, long tmdb, const char *imdb) {
  if (tmdb <= 0 && !(imdb && imdb[0])) return;
  if (!desc_chave_tmdb()[0]) return;
  pthread_mutex_lock(&trava);
  if (tmdb > 0 && eqTitulo == tmdb && (nEq > 0 || !carregando)) { pthread_mutex_unlock(&trava); return; }
  if (tmdb <= 0 && eqTitulo == 0 && eqImdb[0] && imdb && !strcmp(eqImdb, imdb) && (nEq > 0 || !carregando)) {
    pthread_mutex_unlock(&trava); return;
  }
  ger++; nEq = 0; carregando = 1; eqTitulo = tmdb;
  snprintf(eqTipo, sizeof eqTipo, "%s", tipo ? tipo : "movie");
  snprintf(eqImdb, sizeof eqImdb, "%s", imdb ? imdb : "");
  pthread_mutex_unlock(&trava);
  if (fioVivo) { pthread_mutex_unlock(&trava); return; }
  fioVivo = 1;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&fio, NULL, worker, NULL) == 0) pthread_detach(fio);
  else { pthread_mutex_lock(&trava); fioVivo = 0; carregando = 0; pthread_mutex_unlock(&trava); }
}
int equipe_carregando(void) { int v; pthread_mutex_lock(&trava); v = carregando; pthread_mutex_unlock(&trava); return v; }
int equipe_n(void) { int v; pthread_mutex_lock(&trava); v = nEq; pthread_mutex_unlock(&trava); return v; }
const char *equipe_nome(int i) { static char b[64]; pthread_mutex_lock(&trava); snprintf(b, sizeof b, "%s", (i >= 0 && i < nEq) ? eq[i].nome : ""); pthread_mutex_unlock(&trava); return b; }
const char *equipe_papel(int i) { static char b[48]; pthread_mutex_lock(&trava); snprintf(b, sizeof b, "%s", (i >= 0 && i < nEq) ? eq[i].papel : ""); pthread_mutex_unlock(&trava); return b; }
const char *equipe_foto(int i) { static char b[512]; pthread_mutex_lock(&trava); snprintf(b, sizeof b, "%s", (i >= 0 && i < nEq) ? eq[i].foto : ""); pthread_mutex_unlock(&trava); return b; }
long equipe_tmdb(int i) { long v; pthread_mutex_lock(&trava); v = (i >= 0 && i < nEq) ? eq[i].tmdb : 0; pthread_mutex_unlock(&trava); return v; }
