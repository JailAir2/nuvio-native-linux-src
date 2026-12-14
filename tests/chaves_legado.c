// v2.28: um settings.txt escrito pela v2.27 (chaves em portugues) ainda
// carrega todos os ajustes, e o arquivo e regravado em ingles.
//
//   bash tests/chaves_legado.sh
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/ajustes.c"

// main.c nao entra no link do teste (tem main()). Stub do que ele exporta.
void nv_tela_cheia_alternar(void) { }

static int acha(const char *antiga, const char *nova) {
  for (int i = 0; i < AJ_N; i++)
    if (CHAVE[i] && (!strcmp(CHAVE[i], nova) || (CHAVE_VELHA[i] && !strcmp(CHAVE_VELHA[i], antiga))))
      return i;
  return -1;
}

int main(void) {
  char dir[] = "/tmp/nv-legado-XXXXXX";
  char caminho[600];
  FILE *f;
  int erros = 0;
  if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
  snprintf(caminho, sizeof caminho, "%s/settings.txt", dir);
  f = fopen(caminho, "w");
  if (!f) { perror("fopen"); return 1; }
  // Um arquivo da v2.27: chaves em portugues, valores conhecidos.
  fputs("qualidade 3\n", f);
  fputs("legendaIdioma 4\n", f);
  fputs("audioIdioma 5\n", f);
  fputs("idioma 2\n", f);
  fputs("idiomaAutoLocal 0\n", f);
  fputs("itensFileiraLocal 2\n", f);
  fputs("cacheSeekLocal 1\n", f);
  fputs("proporcaoPadraoLocal 1\n", f);
  fputs("telaCheiaLocal 1\n", f);
  fputs("homeLayoutLocal 1\n", f);
  fputs("trailerDestaqueSomLocal 0\n", f);
  fclose(f);

  dados_iniciar(dir);
  ajustes_dir(dir);

  struct { const char *velha, *nova; int esperado; } casos[] = {
    { "qualidade", "quality", 3 },
    { "legendaIdioma", "subtitleLanguage", 4 },
    { "audioIdioma", "audioLanguage", 5 },
    { "itensFileiraLocal", "itemsRowLocal", 2 },
    { "cacheSeekLocal", "cacheSeekLocal", 1 },
    { "proporcaoPadraoLocal", "aspectDefaultLocal", 1 },
    { "telaCheiaLocal", "fullScreenLocal", 1 },
    { "homeLayoutLocal", "homeLayoutLocal", 1 },
    { "trailerDestaqueSomLocal", "heroTrailerSoundLocal", 0 },
  };
  for (unsigned k = 0; k < sizeof casos / sizeof *casos; k++) {
    int i = acha(casos[k].velha, casos[k].nova);
    if (i < 0) { printf("FALHA: chave %s/%s nao existe\n", casos[k].velha, casos[k].nova); erros++; continue; }
    if (valor[i] != casos[k].esperado) {
      printf("FALHA: %s (indice %d) veio %d, esperado %d\n", casos[k].velha, i, valor[i], casos[k].esperado);
      erros++;
    } else {
      printf("ok: %-22s -> %-22s = %d\n", casos[k].velha, CHAVE[i], valor[i]);
    }
  }

  // O arquivo foi regravado em ingles?
  f = fopen(caminho, "r");
  if (!f) { printf("FALHA: settings.txt sumiu depois da migracao\n"); erros++; }
  else {
    char linha[256];
    int velhas = 0, novas = 0;
    while (fgets(linha, sizeof linha, f)) {
      if (!strncmp(linha, "quality ", 8) || !strncmp(linha, "subtitleLanguage ", 17)) novas++;
      if (!strncmp(linha, "qualidade ", 10) || !strncmp(linha, "legendaIdioma ", 14)) velhas++;
    }
    fclose(f);
    printf("arquivo regravado: %d linhas em ingles, %d em portugues\n", novas, velhas);
    if (novas < 2 || velhas) erros++;
  }
  printf(erros ? "FALHOU (%d)\n" : "PASSOU\n", erros);
  return erros ? 1 : 0;
}
