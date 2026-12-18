// Ver discordipc.h.
#include "discordipc.h"
#include "jsw.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

static int fd = -1;

static void fechar(void) {
  if (fd >= 0) close(fd);
  fd = -1;
}

int discipc_vivo(void) { return fd >= 0; }

// Le e descarta o que o Discord mandou. O conteudo nao nos interessa; so
// interessa saber que o cano continua aberto (0 = ele fechou).
static void drenar(void) {
  char buf[2048];
  int i;
  if (fd < 0) return;
  for (i = 0; i < 8; i++) {
    ssize_t n = recv(fd, buf, sizeof buf, MSG_DONTWAIT);
    if (n > 0) continue;
    if (n == 0) { fechar(); return; }
    if (errno == EINTR) continue;
    return;   // EAGAIN: nada na fila
  }
}

static int escrever(const void *p, size_t n) {
  const char *c = (const char *)p;
  while (n) {
    ssize_t k = send(fd, c, n, MSG_NOSIGNAL);
    if (k <= 0) {
      if (k < 0 && errno == EINTR) continue;
      fechar();
      return -1;
    }
    c += k;
    n -= (size_t)k;
  }
  return 0;
}

// op em LE nos 4 primeiros bytes, tamanho em LE nos 4 seguintes.
static int frame(int op, const char *json) {
  unsigned char cab[8];
  size_t n = strlen(json);
  if (fd < 0) return -1;
  cab[0] = (unsigned char)op; cab[1] = 0; cab[2] = 0; cab[3] = 0;
  cab[4] = (unsigned char)(n & 0xff);
  cab[5] = (unsigned char)((n >> 8) & 0xff);
  cab[6] = (unsigned char)((n >> 16) & 0xff);
  cab[7] = (unsigned char)((n >> 24) & 0xff);
  if (escrever(cab, 8) != 0) return -1;
  return escrever(json, n);
}

static int abrirCaminho(const char *caminho) {
  struct sockaddr_un a;
  int s;
  if (strlen(caminho) >= sizeof a.sun_path) return -1;
  s = socket(AF_UNIX, SOCK_STREAM, 0);
  if (s < 0) return -1;
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  snprintf(a.sun_path, sizeof a.sun_path, "%s", caminho);
  if (connect(s, (struct sockaddr *)&a, sizeof a) != 0) { close(s); return -1; }
  fd = s;
  return 0;
}

int discipc_conectar(const char *clientId) {
  static const char *envs[] = { "XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP" };
  char json[400];
  int i, d;
  if (!clientId || !*clientId) return 0;
  if (fd >= 0) return 1;
  // O app do Discord (nativo, flatpak ou snap) publica o soquete em um destes
  // diretorios, sempre com o mesmo nome e indice.
  for (i = 0; i < 10 && fd < 0; i++) {
    char caminho[300];
    snprintf(caminho, sizeof caminho, "/tmp/discord-ipc-%d", i);
    abrirCaminho(caminho);
    for (d = 0; d < (int)(sizeof envs / sizeof envs[0]) && fd < 0; d++) {
      const char *base = getenv(envs[d]);
      if (!base || !*base) continue;
      snprintf(caminho, sizeof caminho, "%s/discord-ipc-%d", base, i);
      abrirCaminho(caminho);
    }
    // Flatpak e snap guardam o soquete numa subpasta do diretorio de runtime.
    for (d = 0; d < (int)(sizeof envs / sizeof envs[0]) && fd < 0; d++) {
      const char *base = getenv(envs[d]);
      if (!base || !*base) continue;
      snprintf(caminho, sizeof caminho, "%s/app/com.discordapp.Discord/discord-ipc-%d", base, i);
      abrirCaminho(caminho);
      snprintf(caminho, sizeof caminho, "%s/snap.discord/discord-ipc-%d", base, i);
      abrirCaminho(caminho);
    }
    if (fd < 0) {
      snprintf(caminho, sizeof caminho, "/run/user/%u/app/com.discordapp.Discord/discord-ipc-%d", (unsigned)getuid(), i);
      abrirCaminho(caminho);
    }
  }
  if (fd < 0) return 0;
  snprintf(json, sizeof json, "{\"v\":1,\"client_id\":\"%s\"}", clientId);
  if (frame(0, json) != 0) return 0;
  drenar();
  if (fd < 0) return 0;
  printf("[discord] cano local of the app open\n");
  fflush(stdout);
  return 1;
}

void discipc_fechar(void) {
  if (fd < 0) return;
  // Fecha o cano com op 2: o Discord some com a atividade na hora.
  frame(2, "{}");
  fechar();
}

int discipc_atividade(int valido, const char *detalhes, const char *estado,
                      long long ini, long long fim, const char *arte,
                      const char *arteTxt) {
  Jsw w;
  char nonce[40];
  static unsigned long seq;
  if (fd < 0) return -1;
  drenar();
  if (fd < 0) return -1;
  snprintf(nonce, sizeof nonce, "%llu", (unsigned long long)time(NULL) * 1000ull + (seq++ % 1000));
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "cmd", "SET_ACTIVITY");
  jsw_cs(&w, "nonce", nonce);
  jsw_chave(&w, "args");
  jsw_obj_ini(&w);
  jsw_ci(&w, "pid", (long long)getpid());
  jsw_chave(&w, "activity");
  if (!valido) {
    jsw_nulo(&w);
  } else {
    jsw_obj_ini(&w);
    // "name" troca a linha de cima do cartao: sem ele o Discord escreve o nome
    // do app ("Nuvio"); com ele, o titulo do que esta tocando.
    jsw_cs(&w, "name", detalhes && detalhes[0] ? detalhes : NULL);
    jsw_cs(&w, "details", detalhes && detalhes[0] ? detalhes : NULL);
    jsw_cs(&w, "state", estado && estado[0] ? estado : NULL);
    jsw_ci(&w, "type", 3);   // 3 = assistindo
    if (ini) {
      jsw_chave(&w, "timestamps");
      jsw_obj_ini(&w);
      jsw_ci(&w, "start", ini);
      if (fim) jsw_ci(&w, "end", fim);
      jsw_obj_fim(&w);
    }
    if (arte && arte[0]) {
      jsw_chave(&w, "assets");
      jsw_obj_ini(&w);
      jsw_cs(&w, "large_image", arte);
      if (arteTxt && arteTxt[0]) jsw_cs(&w, "large_text", arteTxt);
      jsw_obj_fim(&w);
    }
    jsw_obj_fim(&w);
  }
  jsw_obj_fim(&w);
  jsw_obj_fim(&w);
  { int r = frame(1, jsw_texto_final(&w));
    jsw_livre(&w);
    return r; }
}
