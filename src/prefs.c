// Exporta e importa as preferencias desta TV (v2.26). Ver prefs.h.
#include "prefs.h"
#include "dados.h"
#include <ctype.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

// Arquivos que pertencem a ESTE aparelho: ajustes de tela, fileiras, player,
// volume, idioma da interface, teclado, legenda e audio. Fora da lista: addons,
// conta, login, Simkl, Discord, historico, cache e imagens.
static const char *LOCAIS[] = {
  "settings.txt", "settings-scope.txt", "volume.txt", "posters.txt", "fanart.txt",
  "appearance-20.txt", "depth-205.txt", "imagecache-205.txt", "languages-206.txt",
  "uiscale-205.txt", "effects720-205.txt", "enlargeui-206.txt", "livecolor.txt",
  "country.txt", "schedule.txt", "external-player.txt", "profilebackground-20.txt",
  "appiconart.txt", "lognotice.txt", "legalnotice.txt", "curation.txt",
  "trailer-1310.txt", "fps-scene", "fps-scene-base", "p2p.txt", "reminders.txt",
};

// Linhas que NUNCA saem: qualquer coisa que pareca chave, token ou senha.
static int linhaSensivel(const char *l) {
  static const char *proibido[] = {
    "key", "token", "senha", "password", "secret", "chave", "apikey", "api_key",
    "authorization", "bearer", "cookie", "refresh", "access_token",
  };
  char baixo[512];
  size_t i, n = strlen(l), k;
  if (n >= sizeof baixo) n = sizeof baixo - 1;
  for (i = 0; i < n; i++) baixo[i] = (char)tolower((unsigned char)l[i]);
  baixo[n] = 0;
  for (k = 0; k < sizeof proibido / sizeof *proibido; k++)
    if (strstr(baixo, proibido[k])) return 1;
  return 0;
}

static void jsonEscapar(const char *s, FILE *f) {
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"') fputs("\\\"", f);
    else if (c == '\\') fputs("\\\\", f);
    else if (c == '\n') fputs("\\n", f);
    else if (c == '\r') fputs("\\r", f);
    else if (c == '\t') fputs("\\t", f);
    else if (c < 0x20) fprintf(f, "\\u%04x", c);
    else fputc(c, f);
  }
}

const char *prefs_arquivo(void) {
  static char caminho[600];
  snprintf(caminho, sizeof caminho, "%s/nuvio-preferences.json", dados_dir());
  return caminho;
}

int prefs_exportar(char *destino, size_t tam) {
  const char *caminho = prefs_arquivo();
  FILE *f;
  int i, n = 0;
  if (!dados_dir()[0]) return 0;
  f = fopen(caminho, "wb");
  if (!f) return 0;
  fputs("{\n  \"app\": \"nuvio\",\n  \"kind\": \"preferences\",\n  \"version\": 1,\n  \"files\": {\n", f);
  for (i = 0; i < (int)(sizeof LOCAIS / sizeof *LOCAIS); i++) {
    char *t = dados_ler(LOCAIS[i]);
    char *linha, *prox;
    int primeiro = 1;
    if (!t) continue;
    if (n++) fputs(",\n", f);
    fprintf(f, "    \"%s\": \"", LOCAIS[i]);
    // Copia linha a linha, sem as linhas sensiveis.
    for (linha = t; linha && *linha; linha = prox) {
      prox = strchr(linha, '\n');
      if (prox) *prox++ = 0;
      if (linhaSensivel(linha)) continue;
      if (!primeiro) jsonEscapar("\n", f);
      jsonEscapar(linha, f);
      primeiro = 0;
    }
    fputc('"', f);
    free(t);
  }
  fputs("\n  }\n}\n", f);
  fclose(f);
  if (destino && tam) snprintf(destino, tam, "%s", caminho);
  return n > 0;
}

// --- leitura do JSON -----------------------------------------------------------------
// Objeto simples: so o que este modulo escreveu. Sem biblioteca e sem alocacao
// por chave: o arquivo e pequeno (dezenas de KB).
static const char *pularEspaco(const char *p) {
  while (*p && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
  return p;
}

// Le uma string JSON de `p` (no '"') para `dst`. Devolve o proximo caractere.
static const char *lerString(const char *p, char *dst, size_t tam) {
  size_t n = 0;
  if (*p != '"') return NULL;
  p++;
  while (*p && *p != '"') {
    char c = *p++;
    if (c == '\\') {
      c = *p++;
      if (c == 'n') c = '\n';
      else if (c == 'r') c = '\r';
      else if (c == 't') c = '\t';
      else if (c == 'u' && isxdigit((unsigned char)p[0]) && isxdigit((unsigned char)p[1]) &&
               isxdigit((unsigned char)p[2]) && isxdigit((unsigned char)p[3])) {
        p += 4;   // controle ASCII: vira espaco, o conteudo nao depende dele
        c = ' ';
      }
    }
    if (n + 1 < tam) dst[n++] = c;
  }
  if (*p != '"') return NULL;
  dst[n] = 0;
  return p + 1;
}

static int nomeAceito(const char *nome) {
  int i;
  if (strchr(nome, '/') || strstr(nome, "..")) return 0;
  for (i = 0; i < (int)(sizeof LOCAIS / sizeof *LOCAIS); i++)
    if (!strcmp(nome, LOCAIS[i])) return 1;
  return 0;
}

int prefs_importar(const char *arquivo) {
  char caminho[600], *texto, nome[128], *conteudo;
  const char *p;
  int ok = 0, aplicados = 0;
  if (!arquivo || !*arquivo) return 0;
  if (strchr(arquivo, '/')) snprintf(caminho, sizeof caminho, "%s", arquivo);
  else snprintf(caminho, sizeof caminho, "%s/%s", dados_dir(), arquivo);
  texto = NULL;
  {
    FILE *f = fopen(caminho, "rb");
    long n;
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 4 * 1024 * 1024) { fclose(f); return 0; }
    texto = (char *)malloc((size_t)n + 1);
    if (!texto) { fclose(f); return 0; }
    n = (long)fread(texto, 1, (size_t)n, f);
    texto[n] = 0;
    fclose(f);
  }
  conteudo = (char *)malloc(1024 * 1024);
  if (!conteudo) { free(texto); return 0; }
  p = texto;
  // Cabecalho: so aceita o que este app gravou.
  if (!strstr(texto, "\"app\"") || !strstr(texto, "nuvio") ||
      !strstr(texto, "\"kind\"") || !strstr(texto, "preferences")) goto fim;
  p = strstr(texto, "\"files\"");
  if (!p) goto fim;
  p = strchr(p, '{');
  if (!p) goto fim;
  p++;
  for (;;) {
    p = pularEspaco(p);
    if (*p == '}' || !*p) break;
    p = lerString(p, nome, sizeof nome);
    if (!p) goto fim;
    p = pularEspaco(p);
    if (*p != ':') goto fim;
    p = pularEspaco(p + 1);
    p = lerString(p, conteudo, 1024 * 1024);
    if (!p) goto fim;
    if (nomeAceito(nome)) {
      char *limpo = (char *)malloc(strlen(conteudo) + 2);
      if (limpo) {
        // A mesma regra do export: linha sensivel nunca entra.
        char *l, *prox, *out = limpo;
        for (l = conteudo; l && *l; l = prox) {
          size_t len;
          prox = strchr(l, '\n');
          if (prox) *prox++ = 0;
          if (linhaSensivel(l)) continue;
          len = strlen(l);
          memcpy(out, l, len); out += len;
          *out++ = '\n';
        }
        *out = 0;
        if (dados_gravar(nome, limpo)) aplicados++;
        free(limpo);
      }
    }
    p = pularEspaco(p);
    if (*p == ',') p++;
  }
  ok = aplicados > 0;
fim:
  free(conteudo);
  free(texto);
  if (ok) {
    // O app abre de novo com as preferencias restauradas: e o "volta com tudo"
    // pedido, sem tela pela metade. Se o reinicio falhar, os arquivos ja estao
    // no disco e valem no proximo arranque.
    fflush(stdout);
    fflush(stderr);
    execl("/proc/self/exe", "nuvio-native-legacy", (char *)NULL);
  }
  return ok;
}
