// BATERIA DO CONTROLE — ver bateria.h.
#include "bateria.h"

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ajustes.h"
#include "gfx.h"
#include "ilha.h"
#include "layout.h"
#include "text.h"

#define BAT_PRIMEIRA_S  2
#define BAT_INTERVALO_S 15
#define BAT_LINHA       256

// O que o fio publica. Tudo protegido por batMt.
typedef struct {
  int presente, nivel, fonte, forma;
  char nome[80];
} Bat;
static Bat bat;
static pthread_mutex_t batMt = PTHREAD_MUTEX_INITIALIZER;
static pthread_t batFio;
static int batIniciado;

// ------------------------------------------------------------------ utilidades

// Roda um comando com prazo e guarda as primeiras linhas da saida. 1 = rodou.
static int rodar(const char *cmd, char *out, size_t tam) {
  char comando[BAT_LINHA + 32];
  FILE *p;
  size_t n = 0;
  if (out && tam) out[0] = 0;
  snprintf(comando, sizeof comando, "timeout 2 %s 2>/dev/null", cmd);
  p = popen(comando, "r");
  if (!p) return 0;
  if (out && tam > 1) {
    n = fread(out, 1, tam - 1, p);
    out[n] = 0;
  }
  return pclose(p) == 0;
}

static void arquivoLer(const char *caminho, char *out, size_t tam) {
  FILE *f = fopen(caminho, "r");
  size_t n = 0;
  if (out && tam) out[0] = 0;
  if (!f) return;
  if (out && tam > 1) {
    n = fread(out, 1, tam - 1, f);
    out[n] = 0;
  }
  fclose(f);
  while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = 0;
}

// ------------------------------------------------------------------ identidade

typedef struct { char nome[80]; char mac[20]; int fornecedor, produto; } Ident;

static int nomeDeControle(const char *n) {
  static const char *chaves[] = {
    "Wireless Controller", "DualSense", "DualShock", "Xbox", "Gamepad",
    "Controle", "Controller", "8BitDo", "Switch Pro"
  };
  for (unsigned i = 0; i < sizeof chaves / sizeof *chaves; i++)
    if (strcasestr(n, chaves[i])) return 1;
  return 0;
}

// Le /proc/bus/input/devices: nome, MAC (U: Uniq) e ids do controle.
static int identidade(Ident *id) {
  char texto[8192];
  char *p;
  Ident reserva;
  int temReserva = 0;
  memset(id, 0, sizeof *id);
  memset(&reserva, 0, sizeof reserva);
  arquivoLer("/proc/bus/input/devices", texto, sizeof texto);
  if (!texto[0]) return 0;
  for (p = texto; p && *p; ) {
    char *fim = strchr(p, '\n');
    char *bloco = p;
    char *prox;
    char nome[80] = "", mac[20] = "";
    int forn = -1, prod = -1, achouNome = 0;
    if (!fim) break;
    // o bloco vai ate a linha vazia
    while (bloco && *bloco) {
      char *f = strchr(bloco, '\n');
      size_t n = f ? (size_t)(f - bloco) : strlen(bloco);
      if (n == 0) { bloco = f ? f + 1 : NULL; break; }
      if (!strncmp(bloco, "N: Name=", 8) && n > 8) {
        size_t m = n - 8;
        if (m >= sizeof nome) m = sizeof nome - 1;
        memcpy(nome, bloco + 8, m); nome[m] = 0;
        if (nomeDeControle(nome)) achouNome = 1;
      } else if (!strncmp(bloco, "U: Uniq=", 8) && n > 8) {
        size_t m = n - 8;
        if (m >= sizeof mac) m = sizeof mac - 1;
        memcpy(mac, bloco + 8, m); mac[m] = 0;
      } else if (!strncmp(bloco, "I: Bus=", 7)) {
        char *v = strstr(bloco, "Vendor=");
        char *pr = strstr(bloco, "Product=");
        if (v) forn = (int)strtol(v + 7, NULL, 16);
        if (pr) prod = (int)strtol(pr + 8, NULL, 16);
      }
      bloco = f ? f + 1 : NULL;
    }
    // Only a pad by name or a known controller vendor. Any Bluetooth device
    // with a MAC (mice, keyboards) used to pass here and showed its battery.
    if (achouNome || forn == 0x054c || forn == 0x045e || forn == 0x057e ||
        forn == 0x28de || forn == 0x2dc8 || forn == 0x0f0d) {
      if (forn == 0x28de) {
        if (!temReserva) {
          snprintf(reserva.nome, sizeof reserva.nome, "%s", nome);
          snprintf(reserva.mac, sizeof reserva.mac, "%s", mac);
          reserva.fornecedor = forn;
          reserva.produto = prod;
          temReserva = 1;
        }
      } else {
        snprintf(id->nome, sizeof id->nome, "%s", nome);
        snprintf(id->mac, sizeof id->mac, "%s", mac);
        id->fornecedor = forn;
        id->produto = prod;
        return 1;
      }
    }
    prox = bloco;
    p = prox;
  }
  if (temReserva) { *id = reserva; return 1; }
  return 0;
}

// ------------------------------------------------------------------ BlueZ

// "AA:BB:CC:DD:EE:FF" -> "AA_BB_CC_DD_EE_FF" (o nome do caminho no BlueZ).
static void macCaminho(const char *mac, char *out, size_t tam) {
  size_t k = 0;
  for (const char *p = mac; *p && k + 1 < tam; p++) {
    char c = *p;
    if (c == ':') c = '_';
    else if (c >= 'a' && c <= 'f') c = (char)(c - 'a' + 'A');
    out[k++] = c;
  }
  out[k] = 0;
}

// Uma propriedade de um caminho do BlueZ, como numero. -1 = nao veio.
static int bluezProp(const char *caminho, const char *iface, const char *prop,
                     char *texto, size_t tam) {
  char cmd[300], saida[256];
  snprintf(cmd, sizeof cmd, "busctl --system get-property org.bluez %s %s %s", caminho, iface, prop);
  if (!rodar(cmd, saida, sizeof saida)) return -1;
  if (texto && tam) snprintf(texto, tam, "%s", saida);
  return 1;
}

static int numeroNoFim(const char *s) {
  int v = -1;
  for (const char *p = s; *p; p++)
    if (*p >= '0' && *p <= '9') v = (*p - '0');
  // "y 85": pega o ultimo inteiro da linha
  v = -1;
  {
    const char *ini = NULL;
    for (const char *p = s; *p; p++) {
      if (*p >= '0' && *p <= '9') { if (!ini) ini = p; }
      else if (ini) { int x = atoi(ini); v = x; ini = NULL; }
    }
    if (ini) v = atoi(ini);
  }
  return v;
}

// -1 = BlueZ nao respondeu, 0 = desconectado, 1 = conectado.
static int bluezConectado(const char *caminho) {
  char saida[256];
  if (bluezProp(caminho, "org.bluez.Device1", "Connected", saida, sizeof saida) <= 0) return -1;
  return strstr(saida, "true") ? 1 : 0;
}

static int bluezLer(const Ident *id, int *nivel, char *nome, size_t tamNome) {
  char caminho[160], saida[256];
  if (id->mac[0]) {
    char mc[24];
    macCaminho(id->mac, mc, sizeof mc);
    for (int h = 0; h < 4; h++) {
      snprintf(caminho, sizeof caminho, "/org/bluez/hci%d/dev_%s", h, mc);
      if (bluezConectado(caminho) == 0) continue;   // stale entry after the pad turns off
      if (bluezProp(caminho, "org.bluez.Battery1", "Percentage", saida, sizeof saida) < 0) continue;
      int v = numeroNoFim(saida);
      if (v < 0 || v > 100) continue;
      *nivel = v;
      if (nome && tamNome && !id->nome[0]) {
        if (bluezProp(caminho, "org.bluez.Device1", "Alias", saida, sizeof saida) > 0) {
          char *q = strchr(saida, '"');
          char *f = q ? strrchr(saida, '"') : NULL;
          if (q && f && f > q + 1) {
            size_t n = (size_t)(f - q - 1);
            if (n >= tamNome) n = tamNome - 1;
            memcpy(nome, q + 1, n); nome[n] = 0;
          }
        }
      }
      return 1;
    }
  }
  // Sem MAC: percorre a arvore do BlueZ e tenta os aparelhos com Battery1.
  {
    char arvore[2048];
    if (!rodar("busctl --system tree org.bluez", arvore, sizeof arvore)) return 0;
    int tentativas = 0;
    for (char *l = arvore, *fim; l && *l && tentativas < 4; l = fim) {
      char *f = strchr(l, '\n');
      fim = f ? f + 1 : NULL;
      if (f) *f = 0;
      while (*l == ' ' || *l == '`' || *l == '-' || *l == '|') l++;
      if (strncmp(l, "/org/bluez/", 11) || !strstr(l, "dev_")) continue;
      tentativas++;
      if (bluezConectado(l) != 1) continue;   // only a connected pad counts
      if (bluezProp(l, "org.bluez.Battery1", "Percentage", saida, sizeof saida) < 0) continue;
      int v = numeroNoFim(saida);
      if (v < 0 || v > 100) continue;
      *nivel = v;
      return 1;
    }
  }
  return 0;
}

// ------------------------------------------------------------------ sysfs

static int sysfsLer(const Ident *id, int *nivel) {
  DIR *d = opendir("/sys/class/power_supply");
  struct dirent *e;
  char mc[24] = "";
  if (!d) return 0;
  if (id->mac[0]) {
    macCaminho(id->mac, mc, sizeof mc);
    for (char *p = mc; *p; p++) if (*p == '_') *p = ':';   // v3.1.5: ps-controller-battery-AA:BB:CC:...
  }
  while ((e = readdir(d)) != NULL) {
    char caminho[300], cap[32], escopo[32] = "";
    int v;
    if (e->d_name[0] == '.') continue;
    snprintf(caminho, sizeof caminho, "/sys/class/power_supply/%s/capacity", e->d_name);
    arquivoLer(caminho, cap, sizeof cap);
    if (!cap[0]) continue;
    snprintf(caminho, sizeof caminho, "/sys/class/power_supply/%s/scope", e->d_name);
    arquivoLer(caminho, escopo, sizeof escopo);
    int doControle = 0;
    // v3.1.5: o DS4 no kernel 6.2+ usa hid-playstation e cria
    // "ps-controller-battery-<MAC>". Antes o nome nao casava.
    if (strcasestr(e->d_name, "ps-controller") || strcasestr(e->d_name, "controller_battery") ||
        strcasestr(e->d_name, "sony") || strcasestr(e->d_name, "dualsense") ||
        strcasestr(e->d_name, "dualshock") || strcasestr(e->d_name, "wireless_controller") ||
        strcasestr(e->d_name, "xbox") || strcasestr(e->d_name, "microsoft") ||
        strcasestr(e->d_name, "nintendo") || strcasestr(e->d_name, "steam"))   // v3.1.9: no generic "hid" (hidpp_* is a mouse)
      doControle = 1;
    if (!doControle && mc[0] && strcasestr(e->d_name, mc)) doControle = 1;
    if (!doControle && id->mac[0] && strcasestr(e->d_name, id->mac)) doControle = 1;
    if (!doControle) continue;
    if (escopo[0] && strcasecmp(escopo, "Device")) continue;
    v = atoi(cap);
    if (v < 0 || v > 100) continue;
    *nivel = v;
    closedir(d);
    return 1;
  }
  closedir(d);
  return 0;
}

// ------------------------------------------------------------------ upower

static int upowerLer(const Ident *id, int *nivel) {
  char texto[8192];
  char *p;
  if (!rodar("upower -d", texto, sizeof texto)) return 0;
  for (p = texto; p && *p; ) {
    char *fim = strchr(p, '\n');
    char bloco[2048];
    size_t n;
    char *fimBloco;
    if (!fim) break;
    // o bloco acaba na linha em branco
    fimBloco = strstr(p, "\n\n");
    n = fimBloco ? (size_t)(fimBloco - p) : strlen(p);
    if (n >= sizeof bloco) n = sizeof bloco - 1;
    memcpy(bloco, p, n); bloco[n] = 0;
    if (strstr(bloco, "model:") && strstr(bloco, "percentage:")) {
      char *mod = strstr(bloco, "model:");
      char *pct = strstr(bloco, "percentage:");
      int casa = 0;
      if (mod) {
        char *lf = strchr(mod, '\n');
        if (lf) *lf = 0;
        mod += 6;
        while (*mod == ' ') mod++;
        if (nomeDeControle(mod)) casa = 1;
        if (!casa && id->nome[0]) {
          char curto[40];
          snprintf(curto, sizeof curto, "%.24s", id->nome);
          if (strcasestr(mod, curto)) casa = 1;
        }
        if (lf) *lf = '\n';
      }
      if (casa && pct) {
        int v = numeroNoFim(pct);
        if (v >= 0 && v <= 100) { *nivel = v; return 1; }
      }
    }
    p = fim + 1;
    if (!*p) break;
  }
  return 0;
}

// Bateria do proprio Steam Deck. O controle embutido (Valve 28de:1205) nao
// tem bateria separada: ele usa a bateria do aparelho. Le a primeira bateria
// do sistema (escopo System), nunca as de controle (Device).
static int bateriaDoAparelho(int *nivel) {
  DIR *d = opendir("/sys/class/power_supply");
  struct dirent *e;
  if (!d) return 0;
  while ((e = readdir(d)) != NULL) {
    char caminho[300], tipo[32] = "", escopo[32] = "", cap[32] = "";
    int v;
    if (e->d_name[0] == '.') continue;
    snprintf(caminho, sizeof caminho, "/sys/class/power_supply/%s/type", e->d_name);
    arquivoLer(caminho, tipo, sizeof tipo);
    if (strcasecmp(tipo, "Battery")) continue;
    snprintf(caminho, sizeof caminho, "/sys/class/power_supply/%s/scope", e->d_name);
    arquivoLer(caminho, escopo, sizeof escopo);
    if (escopo[0] && !strcasecmp(escopo, "Device")) continue;
    snprintf(caminho, sizeof caminho, "/sys/class/power_supply/%s/capacity", e->d_name);
    arquivoLer(caminho, cap, sizeof cap);
    if (!cap[0]) continue;
    v = atoi(cap);
    if (v >= 0 && v <= 100) { *nivel = v; closedir(d); return 1; }
  }
  closedir(d);
  return 0;
}

// ------------------------------------------------------------------ forma

static int formaDe(const Ident *id) {
  const char *n = id->nome;
  if (id->fornecedor == 0x054c) {
    if (id->produto == 0x0ce6 || strcasestr(n, "DualSense")) return BAT_FORMA_DUALSENSE;
    if (id->produto == 0x05c4 || id->produto == 0x09cc ||
        strcasestr(n, "Wireless Controller") || strcasestr(n, "DualShock")) return BAT_FORMA_DS4;
    return BAT_FORMA_DS4;
  }
  if (id->fornecedor == 0x045e || strcasestr(n, "Xbox")) return BAT_FORMA_XBOX;
  if (id->fornecedor == 0x28de || strcasestr(n, "Valve") || strcasestr(n, "Steam")) return BAT_FORMA_STEAM;
  if (id->fornecedor == 0x057e || strcasestr(n, "Switch") || strcasestr(n, "Pro Controller")) return BAT_FORMA_SWITCH;
  return BAT_FORMA_GENERICA;
}

// ------------------------------------------------------------------ desconectar

// Desconecta SO o controle Bluetooth (org.bluez.Device1.Disconnect no aparelho).
// O Bluetooth do aparelho continua ligado; o controle volta a conectar quando
// for ligado de novo, porque a pareacao continua guardada.
static time_t btVerificadoEm;
static int btConectado;

static int bluezCaminhoControle(char *caminho, size_t tam) {
  Ident id;
  if (identidade(&id) && id.mac[0]) {
    char mc[24];
    macCaminho(id.mac, mc, sizeof mc);
    for (int h = 0; h < 4; h++) {
      snprintf(caminho, tam, "/org/bluez/hci%d/dev_%s", h, mc);
      if (bluezConectado(caminho) == 1) return 1;
    }
  }
  // Sem MAC no /proc: percorre a arvore do BlueZ atras de um aparelho de jogo conectado
  {
    char arvore[2048], saida[256];
    if (!rodar("busctl --system tree org.bluez", arvore, sizeof arvore)) return 0;
    for (char *l = arvore, *fim; l && *l; l = fim) {
      char *f = strchr(l, '\n');
      fim = f ? f + 1 : NULL;
      if (f) *f = 0;
      while (*l == ' ' || *l == '`' || *l == '-' || *l == '|') l++;
      if (strncmp(l, "/org/bluez/", 11) || !strstr(l, "dev_")) continue;
      if (bluezConectado(l) != 1) continue;
      if (bluezProp(l, "org.bluez.Device1", "Class", saida, sizeof saida) > 0) {
        int cls = numeroNoFim(saida);
        if ((cls & 0x0F00) == 0x0500) { snprintf(caminho, tam, "%s", l); return 1; }
      }
      if (bluezProp(l, "org.bluez.Device1", "Alias", saida, sizeof saida) > 0 &&
          nomeDeControle(saida)) { snprintf(caminho, tam, "%s", l); return 1; }
    }
  }
  return 0;
}

// 1 = ha um controle Bluetooth conectado. Guarda o resultado por 5 s para o
// desenho do player nao chamar o busctl a cada quadro.
int bateria_bluetooth_conectado(void) {
  time_t agora = time(NULL);
  if (agora - btVerificadoEm >= 5) {
    char caminho[160];
    btConectado = bluezCaminhoControle(caminho, sizeof caminho);
    btVerificadoEm = agora;
  }
  return btConectado;
}

// Desconecta o controle Bluetooth. 1 = mandou o pedido ao BlueZ.
int bateria_desconectar_controle(void) {
  char caminho[160], cmd[400];
  if (!bluezCaminhoControle(caminho, sizeof caminho)) {
    btConectado = 0;
    btVerificadoEm = time(NULL);
    return 0;
  }
  snprintf(cmd, sizeof cmd, "busctl --system call org.bluez %s org.bluez.Device1 Disconnect", caminho);
  int ok = rodar(cmd, NULL, 0);
  btConectado = 0;
  btVerificadoEm = time(NULL);
  printf("[bateria] disconnect %s: %s\n", caminho, ok ? "ok" : "failed");
  fflush(stdout);
  return ok;
}

// ------------------------------------------------------------------ o fio

static void publicar(int presente, int nivel, int fonte, int forma, const char *nome) {
  pthread_mutex_lock(&batMt);
  bat.presente = presente;
  bat.nivel = nivel;
  bat.fonte = fonte;
  bat.forma = forma;
  snprintf(bat.nome, sizeof bat.nome, "%s", nome ? nome : "");
  pthread_mutex_unlock(&batMt);
}

static const char *nomeFonte(int f) {
  switch (f) {
    case BAT_FONTE_BLUEZ: return "bluez";
    case BAT_FONTE_SYSFS: return "sysfs";
    case BAT_FONTE_UPOWER: return "upower";
    default: return "none";
  }
}

static void lerUmaVez(void) {
  static int eraPresente = -1, eraNivel = -2, eraFonte = -1;
  Ident id;
  char nome[80] = "";
  int nivel = -1, fonte = BAT_FONTE_NENHUMA, forma = BAT_FORMA_GENERICA;

  if (!identidade(&id)) {
    // Sem /proc: ainda pode haver um aparelho no BlueZ com Battery1.
    memset(&id, 0, sizeof id);
    if (bluezLer(&id, &nivel, nome, sizeof nome)) {
      fonte = BAT_FONTE_BLUEZ;
      forma = BAT_FORMA_GENERICA;
      if (!nome[0]) snprintf(nome, sizeof nome, "Bluetooth controller");
      publicar(1, nivel, fonte, forma, nome);
      printf("[bateria] %s: %d%% (bluez)\n", nome, nivel);
      fflush(stdout);
      eraPresente = 1; eraNivel = nivel; eraFonte = fonte;
      return;
    }
    if (eraPresente != 0) {
      printf("[bateria] no pad connected\n");
      fflush(stdout);
      eraPresente = 0; eraNivel = -1; eraFonte = BAT_FONTE_NENHUMA;
    }
    publicar(0, -1, BAT_FONTE_NENHUMA, BAT_FORMA_GENERICA, "");
    return;
  }

  if (bluezLer(&id, &nivel, nome, sizeof nome) && nivel >= 0) fonte = BAT_FONTE_BLUEZ;
  else if (sysfsLer(&id, &nivel)) fonte = BAT_FONTE_SYSFS;
  else if (upowerLer(&id, &nivel)) fonte = BAT_FONTE_UPOWER;
  // v3.1.4: o controle embutido do Steam Deck usa a bateria do aparelho.
  else if (id.fornecedor == 0x28de && (id.produto == 0x1205 || strcasestr(id.nome, "Steam Deck"))) {
    if (bateriaDoAparelho(&nivel)) fonte = BAT_FONTE_SYSFS;
  }

  forma = formaDe(&id);
  if (!nome[0]) snprintf(nome, sizeof nome, "%s", id.nome);
  // O nome cru do /proc e "Valve Software Steam Controller": na tela fica curto.
  if (id.fornecedor == 0x28de && id.produto == 0x1205) snprintf(nome, sizeof nome, "%s", "Steam Deck");

  if (nivel < 0) {
    publicar(1, -1, BAT_FONTE_NENHUMA, forma, nome);
    if (eraNivel != -1 || eraPresente != 1) {
      printf("[bateria] %s: read failed (bluez, sysfs, upower)\n", nome);
      fflush(stdout);
    }
    eraPresente = 1; eraNivel = -1; eraFonte = BAT_FONTE_NENHUMA;
    return;
  }
  publicar(1, nivel, fonte, forma, nome);
  if (nivel != eraNivel || fonte != eraFonte || eraPresente != 1) {
    printf("[bateria] %s: %d%% (%s)\n", nome, nivel, nomeFonte(fonte));
    fflush(stdout);
  }
  eraPresente = 1; eraNivel = nivel; eraFonte = fonte;
}

static void *batLaco(void *u) {
  (void)u;
  sleep(BAT_PRIMEIRA_S);
  for (;;) {
    if (ajustes_bateria_ligada()) lerUmaVez();
    // acorda de segundo em segundo para nao segurar o fio no ajuste desligado
    for (int s = 0; s < BAT_INTERVALO_S; s++) sleep(1);
  }
  return NULL;
}

void bateria_iniciar(void) {
  if (batIniciado) return;
  batIniciado = 1;
  if (pthread_create(&batFio, NULL, batLaco, NULL) != 0) {
    printf("[bateria] thread failed; widget stays hidden\n");
    fflush(stdout);
    return;
  }
  pthread_detach(batFio);
}

int bateria_presente(void) {
  int v;
  pthread_mutex_lock(&batMt);
  v = bat.presente;
  pthread_mutex_unlock(&batMt);
  return v;
}

int bateria_nivel(void) {
  int v;
  pthread_mutex_lock(&batMt);
  v = bat.nivel;
  pthread_mutex_unlock(&batMt);
  return v;
}

int bateria_fonte(void) {
  int v;
  pthread_mutex_lock(&batMt);
  v = bat.fonte;
  pthread_mutex_unlock(&batMt);
  return v;
}

int bateria_forma(void) {
  int v;
  pthread_mutex_lock(&batMt);
  v = bat.forma;
  pthread_mutex_unlock(&batMt);
  return v;
}

const char *bateria_nome(void) {
  static char copia[80];
  pthread_mutex_lock(&batMt);
  snprintf(copia, sizeof copia, "%s", bat.nome);
  pthread_mutex_unlock(&batMt);
  return copia;
}

// ------------------------------------------------------------------ desenho

// Barra fina: o mesmo peso de traco dos icones (2 px).
static void barra(float x, float y, float w, float h, float r, float g, float b, float a) {
  if (w <= 0.0f || h <= 0.0f) return;
  gfx_cor((GfxRect){ x, y, w, h }, 1.0f, r, g, b, a);
}

// Contorno de um retangulo arredondado, em quatro barras finas.
static void contorno(float x, float y, float w, float h, float r, float g, float b, float a) {
  const float t = 1.8f;
  barra(x + 2.0f, y, w - 4.0f, t, r, g, b, a);            // topo
  barra(x + 2.0f, y + h - t, w - 4.0f, t, r, g, b, a);    // base
  barra(x, y + 2.0f, t, h - 4.0f, r, g, b, a);            // esquerda
  barra(x + w - t, y + 2.0f, t, h - 4.0f, r, g, b, a);    // direita
}

// O glifo do controle: traco proprio, sem logo copiado. Cada forma e um
// contorno com os dois analógicos; o DualSense leva as duas alças maiores.
static void glifo(int forma, float x, float y, float a, float r, float g, float b) {
  // v3.1.4: cada controle tem o seu icone, um PNG branco com alfa em
  // art/icones (mesmo caminho de gfx_icone dos outros icones do app):
  //   pad_ds4, pad_dualsense, pad_xbox, pad_steamdeck.
  // O controle desconhecido continua no desenho de traco de antes.
  const char *ic = NULL;
  switch (forma) {
    case BAT_FORMA_DS4:       ic = "pad_ds4"; break;
    case BAT_FORMA_DUALSENSE: ic = "pad_dualsense"; break;
    case BAT_FORMA_XBOX:      ic = "pad_xbox"; break;
    case BAT_FORMA_STEAM:     ic = "pad_steamdeck"; break;
    case BAT_FORMA_SWITCH:    ic = "pad_switchpro"; break;
    default:                  ic = "pad_generic"; break;
  }
  if (ic) {
    // A caixa e 26 x 26 (o icone e quadrado); o desenho ocupa ~26 x 15 dentro.
    gfx_icone((GfxRect){ x, y, 26.0f, 26.0f }, ic, r, g, b, a);
    return;
  }
  { const float w = 26.0f, h = 15.0f;
    y += 5.5f;
    contorno(x, y, w, h, r, g, b, a);
    barra(x + w * 0.5f - 2.5f, y + 4.0f, 5.0f, 1.6f, r, g, b, a);
    barra(x + w * 0.5f - 0.8f, y + 2.2f, 1.6f, 5.2f, r, g, b, a); }
}

// Pilula de carga: os mesmos icones Lucide do resto do app (aj_battery*),
// no traco 2/24 e no branco da ilha. O desenho a mao de antes saiu.
static const char *iconeBateria(int nivel) {
  if (nivel < 0) return "aj_battery";
  if (nivel < 20) return "aj_battery-low";
  if (nivel < 60) return "aj_battery-medium";
  return "aj_battery-full";
}

int bateria_rect(float xDir, float yc, float *x, float *y, float *w, float *h) {
  char txt[96];
  int nivel;
  if (!ajustes_bateria_ligada() || !bateria_presente()) return 0;
  nivel = bateria_nivel();
  if (nivel < 0) snprintf(txt, sizeof txt, "Not known");
  else snprintf(txt, sizeof txt, "%d%%", nivel);
  { TxtLinha linha = txt_linha(TXT_ILHA_CORPO, txt, 243, 242, 239, 255);
    const float recuo = 18.0f, alt = NV_ILHA_H;
    float ww = recuo + 26.0f + 8.0f + 24.0f + 8.0f + (float)linha.w + recuo;
    *x = xDir - ww; *y = yc - alt * 0.5f; *w = ww; *h = alt; }
  return 1;
}

void bateria_desenhar(float xDir, float yc, float a) {
  int nivel, forma, fonte;
  char txt[96];
  TxtLinha linha;
  float x, largura;
  float cr = 0.953f, cg = 0.949f, cb = 0.937f;   // o mesmo branco da ilha (243,242,239)
  int baixa;
  if (a < 0.01f) return;
  if (!ajustes_bateria_ligada()) return;
  if (!bateria_presente()) return;
  nivel = bateria_nivel();
  forma = bateria_forma();
  fonte = bateria_fonte();
  baixa = nivel >= 0 && nivel < 20;
  if (baixa) { cr = 1.0f; cg = 0.45f; cb = 0.42f; }

  if (nivel < 0) snprintf(txt, sizeof txt, "Not known");
  else snprintf(txt, sizeof txt, "%d%%", nivel);
  linha = txt_linha(TXT_ILHA_CORPO, txt, (int)(cr * 255), (int)(cg * 255), (int)(cb * 255), 255);

  // v3.2.8: o pad e a bateria ficam numa bolha propria ao lado da ilha, com a
  // mesma altura, capsula e material (gfx_chrome) da pilula do relogio.
  { const float recuo = 18.0f, h = NV_ILHA_H;
    float w = recuo + 26.0f + 8.0f + 24.0f + 8.0f + (float)linha.w + recuo;
    float bx = xDir - w, by = yc - h * 0.5f;
    GfxRect R = { bx, by, w, h };
    gfx_rect((GfxRect){ bx - 16.0f, by - 4.0f, w + 32.0f, h + 26.0f }, 0, GFX_SOMBRA,
             1.0f, 0, 0, 0.5f, 0, 0, 0, 0.34f * a);
    gfx_chrome(R, 0.5f, a);
    x = bx + recuo;
    glifo(forma, x, yc - 13.0f, a * 0.92f, cr, cg, cb);
    x += 26.0f + 8.0f;
    gfx_icone((GfxRect){ x, yc - 12.0f, 24.0f, 24.0f }, iconeBateria(nivel), cr, cg, cb, a * 0.92f);
    x += 24.0f + 8.0f;
    txt_desenhar_alpha(linha, x, yc - (float)linha.h * 0.5f, a);
  }
  (void)fonte;
}
