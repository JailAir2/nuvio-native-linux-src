#!/bin/bash
# Build the AppDir and the self-contained AppImage for Linux x86_64.
#
#   bash build/make-appimage.sh              # build + package
#   bash build/make-appimage.sh --no-build   # package an existing binary
#
# Needs: cmake, a C compiler, sdl2/libmpv dev packages, patchelf, curl, wget.
# The binary is picked from build/linux/nuvio-native-legacy.
set -euo pipefail
cd "$(dirname "$0")/.."
RAIZ="$PWD"

BUILD=1
[ "${1:-}" = "--no-build" ] && BUILD=0

APP=nuvio-native-legacy
SAIDA="${NUVIO_APPIMAGE_OUT:-$HOME/Nuvio-Native-Legacy-x86_64.AppImage}"
APPDIR="$RAIZ/build/AppDir"
BIN="$RAIZ/build/linux/$APP"

# Never ship these: SteamOS owns the GPU/window stack, the sound stack and the
# C runtime. Uma lib de cliente de som (pulse, alsa, pipewire, sndio) tem
# ficheiros privados fora do caminho normal de busca — no Ubuntu,
# libpulsecommon-*.so vive em usr/lib/x86_64-linux-gnu/pulseaudio/, os plugins
# do ALSA em alsa-lib/ e os modulos do pipewire em pipewire-0.3/ — e um cliente
# de som empacotado a falar com o servidor de som do SteamOS cruza versoes.
# Usamos sempre a pilha de som do sistema, tal como o libcurl do login.
EXCLUI=(
  "libc.so.6" "libm.so.6" "libpthread.so.0" "libdl.so.2" "librt.so.1"
  "libGL.so.1" "libEGL.so.1" "libGLESv2.so.2" "libGLX.so.0" "libGLdispatch.so.0"
  "libOpenGL.so.0" "libdrm.so.2" "libwayland-client.so.0" "libwayland-server.so.0"
  "libwayland-egl.so.1" "libwayland-cursor.so.0" "libX11.so.6" "libX11-xcb.so.1"
  "libxcb.so.1" "libgbm.so.1" "libstdc++.so.6" "libgcc_s.so.1" "ld-linux-x86-64.so.2"
  "libpulse.so.0" "libpulse-simple.so.0" "libpulse-mainloop-glib.so.0"
  "libasound.so.2" "libpipewire-0.3.so.0" "libsndio.so.7"
)
# Ficheiros privados de uma lib do sistema (mesma regra, por padrao de nome).
EXCLUI_PADRAO=(
  "libpulsecommon-*" "libspa-*" "libasound_module_*" "libpipewire-module-*"
)

# Teste de texto: falha o build se a tabela de idiomas estiver fora de ordem ou
# se uma frase de tela passada por i18n("...") nao tiver linha em ingles.
echo "teste de texto:"
python3 tools/check_texto.py

MOTOR_DIR="${NUVIO_P2P_MOTOR_DIR:-${NUVIO_P2P_MOTOR:-$HOME/.nuvio-p2p-motor}/linux}"
# CMake needs the header next to the .so. If the motor folder only has the
# .so, stage one in build/ with the engine header from this repo.
MOTOR_CMAKE=""
if [ "${NUVIO_P2P_MOTOR:-}" != none ]; then
  if [ -s "$MOTOR_DIR/libnuvio_engine.so" ] && [ -s "$MOTOR_DIR/include/nuvio_engine/nuvio_engine.h" ]; then
    MOTOR_CMAKE="$MOTOR_DIR"
  elif [ -s "$MOTOR_DIR/libnuvio_engine.so" ] && [ -s "$RAIZ/engine/include/nuvio_engine/nuvio_engine.h" ]; then
    MOTOR_CMAKE="$RAIZ/build/p2p-motor"
    rm -rf "$MOTOR_CMAKE"
    mkdir -p "$MOTOR_CMAKE/include"
    cp -a "$RAIZ/engine/include/nuvio_engine" "$MOTOR_CMAKE/include/"
    cp -a "$MOTOR_DIR/libnuvio_engine.so" "$MOTOR_CMAKE/libnuvio_engine.so"
  fi
fi

if [ "$BUILD" = 1 ]; then
  if [ -n "$MOTOR_CMAKE" ]; then
    cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release -DNV_P2P_MOTOR=ON -DNV_P2P_MOTOR_DIR="$MOTOR_CMAKE"
  else
    cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release -DNV_P2P_MOTOR=OFF
  fi
  cmake --build build/linux -j"$(nproc)"
fi
[ -x "$BIN" ] || { echo "erro: $BIN nao existe" >&2; exit 1; }
if [ -n "$MOTOR_CMAKE" ]; then
  # The P2P boundary only compiles with NV_P2P_MOTOR. Without this check an
  # AppImage can carry the .so while the binary still has no engine at all.
  if ! grep -q "libnuvio_engine.so missing from the package" "$BIN"; then
    echo "erro: binario compilado sem o motor P2P (NV_P2P_MOTOR)" >&2
    exit 1
  fi
fi

rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib" "$APPDIR/usr/share/nuvio" \
         "$APPDIR/usr/share/applications" "$APPDIR/usr/share/icons/hicolor/512x512/apps"

install -m755 "$BIN" "$APPDIR/usr/bin/$APP"

# --- YouTube in-app trailer resolver ----------------------------------------
# The app calls these two tools beside its binary to get a direct video URL
# for TMDB YouTube trailers, then plays it in its own fullscreen mpv player.
YTDLP="$RAIZ/build/vendor/yt-dlp"
QJS="$RAIZ/build/vendor/qjs"
mkdir -p "$RAIZ/build/vendor"
if [ ! -x "$YTDLP" ]; then
  echo "baixando yt-dlp..."
  curl -sfL -o "$YTDLP.tmp" https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux
  chmod +x "$YTDLP.tmp"
  mv "$YTDLP.tmp" "$YTDLP"
fi
if [ ! -x "$QJS" ]; then
  echo "compilando quickjs..."
  QVER=2025-09-13
  QDIR="$RAIZ/build/vendor/quickjs-$QVER"
  rm -rf "$QDIR"
  curl -sfL -o "$RAIZ/build/vendor/quickjs.tar.xz" "https://bellard.org/quickjs/quickjs-$QVER.tar.xz"
  tar -xf "$RAIZ/build/vendor/quickjs.tar.xz" -C "$RAIZ/build/vendor"
  make -C "$QDIR" -j"$(nproc)" qjs
  cp "$QDIR/qjs" "$QJS"
  chmod +x "$QJS"
fi
install -m755 "$YTDLP" "$APPDIR/usr/bin/yt-dlp"
install -m755 "$QJS" "$APPDIR/usr/bin/qjs"
command -v strip >/dev/null && strip --strip-debug "$APPDIR/usr/bin/qjs" 2>/dev/null || true
echo "youtube tools: yt-dlp $(du -h "$APPDIR/usr/bin/yt-dlp" | cut -f1), qjs $(du -h "$APPDIR/usr/bin/qjs" | cut -f1)"

# --- motor P2P: a .so vai AO LADO do binario -------------------------------
# p2pmotor_motor.c a abre por dlopen no diretorio do executavel. Dentro do
# AppImage esse diretorio e usr/bin, entao a .so mora ali (nao em usr/lib).
# Sem motor NAO se empacota: ja saiu um linux-v1.1 que so falhava no Deck.
if [ "${NUVIO_P2P_MOTOR:-}" = none ]; then
  echo "motor P2P: DESLIGADO de proposito (NUVIO_P2P_MOTOR=none)" >&2
else
  [ -s "$MOTOR_DIR/libnuvio_engine.so" ] || {
    echo "erro: $MOTOR_DIR/libnuvio_engine.so nao existe." >&2
    echo "  rode tools/p2p-motor/build-linux.sh, ou NUVIO_P2P_MOTOR=none para um build sem P2P." >&2
    exit 1
  }
  install -m755 "$MOTOR_DIR/libnuvio_engine.so" "$APPDIR/usr/bin/libnuvio_engine.so"
  echo "motor P2P: $(ls -lh "$APPDIR/usr/bin/libnuvio_engine.so" | awk '{print $5}')"
  if command -v nm >/dev/null && [ "$(nm -D --defined-only "$APPDIR/usr/bin/libnuvio_engine.so" | grep -c ' T nuvio_engine_')" -lt 20 ]; then
    echo "erro: a libnuvio_engine.so nao exporta a API C nuvio_engine_*" >&2
    exit 1
  fi
fi

# Arte, fontes e metadados do pacote. Tudo somente leitura, como no AppImage.
cp -a deploy/app/art deploy/app/fonts deploy/app/appinfo.json "$APPDIR/usr/share/nuvio/"
[ -d deploy/app/licencas ] && cp -a deploy/app/licencas "$APPDIR/usr/share/nuvio/"

# Lista de exemplo: o app copia para ~/.local/share/nuvio-native-legacy.
if [ ! -f "$APPDIR/usr/share/nuvio/art/addons.txt" ]; then
  cp deploy/app/art/addons.txt.example "$APPDIR/usr/share/nuvio/art/addons.txt"
fi

install -m755 add-addons.sh "$APPDIR/add-addons.sh"

# Icone: o maior PNG do pacote.
ICONE="deploy/app/icon-large.png"
[ -f "$ICONE" ] || ICONE="deploy/app/icon.png"
cp "$ICONE" "$APPDIR/usr/share/icons/hicolor/512x512/apps/$APP.png"
cp "$ICONE" "$APPDIR/$APP.png"

cat > "$APPDIR/$APP.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=Nuvio Native Legacy
GenericName=Media browser
Comment=Native Nuvio client for Linux (Steam Deck / SteamOS)
Exec=nuvio-native-legacy
Icon=nuvio-native-legacy
Terminal=false
Categories=AudioVideo;Video;Player;Network;
StartupWMClass=Nuvio
DESKTOP
cp "$APPDIR/$APP.desktop" "$APPDIR/usr/share/applications/$APP.desktop"

# AppRun: resolve o proprio caminho, expoe a arte do pacote e usa as libs nossas.
cat > "$APPDIR/AppRun" <<'APPRUN'
#!/bin/sh
# AppRun do Nuvio Native Legacy (AppImage).
HERE="$(dirname "$(readlink -f "$0")")"
export LD_LIBRARY_PATH="$HERE/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# Gamescope e Wayland: o SDL2 escolhe o driver; nao forcar nada aqui.
ARTE="$HERE/usr/share/nuvio/art"
exec "$HERE/usr/bin/nuvio-native-legacy" "$ARTE" "$@"
APPRUN
chmod 755 "$APPDIR/AppRun"

# --- bibliotecas: ldd + patchelf para $ORIGIN/../lib -------------------------
excluida() {
  local nome="$1" e p
  for e in "${EXCLUI[@]}"; do [ "$nome" = "$e" ] && return 0; done
  for p in "${EXCLUI_PADRAO[@]}"; do
    # shellcheck disable=SC2254
    case "$nome" in $p) return 0 ;; esac
  done
  return 1
}

copiar_lib() {
  local lib="$1" nome destino
  nome="$(basename "$lib")"
  excluida "$nome" && return 0
  destino="$APPDIR/usr/lib/$nome"
  [ -e "$destino" ] && return 0
  [ -r "$lib" ] || return 0
  cp -L "$lib" "$destino"
  echo "  + $nome"
}

LIBDIRS=()
copiar_deps() {
  local alvo="$1" saida
  # NUVIO_SYSROOT entra na busca: numa maquina sem os pacotes instalados, o ldd
  # so resolve o que estiver la (e "=> not found" nao pode derrubar o script).
  saida="$(LD_LIBRARY_PATH="${NUVIO_SYSROOT:+$NUVIO_SYSROOT/usr/lib/x86_64-linux-gnu:$NUVIO_SYSROOT/usr/lib:}${LD_LIBRARY_PATH:-}" ldd "$alvo" 2>/dev/null || true)"
  while read -r linha; do
    case "$linha" in
      *"=>"*)
        local lib
        lib="$(printf '%s' "$linha" | awk '{print $3}')"
        if [ -n "$lib" ] && [ -r "$lib" ]; then copiar_lib "$lib"; fi
        ;;
    esac
  done <<< "$saida"
}

echo "bibliotecas:"
copiar_deps "$APPDIR/usr/bin/$APP"

# Bibliotecas que so entram por dlopen: o ldd nao as ve, porque o app nao as
# linka. libcurl e a do login: sem ela no pacote vale a do sistema — na SteamOS
# e mais nova e pede simbolos da OpenSSL dela, que nao fecham com a OpenSSL
# (mais antiga) que o AppImage traz. O dlopen falha e o login morre antes de
# qualquer pedido (o aviso mostra "[transport; curl 2]").
for nome in libcurl.so.4; do
  achou=""
  for d in "${NUVIO_LIBDIRS:-}" "${NUVIO_SYSROOT:+$NUVIO_SYSROOT/usr/lib/x86_64-linux-gnu}" \
           "${NUVIO_SYSROOT:+$NUVIO_SYSROOT/usr/lib}" \
           /usr/lib/x86_64-linux-gnu /usr/lib64 /usr/lib /usr/local/lib; do
    [ -n "$d" ] || continue
    if [ -e "$d/$nome" ]; then achou="$d/$nome"; break; fi
  done
  if [ -z "$achou" ] && command -v ldconfig >/dev/null; then
    achou="$(ldconfig -p 2>/dev/null | awk -v n="$nome" '$1 == n {print $NF; exit}')"
  fi
  if [ -n "$achou" ]; then
    echo "  dlopen: $nome de $achou"
    copiar_lib "$achou"
  else
    echo "  aviso: $nome nao encontrada; o app vai usar a do sistema" >&2
  fi
done
# Depois das nossas, as de cada lib copiada (libmpv puxa ffmpeg, SDL2_image puxa
# png/jpeg/tiff/webp, e assim por diante).
for passada in 1 2 3 4 5 6; do
  novo=0
  for lib in "$APPDIR/usr/lib/"*.so*; do
    [ -e "$lib" ] || continue
    antes="$(ls "$APPDIR/usr/lib" | wc -l)"
    copiar_deps "$lib"
    depois="$(ls "$APPDIR/usr/lib" | wc -l)"
    [ "$antes" != "$depois" ] && novo=1
  done
  [ "$novo" = 0 ] && break
done

# Strip de debug das libs copiadas (o binario fica com -g para backtrace).
command -v strip >/dev/null && for lib in "$APPDIR/usr/lib/"*.so*; do
  [ -e "$lib" ] && strip --strip-unneeded "$lib" 2>/dev/null || true
done
command -v strip >/dev/null && strip --strip-debug "$APPDIR/usr/bin/$APP" 2>/dev/null || true

# rpath: cada binario e cada lib procuram em $ORIGIN/../lib e em $ORIGIN.
patch_elf() {
  local f="$1" rp
  case "$f" in *.so*) rp='$ORIGIN' ;; *) rp='$ORIGIN/../lib:$ORIGIN' ;; esac
  patchelf --set-rpath "$rp" "$f" 2>/dev/null || echo "  aviso: patchelf falhou em $f" >&2
}
for lib in "$APPDIR/usr/lib/"*.so*; do
  [ -e "$lib" ] && patch_elf "$lib"
done
patch_elf "$APPDIR/usr/bin/$APP"

# --- auditoria ---------------------------------------------------------------
# O que fica de fora e o que vai dentro, e a prova de que nada do pacote fica
# com uma dependencia sem destino. Uma lib sem destino so aparece mais tarde,
# com "error while loading shared libraries", como o libpulsecommon-16.1.so do
# linux-v1.1. Aqui o build para antes de gerar o AppImage.
# A busca do ldd tem o AppDir primeiro (como o AppRun) e depois o sistema. Os
# subdiretorios do sistema entram na lista porque as libs do sistema os pedem
# pelo RUNPATH: /usr/lib/x86_64-linux-gnu/libpulse.so.0 procura
# libpulsecommon-16.1.so em /usr/lib/x86_64-linux-gnu/pulseaudio. Sem eles, o
# ldd acusaria uma falta que o SteamOS resolve sozinho.
SUB_AUDIT=()
if [ -n "${NUVIO_SYSROOT:-}" ]; then
  for d in "$NUVIO_SYSROOT/usr/lib/x86_64-linux-gnu" "$NUVIO_SYSROOT/usr/lib"; do
    [ -d "$d" ] || continue
    SUB_AUDIT+=("$d")
    for sub in "$d"/*/; do [ -d "$sub" ] && SUB_AUDIT+=("${sub%/}"); done
  done
fi
BUSCA_AUDIT="$APPDIR/usr/lib$(IFS=:; [ ${#SUB_AUDIT[@]} -gt 0 ] && printf ':%s' "${SUB_AUDIT[*]}")"
echo "politica de bibliotecas:"
echo "  fora (do sistema): ${EXCLUI[*]} ${EXCLUI_PADRAO[*]}"
echo "  dentro ($(ls "$APPDIR/usr/lib" | wc -l)): $(ls "$APPDIR/usr/lib" | tr '\n' ' ')"
echo "  motor P2P (usr/bin): $(ls -1 "$APPDIR/usr/bin" | tr '\n' ' ')"

echo "auditoria (ldd em todo o pacote):"
FALTANDO=0
for alvo in "$APPDIR/usr/bin/$APP" "$APPDIR/usr/bin/"*.so* "$APPDIR/usr/lib/"*.so*; do
  [ -e "$alvo" ] || continue
  # O motor P2P vem pronto de outra maquina (glibc mais nova): o ldd daqui nao
  # o resolve, e ele usa so libc/libm do sistema. Fora da auditoria.
  [ "${alvo##*/}" = "libnuvio_engine.so" ] && continue
  while IFS= read -r linha; do
    case "$linha" in
      *"not found"*)
        echo "  SEM DESTINO: $(basename "$alvo") precisa de $(printf '%s' "$linha" | awk '{print $1}')"
        FALTANDO=$((FALTANDO + 1))
        ;;
    esac
  done <<< "$(LD_LIBRARY_PATH="$BUSCA_AUDIT" ldd "$alvo" 2>/dev/null || true)"
done
if [ "$FALTANDO" -gt 0 ]; then
  echo "erro: $FALTANDO dependencia(s) sem destino no pacote" >&2
  exit 1
fi
echo "  ok: zero dependencias sem destino"

echo "AppDir pronto: $APPDIR ($(du -sh "$APPDIR" | cut -f1))"

# --- AppImage ---------------------------------------------------------------
TOOL="$RAIZ/build/appimagetool-x86_64.AppImage"
if [ ! -x "$TOOL" ]; then
  echo "baixando appimagetool..."
  (curl -sfL -o "$TOOL" \
    https://github.com/AppImage/AppImageKit/releases/download/continuous/appimagetool-x86_64.AppImage \
   || wget -qO "$TOOL" \
    https://github.com/AppImage/AppImageKit/releases/download/continuous/appimagetool-x86_64.AppImage)
  chmod +x "$TOOL"
fi

rm -f "$SAIDA"
# Sem FUSE na maquina de build: extrai e roda.
ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$TOOL" --no-appstream "$APPDIR" "$SAIDA"
chmod +x "$SAIDA"
echo "AppImage: $SAIDA ($(du -h "$SAIDA" | cut -f1))"

# --- conferencia do que ficou DENTRO do AppImage ------------------------------
# O pacote so presta se as bibliotecas de video, os SDL e o motor P2P estao
# la dentro. Falta de qualquer um deles = build falhou, antes de publicar.
echo "conferencia do pacote (dentro do AppImage):"
EXTRAI="$(mktemp -d)"
(cd "$EXTRAI" && "$SAIDA" --appimage-extract >/dev/null)
FALTA=0
for p in usr/lib/libmpv.so.2 usr/lib/libSDL2-2.0.so.0 \
         usr/lib/libSDL2_image-2.0.so.0 usr/lib/libSDL2_ttf-2.0.so.0 \
         usr/bin/libnuvio_engine.so usr/bin/yt-dlp usr/bin/qjs; do
  f="$EXTRAI/squashfs-root/$p"
  if [ ! -e "$f" ]; then
    echo "  FALTANDO: $p" >&2
    FALTA=$((FALTA + 1))
  else
    echo "  $p $(stat -Lc%s "$f") bytes"
  fi
done
rm -rf "$EXTRAI"
if [ "$FALTA" -gt 0 ]; then
  echo "erro: $FALTA arquivo(s) obrigatorio(s) faltando no AppImage" >&2
  exit 1
fi
echo "  ok: os 7 arquivos obrigatorios estao no AppImage"
