// Fronteira com o nuvio-engine real (API C, NUVIO_ENGINE_API_VERSION 4: o 0.1.3
// mais tools/p2p-motor/janela-334.patch, janela de streaming do #334).
// So compila o motor com -DNV_P2P_MOTOR e as bibliotecas ligadas
// (tools/p2p-motor/). Sem isso, p2pmotor_ops_reais() devolve NULL e o resto do
// app ve "sem motor neste pacote".
//
// Android e LG: o motor e ESTATICO dentro do binario. .tpk (Tizen 6+):
// -DNV_P2P_MOTOR_DLOPEN. A libnuvio_engine.so vai no pacote ao lado da
// libnuvio.so e e aberta por dlopen NA PRIMEIRA PERGUNTA (nao no arranque).
// Ligar direto (NEEDED) quebraria a auto-atualizacao do .tpk: uma
// libnuvio.so nova encenada em data/ num pacote antigo, sem a .so do motor,
// nao carregaria e o app nao abriria. Com dlopen, sem a .so = "sem motor".
// dladdr/Dl_info (carregar, abaixo) so existem com _GNU_SOURCE no glibc. No .tpk
// o -include src/tpk.h puxa os headers do sistema antes deste arquivo, entao o
// define aqui chega tarde: tools/tpk.sh passa -D_GNU_SOURCE a ESTE arquivo.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "p2pmotor.h"
#include <stddef.h>

static const char *erroCarga = "";
const char *p2pmotor_motor_erro(void) { return erroCarga; }

#if !defined(NV_P2P_MOTOR)
const P2pmOps *p2pmotor_ops_reais(void) { return NULL; }
#elif defined(NV_P2P_SBENGINE)

#include <SDL2/SDL.h>
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#define SBE_API_VERSION 3
typedef struct { char path[512]; uint64_t size; } sbe_file;
typedef struct {
  uint32_t peers, seeds, known, connecting;
  uint64_t down_bps, up_bps, downloaded, disk_used, disk_capacity;
  uint64_t window, resident, freed, refetched;
  uint64_t mem_cache_used;
  uint32_t window_unsupported;
} sbe_stats;
typedef struct {
  int         (*api)(void);
  const char *(*version)(void);
  int         (*start)(const char *stateDir, const char *cacheDir, uint64_t windowBytes,
                       uint64_t uploadBps, uint64_t memCacheBytes, uint64_t segmentBytes);
  void        (*stop)(void);
  int         (*open)(const char *magnet, const char *ih);
  int         (*files)(const char *ih, sbe_file *out, int max);
  int         (*stream)(const char *ih, uint32_t idx, char *url, int cap);
  const char *(*error)(const char *ih);
  int         (*stats)(sbe_stats *out);
  void        (*limits)(uint64_t downBps, uint64_t upBps);
  void        (*remove)(const char *ih);
  void        (*remove_all)(void);
  void        (*window)(uint64_t bytes);
  int         (*setting)(const char *name, int value);
  int         (*relocate)(const char *cacheDir, uint64_t segmentBytes);
} sbe_api;

static const sbe_api *E;
static int sb_carregado;
static pthread_once_t sb_uma_vez = PTHREAD_ONCE_INIT;
static pthread_mutex_t sb_mu = PTHREAD_MUTEX_INITIALIZER;
static int sb_running;
static uint64_t sb_next_rid = 1;
static char sb_ih[41];
static uint64_t sb_add_rid, sb_prep_rid;
static int sb_added_emitted, sb_meta_emitted, sb_prep_pending;
static uint32_t sb_prep_idx;
static sbe_file sb_files[128];
static int sb_nfiles;

static void sb_carregar(void) {
  char path[1024] = "";
  char *base = SDL_GetBasePath();
  HMODULE h = NULL;
  if (base) {
    snprintf(path, sizeof path, "%slibsbengine.dll", base);
    SDL_free(base);
    h = LoadLibraryA(path);
  }
  if (!h) h = LoadLibraryA("libsbengine.dll");
  if (!h) {
    erroCarga = "libsbengine.dll missing from app directory";
    printf("[p2p-motor] %s\n", erroCarga);
    return;
  }
  typedef const sbe_api *(*sbe_get_fn)(void);
  sbe_get_fn get = (sbe_get_fn)(void *)GetProcAddress(h, "sbe_get");
  if (!get || !get()) {
    erroCarga = "libsbengine.dll lacks sbe_get";
    printf("[p2p-motor] %s\n", erroCarga);
    return;
  }
  const sbe_api *api = get();
  if (api->api() != SBE_API_VERSION) {
    erroCarga = "libsbengine.dll API version mismatch";
    printf("[p2p-motor] %s (%d)\n", erroCarga, api->api());
    return;
  }
  E = api;
  sb_carregado = 1;
  printf("[p2p-motor] libsbengine.dll loaded (%s)\n", E->version());
}

static int sb_extract_ih(const char *magnet, char out[41]) {
  const char *p;
  int i;
  if (!magnet) return 0;
  for (p = magnet; *p; p++) {
    if ((p[0] == 'b' || p[0] == 'B') && (p[1] == 't' || p[1] == 'T') &&
        (p[2] == 'i' || p[2] == 'I') && (p[3] == 'h' || p[3] == 'H') && p[4] == ':') {
      p += 5;
      for (i = 0; i < 40 && isxdigit((unsigned char)p[i]); i++)
        out[i] = (char)tolower((unsigned char)p[i]);
      if (i == 40) { out[40] = 0; return 1; }
      return 0;
    }
  }
  return 0;
}

static const char *sb_versao(void) {
  return E ? E->version() : "sbengine";
}

static int sb_criar(const P2pmConfig *c, void **m) {
  int rc;
  uint64_t win, up;
  *m = NULL;
  if (!E) return -1;
  win = c->janela > 0 ? c->janela : c->disco;
  if (win == 0) win = 256ULL << 20;
  up = c->upload_bps > 0 ? c->upload_bps : (128ULL * 1024);
  rc = E->start(c->dados, c->cache, win, up, c->ram, 0);
  if (rc != 0) {
    printf("[p2p-motor] sbengine start failed (%d): %s\n", rc, E->error("") ? E->error("") : "");
    return -1;
  }
  pthread_mutex_lock(&sb_mu);
  sb_running = 1;
  sb_ih[0] = 0;
  sb_added_emitted = sb_meta_emitted = sb_prep_pending = 0;
  sb_nfiles = 0;
  pthread_mutex_unlock(&sb_mu);
  *m = (void *)E;
  return 0;
}

static void sb_destruir(void *m) {
  (void)m;
  pthread_mutex_lock(&sb_mu);
  sb_running = 0;
  sb_ih[0] = 0;
  sb_prep_pending = 0;
  pthread_mutex_unlock(&sb_mu);
  if (E) E->stop();
}

static int sb_add_magnet(void *m, const char *magnet, uint64_t *rid) {
  char ih[41];
  (void)m;
  if (!E || !sb_extract_ih(magnet, ih)) return -1;
  if (E->open(magnet, ih) != 0) return -1;
  pthread_mutex_lock(&sb_mu);
  *rid = sb_next_rid++;
  snprintf(sb_ih, sizeof sb_ih, "%s", ih);
  sb_add_rid = *rid;
  sb_added_emitted = 0;
  sb_meta_emitted = 0;
  sb_prep_pending = 0;
  sb_nfiles = 0;
  pthread_mutex_unlock(&sb_mu);
  return 0;
}

static int sb_poll(void *m, P2pmEvento *ev) {
  char ih[41];
  uint64_t add_rid, prep_rid;
  int added_em, meta_em, prep_pend;
  uint32_t prep_idx;
  (void)m;
  memset(ev, 0, sizeof *ev);
  if (!E) return 0;

  pthread_mutex_lock(&sb_mu);
  snprintf(ih, sizeof ih, "%s", sb_ih);
  add_rid = sb_add_rid;
  prep_rid = sb_prep_rid;
  added_em = sb_added_emitted;
  meta_em = sb_meta_emitted;
  prep_pend = sb_prep_pending;
  prep_idx = sb_prep_idx;
  pthread_mutex_unlock(&sb_mu);

  if (!ih[0]) return 0;

  if (!added_em) {
    pthread_mutex_lock(&sb_mu);
    sb_added_emitted = 1;
    pthread_mutex_unlock(&sb_mu);
    ev->tipo = P2PM_EV_ADDED;
    ev->rid = add_rid;
    snprintf(ev->tid, sizeof ev->tid, "%s", ih);
    return 1;
  }

  if (!meta_em) {
    sbe_file tmp[128];
    int n = E->files(ih, tmp, 128);
    if (n >= 0) {
      pthread_mutex_lock(&sb_mu);
      if (n > 128) n = 128;
      if (n > 0) memcpy(sb_files, tmp, (size_t)n * sizeof(sbe_file));
      sb_nfiles = n;
      sb_meta_emitted = 1;
      pthread_mutex_unlock(&sb_mu);
      ev->tipo = P2PM_EV_META;
      ev->rid = add_rid;
      snprintf(ev->tid, sizeof ev->tid, "%s", ih);
      return 1;
    } else if (n == -2) {
      const char *er = E->error(ih);
      pthread_mutex_lock(&sb_mu);
      sb_meta_emitted = 1;
      pthread_mutex_unlock(&sb_mu);
      ev->tipo = P2PM_EV_ERRO;
      ev->rid = add_rid;
      snprintf(ev->tid, sizeof ev->tid, "%s", ih);
      snprintf(ev->msg, sizeof ev->msg, "%s", er ? er : "torrent metadata error");
      return 1;
    }
    return 0;
  }

  if (prep_pend) {
    char u[512] = "";
    int sr = E->stream(ih, prep_idx, u, sizeof u);
    if (sr == 1) {
      pthread_mutex_lock(&sb_mu);
      sb_prep_pending = 0;
      pthread_mutex_unlock(&sb_mu);
      ev->tipo = P2PM_EV_PREPARADO;
      ev->rid = prep_rid;
      snprintf(ev->tid, sizeof ev->tid, "%s", ih);
      snprintf(ev->sid, sizeof ev->sid, "%s:%u", ih, prep_idx);
      snprintf(ev->url, sizeof ev->url, "%s", u);
      return 1;
    } else if (sr < 0) {
      const char *er = E->error(ih);
      pthread_mutex_lock(&sb_mu);
      sb_prep_pending = 0;
      pthread_mutex_unlock(&sb_mu);
      ev->tipo = P2PM_EV_ERRO;
      ev->rid = prep_rid;
      snprintf(ev->tid, sizeof ev->tid, "%s", ih);
      snprintf(ev->msg, sizeof ev->msg, "%s", er ? er : "torrent stream error");
      return 1;
    }
  }
  return 0;
}

static int sb_qtd_arquivos(void *m, const char *tid, size_t *n) {
  sbe_file tmp[128];
  int c;
  (void)m;
  *n = 0;
  if (!E || !tid || !tid[0]) return -1;
  c = E->files(tid, tmp, 128);
  if (c < 0) return -1;
  if (c > 128) c = 128;
  pthread_mutex_lock(&sb_mu);
  if (c > 0) memcpy(sb_files, tmp, (size_t)c * sizeof(sbe_file));
  sb_nfiles = c;
  pthread_mutex_unlock(&sb_mu);
  *n = (size_t)c;
  return 0;
}

static int sb_arquivo(void *m, const char *tid, size_t i, char *path, unsigned np, uint64_t *tam) {
  (void)m; (void)tid;
  pthread_mutex_lock(&sb_mu);
  if (i >= (size_t)sb_nfiles) { pthread_mutex_unlock(&sb_mu); return -1; }
  snprintf(path, np, "%s", sb_files[i].path);
  *tam = sb_files[i].size;
  pthread_mutex_unlock(&sb_mu);
  return 0;
}

static int sb_preparar(void *m, const char *tid, uint32_t idx, uint64_t *rid) {
  (void)m; (void)tid;
  pthread_mutex_lock(&sb_mu);
  *rid = sb_next_rid++;
  sb_prep_rid = *rid;
  sb_prep_idx = idx;
  sb_prep_pending = 1;
  pthread_mutex_unlock(&sb_mu);
  return 0;
}

static void sb_parar_stream(void *m, const char *sid) {
  (void)m; (void)sid;
  pthread_mutex_lock(&sb_mu);
  sb_prep_pending = 0;
  pthread_mutex_unlock(&sb_mu);
}

static void sb_remover(void *m, const char *tid) {
  (void)m;
  if (E && tid && tid[0]) E->remove(tid);
  pthread_mutex_lock(&sb_mu);
  if (tid && !strcmp(tid, sb_ih)) {
    sb_ih[0] = 0;
    sb_prep_pending = 0;
  }
  pthread_mutex_unlock(&sb_mu);
}

static int sb_stats(void *m, P2pmStats *s) {
  sbe_stats st;
  (void)m;
  memset(&st, 0, sizeof st);
  if (!E || E->stats(&st) != 0) return -1;
  s->ram_usada = st.mem_cache_used;
  s->disco_motor = st.disk_used;
  s->baixando_bps = st.down_bps;
  s->baixado = st.downloaded;
  s->pares = st.peers;
  s->janela_apagado = st.freed;
  s->janela_rebaixadas = st.refetched;
  s->janela_sem_suporte = st.window_unsupported != 0;
  return 0;
}

static const P2pmOps SB_REAIS = {
  sb_versao, sb_criar, sb_destruir, sb_add_magnet, sb_poll,
  sb_qtd_arquivos, sb_arquivo, sb_preparar, sb_parar_stream, sb_remover, sb_stats
};

const P2pmOps *p2pmotor_ops_reais(void) {
  pthread_once(&sb_uma_vez, sb_carregar);
  return sb_carregado ? &SB_REAIS : NULL;
}

#else

#include "nuvio_engine/nuvio_engine.h"
#include <stdio.h>
#include <string.h>

#ifdef NV_P2P_MOTOR_DLOPEN
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
static struct {
  __typeof__(nuvio_engine_api_version) *api_version;
  __typeof__(nuvio_engine_version_string) *version_string;
  __typeof__(nuvio_engine_protocol_backend_version) *protocol_backend_version;
  __typeof__(nuvio_engine_status_message) *status_message;
  __typeof__(nuvio_engine_config_init_sized) *config_init_sized;
  __typeof__(nuvio_engine_torrent_request_init_sized) *torrent_request_init_sized;
  __typeof__(nuvio_engine_event_init_sized) *event_init_sized;
  __typeof__(nuvio_engine_file_init_sized) *file_init_sized;
  __typeof__(nuvio_engine_stream_request_init_sized) *stream_request_init_sized;
  __typeof__(nuvio_engine_stats_init_sized) *stats_init_sized;
  __typeof__(nuvio_engine_create) *create;
  __typeof__(nuvio_engine_destroy) *destroy;
  __typeof__(nuvio_engine_add_torrent) *add_torrent;
  __typeof__(nuvio_engine_poll_event) *poll_event;
  __typeof__(nuvio_engine_get_file_count) *get_file_count;
  __typeof__(nuvio_engine_get_file) *get_file;
  __typeof__(nuvio_engine_prepare_stream) *prepare_stream;
  __typeof__(nuvio_engine_remove_torrent) *remove_torrent;
  __typeof__(nuvio_engine_stop_stream) *stop_stream;
  __typeof__(nuvio_engine_set_stream_window) *set_stream_window;
  __typeof__(nuvio_engine_get_stats) *get_stats;
} F;
static int carregado;
static pthread_once_t umaVez = PTHREAD_ONCE_INIT;
static void *abrir(const char *pasta) {
  char p[700];
  if (!pasta || !pasta[0]) return NULL;
  snprintf(p, sizeof p, "%s/libnuvio_engine.so", pasta);
  return dlopen(p, RTLD_NOW | RTLD_LOCAL);
}
static void carregar(void) {
  Dl_info di;
  void *h = NULL;
  char pasta[600];
  // 1) ao lado desta libnuvio.so (o caso normal: <pacote>/lib)
  if (dladdr((void *)carregar, &di) && di.dli_fname) {
    char *b;
    snprintf(pasta, sizeof pasta, "%s", di.dli_fname);
    b = strrchr(pasta, '/');
    if (b) { *b = 0; h = abrir(pasta); }
  }
  // 2) <binario>/../lib: o AppDir de teste guarda a .so em usr/lib, e o
  // executavel em usr/bin. Dentro do AppImage empacotado a .so vai ao lado do
  // binario (passo 1); esta segunda tentativa cobre o AppDir.
  if (!h && pasta[0]) {
    char p2[700];
    if (snprintf(p2, sizeof p2, "%s/../lib", pasta) < (int)sizeof p2) h = abrir(p2);
  }
  // 3) libnuvio.so encenada em data/: <pacote>/res/art/../../lib
  if (!h && getenv("NUVIO_TPK_ARTE")) {
    snprintf(pasta, sizeof pasta, "%s/../../lib", getenv("NUVIO_TPK_ARTE"));
    h = abrir(pasta);
  }
  if (!h) { erroCarga = "libnuvio_engine.so missing from the package"; printf("[p2p-motor] %s\n", erroCarga); return; }
#define PEGA(c) if (!(*(void **)&F.c = dlsym(h, "nuvio_engine_" #c))) { erroCarga = "libnuvio_engine.so lacks " #c; printf("[p2p-motor] %s\n", erroCarga); return; }
  PEGA(api_version) PEGA(version_string) PEGA(protocol_backend_version) PEGA(status_message)
  PEGA(config_init_sized) PEGA(torrent_request_init_sized) PEGA(event_init_sized)
  PEGA(file_init_sized) PEGA(stream_request_init_sized) PEGA(stats_init_sized)
  PEGA(create) PEGA(destroy) PEGA(add_torrent) PEGA(poll_event) PEGA(get_file_count)
  PEGA(get_file) PEGA(prepare_stream) PEGA(remove_torrent) PEGA(stop_stream) PEGA(get_stats)
  // v2.23: opcional. Uma .so anterior a 2.23 continua carregando; sem ela o
  // motor nao segue a posicao (o resto do P2P funciona igual).
  *(void **)&F.set_stream_window = dlsym(h, "nuvio_engine_set_stream_window");
#undef PEGA
  if (F.api_version() != NUVIO_ENGINE_API_VERSION) {
    erroCarga = "libnuvio_engine.so has another API version";
    printf("[p2p-motor] %s (%u)\n", erroCarga, F.api_version());
    return;
  }
  carregado = 1;
  printf("[p2p-motor] libnuvio_engine.only loaded of %s\n", pasta);
}
// Daqui para baixo o mesmo codigo do motor estatico, pelos ponteiros.
#define nuvio_engine_api_version (*F.api_version)
#define nuvio_engine_version_string (*F.version_string)
#define nuvio_engine_protocol_backend_version (*F.protocol_backend_version)
#define nuvio_engine_status_message (*F.status_message)
#define nuvio_engine_config_init_sized (*F.config_init_sized)
#define nuvio_engine_torrent_request_init_sized (*F.torrent_request_init_sized)
#define nuvio_engine_event_init_sized (*F.event_init_sized)
#define nuvio_engine_file_init_sized (*F.file_init_sized)
#define nuvio_engine_stream_request_init_sized (*F.stream_request_init_sized)
#define nuvio_engine_stats_init_sized (*F.stats_init_sized)
#define nuvio_engine_create (*F.create)
#define nuvio_engine_destroy (*F.destroy)
#define nuvio_engine_add_torrent (*F.add_torrent)
#define nuvio_engine_poll_event (*F.poll_event)
#define nuvio_engine_get_file_count (*F.get_file_count)
#define nuvio_engine_get_file (*F.get_file)
#define nuvio_engine_prepare_stream (*F.prepare_stream)
#define nuvio_engine_remove_torrent (*F.remove_torrent)
#define nuvio_engine_stop_stream (*F.stop_stream)
#define nuvio_engine_set_stream_window (*F.set_stream_window)
#define nuvio_engine_get_stats (*F.get_stats)
#endif

static const char *versao(void) {
  static char v[64];
  if (!v[0]) snprintf(v, sizeof v, "%s / libtorrent %s", nuvio_engine_version_string(),
                      nuvio_engine_protocol_backend_version());
  return v;
}

static int criar(const P2pmConfig *c, void **m) {
  nuvio_engine_config k;
  nuvio_engine *e = NULL;
  nuvio_engine_status st;
  *m = NULL;
  // Biblioteca de outra versao (a .so do .tpk e separada): recusa em vez de
  // passar structs com tamanho errado.
  if (nuvio_engine_api_version() != NUVIO_ENGINE_API_VERSION) {
    printf("[p2p-motor] API of the engine %u, esperada %u\n", nuvio_engine_api_version(),
           NUVIO_ENGINE_API_VERSION);
    return -1;
  }
  nuvio_engine_config_init(&k);
  k.data_directory = c->dados;
  k.cache_directory = c->cache;
  k.memory_cache_capacity_bytes = c->ram;
  k.disk_cache_capacity_bytes = c->disco;
  k.upload_mode = NUVIO_ENGINE_UPLOAD_LIMITED;
  k.upload_limit_bytes_per_second = c->upload_bps;
  k.torrent_profile = NUVIO_ENGINE_TORRENT_PROFILE_BALANCED;
  // v3.2.7: o motor nao expira o stream nem pausa o torrent enquanto o player
  // esta aberto. O app para o motor quando o player fecha (com espera de
  // 10 min). Sem isto, uma pausa ou um buffer cheio fechava o stream, o motor
  // pausava o torrent (pares=0) e o download nao voltava mais.
  k.stream_inactivity_timeout_milliseconds = 0;
  k.warm_torrent_timeout_milliseconds = 0;
  k.streaming_window_bytes = c->janela;   // #334; 0 = arquivo inteiro, como antes
  st = nuvio_engine_create(&k, &e);
  if (st != NUVIO_ENGINE_STATUS_OK || !e) {
    printf("[p2p-motor] create: %s\n", nuvio_engine_status_message(st));
    return -1;
  }
  *m = e;
  return 0;
}

static void destruir(void *m) { nuvio_engine_destroy((nuvio_engine *)m); }

static int addMagnet(void *m, const char *magnet, uint64_t *rid) {
  nuvio_engine_torrent_request q;
  nuvio_engine_torrent_request_init(&q);
  q.magnet_uri = magnet;
  q.source_type = NUVIO_ENGINE_TORRENT_SOURCE_MAGNET;
  return nuvio_engine_add_torrent((nuvio_engine *)m, &q, rid) == NUVIO_ENGINE_STATUS_OK ? 0 : -1;
}

static int evPoll(void *m, P2pmEvento *ev) {
  nuvio_engine_event e;
  nuvio_engine_event_init(&e);
  if (nuvio_engine_poll_event((nuvio_engine *)m, &e) != NUVIO_ENGINE_STATUS_OK) return 0;
  memset(ev, 0, sizeof *ev);
  switch (e.type) {
    case NUVIO_ENGINE_EVENT_TORRENT_ADDED:          ev->tipo = P2PM_EV_ADDED; break;
    case NUVIO_ENGINE_EVENT_TORRENT_METADATA_READY: ev->tipo = P2PM_EV_META; break;
    case NUVIO_ENGINE_EVENT_TORRENT_ERROR:          ev->tipo = P2PM_EV_ERRO; break;
    case NUVIO_ENGINE_EVENT_STREAM_PREPARED:        ev->tipo = P2PM_EV_PREPARADO; break;
    case NUVIO_ENGINE_EVENT_TORRENT_REMOVED:        ev->tipo = P2PM_EV_REMOVIDO; break;
    case NUVIO_ENGINE_EVENT_STREAM_STOPPED:         ev->tipo = P2PM_EV_PARADO; break;
    default:                                        ev->tipo = P2PM_EV_OUTRO; break;
  }
  if (e.dropped_events) printf("[p2p-motor] fila of the engine lost %llu events\n",
                               (unsigned long long)e.dropped_events);
  ev->rid = e.request_id;
  snprintf(ev->tid, sizeof ev->tid, "%s", e.torrent_id);
  snprintf(ev->sid, sizeof ev->sid, "%s", e.stream_id);
  snprintf(ev->url, sizeof ev->url, "%s", e.stream_url);
  snprintf(ev->msg, sizeof ev->msg, "%s", e.message);
  return 1;
}

static int qtdArquivos(void *m, const char *tid, size_t *n) {
  *n = 0;
  return nuvio_engine_get_file_count((nuvio_engine *)m, tid, n) == NUVIO_ENGINE_STATUS_OK ? 0 : -1;
}

static int arquivo(void *m, const char *tid, size_t i, char *path, unsigned np, uint64_t *tam) {
  nuvio_engine_file f;
  nuvio_engine_file_init(&f);
  if (nuvio_engine_get_file((nuvio_engine *)m, tid, i, &f) != NUVIO_ENGINE_STATUS_OK) return -1;
  f.path[sizeof f.path - 1] = 0;
  snprintf(path, np, "%s", f.path);
  *tam = f.size;
  return 0;
}

static int preparar(void *m, const char *tid, uint32_t idx, uint64_t *rid) {
  nuvio_engine_stream_request s;
  nuvio_engine_stream_request_init(&s);
  s.torrent_id = tid;
  s.file_index = idx;
  return nuvio_engine_prepare_stream((nuvio_engine *)m, &s, rid) == NUVIO_ENGINE_STATUS_OK ? 0 : -1;
}

static void pararStream(void *m, const char *sid) {
  uint64_t rid;
  nuvio_engine_stop_stream((nuvio_engine *)m, sid, &rid);
}

static void remover(void *m, const char *tid) {
  uint64_t rid;
  nuvio_engine_remove_torrent((nuvio_engine *)m, tid, &rid);
}

static void seguir(void *m, const char *sid, uint64_t offset, uint64_t janela) {
  nuvio_engine_set_stream_window((nuvio_engine *)m, sid, offset, janela);
}

static int stats(void *m, P2pmStats *s) {
  nuvio_engine_stats st;
  nuvio_engine_stats_init(&st);
  if (nuvio_engine_get_stats((nuvio_engine *)m, &st) != NUVIO_ENGINE_STATUS_OK) return -1;
  s->ram_usada = st.memory_cache_used_bytes;
  s->disco_motor = st.disk_cache_used_bytes;
  s->baixando_bps = st.download_rate_bytes_per_second;
  s->enviando_bps = st.upload_rate_bytes_per_second;
  s->baixado = st.total_payload_download_bytes;
  s->pares = st.connected_peers;
  s->sementes = st.connected_seeds;
  s->trackerOk = st.tracker_reply_events;
  s->trackerErro = st.tracker_error_events;
  s->dhtOk = st.dht_reply_events;
  s->janela_apagado = st.window_freed_bytes;
  s->janela_rebaixadas = st.window_refetched_pieces;
  s->janela_sem_suporte = st.window_unsupported != 0;
  return 0;
}

static const P2pmOps REAIS = {
  versao, criar, destruir, addMagnet, evPoll, qtdArquivos, arquivo, preparar,
  pararStream, remover, seguir, stats
};
const P2pmOps *p2pmotor_ops_reais(void) {
#ifdef NV_P2P_MOTOR_DLOPEN
  pthread_once(&umaVez, carregar);
  if (!carregado) return NULL;
#endif
  return &REAIS;
}
#endif
