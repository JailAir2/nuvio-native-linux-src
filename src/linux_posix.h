// Linux (POSIX) platform helpers for the desktop port: XDG data folder, the
// writable addons.txt, the external player launch and the gamepad bridge.
// Built only with NV_LINUX_DESKTOP and never on Windows.
#ifndef NV_LINUX_POSIX_H
#define NV_LINUX_POSIX_H

#if defined(NV_LINUX_DESKTOP) && !defined(_WIN32)

#include <stddef.h>

// ~/.local/share/nuvio-native-legacy (or $XDG_DATA_HOME/nuvio-native-legacy).
// Created on demand. "" when $HOME is missing.
const char *nv_posix_dados_dir(void);

// First run: copy the bundled <dirArte>/addons.txt into the data folder so the
// list lives outside the read-only AppImage and survives updates.
void nv_posix_dados_preparar(const char *dirArte);

// The addons.txt the app should read: the data folder one when it exists, the
// bundled one otherwise, and <dirArte> when neither exists (app logs it).
const char *nv_posix_addons_dir(const char *dirArte);

// External players, one "pkg<TAB>name" per line, only the installed ones.
int  nv_posix_extplayer_list(char *dst, size_t tam);
// Fork+exec an installed player. `cabs` are "Header: value" lines, one per line.
// 1 = a player was launched, 0 = none available.
int  nv_posix_extplayer_open(const char *url, const char *titulo, const char *pkg,
                             const char *cabs);
// Extra subtitle to hand to the player ("" clears it).
void nv_posix_extplayer_legenda(const char *url);

// Grep-friendly log of the resolved folder, printed once.
void nv_posix_log_caminhos(const char *dirArte);

// --- gamepad ----------------------------------------------------------------
// The UI only reads keys, so a controller must arrive as keys. D-pad drives the
// arrows, A confirms, B goes back (the same mapping Steam Deck users expect).
union SDL_Event;
void nv_posix_gamepad_iniciar(void);
// Rewrite a controller event into the key event the app already handles.
// 1 = the event was rewritten, 0 = leave it alone.
int  nv_posix_gamepad_evento(union SDL_Event *e);
#include <stddef.h>
// Open an http(s) link outside the app: desktop portal, xdg-open, the default
// browser, then the known browsers. 1 = opened; `metodo` gets the name of the
// one that worked. Every attempt goes to /tmp/nuvio.log with its exit code.
int  nv_posix_abrir_url(const char *url, char *metodo, size_t n);

#endif /* NV_LINUX_DESKTOP && !_WIN32 */
#endif /* NV_LINUX_POSIX_H */
