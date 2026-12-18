#include "plropts.h"
#include "gfx.h"
#include "text.h"
#include "idioma.h"
#include "ajustes.h"
#include "ponteiro.h"
#include "dados.h"
#include "video.h"
#include "player.h"
#include "ctxmenu.h"
#define NV_ESCALA_TELA
#include "escala.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef struct { const char *rot, *val; } PlrEscolha;
typedef struct {
  const char *chave, *rotulo, *icone;
  const PlrEscolha *esc;
  int n, padrao, atual;
} PlrOpcao;

static const PlrEscolha E_ONOFF[] = {
  { "Desligado", "no" }, { "Ligado", "yes" },
};
static const PlrEscolha E_ANIME[] = {
  { "Desligado", "off" }, { "Otimizado", "optimized" }, { "Rápido", "fast" }, { "HQ", "hq" },
  { "Mode A Fast", "a_fast" }, { "Mode A HQ", "a_hq" },
  { "Mode B Fast", "b_fast" }, { "Mode B HQ", "b_hq" },
  { "Mode C Fast", "c_fast" }, { "Mode C HQ", "c_hq" },
};
static const PlrEscolha E_SHARPEN[] = {
  { "Desligado", "0" }, { "Suave", "1.0" }, { "Alto", "2.0" },
};
static const PlrEscolha E_SCALE[] = {
  { "Padrão", "spline36" }, { "Nítido", "ewa_lanczossharp" }, { "Rápido", "bilinear" },
};
static const PlrEscolha E_GRAIN[] = {
  { "Padrão", "default" }, { "Nenhum", "none" }, { "Leve", "light" }, { "Forte", "heavy" },
};
static const PlrEscolha E_DISPLAY[] = {
  { "LCD", "lcd" }, { "OLED", "oled" },
};
static const PlrEscolha E_AUDIO[] = {
  { "Desligado", "" },
  { "Normalizar volume", "dynaudnorm=f=150:g=15" },
  { "Modo noite", "lavfi=[acompressor=ratio=3:threshold=-20dB:attack=20:release=300:makeup=4dB]" },
  { "Clareza de voz", "lavfi=[equalizer=f=300:t=q:w=1:g=-3,equalizer=f=2800:t=q:w=1:g=5]" },
  { "Mais graves", "lavfi=[bass=g=7:f=110:w=0.6]" },
  { "Menos graves", "lavfi=[bass=g=-8:f=110:w=0.6]" },
};
static const PlrEscolha E_CHANNELS[] = {
  { "Automático (saída do aparelho)", "auto-safe" },
  { "Estéreo (mixagem)", "stereo" },
  { "5.1", "5.1" }, { "7.1", "7.1" },
};
static const PlrEscolha E_DIALOGUE[] = {
  { "Normal", "" }, { "+3 dB", "center_mix_level=1.0" },
  { "+6 dB", "center_mix_level=1.414" }, { "+9 dB", "center_mix_level=2.0" },
};
static const PlrEscolha E_HEADPHONE[] = {
  { "Desligado", "" }, { "Ligado", "on" },
};

static PlrOpcao ops[] = {
  { "anime_shader", "Anime shader", "aj_sparkles", E_ANIME, 10, 0, 0 },
  { "deband", "Debanding", "aj_layers", E_ONOFF, 2, 0, 0 },
  { "deinterlace", "Desentrelaçamento", "aj_activity", E_ONOFF, 2, 0, 0 },
  { "sharpen", "Nitidez", "aj_zap", E_SHARPEN, 3, 0, 0 },
  { "scale", "Redimensionamento", "aj_image", E_SCALE, 3, 0, 0 },
  { "film_grain", "Grão de filme", "aj_film", E_GRAIN, 4, 0, 0 },
  { "display", "Tipo de tela", "aj_palette", E_DISPLAY, 2, 0, 0 },
  { "interp", "Interpolação de movimento", "aj_gauge", E_ONOFF, 2, 0, 0 },
  { "audio_profile", "Perfil de áudio", "aj_audio-lines", E_AUDIO, 6, 0, 0 },
  { "audio_channels", "Canais de áudio", "aj_volume-2", E_CHANNELS, 4, 0, 0 },
  { "dialogue", "Reforço de diálogo (downmix)", "aj_languages", E_DIALOGUE, 4, 0, 0 },
  { "headphone", "Surround para fones", "aj_blend", E_HEADPHONE, 2, 0, 0 },
};
#define N_OPS ((int)(sizeof ops / sizeof *ops))
#define LINHA_RESET N_OPS
#define N_LINHAS (N_OPS + 1)

static int aberta, foco, carregado;
static float anim, focoAnim[N_LINHAS];
static char shaderDir[512];

void plropts_recursos(const char *dirArte) {
  if (dirArte && dirArte[0]) snprintf(shaderDir, sizeof shaderDir, "%s/shaders", dirArte);
  else shaderDir[0] = 0;
}
const char *plropts_dir_shaders(void) { return shaderDir; }

static void salvar(void) {
  char buf[4096];
  size_t u = 0;
  int i;
  buf[0] = 0;
  for (i = 0; i < N_OPS; i++) {
    int n = snprintf(buf + u, sizeof buf - u, "%s=%s\n", ops[i].chave, ops[i].esc[ops[i].atual].val);
    if (n > 0 && u + (size_t)n < sizeof buf) u += (size_t)n;
  }
  dados_gravar("player-opts.txt", buf);
}

void plropts_iniciar(void) {
  char *txt;
  int i;
  if (carregado) return;
  carregado = 1;
  for (i = 0; i < N_OPS; i++) ops[i].atual = ops[i].padrao;
  txt = dados_ler("player-opts.txt");
  if (!txt) return;
  { char *linha = txt;
    while (linha && *linha) {
      char *nl = strchr(linha, '\n');
      char *eq;
      if (nl) *nl = 0;
      eq = strchr(linha, '=');
      if (eq) {
        *eq = 0;
        for (i = 0; i < N_OPS; i++) if (!strcmp(ops[i].chave, linha)) {
          int j;
          for (j = 0; j < ops[i].n; j++) if (!strcmp(ops[i].esc[j].val, eq + 1)) { ops[i].atual = j; break; }
          break;
        }
      }
      linha = nl ? nl + 1 : NULL;
    } }
  free(txt);
}

const char *plropts_valor(const char *chave) {
  int i;
  if (!carregado) plropts_iniciar();
  for (i = 0; i < N_OPS; i++) if (!strcmp(ops[i].chave, chave)) return ops[i].esc[ops[i].atual].val;
  return "";
}

int plropts_aberta(void) { return aberta; }
float plropts_anim(void) { return anim; }

void plropts_abrir(void) {
  if (!carregado) plropts_iniciar();
  aberta = 1; foco = 0; anim = 0.0f;
  memset(focoAnim, 0, sizeof focoAnim);
}

static void mudar(int i, int dir) {
  if (i < 0 || i >= N_OPS) return;
  ops[i].atual = (ops[i].atual + dir + ops[i].n) % ops[i].n;
  salvar();
  video_aplicar_opcoes_player();
}
static void restaurar(void) {
  int i;
  for (i = 0; i < N_OPS; i++) ops[i].atual = ops[i].padrao;
  salvar();
  video_aplicar_opcoes_player();
}

static void ponteiroFoco(int i, int b) { (void)b; if (i >= 0 && i < N_LINHAS) foco = i; }
static void ponteiroAtivar(int i, int b) {
  (void)b;
  if (i < 0 || i >= N_LINHAS) return;
  foco = i;
  if (i == LINHA_RESET) restaurar(); else mudar(i, 1);
}
static void ponteiroFora(int a, int b) { (void)a; (void)b; aberta = 0; }

void plropts_evento(const SDL_Event *e) {
  SDL_Keycode k;
  int ok;
  if (!aberta || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  ok = (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE);
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE || k == SDLK_DELETE) { aberta = 0; return; }
  if (k == SDLK_UP) { foco = (foco + N_LINHAS - 1) % N_LINHAS; return; }
  if (k == SDLK_DOWN) { foco = (foco + 1) % N_LINHAS; return; }
  if (k == SDLK_LEFT) { if (foco < N_OPS) mudar(foco, -1); return; }
  if (k == SDLK_RIGHT) { if (foco < N_OPS) mudar(foco, 1); return; }
  if (ok) {
    if (e->key.repeat) return;
    if (foco == LINHA_RESET) restaurar(); else mudar(foco, 1);
    return;
  }
}

void plropts_atualizar(float dt, Uint32 agora) {
  int i;
  (void)agora;
  if (aberta && !player_aberto()) aberta = 0;
  if (aberta) { anim += dt * 7.0f; if (anim > 1.0f) anim = 1.0f; }
  else { anim -= dt * 7.0f; if (anim < 0.0f) anim = 0.0f; }
  for (i = 0; i < N_LINHAS; i++) {
    float alvo = (aberta && i == foco) ? 1.0f : 0.0f;
    float d = dt * 14.0f; if (d > 1.0f) d = 1.0f;
    focoAnim[i] += (alvo - focoAnim[i]) * d;
  }
}

static void desenharLinha(GfxRect r, const char *rot, const char *icone, const char *valor, float f, float a) {
  float k = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
  float lum = 0.72f + 0.28f * k;
  int cr = 243, cg = 242, cb = 239;
  if (k > 0.01f) {
    if (gfx_foco_placa(r, 0.5f, k, a)) { /* placa do acento */ }
    else if (ajustes_vidro()) gfx_cor(r, 0.5f, 1, 1, 1, 0.14f * k * a);
    else gfx_cor(r, 0.5f, 0.19f, 0.195f, 0.215f, k * a);
  }
  if (icone && icone[0])
    gfx_icone((GfxRect){ r.x + 20.0f, r.y + (r.h - 24.0f) * 0.5f, 24.0f, 24.0f },
              icone, cr / 255.0f, cg / 255.0f, cb / 255.0f, lum * a);
  { float vw = (valor && valor[0]) ? (float)txt_largura(TXT_PG_ROTULO, valor) : 0.0f;
    float lw = r.w - 20.0f - 24.0f - 18.0f - (vw > 0.0f ? vw + 24.0f : 0.0f) - 20.0f;
    TxtLinha t = txt_linha_corta(TXT_PG_ROTULO, rot, cr, cg, cb, 255, lw);
    txt_desenhar_alpha(t, r.x + 20.0f + 24.0f + 18.0f, r.y + (r.h - t.h) * 0.5f, lum * a);
    if (vw > 0.0f) {
      int vr = 200, vg = 199, vb = 196;
      float va = 0.8f * a;
      if (k > 0.01f) {
        float ar, ag, ab;
        ajustes_acento(&ar, &ag, &ab);
        vr = (int)(ar * 255.0f + 0.5f); vg = (int)(ag * 255.0f + 0.5f); vb = (int)(ab * 255.0f + 0.5f);
        va = a;
      }
      { TxtLinha v = txt_linha(TXT_PG_ROTULO, valor, vr, vg, vb, 255);
        txt_desenhar_alpha(v, r.x + r.w - 20.0f - v.w, r.y + (r.h - v.h) * 0.5f, va); }
    } }
}

void plropts_desenhar(Uint32 agora) {
  float a, x, y, w, h, passo, y0;
  int i;
  char sub[96];
  (void)agora;
  if (anim < 0.01f) return;
  ESCALA_INI();
  a = anim;
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0, 0, 0, 0, 0.45f * a);
  w = 640.0f; if (w > NV_TELA_W - 48.0f) w = NV_TELA_W - 48.0f;
  h = NV_TELA_H - 56.0f;
  x = NV_TELA_W - w - 28.0f + (1.0f - a) * 40.0f;
  y = 28.0f;
  { GfxRect p = { x, y, w, h }; ctx_menu_ilha(p, 30.0f, a); }
  if (ponteiro_ativo() && a > 0.5f) {
    ponteiro_camada();
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, ponteiroFora, 0, 0);
    ponteiro_alvo(x, y, w, h, NULL, NULL, 0, 0);
  }
  { TxtLinha t = txt_linha_corta(TXT_ILHA_TITULO, i18n("Opções do player"), 243, 242, 239, 255, w - 64.0f);
    txt_desenhar_alpha(t, x + 32.0f, y + 28.0f, a); }
  snprintf(sub, sizeof sub, "%s · %s", i18n("Vídeo"), i18n("Áudio"));
  { TxtLinha t = txt_linha_corta(TXT_ILHA_APOIO, sub, 243, 242, 239, 255, w - 64.0f);
    txt_desenhar_alpha(t, x + 32.0f, y + 72.0f, 0.55f * a); }
  passo = 62.0f; y0 = y + 112.0f;
  for (i = 0; i < N_LINHAS; i++) {
    GfxRect r = { x + 14.0f, y0 + (float)i * passo, w - 28.0f, 58.0f };
    if (i == LINHA_RESET)
      desenharLinha(r, i18n("Restaurar padrão"), "aj_rotate-ccw", NULL, focoAnim[i], a);
    else
      desenharLinha(r, i18n(ops[i].rotulo), ops[i].icone, i18n(ops[i].esc[ops[i].atual].rot), focoAnim[i], a);
    if (ponteiro_ativo() && a > 0.5f) ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroFoco, ponteiroAtivar, i, 0);
  }
  ESCALA_FIM();
}
