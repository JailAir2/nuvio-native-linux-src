// UM CAMINHO SO PARA O CARTAZ — ver postercomum.h.
#include "postercomum.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "dados.h"
#include "posterprov.h"

#define PC_ARQ        "posters-cache.txt"
#define PC_LINHAS     600
#define PC_ID         "1"
#define PC_URL        PP_URL_MAX

typedef struct { char id[48]; char url[PC_URL]; } PcEntrada;

static PcEntrada pcCache[PC_LINHAS];
static int pcN;
static int pcLido, pcSujo;
static long pcGravadoEm;
static pthread_mutex_t pcTrava = PTHREAD_MUTEX_INITIALIZER;

// Ids que ja deram falha: um aviso por cartao, nunca um por quadro.
#define PC_FALHAS 256
static uint32_t pcFalhou[PC_FALHAS];
static int pcNFalhas;

static uint32_t pcHash(const char *s) {
  uint32_t h = 2166136261u;
  for (; s && *s; s++) { h ^= (uint8_t)*s; h *= 16777619u; }
  return h ? h : 1u;
}

static int pcJaFalhou(uint32_t h) {
  for (int i = 0; i < pcNFalhas; i++) if (pcFalhou[i] == h) return 1;
  return 0;
}

static void pcMarcarFalha(uint32_t h) {
  for (int i = 0; i < pcNFalhas; i++) if (pcFalhou[i] == h) return;
  if (pcNFalhas < PC_FALHAS) pcFalhou[pcNFalhas++] = h;
  else pcFalhou[pcNFalhas - 1] = h;
}

// ---------------------------------------------------------------- o arquivo

static void pcLer(void) {
  char *t;
  if (pcLido) return;
  pcLido = 1;
  t = dados_ler(PC_ARQ);
  if (!t) return;
  for (char *l = t; l && *l; ) {
    char *fim = strchr(l, '\n');
    char *tab;
    if (fim) *fim = 0;
    tab = strchr(l, '\t');
    if (tab && pcN < PC_LINHAS) {
      *tab = 0;
      if (l[0] && tab[1]) {
        snprintf(pcCache[pcN].id, sizeof pcCache[pcN].id, "%s", l);
        snprintf(pcCache[pcN].url, sizeof pcCache[pcN].url, "%s", tab + 1);
        pcN++;
      }
    }
    l = fim ? fim + 1 : NULL;
  }
  free(t);
}

static const char *pcBusca(const char *id) {
  if (!id || !id[0]) return NULL;
  for (int i = 0; i < pcN; i++)
    if (!strcmp(pcCache[i].id, id)) return pcCache[i].url;
  return NULL;
}

static void pcGuarda(const char *id, const char *url) {
  if (!id || !id[0] || !url || !url[0]) return;
  for (int i = 0; i < pcN; i++) {
    if (strcmp(pcCache[i].id, id)) continue;
    if (!strcmp(pcCache[i].url, url)) return;
    snprintf(pcCache[i].url, sizeof pcCache[i].url, "%s", url);
    pcSujo = 1;
    return;
  }
  if (pcN >= PC_LINHAS) {            // o mais antigo sai
    memmove(&pcCache[0], &pcCache[1], sizeof pcCache[0] * (PC_LINHAS - 1));
    pcN = PC_LINHAS - 1;
  }
  snprintf(pcCache[pcN].id, sizeof pcCache[pcN].id, "%s", id);
  snprintf(pcCache[pcN].url, sizeof pcCache[pcN].url, "%s", url);
  pcN++;
  pcSujo = 1;
}

// A GRAVACAO SAI DO FIO DE DESENHO (v2.32). Antes o quadro que fechava a
// janela de 5 s montava ate 1 MB de texto e gravava em disco no meio do
// desenho da home. Agora um fio so de gravacao acorda de segundo em segundo,
// monta o texto com a trava presa, solta a trava e so entao grava: o desenho
// nunca espera o disco. Grava no maximo a cada 5 s, como antes, e so quando a
// lista mudou.
static char pcBuf[PC_LINHAS * (PC_URL + 56)];
static int  pcFioVivo;

static void *pcFioGravar(void *arg) {
  (void)arg;
  for (;;) {
    long agora;
    size_t p = 0;
    sleep(1);
    agora = (long)time(NULL);
    pthread_mutex_lock(&pcTrava);
    if (!pcSujo || (pcGravadoEm && agora - pcGravadoEm < 5)) {
      pthread_mutex_unlock(&pcTrava);
      continue;
    }
    for (int i = 0; i < pcN && p + 1 < sizeof pcBuf; i++)
      p += (size_t)snprintf(pcBuf + p, sizeof pcBuf - p, "%s\t%s\n",
                            pcCache[i].id, pcCache[i].url);
    pcSujo = 0;
    pcGravadoEm = agora;
    pthread_mutex_unlock(&pcTrava);
    if (p) dados_gravar(PC_ARQ, pcBuf);
  }
  return NULL;
}

void postercomum_iniciar(void) {
  static int vez;
  if (vez) return;
  vez = 1;
  pthread_mutex_lock(&pcTrava);
  pcLer();
  pthread_mutex_unlock(&pcTrava);
  if (!pcFioVivo) {
    pthread_t t;
    if (!pthread_create(&t, NULL, pcFioGravar, NULL)) { pthread_detach(t); pcFioVivo = 1; }
  }
}

// ---------------------------------------------------------------- resolucao

// Chave do cache: o id do TMDB/IMDB quando existe, senao o proprio cartaz.
static void pcChave(char *dst, size_t n, const char *imdb, long tmdb, const char *tipo,
                    const char *poster) {
  if (tmdb > 0) snprintf(dst, n, "%s%ld", tipo && tipo[0] ? tipo : "x", tmdb);
  else if (imdb && imdb[0]) snprintf(dst, n, "%s", imdb);
  else if (poster && poster[0]) snprintf(dst, n, "%s", poster);
  else dst[0] = 0;
}

const char *postercomum_campos(const char *origem, const char *imdb, long tmdb,
                               const char *tipo, const char *poster,
                               const char *fundo, const char *canal) {
  static _Thread_local char ret[PP_URL_MAX];
  const char *prov;
  char chave[64];
  postercomum_iniciar();
  // 1. o addon de arte. Falhou (voltou o cartaz do item), UMA segunda
  // tentativa: o disjuntor do provedor reabre sozinho, e um card so nao pode
  // ficar sem arte por causa de um quadro ruim. Se as duas falharem, a falha
  // vira UMA linha no log por id (postercomum_falha), nunca uma por quadro.
  prov = posterprov_card_addon(origem, imdb, tmdb, tipo, poster);
  if ((!prov || !prov[0] || prov == poster) && posterprov_ativo() &&
      (tmdb > 0 || (imdb && !strncmp(imdb, "tt", 2)))) {
    prov = posterprov_card_addon(origem, imdb, tmdb, tipo, poster);
    if (!prov || !prov[0] || prov == poster) {
      pcChave(chave, sizeof chave, imdb, tmdb, tipo, poster);
      postercomum_falha(chave, NULL, "the artwork add-on gave no poster");
    }
  }
  if (prov && prov[0] && (!poster || prov != poster)) {
    pthread_mutex_lock(&pcTrava);
    pcChave(chave, sizeof chave, imdb, tmdb, tipo, poster);
    pcGuarda(chave, prov);
    pthread_mutex_unlock(&pcTrava);
    // Copia para o buffer do fio: o ponteiro do provedor vive num slot
    // compartilhado e pode ser trocado pelo proximo cartao antes do uso.
    snprintf(ret, sizeof ret, "%s", prov);
    return ret;
  }
  // Sem provedor agora: o cartao que ja funcionou antes usa o que ficou no disco.
  pthread_mutex_lock(&pcTrava);
  pcChave(chave, sizeof chave, imdb, tmdb, tipo, poster);
  {
    const char *salvo = pcBusca(chave);
    if (salvo) {
      snprintf(ret, sizeof ret, "%s", salvo);
      pthread_mutex_unlock(&pcTrava);
      return ret;
    }
  }
  pthread_mutex_unlock(&pcTrava);
  // 2..4: o cartaz do proprio addon, o fundo, a arte de canal/pasta.
  if (poster && poster[0]) return poster;
  if (fundo && fundo[0]) return fundo;
  if (canal && canal[0]) return canal;
  return "";
}

const char *postercomum_item(const CatItem *it) {
  if (!it) return "";
  return postercomum_campos(it->origem, it->imdb, (long)it->tmdb, it->tipo,
                            it->poster, it->backdrop, it->logo);
}

void postercomum_falha(const char *id, const char *addon, const char *motivo) {
  uint32_t h;
  if (!id) id = "";
  h = pcHash(id);
  pthread_mutex_lock(&pcTrava);
  if (pcJaFalhou(h)) { pthread_mutex_unlock(&pcTrava); return; }
  pcMarcarFalha(h);
  pthread_mutex_unlock(&pcTrava);
  printf("[poster] %s (%s): %s\n", id[0] ? id : "(no id)",
         addon && addon[0] ? addon : "artwork add-on",
         motivo && motivo[0] ? motivo : "empty answer");
  fflush(stdout);
}
