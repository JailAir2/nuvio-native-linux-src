#include "traileryt.h"
#include "mediaurl.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static pthread_mutex_t g_trava = PTHREAD_MUTEX_INITIALIZER;
static char g_id[32];
static char g_url[NV_MEDIA_URL_MAX];
static int g_estado = TRAILERYT_IDLE;
static unsigned g_geracao;

typedef struct {
  char id[32];
  unsigned geracao;
} TrabalhoYt;

static int idValido(const char *id) {
  size_t n, i;
  if (!id) return 0;
  n = strlen(id);
  if (n < 6 || n > 24) return 0;
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)id[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
  }
  return 1;
}

static int ferramenta(const char *env, const char *nome, char *dst, size_t tam) {
  const char *v = getenv(env);
  char exe[PATH_MAX];
  ssize_t n;
  char *barra;
  if (v && v[0]) {
    snprintf(dst, tam, "%s", v);
    if (access(dst, X_OK) == 0) return 1;
  }
  n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  if (n <= 0) return 0;
  exe[n] = 0;
  barra = strrchr(exe, '/');
  if (!barra) return 0;
  *barra = 0;
  snprintf(dst, tam, "%s/%s", exe, nome);
  return access(dst, X_OK) == 0;
}

static int resolverYoutube(const char *id, char *dst, size_t tam) {
  char ytdlp[PATH_MAX], qjs[PATH_MAX], runtime[PATH_MAX + 16];
  char url[128], saida[NV_MEDIA_URL_MAX];
  int pfd[2], st = 0;
  pid_t pid;
  size_t usado = 0;
  ssize_t r;

  if (!ferramenta("NUVIO_YTDLP", "yt-dlp", ytdlp, sizeof ytdlp) ||
      !ferramenta("NUVIO_QJS", "qjs", qjs, sizeof qjs)) {
    printf("[trailer] youtube in-app unavailable: yt-dlp or qjs missing\n");
    fflush(stdout);
    return 0;
  }
  if (pipe(pfd) != 0) return 0;
  snprintf(runtime, sizeof runtime, "quickjs:%s", qjs);
  snprintf(url, sizeof url, "https://www.youtube.com/watch?v=%s", id);
  pid = fork();
  if (pid < 0) {
    close(pfd[0]); close(pfd[1]);
    return 0;
  }
  if (pid == 0) {
    int nulo = open("/dev/null", O_WRONLY);
    close(pfd[0]);
    if (dup2(pfd[1], STDOUT_FILENO) < 0) _exit(126);
    close(pfd[1]);
    if (nulo >= 0) {
      dup2(nulo, STDERR_FILENO);
      close(nulo);
    }
    unsetenv("LD_LIBRARY_PATH");
    alarm(25);
    execl(ytdlp, ytdlp, "--no-js-runtimes", "--js-runtimes", runtime,
          "-f", "18/best[height<=720][ext=mp4]/best", "-g", url, (char *)NULL);
    _exit(127);
  }
  close(pfd[1]);
  while (usado + 1 < sizeof saida) {
    r = read(pfd[0], saida + usado, sizeof saida - 1 - usado);
    if (r > 0) { usado += (size_t)r; continue; }
    if (r < 0 && errno == EINTR) continue;
    break;
  }
  close(pfd[0]);
  while (waitpid(pid, &st, 0) < 0) {
    if (errno != EINTR) { st = -1; break; }
  }
  saida[usado] = 0;
  { char *nl = strchr(saida, '\n'); if (nl) *nl = 0; }
  while (usado > 0 && (saida[usado - 1] == '\r' || saida[usado - 1] == ' ' ||
                       saida[usado - 1] == '\t')) saida[--usado] = 0;
  if (!WIFEXITED(st) || WEXITSTATUS(st) != 0 || strncmp(saida, "http", 4) != 0) {
    printf("[trailer] youtube in-app resolve failed (status %d, out %u)\n",
           WIFEXITED(st) ? WEXITSTATUS(st) : -1, (unsigned)usado);
    fflush(stdout);
    return 0;
  }
  snprintf(dst, tam, "%s", saida);
  return 1;
}

static void *trabalho(void *arg) {
  TrabalhoYt *t = (TrabalhoYt *)arg;
  char url[NV_MEDIA_URL_MAX];
  int ok = resolverYoutube(t->id, url, sizeof url);
  pthread_mutex_lock(&g_trava);
  if (t->geracao == g_geracao) {
    if (ok) {
      snprintf(g_url, sizeof g_url, "%s", url);
      g_estado = TRAILERYT_READY;
    } else {
      g_url[0] = 0;
      g_estado = TRAILERYT_FAIL;
    }
  }
  pthread_mutex_unlock(&g_trava);
  free(t);
  return NULL;
}

void traileryt_pedir(const char *id) {
  pthread_t th;
  TrabalhoYt *t;
  if (!idValido(id)) return;
  pthread_mutex_lock(&g_trava);
  if (!strcmp(g_id, id) && (g_estado == TRAILERYT_WORK || g_estado == TRAILERYT_READY)) {
    pthread_mutex_unlock(&g_trava);
    return;
  }
  g_geracao++;
  snprintf(g_id, sizeof g_id, "%s", id);
  g_url[0] = 0;
  g_estado = TRAILERYT_WORK;
  t = (TrabalhoYt *)calloc(1, sizeof *t);
  if (t) {
    snprintf(t->id, sizeof t->id, "%s", id);
    t->geracao = g_geracao;
    if (pthread_create(&th, NULL, trabalho, t) == 0) {
      pthread_detach(th);
    } else {
      free(t);
      g_estado = TRAILERYT_FAIL;
    }
  } else {
    g_estado = TRAILERYT_FAIL;
  }
  pthread_mutex_unlock(&g_trava);
}

int traileryt_estado(const char *id) {
  int e = TRAILERYT_IDLE;
  if (!id) return e;
  pthread_mutex_lock(&g_trava);
  if (!strcmp(g_id, id)) e = g_estado;
  pthread_mutex_unlock(&g_trava);
  return e;
}

int traileryt_copiar(const char *id, char *dst, size_t tam) {
  int ok = 0;
  if (!id || !dst || tam == 0) return 0;
  pthread_mutex_lock(&g_trava);
  if (!strcmp(g_id, id) && g_estado == TRAILERYT_READY && g_url[0]) {
    snprintf(dst, tam, "%s", g_url);
    ok = 1;
  }
  pthread_mutex_unlock(&g_trava);
  return ok;
}
