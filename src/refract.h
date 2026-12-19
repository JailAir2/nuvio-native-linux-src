// Refract API (personal key): full media sync and write-back.
#ifndef NV_REFRACT_H
#define NV_REFRACT_H

#include <stddef.h>
#include "vistoep.h"

// 1 when a personal key is configured for this device.
int  refract_ativo(void);
// Masked key for the Settings row.
const char *refract_mascarada(void);
// Load the saved key and start the background sync (safe to call every frame).
void refract_passo(unsigned agoraMs);
// Save a new personal key (rfk_...). Empty removes it. Starts a sync.
void refract_definir_chave(const char *txt);
// Logout: forget the key and stop syncing.
void refract_esquecer(void);
// Last sync error text, or "".
const char *refract_erro(void);
// 1 while remote data is being applied locally (write hooks must stay quiet).
int  refract_importando(void);

// Raw authenticated JSON helpers for the Lists screen.
char *refract_baixar_json(const char *caminho, int *st);
char *refract_enviar_json(const char *metodo, const char *caminho, const char *corpo,
                          const char *idem, int *st);

// Write-back hooks called by the app when the user changes something.
int refract_empurrar_episodios(const char *imdb, const VistoPar *pares, int n, int visto);
int refract_empurrar_titulo(const char *imdb, const char *tipo, int visto);
int refract_empurrar_progresso(const char *imdb, int temporada, int episodio,
                               double posSeg, double durSeg);
int refract_empurrar_nota(const char *imdb, const char *tipo, int nota);
int refract_empurrar_lista(const char *imdb, const char *tipo, int salvo);

#endif
