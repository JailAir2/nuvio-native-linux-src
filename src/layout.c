#include "layout.h"

int layout_modo_resolver(int preferencia, int automaticoMobile) {
  if (preferencia == 0) return 0;
  if (preferencia == 1) return 1;
  return automaticoMobile != 0;
}

float nv_layout_w = NV_TELA_BASE_W;
float nv_layout_h = NV_TELA_BASE_H;

#ifdef NV_TOUCH_UI
static int telaW = (int)NV_TELA_BASE_W;
static int telaH = (int)NV_TELA_BASE_H;
static int modoMobile;

static void layoutAtualizar(void) {
  if (modoMobile) {
    float shortEdge = (float)(telaW < telaH ? telaW : telaH);
    nv_layout_w = NV_TELA_BASE_H * (float)telaW / shortEdge;
    nv_layout_h = NV_TELA_BASE_H * (float)telaH / shortEdge;
  } else {
    nv_layout_w = NV_TELA_BASE_W;
    nv_layout_h = NV_TELA_BASE_H;
  }
}

void layout_tela_definir(int width, int height) {
  if (width > 0 && height > 0) {
    telaW = width;
    telaH = height;
    layoutAtualizar();
  }
}

void layout_modo_definir(int mobile) {
  modoMobile = mobile != 0;
  layoutAtualizar();
}
int layout_modo_mobile(void) { return modoMobile; }
#else
// v3.3.15: desktop/TV. The layout keeps the 16:9 shape of the interface and
// grows the axis that has spare room, so every rectangle is drawn at one
// scale. A 1280x800 screen gives 1920x1200 instead of a stretched 1920x1080.
void layout_tela_definir(int width, int height) {
  if (width <= 0 || height <= 0) return;
  float aspect = (float)width / (float)height;
  float base = NV_TELA_BASE_W / NV_TELA_BASE_H;
  if (aspect <= base) {
    nv_layout_w = NV_TELA_BASE_W;
    nv_layout_h = NV_TELA_BASE_W / aspect;
  } else {
    nv_layout_h = NV_TELA_BASE_H;
    nv_layout_w = NV_TELA_BASE_H * aspect;
  }
}
void layout_modo_definir(int mobile) { (void)mobile; }
int layout_modo_mobile(void) { return 0; }
#endif

