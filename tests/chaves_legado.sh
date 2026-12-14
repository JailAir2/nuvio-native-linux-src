#!/bin/bash
# v2.28: settings.txt da v2.27 (chaves em portugues) carrega tudo e e regravado
# em ingles. Ver tests/chaves_legado.c.
#
#   bash tests/chaves_legado.sh
#
# Usa os objetos ja compilados do build do app: so o teste e compilado agora.
set -eu
cd "$(dirname "$0")/.."
source "$HOME/nvenv.sh"
objs=()
for o in build/linux/CMakeFiles/nuvio-native-legacy.dir/src/*.o \
         build/linux/CMakeFiles/nuvio-native-legacy.dir/src/dts/*.o; do
  case "$o" in */src/main.c.o|*/src/ajustes.c.o) continue;; esac
  objs+=("$o")
done
# As flags de link do app, sem os objetos que o teste ja traz.
libs=$(sed 's/.*-o nuvio-native-legacy//' build/linux/CMakeFiles/nuvio-native-legacy.dir/link.txt \
       | tr ' ' '\n' | grep -v '\.o$' | grep -v '^$' | tr '\n' ' ')
${CC:-cc} -O0 -g -Isrc -Iinclude \
  -I"$HOME/root/usr/include" -I"$HOME/root/usr/include/x86_64-linux-gnu" \
  -I"$HOME/.nuvio-p2p-motor/linux/include" \
  -Wno-deprecated-declarations \
  -o /tmp/nv-chaves-legado tests/chaves_legado.c "${objs[@]}" $libs -L"$HOME/root/usr/lib/x86_64-linux-gnu" "$HOME/root/usr/lib/x86_64-linux-gnu/libpulse.so.0" "$HOME/root/usr/lib/x86_64-linux-gnu/pulseaudio/libpulsecommon-16.1.so" -Wl,-rpath,"$HOME/root/usr/lib/x86_64-linux-gnu"
LD_LIBRARY_PATH="$HOME/root/usr/lib/x86_64-linux-gnu:$HOME/root/usr/lib/x86_64-linux-gnu/pulseaudio:${LD_LIBRARY_PATH:-}" /tmp/nv-chaves-legado
