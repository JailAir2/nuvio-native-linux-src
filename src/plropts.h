// OPCOES DO PLAYER: a folha de ajustes de video e audio aberta pelo botao
// "Opcoes do player" na barra do player. Traz as opcoes do Nuvio-HTPC
// (anime shader, debanding, desentrelacamento, nitidez, redimensionamento,
// grao de filme, tipo de tela, interpolacao de movimento, perfil de audio,
// canais de audio, reforco de dialogo e surround para fones).
//
// As escolhas ficam em player-opts.txt (dados_gravar) e sao aplicadas ao mpv
// por video_aplicar_opcoes_player() (video.c).
#ifndef NV_PLROPTS_H
#define NV_PLROPTS_H
#include <SDL2/SDL.h>

// Guarda a pasta de arte (os shaders ficam em <dirArte>/shaders).
void plropts_recursos(const char *dirArte);
// Le as escolhas salvas. Chamar uma vez no arranque.
void plropts_iniciar(void);
void plropts_abrir(void);
int  plropts_aberta(void);
float plropts_anim(void);
void plropts_evento(const SDL_Event *e);
void plropts_atualizar(float dt, Uint32 agora);
void plropts_desenhar(Uint32 agora);
// Valor da escolha atual de uma opcao (chave: "deband", "scale", ...).
const char *plropts_valor(const char *chave);
// Pasta dos shaders ("" se nao houver).
const char *plropts_dir_shaders(void);
#endif
