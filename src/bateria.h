// BATERIA DO CONTROLE NA ILHA DO RELOGIO (v2.29).
//
// Le a carga do controle Bluetooth ligado nesta TV e a desenha ao lado do
// relogio, dentro da pilula. A leitura roda num fio proprio: a Home nunca
// espera. Uma leitura nos primeiros 2 s e depois a cada 60 s.
//
// Ordem da leitura (o dono pediu esta ordem):
//   1. BlueZ por D-Bus: org.bluez.Battery1, propriedade Percentage. Sem
//      libdbus no build: busctl num processo curto, com prazo.
//   2. /sys/class/power_supply/<sup>/capacity do controle.
//   3. upower (upower -d).
//
// O controle pode estar sob o Steam Input: o aparelho Bluetooth continua na
// lista do BlueZ e a fonte de energia continua em /sys, entao a leitura nao
// depende de o jogo ver o controle.
#ifndef NV_BATERIA_H
#define NV_BATERIA_H

// Forma do glifo, tirada de vendor:product e do nome. Desenho proprio, de
// traco, no mesmo peso dos outros icones: nao e logo copiado.
enum { BAT_FORMA_GENERICA, BAT_FORMA_DS4, BAT_FORMA_DUALSENSE, BAT_FORMA_XBOX, BAT_FORMA_STEAM, BAT_FORMA_SWITCH };
// Fonte que deu o numero.
enum { BAT_FONTE_NENHUMA, BAT_FONTE_BLUEZ, BAT_FONTE_SYSFS, BAT_FONTE_UPOWER };

// Comeca o fio (uma vez). Seguro chamar a cada quadro.
void bateria_iniciar(void);
// 1 = um controle esta ligado e reporta algo (ou nada, ver bateria_conhecida).
int  bateria_presente(void);
// Carga 0..100; -1 = o controle esta ligado mas nao reporta carga.
int  bateria_nivel(void);
int  bateria_fonte(void);
int  bateria_forma(void);
const char *bateria_nome(void);
// Desenha alinhado a direita em xDir, centrado em yc. Pinta o glifo, a
// porcentagem e, com foco, o nome do controle.
void bateria_desenhar(float xDir, float yc, float a);
// Retangulo da bolha desenhada por bateria_desenhar. 0 = bolha escondida.
int  bateria_rect(float xDir, float yc, float *x, float *y, float *w, float *h);
// 1 = ha um controle ligado por Bluetooth agora.
int  bateria_bluetooth_conectado(void);
// Desliga SO o controle Bluetooth (o Bluetooth do aparelho fica ligado).
// 1 = pedido enviado ao BlueZ.
int  bateria_desconectar_controle(void);

#endif
