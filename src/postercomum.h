// UM CAMINHO SO PARA O CARTAZ DE TODO CARTAO (v2.30).
//
// Antes cada tela escolhia a arte do seu jeito: home.c lia item->poster, a
// fileira de recomendacoes da ficha do titulo nao passava pelo provedor de
// arte, e um item sem `poster` ficava so com o titulo, mesmo tendo fundo.
//
// Ordem daqui (o dono pediu nesta ordem):
//   1. o addon de arte (posterprov_card_addon: SpatialPosters/RPDB/modelo);
//   2. o cartaz do proprio addon do item (item->poster);
//   3. o fundo do item (item->backdrop);
//   4. a arte de canal ou de pasta (item->logo).
// So quando as quatro faltam o cartao fica com o titulo.
//
// CACHE EM DISCO: toda URL que ja funcionou fica em posters-cache.txt, por id.
// Um cartao que funcionou uma vez continua com arte depois de reiniciar, mesmo
// com o provedor fora do ar. Grava no maximo a cada 5 s.
//
// Falha: uma linha por cartao, com o id, o nome do addon e o motivo. Nunca por
// quadro: o conjunto `jaReclamou` guarda os ids ja reclamados nesta sessao.
#ifndef NV_POSTERCOMUM_H
#define NV_POSTERCOMUM_H

#include "catalogo.h"

// Carrega o cache do disco (uma vez; seguro chamar a cada quadro).
void postercomum_iniciar(void);
// O cartaz do item, na ordem acima. Nunca devolve NULL.
const char *postercomum_item(const CatItem *it);
// Mesma ordem, para telas que tem os campos soltos.
const char *postercomum_campos(const char *origem, const char *imdb, long tmdb,
                               const char *tipo, const char *poster,
                               const char *fundo, const char *canal);
// Registra a falha de um cartao (uma linha no log por id).
void postercomum_falha(const char *id, const char *addon, const char *motivo);

#endif
