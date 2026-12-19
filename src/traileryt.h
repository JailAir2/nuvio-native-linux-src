// Resolve YouTube trailer IDs to direct video URLs that libmpv can play
// inside the app. Linux desktop only.
#ifndef NV_TRAILERYT_H
#define NV_TRAILERYT_H

#include <stddef.h>

#define TRAILERYT_IDLE   0
#define TRAILERYT_WORK   1
#define TRAILERYT_READY  2
#define TRAILERYT_FAIL  -1

// Start resolving `id` in a worker thread. Calling again for the same ID while
// it is working or ready does nothing. A failed ID can be requested again.
void traileryt_pedir(const char *id);

// Current state for `id` (TRAILERYT_*). An ID that is not the current request
// reads as TRAILERYT_IDLE.
int traileryt_estado(const char *id);

// Copy the resolved direct URL into `dst` when ready. Returns 1 on success.
int traileryt_copiar(const char *id, char *dst, size_t tam);

#endif
