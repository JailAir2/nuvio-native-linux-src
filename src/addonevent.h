// Nuvio tracking events (https://nuvio.tv/docs/tracking-events).
// Addons that declare the "player" and/or "library" resources receive GET
// requests for playback and library changes. This module parses those two
// resource declarations and sends events on a small best-effort queue.
#ifndef NV_ADDONEVENT_H
#define NV_ADDONEVENT_H
#include <stddef.h>

#define AE_PREF_MAX 8
#define AE_PREF_TAM 24

typedef struct {
  int ativo;
  char tipos[64];                  // "|movie|series|" lowercase; empty = any
  char pref[AE_PREF_MAX][AE_PREF_TAM];
  int nPref;                       // 0 = any id
} AeRecurso;

typedef struct {
  AeRecurso player;
  AeRecurso library;
} AddonEventosDecl;

// Reads the manifest body and fills both resource declarations.
void ae_decl_ler(const char *corpo, AddonEventosDecl *d);
int ae_player_aceita(const AddonEventosDecl *d, const char *tipo, const char *videoId);
int ae_library_aceita(const AddonEventosDecl *d, const char *tipo, const char *id);

// Playback event: acao is start, pause or stop. id is the episode id for a
// series and the movie id for a movie. Times are milliseconds.
void ae_player_evento(const char *tipo, const char *id, const char *acao,
                      long long posMs, long long durMs);
// Library event: acao is libraryAdd, libraryRemove, watched or unwatched.
// videoIds is an optional comma-separated episode id list.
void ae_library_evento(const char *tipo, const char *id, const char *acao,
                       const char *videoIds);
// Episode batch helper: sends videoId chunks of at most 100 ids.
void ae_library_episodios(const char *tipo, const char *id, const char *acao,
                          const char *const *videos, int n);
void ae_iniciar(void);

#endif
