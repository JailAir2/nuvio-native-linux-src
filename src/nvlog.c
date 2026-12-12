// ONE FILE WITH THE EVIDENCE (v2.0). Ver nvlog.h.
#include "nvlog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int ativo;
static char caminho[600];

int nv_log_ativo(void) { return ativo; }
const char *nv_log_caminho(void) { return caminho; }

// mkdir -p raso: o caminho tem no maximo tres niveis que podem faltar
// (~/.local, ~/.local/share, ~/.local/share/nuvio-native-legacy).
static void criarPastas(char *p) {
  for (char *q = p + 1; *q; q++) {
    if (*q != '/') continue;
    *q = 0;
    mkdir(p, 0755);
    *q = '/';
  }
  mkdir(p, 0755);
}

void nv_log_iniciar(void) {
  const char *e;
  const char *base;
  char pasta[520];
  if (ativo) return;
  e = getenv("NUVIO_DEBUG_LOG");
  if (!e || !e[0] || !strcmp(e, "0")) return;
  base = getenv("XDG_DATA_HOME");
  if (base && base[0]) snprintf(pasta, sizeof pasta, "%s/nuvio-native-legacy", base);
  else {
    base = getenv("HOME");
    if (!base || !base[0]) return;
    snprintf(pasta, sizeof pasta, "%s/.local/share/nuvio-native-legacy", base);
  }
  criarPastas(pasta);
  snprintf(caminho, sizeof caminho, "%s/p2p-debug.log", pasta);
  // "a": a busca anterior fica no arquivo. Uma execucao por problema.
  if (!freopen(caminho, "a", stdout)) { caminho[0] = 0; return; }
  setvbuf(stdout, NULL, _IOLBF, 0);
  ativo = 1;
  printf("\n===== nuvio p2p-debug start =====\n");
  printf("[debug-log] arquivo=%s\n", caminho);
  fflush(stdout);
}
