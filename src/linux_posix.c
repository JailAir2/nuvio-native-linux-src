// Linux (POSIX) platform layer, the counterpart of win32/win_sys.c.
//
// Everything the Windows fork solved with Win32 lives here instead:
//   * save folder  -> XDG data dir, never the read-only AppImage
//   * addons.txt   -> seeded from the bundle on first run, then user owned
//   * external player -> fork/exec of mpv, vlc, or their Flatpak builds
//   * headers and User-Agent are passed to the player, not dropped
// Clipboard and keyboard already go through SDL2 (teclado.c), so Ctrl+V works
// on X11, Wayland and Gamescope without anything here.
#include "linux_posix.h"

#if defined(NV_LINUX_DESKTOP) && !defined(_WIN32)

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define NV_APP_PASTA "nuvio-native-legacy"

static char pastaDados[512];
static int  pastaPronta;

static int mkdirp(const char *caminho) {
  char tmp[512];
  size_t i, n;
  if (!caminho || !*caminho) return -1;
  n = strlen(caminho);
  if (n >= sizeof tmp) return -1;
  memcpy(tmp, caminho, n + 1);
  for (i = 1; i < n; i++) {
    if (tmp[i] != '/') continue;
    tmp[i] = 0;
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
    tmp[i] = '/';
  }
  if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
  return 0;
}

const char *nv_posix_dados_dir(void) {
  const char *base;
  int n;
  if (pastaPronta) return pastaDados;
  base = getenv("XDG_DATA_HOME");
  if (base && base[0] == '/') {
    n = snprintf(pastaDados, sizeof pastaDados, "%s/%s", base, NV_APP_PASTA);
  } else {
    const char *home = getenv("HOME");
    if (!home || !*home) { pastaDados[0] = 0; pastaPronta = 1; return pastaDados; }
    n = snprintf(pastaDados, sizeof pastaDados, "%s/.local/share/%s", home, NV_APP_PASTA);
  }
  if (n <= 0 || n >= (int)sizeof pastaDados) pastaDados[0] = 0;
  pastaPronta = 1;
  return pastaDados;
}

static int copiarArquivo(const char *de, const char *para) {
  char buf[8192];
  size_t lidos;
  FILE *in = fopen(de, "rb");
  FILE *out;
  if (!in) return 0;
  out = fopen(para, "wb");
  if (!out) { fclose(in); return 0; }
  while ((lidos = fread(buf, 1, sizeof buf, in)) > 0) {
    if (fwrite(buf, 1, lidos, out) != lidos) { fclose(in); fclose(out); return 0; }
  }
  fclose(in);
  return fclose(out) == 0;
}

void nv_posix_dados_preparar(const char *dirArte) {
  const char *pasta = nv_posix_dados_dir();
  char destino[600], origem[600];
  if (!pasta || !*pasta) {
    printf("[linux] without $HOME: settings and add-ons not vao persistir\n");
    return;
  }
  if (mkdirp(pasta) != 0) {
    printf("[linux] not consegui criar %s: %s\n", pasta, strerror(errno));
    return;
  }
  snprintf(destino, sizeof destino, "%s/addons.txt", pasta);
  if (access(destino, R_OK) == 0) return;   // ja existe: lista do usuario manda
  if (!dirArte || !*dirArte) return;
  snprintf(origem, sizeof origem, "%s/addons.txt", dirArte);
  if (access(origem, R_OK) != 0) return;    // pacote sem lista: nada a semear
  if (copiarArquivo(origem, destino))
    printf("[linux] add-ons.txt semeado: %s -> %s\n", origem, destino);
  else
    printf("[linux] fails to the semear add-ons.txt in %s\n", destino);
}

const char *nv_posix_addons_dir(const char *dirArte) {
  const char *pasta = nv_posix_dados_dir();
  static char caminho[600];
  if (pasta && *pasta) {
    snprintf(caminho, sizeof caminho, "%s/addons.txt", pasta);
    if (access(caminho, R_OK) == 0) return pasta;
  }
  return dirArte;
}

void nv_posix_log_caminhos(const char *dirArte) {
  printf("[linux] data=%s\n", nv_posix_dados_dir());
  printf("[linux] art=%s\n", dirArte && *dirArte ? dirArte : "(nenhum)");
  fflush(stdout);
}

// --- player externo ---------------------------------------------------------

static int existeBinario(const char *nome) {
  const char *path = getenv("PATH");
  char buf[600];
  if (!nome || !*nome) return 0;
  if (strchr(nome, '/')) return access(nome, X_OK) == 0;
  if (!path) return 0;
  while (*path) {
    const char *fim = strchr(path, ':');
    size_t n = fim ? (size_t)(fim - path) : strlen(path);
    if (n == 0) snprintf(buf, sizeof buf, "./%s", nome);
    else snprintf(buf, sizeof buf, "%.*s/%s", (int)n, path, nome);
    if (access(buf, X_OK) == 0) return 1;
    if (!fim) break;
    path = fim + 1;
  }
  return 0;
}

static int flatpakInstalado(const char *app) {
  char buf[600];
  const char *home = getenv("HOME");
  if (!existeBinario("flatpak")) return 0;
  if (access("/var/lib/flatpak/app", F_OK) == 0) {
    snprintf(buf, sizeof buf, "/var/lib/flatpak/app/%s", app);
    if (access(buf, F_OK) == 0) return 1;
  }
  if (home && *home) {
    snprintf(buf, sizeof buf, "%s/.local/share/flatpak/app/%s", home, app);
    if (access(buf, F_OK) == 0) return 1;
  }
  return 0;
}

// Quatro alvos, na ordem em que o app tenta abrir: mpv nativo, VLC nativo,
// mpv do Flatpak, VLC do Flatpak. `pkg` e o que a interface guarda.
static const struct { const char *pkg; const char *nome; } alvos[] = {
  { "mpv",                    "mpv" },
  { "vlc",                    "VLC" },
  { "flatpak:io.mpv.Mpv",     "mpv (Flatpak)" },
  { "flatpak:org.videolan.VLC", "VLC (Flatpak)" },
};

static int alvoInstalado(const char *pkg) {
  size_t i;
  for (i = 0; i < sizeof alvos / sizeof alvos[0]; i++) {
    if (!pkg || strcmp(pkg, alvos[i].pkg)) continue;
    if (!strncmp(pkg, "flatpak:", 8)) return flatpakInstalado(pkg + 8);
    return existeBinario(pkg);
  }
  return 0;
}

int nv_posix_extplayer_list(char *dst, size_t tam) {
  size_t i, usado = 0;
  if (!dst || !tam) return 0;
  dst[0] = 0;
  for (i = 0; i < sizeof alvos / sizeof alvos[0]; i++) {
    int n;
    if (!alvoInstalado(alvos[i].pkg)) continue;
    n = snprintf(dst + usado, tam - usado, "%s%s\t%s",
                 usado ? "\n" : "", alvos[i].pkg, alvos[i].nome);
    if (n <= 0 || (size_t)n >= tam - usado) break;
    usado += (size_t)n;
  }
  return usado > 0;
}

static char legendaAtual[2048];

void nv_posix_extplayer_legenda(const char *url) {
  snprintf(legendaAtual, sizeof legendaAtual, "%s", url ? url : "");
}

// "Header: valor\r\nHeader2: valor2" -> "Header: valor,Header2: valor2", que e a
// forma que o mpv (--http-header-fields) e o VLC (--http-referrer) entendem.
static void juntarCabecalhos(const char *cabs, char *dst, size_t tam) {
  size_t usado = 0;
  const char *p = cabs;
  if (!dst || !tam) return;
  dst[0] = 0;
  while (p && *p && usado + 2 < tam) {
    const char *fim = p + strcspn(p, "\r\n");
    if (fim > p && strchr(p, ':')) {
      size_t n = (size_t)(fim - p);
      if (usado) dst[usado++] = ',';
      if (n > tam - usado - 1) n = tam - usado - 1;
      memcpy(dst + usado, p, n);
      usado += n;
      dst[usado] = 0;
    }
    p = fim + strspn(fim, "\r\n");
  }
}

// Valor de um cabecalho, "" quando ausente.
static void valorCabecalho(const char *cabs, const char *chave, char *dst, size_t tam) {
  const char *p = cabs;
  size_t n = strlen(chave);
  if (dst && tam) dst[0] = 0;
  while (p && *p) {
    const char *fim = p + strcspn(p, "\r\n");
    if (!strncasecmp(p, chave, n) && p[n] == ':') {
      const char *v = p + n + 1;
      while (*v == ' ') v++;
      snprintf(dst, tam, "%.*s", (int)(fim - v), v);
      return;
    }
    p = fim + strspn(fim, "\r\n");
  }
}

int nv_posix_extplayer_open(const char *url, const char *titulo, const char *pkg,
                            const char *cabs) {
  char cab[2048], ua[512], ref[512];
  const char *alvo = (pkg && *pkg) ? pkg : NULL;
  const char *argv[1];
  int argc = 0, fds[2];
  pid_t pid;

  if (!url || !*url) return 0;
  if (!alvo || !alvoInstalado(alvo)) {
    size_t i;
    alvo = NULL;
    for (i = 0; i < sizeof alvos / sizeof alvos[0]; i++)
      if (alvoInstalado(alvos[i].pkg)) { alvo = alvos[i].pkg; break; }
    if (!alvo) return 0;
  }
  juntarCabecalhos(cabs, cab, sizeof cab);
  valorCabecalho(cabs, "User-Agent", ua, sizeof ua);
  valorCabecalho(cabs, "Referer", ref, sizeof ref);

  (void)argv;
  (void)argc;

  {
    const char *a[24];
    int n = 0;
    char tituloBuf[300];
    snprintf(tituloBuf, sizeof tituloBuf, "%s", titulo && *titulo ? titulo : "");
    if (!strcmp(alvo, "mpv")) {
      a[n++] = "mpv";
      a[n++] = "--fullscreen";
      a[n++] = "--force-window=yes";
      a[n++] = "--no-terminal";
      a[n++] = "--really-quiet";
      a[n++] = "--keep-open=no";
      if (cab[0]) { a[n++] = "--http-header-fields"; a[n++] = cab; }
      if (ua[0]) { a[n++] = "--user-agent"; a[n++] = ua; }
      if (tituloBuf[0]) { a[n++] = "--force-media-title"; a[n++] = tituloBuf; }
      if (legendaAtual[0]) { a[n++] = "--sub-file"; a[n++] = legendaAtual; }
      a[n++] = url;
    } else if (!strcmp(alvo, "flatpak:io.mpv.Mpv")) {
      a[n++] = "flatpak"; a[n++] = "run"; a[n++] = "io.mpv.Mpv";
      a[n++] = "--fullscreen";
      a[n++] = "--force-window=yes";
      a[n++] = "--no-terminal";
      if (cab[0]) { a[n++] = "--http-header-fields"; a[n++] = cab; }
      if (ua[0]) { a[n++] = "--user-agent"; a[n++] = ua; }
      if (tituloBuf[0]) { a[n++] = "--force-media-title"; a[n++] = tituloBuf; }
      if (legendaAtual[0]) { a[n++] = "--sub-file"; a[n++] = legendaAtual; }
      a[n++] = url;
    } else if (!strcmp(alvo, "vlc")) {
      a[n++] = "vlc";
      a[n++] = "--fullscreen";
      a[n++] = "--play-and-exit";
      if (ua[0]) { a[n++] = "--http-user-agent"; a[n++] = ua; }
      if (ref[0]) { a[n++] = "--http-referrer"; a[n++] = ref; }
      if (legendaAtual[0]) { a[n++] = "--sub-file"; a[n++] = legendaAtual; }
      a[n++] = url;
    } else {
      a[n++] = "flatpak"; a[n++] = "run"; a[n++] = "org.videolan.VLC";
      a[n++] = "--fullscreen";
      a[n++] = "--play-and-exit";
      if (ua[0]) { a[n++] = "--http-user-agent"; a[n++] = ua; }
      if (ref[0]) { a[n++] = "--http-referrer"; a[n++] = ref; }
      if (legendaAtual[0]) { a[n++] = "--sub-file"; a[n++] = legendaAtual; }
      a[n++] = url;
    }
    a[n] = NULL;

    if (pipe(fds) != 0) return 0;
    pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return 0; }
    if (pid == 0) {
      int devnull;
      char err;
      close(fds[0]);
      devnull = open("/dev/null", O_RDONLY);
      if (devnull >= 0) { dup2(devnull, STDIN_FILENO); close(devnull); }
      setsid();   // sobrevive ao app fechar
      execvp(a[0], (char *const *)a);
      err = (char)errno;
      if (write(fds[1], &err, 1) != 1) { /* nada a fazer */ }
      _exit(127);
    }
    close(fds[1]);
    {
      char err = 0;
      ssize_t r = read(fds[0], &err, 1);
      close(fds[0]);
      if (r > 0) {
        // exec falhou: recolhe o filho e diz que nao abriu.
        waitpid(pid, NULL, 0);
        printf("[linux] player '%s' did not open: %s\n", alvo, strerror(err ? err : ENOENT));
        return 0;
      }
    }
    waitpid(pid, NULL, WNOHANG);   // ja saiu? limpa sem bloquear
    printf("[linux] player external: %s\n", alvo);
    return 1;
  }
}

// --- gamepad ----------------------------------------------------------------
// O SDL2 do Linux entrega controle como evento de controle, e o app so le
// teclas. Traduzir aqui, num ponto so, vale para todas as telas: nada de
// duplicar o mapeamento em cada modulo.
//
// O CONTROLE DO DECK NAO E O UNICO: no Desktop Mode o controle interno chega
// pelo Steam Input como TECLADO (por isso "funcionava"), e um DualShock 4
// ligado por Bluetooth/USB chega como um SDL GameController DE VERDADE — outro
// dispositivo, que nao precisa ser o joystick 0. A v1.3 nem inicializava o
// subsistema de controle (SDL_Init pede so VIDEO) e abria no maximo quatro,
// entao o PS4 nao fazia nada. Aqui: inicializa o subsistema, abre TODOS os
// joysticks (mapeados como GameController e, se o SDL nao tiver o mapeamento,
// como joystick cru), e o stick esquerdo tambem anda.
#include <SDL2/SDL.h>
#include "nvlog.h"
#include "esmaecer.h"
#include "teclado.h"
#include "app.h"

#define NV_MAX_JOY 8
// v2.1: ZONA MORTA MEDIDA NO DECK. O log do dono mostrava o eixo 1 parado em
// 340..467, e o eixo que ele usa de verdade nao voltava ao centro: com a zona
// antiga (12000) o stick nao disparava sozinho, mas o valor de descanso tambem
// nao rearmava a direcao, e cada evento virava passo.
#define NV_EIXO_ZONA 8000        // ~24% de 32767: abaixo disto o stick nao anda
#define NV_EIXO_VOLTA 3000       // tem de voltar abaixo disto para andar de novo
// v2.1: SEM REPETICAO AUTOMATICA. Segurar o stick da UM passo, e outro so
// depois de voltar ao centro. Quem quer andar depressa usa o D-pad.
#define NV_PASSO_MESMO_QUADRO_MS 20u   // um passo por quadro: stick e botao nao somam
// v2.8: NO DESKTOP MODE O STEAM INPUT ESPELHA O CONTROLE. O DualShock 4 por
// Bluetooth chega como "PS4 Controller" e outra vez como "Steam Virtual
// Gamepad": o mesmo aperto vinha por dois controles abertos e virava DOIS
// passos (log do dono, 11/12: CONTROLLERDOWN which=1 e which=2 no mesmo ms).
// Uma tecla dada ha menos disto e a mesma: o espelho nao repete o passo.
#define NV_PASSO_ESPELHO_MS 50u
static SDL_Keycode teclaPassoUltima;
static Uint32 teclaPassoMs;
static int passoEspelhado(SDL_Keycode sym) {
  Uint32 agora = SDL_GetTicks();
  if (sym == teclaPassoUltima && (Uint32)(agora - teclaPassoMs) < NV_PASSO_ESPELHO_MS) return 1;
  teclaPassoUltima = sym;
  teclaPassoMs = agora;
  return 0;
}

static SDL_GameController *joy[NV_MAX_JOY];   // mapeados: botoes e eixos nomeados
static SDL_Joystick *joyCru[NV_MAX_JOY];      // sem mapeamento: so hat e botoes crus
// v1.8: ESTADO POR APARELHO, POR DIRECAO. Um aperto so vale uma vez: o botao
// (ou o stick) precisa VOLTAR ao neutro para andar de novo. E aqui que o
// D-pad do Deck deixava de pular dois itens.
static Uint8 btnUlt[NV_MAX_JOY][SDL_CONTROLLER_BUTTON_MAX];
static Sint32 eixoUlt[NV_MAX_JOY][2];         // ultimo passo do stick por eixo (-1/0/1)
static Uint32 passoMs;                        // instante do ultimo passo dado
static int passoDeBotao;                      // 1 = esse passo veio de botao ou hat
static Uint8 btnCru[NV_MAX_JOY][32];          // botoes do joystick cru (Cross/Options/...)
static Uint8 hatUlt[NV_MAX_JOY];              // ultimo hat de cada joystick cru

// Diagnostico temporario: NUVIO_GAMEPAD_LOG=1 imprime CADA evento do controle
// (aparelho, tipo, eixo/hat/botao, valor e instante) para medir um aperto.
static int logPad(void) {
  static int v = -1;
  if (v < 0) { const char *s = getenv("NUVIO_GAMEPAD_LOG"); v = s && s[0] == '1'; }
  // v2.0: o mesmo registro do arquivo de evidencia (NUVIO_DEBUG_LOG=1) liga
  // este log, para um teste so trazer os dois lados (controle e navegacao).
  return v || nv_log_ativo();
}
static void logEvento(const SDL_Event *e) {
  if (!logPad()) return;
  switch (e->type) {
    case SDL_CONTROLLERAXISMOTION:
    case SDL_JOYAXISMOTION:
      // v2.1: eixo NAO se registra a 60 Hz. So o passo que o stick gerou entra
      // no log, em eventoEixo ("[gamepad] stick ...").
      break;
    case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
      printf("[gamepad-log] t=%u %s which=%u button=%d\n", SDL_GetTicks(),
             e->type == SDL_CONTROLLERBUTTONDOWN ? "CONTROLLERDOWN" : "CONTROLLERUP",
             (unsigned)e->cbutton.which, e->cbutton.button); break;
    case SDL_JOYHATMOTION:
      printf("[gamepad-log] t=%u JOYHAT which=%u hat=%d valor=%d\n",
             SDL_GetTicks(), (unsigned)e->jhat.which, e->jhat.hat, e->jhat.value); break;
    case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP:
      printf("[gamepad-log] t=%u %s which=%u button=%d\n", SDL_GetTicks(),
             e->type == SDL_JOYBUTTONDOWN ? "JOYDOWN" : "JOYUP",
             (unsigned)e->jbutton.which, e->jbutton.button); break;
    default: break;
  }
  fflush(stdout);
}
// Indice do controle mapeado dono deste instance id (-1 se nao for um deles).
static int slotDe(Uint32 which) {
  for (int i = 0; i < NV_MAX_JOY; i++)
    if (joy[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(joy[i])) == (SDL_JoystickID)which)
      return i;
  return -1;
}

static int indiceLivre(void) {
  int i;
  for (i = 0; i < NV_MAX_JOY; i++) if (!joy[i]) return i;
  return -1;
}

static void abrirJoy(int indice) {
  int livre;
  SDL_Joystick *j;
  if (indice < 0) return;
  // Ja aberto? O SDL numera o dispositivo, e o instance id e outro: abrir de
  // novo duplicaria todo aperto.
  if (SDL_IsGameController(indice)) {
    SDL_GameController *g = SDL_GameControllerOpen(indice);
    if (g) {
      livre = indiceLivre();
      if (livre < 0) { SDL_GameControllerClose(g); return; }
      joy[livre] = g;
      printf("[gamepad] %s (controle mapeado)\n", SDL_GameControllerName(g));
      fflush(stdout);
      return;
    }
    printf("[gamepad] %s: SDL did not open (%s)\n", SDL_JoystickNameForIndex(indice), SDL_GetError());
  }
  j = SDL_JoystickOpen(indice);
  if (!j) {
    printf("[gamepad] joystick %d did not open (%s)\n", indice, SDL_GetError());
    fflush(stdout);
    return;
  }
  for (livre = 0; livre < NV_MAX_JOY; livre++) if (!joyCru[livre]) break;
  if (livre >= NV_MAX_JOY) { SDL_JoystickClose(j); return; }
  joyCru[livre] = j;
  hatUlt[livre] = 0;
  printf("[gamepad] %s (%d eixos, %d botoes; without mapeamento, uso hat and botoes)\n",
         SDL_JoystickName(j), SDL_JoystickNumAxes(j), SDL_JoystickNumButtons(j));
  fflush(stdout);
}

void nv_posix_gamepad_iniciar(void) {
  int i, n;
  // SEM ISTO NAO HA CONTROLE NENHUM: o SDL_Init de main.c pede so VIDEO, e o
  // subsistema de controle precisa ser inicializado a parte.
  if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
    printf("[gamepad] subsistema of controle unavailable: %s\n", SDL_GetError());
    fflush(stdout);
    return;
  }
  SDL_GameControllerEventState(SDL_ENABLE);
  SDL_JoystickEventState(SDL_ENABLE);
  n = SDL_NumJoysticks();
  printf("[gamepad] %d joystick(s) visivel(is)\n", n);
  for (i = 0; i < n; i++) abrirJoy(i);
  fflush(stdout);
}

// D-pad -> setas, A -> Enter, B/BACK -> Escape (main.c converte para AC_BACK),
// START -> Enter, Y -> Backspace. Sem isso o controle do Steam Deck nao navega.
static int teclaDe(int botao, SDL_Keycode *sym, SDL_Scancode *sc) {
  switch (botao) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP:    *sym = SDLK_UP;     *sc = SDL_SCANCODE_UP; return 1;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  *sym = SDLK_DOWN;   *sc = SDL_SCANCODE_DOWN; return 1;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  *sym = SDLK_LEFT;   *sc = SDL_SCANCODE_LEFT; return 1;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: *sym = SDLK_RIGHT;  *sc = SDL_SCANCODE_RIGHT; return 1;
    // DualShock 4: Cross e A, Circle e B, Options e START, Share e BACK.
    case SDL_CONTROLLER_BUTTON_A:          *sym = SDLK_RETURN; *sc = SDL_SCANCODE_RETURN; return 1;
    case SDL_CONTROLLER_BUTTON_START:      *sym = SDLK_RETURN; *sc = SDL_SCANCODE_RETURN; return 1;
    case SDL_CONTROLLER_BUTTON_B:          *sym = SDLK_ESCAPE; *sc = SDL_SCANCODE_ESCAPE; return 1;
    case SDL_CONTROLLER_BUTTON_BACK:       *sym = SDLK_ESCAPE; *sc = SDL_SCANCODE_ESCAPE; return 1;
    case SDL_CONTROLLER_BUTTON_Y:          *sym = SDLK_BACKSPACE; *sc = SDL_SCANCODE_BACKSPACE; return 1;
    // v3.1: o botao OESTE (Quadrado do DualShock, X do Xbox). Com o teclado
    // da tela aberto ele apaga um caractere (Backspace); sem ele ele volta
    // a F11 e alterna a tela cheia. A escolha e feita aqui, antes de virar
    // tecla, para nao depender de main.c.
    case SDL_CONTROLLER_BUTTON_X:
      if (app_teclado_na_tela()) {
        printf("[gamepad] X -> %s (teclado=%d)\n", "BACKSPACE", 1);
        *sym = SDLK_BACKSPACE; *sc = SDL_SCANCODE_BACKSPACE;
      } else {
        printf("[gamepad] X -> %s (teclado=%d)\n", "F11", 0);
        *sym = SDLK_F11; *sc = SDL_SCANCODE_F11;
      }
      return 1;
    // v2.9: L1/LB e R1/RB andam entre os chips do topo dos menus.
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  *sym = SDLK_LEFTBRACKET;  *sc = SDL_SCANCODE_LEFTBRACKET;  return 1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: *sym = SDLK_RIGHTBRACKET; *sc = SDL_SCANCODE_RIGHTBRACKET; return 1;
    default: return 0;
  }
}

static void virarTecla(SDL_Event *e, Uint32 tipo, SDL_Keycode sym) {
  SDL_zero(*e);
  e->type = tipo;
  e->key.state = tipo == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
  e->key.repeat = 0;
  e->key.keysym.sym = sym;
  e->key.keysym.scancode = SDL_GetScancodeFromKey(sym);
}

// Um passo do stick: entrega o par DOWN/UP, que e o que a navegacao por teclado
// ja entende (mesmo caminho das setas). O UP vai na fila para o proximo laco.
static int passoDoStick(SDL_Event *e, SDL_Keycode sym) {
  SDL_Event solta;
  virarTecla(e, SDL_KEYDOWN, sym);
  virarTecla(&solta, SDL_KEYUP, sym);
  SDL_PushEvent(&solta);
  return 1;
}

// Stick esquerdo -> setas. UMA direcao = UM passo (v2.1). O stick precisa
// voltar abaixo de NV_EIXO_VOLTA para armar a mesma direcao outra vez; nao ha
// repeticao automatica, e o passo do stick nunca cai no mesmo quadro de um
// passo de botao (o log do dono mostrou os dois somando).
static int eventoEixo(SDL_Event *e) {
  int v = e->caxis.value, ax;
  int dir = v > NV_EIXO_ZONA ? 1 : v < -NV_EIXO_ZONA ? -1 : 0;
  SDL_Keycode menos, mais;
  Uint32 agora = SDL_GetTicks();
  int sl = slotDe(e->caxis.which);
  if (sl < 0) return 1;
  if (e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) { ax = 0; menos = SDLK_LEFT; mais = SDLK_RIGHT; }
  else if (e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) { ax = 1; menos = SDLK_UP; mais = SDLK_DOWN; }
  else return 1;   // outros eixos nao navegam
  // Voltou perto do centro: arma a direcao para o proximo aperto.
  if (v > -NV_EIXO_VOLTA && v < NV_EIXO_VOLTA) eixoUlt[sl][ax] = 0;
  if (dir == 0) return 1;                      // dentro da zona morta: nada
  if (eixoUlt[sl][ax] == dir) return 1;        // segurado: sem rajada
  if (passoDeBotao && agora - passoMs < NV_PASSO_MESMO_QUADRO_MS) return 1;
  eixoUlt[sl][ax] = dir;
  if (passoEspelhado(dir > 0 ? mais : menos)) return 1;   // v2.8: controle espelhado
  passoMs = agora; passoDeBotao = 0;
  if (logPad())
    printf("[gamepad] stick eixo=%d valor=%d dir=%d t=%u\n", ax, v, dir, (unsigned)agora);
  return passoDoStick(e, dir > 0 ? mais : menos);
}

// Joystick sem mapeamento (o SDL nao conhece o modelo): hat 0 e os primeiros
// botoes, que e onde o DualShock 4 cai quando nao ha mapeamento. O hat so
// entrega o estado: comparo com o anterior para saber o que apertou/soltou.
#define NV_HAT_CIMA    0x01
#define NV_HAT_DIREITA 0x02
#define NV_HAT_BAIXO   0x04
#define NV_HAT_ESQ     0x08
static int eventoHat(SDL_Event *e) {
  static const struct { Uint8 bit; SDL_Keycode sym; } DIRS[] = {
    { NV_HAT_CIMA, SDLK_UP }, { NV_HAT_BAIXO, SDLK_DOWN },
    { NV_HAT_ESQ, SDLK_LEFT }, { NV_HAT_DIREITA, SDLK_RIGHT },
  };
  int i, k;
  if (e->jhat.hat != 0) return 1;
  for (k = 0; k < NV_MAX_JOY; k++)
    if (joyCru[k] && SDL_JoystickInstanceID(joyCru[k]) == e->jhat.which) break;
  if (k >= NV_MAX_JOY) return 0;
  for (i = 0; i < 4; i++) {
    int antes = (hatUlt[k] & DIRS[i].bit) != 0;
    int agora = (e->jhat.value & DIRS[i].bit) != 0;
    if (antes == agora) continue;
    hatUlt[k] = (Uint8)((hatUlt[k] & ~DIRS[i].bit) | (agora ? DIRS[i].bit : 0));
    virarTecla(e, agora ? SDL_KEYDOWN : SDL_KEYUP, DIRS[i].sym);
    if (agora) {   // o UP do mesmo passo vai na fila; o resto espera o proximo evento
      SDL_Event solta;
      virarTecla(&solta, SDL_KEYUP, DIRS[i].sym);
      SDL_PushEvent(&solta);
      passoMs = SDL_GetTicks(); passoDeBotao = 1;
    }
    return 1;
  }
  return 1;
}

// v2.21: O CONTROLE CONTA COMO GENTE. Toda entrada que muda a selecao, abre
// uma tela ou clica usa o MESMO relogio da tecla e do ponteiro (esmaecer_entrada,
// esmaecer.h), e renova o pedido de "nao apagar a tela" do sistema. Nao ha um
// segundo relogio: quem manda no descanso continua sendo um so.
static int atividadeControle(const SDL_Event *e) {
  int age = 0;
  switch (e->type) {
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_JOYBUTTONDOWN:
      age = 1; break;
    case SDL_JOYHATMOTION:
      if (e->jhat.value == 0) return 0;   // soltar o hat nao e atividade
      age = 1; break;
    case SDL_CONTROLLERAXISMOTION:
      if (e->caxis.value > -NV_EIXO_ZONA && e->caxis.value < NV_EIXO_ZONA) return 0;
      break;
    default: return 0;
  }
  SDL_DisableScreenSaver();   // renova o inibidor de ociosidade do sistema
  return esmaecer_entrada(SDL_GetTicks(), age);
}

int nv_posix_gamepad_evento(union SDL_Event *ev) {
  SDL_Event *e = (SDL_Event *)ev;
  SDL_Keycode sym;
  SDL_Scancode sc;
  int i;
  if (!e) return 0;
  logEvento(e);
  // Acordou a tela: o aperto so acorda, como a primeira tecla (esmaecer.h).
  if (atividadeControle(e)) return 1;
  if (e->type == SDL_CONTROLLERDEVICEADDED) { abrirJoy(e->cdevice.which); return 1; }
  if (e->type == SDL_JOYDEVICEADDED) {
    // Chega antes do CONTROLLERDEVICEADDED do mesmo aparelho; abrir aqui so o
    // que o SDL NAO mapeia evita dois caminhos para o mesmo controle.
    if (!SDL_IsGameController(e->jdevice.which)) abrirJoy(e->jdevice.which);
    return 1;
  }
  if (e->type == SDL_CONTROLLERDEVICEREMOVED) {
    for (i = 0; i < NV_MAX_JOY; i++) {
      if (joy[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(joy[i])) == e->cdevice.which) {
        printf("[gamepad] left %s\n", SDL_GameControllerName(joy[i]));
        SDL_GameControllerClose(joy[i]);
        joy[i] = NULL;
      }
    }
    return 1;
  }
  if (e->type == SDL_JOYDEVICEREMOVED) {
    for (i = 0; i < NV_MAX_JOY; i++)
      if (joyCru[i] && SDL_JoystickInstanceID(joyCru[i]) == e->jdevice.which) {
        SDL_JoystickClose(joyCru[i]);
        joyCru[i] = NULL;
      }
    return 1;
  }
  if (e->type == SDL_CONTROLLERAXISMOTION) return eventoEixo(e);
  if (e->type == SDL_JOYHATMOTION) return eventoHat(e);
  if (e->type == SDL_JOYBUTTONDOWN || e->type == SDL_JOYBUTTONUP) {
    // Sem mapeamento: indices do DualShock 4 no Linux (0 = Cross, 1 = Circle,
    // 8 = Share, 9 = Options). So vale para joystick cru.
    for (i = 0; i < NV_MAX_JOY; i++)
      if (joyCru[i] && SDL_JoystickInstanceID(joyCru[i]) == e->jbutton.which) break;
    if (i >= NV_MAX_JOY) return 0;
    switch (e->jbutton.button) {
      case 0: case 9: sym = SDLK_RETURN; break;
      case 1: case 8: sym = SDLK_ESCAPE; break;
      // v2.9: L1/R1 do controle sem mapeamento (DualShock 4 cru).
      case 4: sym = SDLK_LEFTBRACKET; break;
      case 5: sym = SDLK_RIGHTBRACKET; break;
      case 2:
        // v3.1: quadrado cru. Com o teclado da tela aberto apaga um
        // caractere; sem ele, F11 alterna a tela cheia.
        if (app_teclado_na_tela()) {
          printf("[gamepad] X -> %s (teclado=%d)\n", "BACKSPACE", 1);
          sym = SDLK_BACKSPACE;
        } else {
          printf("[gamepad] X -> %s (teclado=%d)\n", "F11", 0);
          sym = SDLK_F11;
        }
        break;   // v3.1: quadrado cru = F11 ou Backspace (ver acima)
      default: return 1;
    }
    // v1.8: mesmo cuidado do controle mapeado — um aperto, um passo.
    if (e->jbutton.button < 32) {
      if (e->type == SDL_JOYBUTTONDOWN) {
        if (btnCru[i][e->jbutton.button]) return 1;
        btnCru[i][e->jbutton.button] = 1;
      } else btnCru[i][e->jbutton.button] = 0;
    }
    virarTecla(e, e->type == SDL_JOYBUTTONDOWN ? SDL_KEYDOWN : SDL_KEYUP, sym);
    if (e->type == SDL_JOYBUTTONDOWN) { passoMs = SDL_GetTicks(); passoDeBotao = 1; }
    return 1;
  }
  if (e->type != SDL_CONTROLLERBUTTONDOWN && e->type != SDL_CONTROLLERBUTTONUP) return 0;
  { int sl = slotDe(e->cbutton.which);
    if (sl < 0 || e->cbutton.button >= SDL_CONTROLLER_BUTTON_MAX) return 0;
    // v1.8: um aperto = um passo. DOWN repetido sem UP nao gera outra tecla.
    if (e->type == SDL_CONTROLLERBUTTONDOWN) {
      if (btnUlt[sl][e->cbutton.button]) return 1;
      btnUlt[sl][e->cbutton.button] = 1;
    } else btnUlt[sl][e->cbutton.button] = 0; }
  if (!teclaDe(e->cbutton.button, &sym, &sc)) return 0;
  // LB/RB diagnostic: the log shows whether the shoulder buttons reach the app
  // at all (Steam Input can drop them on the Deck).
  if ((sym == SDLK_LEFTBRACKET || sym == SDLK_RIGHTBRACKET) && e->type == SDL_CONTROLLERBUTTONDOWN) {
    printf("[gamepad] %s (botao %d) -> bracket\n",
           sym == SDLK_LEFTBRACKET ? "LB" : "RB", e->cbutton.button);
    fflush(stdout);
  }
  // v2.8: o mesmo aperto vindo do controle espelhado do Steam nao anda de novo.
  if (e->type == SDL_CONTROLLERBUTTONDOWN && passoEspelhado(sym)) return 1;
  virarTecla(e, e->type == SDL_CONTROLLERBUTTONDOWN ? SDL_KEYDOWN : SDL_KEYUP, sym);
  if (e->type == SDL_CONTROLLERBUTTONDOWN) { passoMs = SDL_GetTicks(); passoDeBotao = 1; }
  // v2.0: cada tecla que o controle GERA, com o aparelho e o instante. E o
  // outro lado da linha [gamepad-log]: juntos dizem quantos passos um aperto
  // produziu.
  if (logPad()) printf("[gamepad] -> tecla %s which=%u button=%d t=%u\n",
    e->type == SDL_KEYDOWN ? "DOWN" : "UP", (unsigned)e->cbutton.which,
    e->cbutton.button, (unsigned)SDL_GetTicks());
  return 1;
}

// v2.21: ABRIR UM LINK EXTERNO (trailer no YouTube) SEM DEPENDER SO DO xdg-open.
// Ordem: portal do desktop (org.freedesktop.portal.OpenURI), xdg-open, navegador
// padrao do xdg-settings, e por fim os navegadores conhecidos. Cada tentativa
// fica em /tmp/nuvio.log com o codigo de saida, e o nome do que funcionou volta
// em `metodo`.
static int rodarComando(const char *cmd) {
  int st = system(cmd);
  if (st < 0) return -1;
  if (WIFEXITED(st)) return WEXITSTATUS(st);
  return -2;   // morto por sinal
}

static void logTentativa(const char *metodo, const char *url, int rc) {
  FILE *f = fopen("/tmp/nuvio.log", "a");
  if (!f) return;
  fprintf(f, "[trailer] %s url=%s rc=%d\n", metodo, url, rc);
  fclose(f);
}

int nv_posix_abrir_url(const char *url, char *metodo, size_t n) {
  char cmd[1200], base[256];
  int rc;
  const char *p;
  if (metodo && n) metodo[0] = 0;
  if (!url || !*url) return 0;
  // So http(s) e nada que o shell possa interpretar.
  if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) return 0;
  for (p = url; *p; p++)
    if (*p == '\'' || *p == '"' || *p == '`' || *p == ';' || *p == '$' || *p == '\n') return 0;

  // 1. Portal do desktop: e o caminho que o KDE do SteamOS espera.
  snprintf(cmd, sizeof cmd,
    "command -v gdbus >/dev/null 2>&1 && gdbus call --session "
    "--dest org.freedesktop.portal.Desktop --object-path /org/freedesktop/portal/desktop "
    "--method org.freedesktop.portal.OpenURI.OpenURI '' '%s' '{}' >/dev/null 2>&1", url);
  rc = rodarComando(cmd);
  logTentativa("portal", url, rc);
  if (rc == 0) { if (metodo && n) snprintf(metodo, n, "portal"); return 1; }

  // 2. xdg-open.
  snprintf(cmd, sizeof cmd, "command -v xdg-open >/dev/null 2>&1 && xdg-open '%s' >/dev/null 2>&1", url);
  rc = rodarComando(cmd);
  logTentativa("xdg-open", url, rc);
  if (rc == 0) { if (metodo && n) snprintf(metodo, n, "xdg-open"); return 1; }

  // 3. Navegador padrao escolhido no sistema.
  base[0] = 0;
  { FILE *f = popen("xdg-settings get default-web-browser 2>/dev/null", "r");
    if (f) {
      if (fgets(base, sizeof base, f)) base[strcspn(base, "\r\n")] = 0;
      pclose(f);
    }
  }
  { char *ponto = strstr(base, ".desktop"); if (ponto) *ponto = 0; }
  if (base[0]) {
    snprintf(cmd, sizeof cmd, "command -v '%s' >/dev/null 2>&1 && '%s' '%s' >/dev/null 2>&1 &",
             base, base, url);
    rc = rodarComando(cmd);
    logTentativa(base, url, rc);
    if (rc == 0) { if (metodo && n) snprintf(metodo, n, "%s", base); return 1; }
  }

  // 4. Os navegadores que existem numa instalacao comum de Linux.
  {
    static const char *NAV[] = { "firefox", "chromium", "chromium-browser",
                                 "google-chrome", "google-chrome-stable", "brave-browser", "brave" };
    size_t i;
    for (i = 0; i < sizeof NAV / sizeof *NAV; i++) {
      snprintf(cmd, sizeof cmd, "command -v %s >/dev/null 2>&1 && %s '%s' >/dev/null 2>&1 &",
               NAV[i], NAV[i], url);
      rc = rodarComando(cmd);
      logTentativa(NAV[i], url, rc);
      if (rc == 0) { if (metodo && n) snprintf(metodo, n, "%s", NAV[i]); return 1; }
    }
  }
  logTentativa("nenhum", url, -1);
  return 0;
}

#endif /* NV_LINUX_DESKTOP && !_WIN32 */
