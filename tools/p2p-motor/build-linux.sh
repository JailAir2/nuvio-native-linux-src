#!/bin/bash
# Motor P2P para Linux x86_64 (SteamOS/AppImage): libnuvio_engine.so propria,
# com libtorrent, OpenSSL, zlib, libstdc++, libgcc e libatomic DENTRO, e so a
# API C (nuvio_engine_*) exportada.
#
#   bash tools/p2p-motor/build-linux.sh [pasta]   # padrao ~/.nuvio-p2p-motor/linux
#
# A pasta recebe libnuvio_engine.so + include/nuvio_engine/ (o mesmo formato de
# tools/p2p-motor/build-tpk.sh); tools/p2p-motor/pasta.sh acha a raiz sozinha
# (~/.nuvio-p2p-motor) e o build Linux do app usa essa .so por dlopen ao lado
# do binario.
#
# POR QUE COMPILAR AS DEPENDENCIAS AQUI: o link de uma .so com -fPIC precisa de
# arquivos estaticos compilados com -fPIC. Os .a da distribuicao nem sempre sao
# (Ubuntu nao garante), e sem headers de OpenSSL/Boost este container nao
# consegue nem configurar o libtorrent. Entao OpenSSL e zlib saem do fonte com
# -fPIC em <raiz>/deps; o Boost 1.86 (so headers) e o libtorrent 2.0.12 vem do
# FetchContent do proprio nuvio-engine, pinados no commit 02938d7.
#
# Repro: OpenSSL 3.5.1 e zlib 1.3.1, versoes fixas nas URLs e nos avisos de
# licenca (deploy/app/licencas/p2p-avisos.txt).
set -eu
cd "$(dirname "$0")/../.."
. tools/p2p-motor/pasta.sh
nv_p2p_raiz
W="${1:-${NV_P2P_RAIZ:-$HOME/.nuvio-p2p-motor}/linux}"
DEPS="${NV_P2P_DEPS:-$(dirname "$W")/deps}"
CMAKE="${CMAKE:-cmake}"
OPENSSL_VER=3.5.1
ZLIB_VER=1.3.1
SRC="$DEPS/src"
mkdir -p "$W" "$DEPS" "$SRC"

# -j baixo: com -j$(nproc) o cc1plus do libtorrent estoura a RAM do container
# (Killed); o mesmo motivo do build-tpk.sh.
JOBS="${NV_JOBS:-2}"

baixar() { # url destino
  [ -s "$2" ] && return 0
  echo "  baixando $1"
  curl -fsSL -o "$2" "$1"
}

# --- OpenSSL estatico com -fPIC ---------------------------------------------
if [ ! -s "$DEPS/openssl/lib/libssl.a" ] && [ ! -s "$DEPS/openssl/lib64/libssl.a" ]; then
  echo "== OpenSSL $OPENSSL_VER estatico (-fPIC)"
  baixar "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VER/openssl-$OPENSSL_VER.tar.gz" \
         "$SRC/openssl-$OPENSSL_VER.tar.gz"
  [ -d "$SRC/openssl-$OPENSSL_VER" ] || tar -C "$SRC" -xzf "$SRC/openssl-$OPENSSL_VER.tar.gz"
  ( cd "$SRC/openssl-$OPENSSL_VER"
    ./Configure no-shared no-tests no-docs -fPIC \
      --prefix="$DEPS/openssl" --openssldir="$DEPS/openssl/ssl" linux-x86_64 >/dev/null
    make -j"$JOBS" >/dev/null 2>&1
    make install_sw >/dev/null )
fi
# OpenSSL no Linux instala em lib64/, nao em lib/.
if [ -d "$DEPS/openssl/lib64" ]; then OSSL_LIB="$DEPS/openssl/lib64"; else OSSL_LIB="$DEPS/openssl/lib"; fi
if [ ! -s "$OSSL_LIB/libssl.a" ] || [ ! -s "$OSSL_LIB/libcrypto.a" ]; then
  echo "erro: OpenSSL estatico nao foi gerado em $OSSL_LIB" >&2
  exit 1
fi

# --- zlib estatico com -fPIC (libtorrent pede) -------------------------------
if [ ! -s "$DEPS/zlib/lib/libz.a" ]; then
  echo "== zlib $ZLIB_VER estatico (-fPIC)"
  baixar "https://zlib.net/fossils/zlib-$ZLIB_VER.tar.gz" "$SRC/zlib-$ZLIB_VER.tar.gz"
  [ -d "$SRC/zlib-$ZLIB_VER" ] || tar -C "$SRC" -xzf "$SRC/zlib-$ZLIB_VER.tar.gz"
  ( cd "$SRC/zlib-$ZLIB_VER"
    CFLAGS="-O2 -fPIC" ./configure --static --prefix="$DEPS/zlib" >/dev/null
    make -j"$JOBS" >/dev/null
    make install >/dev/null )
fi

# --- fonte do motor: commit fixado + janela-334.patch -----------------------
[ -d "$W/nuvio-engine/.git" ] || git clone -q https://github.com/NuvioMedia/nuvio-engine "$W/nuvio-engine"
nv_p2p_fonte "$W/nuvio-engine"

# --- libnuvio_engine.so ------------------------------------------------------
# -static-libstdc++/-static-libgcc e -latomic estatico: o runtime C++ viaja
# dentro, como no build-tpk.sh. --exclude-libs,ALL + o version script do engine
# (cmake/nuvio-engine-linux.map) deixam so nuvio_engine_* visivel.
echo "== cmake (libnuvio_engine.so)"
"$CMAKE" -S "$W/nuvio-engine" -B "$W/build-linux" \
  -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DNUVIO_ENGINE_ENABLE_LIBTORRENT=ON \
  -DNUVIO_ENGINE_BUILD_SHARED=ON \
  -DNUVIO_ENGINE_BUILD_TESTS=OFF \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DOPENSSL_ROOT_DIR="$DEPS/openssl" -DOPENSSL_USE_STATIC_LIBS=TRUE \
  -DZLIB_ROOT="$DEPS/zlib" -DZLIB_USE_STATIC_LIBS=TRUE \
  -DCMAKE_PREFIX_PATH="$DEPS/openssl;$DEPS/zlib" \
  -DCMAKE_SHARED_LINKER_FLAGS="-static-libstdc++ -static-libgcc -Wl,--gc-sections -Wl,--exclude-libs,ALL -Wl,--push-state,-Bstatic -latomic -Wl,--pop-state" \
  >"$W/cmake-linux.log"
"$CMAKE" --build "$W/build-linux" -j"$JOBS" --target nuvio_engine >>"$W/cmake-linux.log" 2>&1

S=$(ls "$W"/build-linux/libnuvio_engine.so.*.*.* | head -1)
cp "$S" "$W/libnuvio_engine.so"
strip --strip-unneeded "$W/libnuvio_engine.so"
rm -rf "$W/include"; cp -R "$W/nuvio-engine/include" "$W/include"

echo "== conferencia"
ls -l "$W/libnuvio_engine.so"
echo "NEEDED:"
readelf -d "$W/libnuvio_engine.so" | grep NEEDED
echo "exportadas: $(nm -D --defined-only "$W/libnuvio_engine.so" | grep -c ' T nuvio_engine_')"
echo "glibc maxima: $(objdump -T "$W/libnuvio_engine.so" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)"
echo "glibcxx maxima: $(objdump -T "$W/libnuvio_engine.so" | grep -o 'GLIBCXX_[0-9.]*' | sort -Vu | tail -1)"
if ldd "$W/libnuvio_engine.so" | grep -q 'not found'; then
  echo "erro: a .so tem dependencia sem destino" >&2
  ldd "$W/libnuvio_engine.so" >&2
  exit 1
fi
echo "pronto: $W/libnuvio_engine.so + include/"
