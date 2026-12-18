// Refract API (personal key): read watched history and marks into Nuvio.
#ifndef NV_REFRACT_H
#define NV_REFRACT_H

#include <stddef.h>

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

#endif
