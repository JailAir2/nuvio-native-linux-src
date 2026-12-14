// PREFERENCIAS DESTA TV EM UM ARQUIVO (v2.26).
//
// Exporta so o que pertence a ESTE aparelho: os arquivos locais de ajuste que
// moram em ~/.nuvio. O que vem da conta e sincroniza sozinho (addons, login,
// Simkl, Discord, historico) fica de fora, e nenhum valor com cara de chave,
// token ou senha entra no arquivo.
#ifndef NV_PREFS_H
#define NV_PREFS_H

#include <stddef.h>

// Escreve nuvio-preferences.json na pasta de dados e devolve o caminho em
// `destino`. 1 = gravado.
int prefs_exportar(char *destino, size_t tam);

// Le o arquivo indicado (caminho completo ou nome dentro da pasta de dados),
// confere o formato e grava os arquivos locais. 1 = aplicado.
int prefs_importar(const char *arquivo);

// Caminho padrao do arquivo (pasta de dados + nuvio-preferences.json).
const char *prefs_arquivo(void);

#endif
