// Equipe (direcao, roteiro, producao...) do titulo, para a aba Producao do
// detalhe. A lista vem do /credits do TMDB, ao vivo, e vive so na memoria do
// titulo aberto.
#ifndef NV_EQUIPE_H
#define NV_EQUIPE_H

#define EQUIPE_MAX 18
void equipe_pedir(const char *tipo, long tmdb, const char *imdb);
void equipe_limpar(void);
int  equipe_carregando(void);
int  equipe_n(void);
const char *equipe_nome(int i);
const char *equipe_papel(int i);
const char *equipe_foto(int i);
long equipe_tmdb(int i);

#endif
