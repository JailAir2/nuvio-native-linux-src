# Nuvio Native Legacy - Linux x86_64 desktop build (SDL2 + GLES2 + libmpv).
#
#   cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/linux -j"$(nproc)"
#
# The Windows fork builds the same sources with win32/Makefile and -DNV_WINDOWS.
# Here the platform layer is src/linux_posix.c instead of win32/win_sys.c.
cmake_minimum_required(VERSION 3.16)
project(nuvio-native-legacy C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(SDL2IMG REQUIRED IMPORTED_TARGET SDL2_image)
pkg_check_modules(SDL2TTF REQUIRED IMPORTED_TARGET SDL2_ttf)
pkg_check_modules(GLES2 REQUIRED IMPORTED_TARGET glesv2)
pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)

# libmpv is the embedded player. The .pc file pulls libva/vdpau, which libmpv
# only opens at runtime, so headers and the library are looked up directly.
# Without libmpv the app still builds: playback then goes through mpv/vlc as a
# subprocess (src/linux_posix.c).
find_path(MPV_INCLUDE_DIR mpv/client.h)
find_library(MPV_LIBRARY NAMES mpv)

file(GLOB NV_SOURCES CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
     "${CMAKE_CURRENT_SOURCE_DIR}/src/dts/*.c")

# qjs.c must be compiled first: it carries the QuickJS build that the other
# translation units expect. Same order trick as win32/Makefile.
list(FIND NV_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/qjs.c" NV_QJS_INDEX)
if(NV_QJS_INDEX GREATER -1)
  list(REMOVE_AT NV_SOURCES ${NV_QJS_INDEX})
  list(INSERT NV_SOURCES 0 "${CMAKE_CURRENT_SOURCE_DIR}/src/qjs.c")
endif()

set(NV_VERSION "3.3.15")
# Public values only. A personal Debrid/TorBox key never goes in here.
set(NV_SUPABASE_URL "https://api.nuvio.tv" CACHE STRING "")
set(NV_SUPABASE_ANON_KEY "sb_publishable_1Clq8rlTVACkdcZuqr6_AD__xUUC_EN" CACHE STRING "")
set(NV_TV_LOGIN_BASE "https://nuvio.tv/tv-login" CACHE STRING "")
# Simkl: client_id e app-name da API (simkl.com/settings/developer).
set(NV_SIMKL_CLIENT_ID "8beb228be921ed2c81f1b39cb8ff60f68e021e6df2144a5f7213ffa4ebe77ac9" CACHE STRING "Simkl API client_id")
set(NV_SIMKL_APP "nuvio" CACHE STRING "Simkl app-name")
# Discord Rich Presence: so o client id do app (Public Client, sem segredo).
set(NV_DISCORD_CLIENT_ID "1581213525290909738" CACHE STRING "Discord application id")
# Trakt: app PKCE sem segredo; device code pede so o client_id.
set(NV_TRAKT_CLIENT_ID "dzgLMXsBMs7C1yN6E7jrvuCa7wekI-5unNuv3sxNscg")
set(NV_TRAKT_CLIENT_SECRET "")

add_executable(nuvio-native-legacy ${NV_SOURCES})

target_include_directories(nuvio-native-legacy PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  ${SDL2_INCLUDE_DIRS} ${SDL2IMG_INCLUDE_DIRS} ${SDL2TTF_INCLUDE_DIRS}
  ${GLES2_INCLUDE_DIRS} ${EGL_INCLUDE_DIRS})

target_compile_definitions(nuvio-native-legacy PRIVATE
  NV_LINUX_DESKTOP=1
  NV_VERSAO="${NV_VERSION}"
  NV_SUPABASE_URL="${NV_SUPABASE_URL}"
  NV_SUPABASE_ANON_KEY="${NV_SUPABASE_ANON_KEY}"
  NV_TV_LOGIN_BASE="${NV_TV_LOGIN_BASE}"
  NV_SIMKL_CLIENT_ID="${NV_SIMKL_CLIENT_ID}"
  NV_SIMKL_APP="${NV_SIMKL_APP}"
  NV_DISCORD_CLIENT_ID="${NV_DISCORD_CLIENT_ID}"
  NV_TRAKT_CLIENT_ID="${NV_TRAKT_CLIENT_ID}"
  NV_TRAKT_CLIENT_SECRET="${NV_TRAKT_CLIENT_SECRET}"
  NV_DISCORD_IPC=1
  _FILE_OFFSET_BITS=64)

target_compile_options(nuvio-native-legacy PRIVATE
  -O2 -g -std=gnu11 -Wno-deprecated-declarations -Wno-unused-function
  -Werror=implicit-function-declaration)

target_link_libraries(nuvio-native-legacy PRIVATE
  PkgConfig::SDL2 PkgConfig::SDL2IMG PkgConfig::SDL2TTF
  PkgConfig::GLES2 PkgConfig::EGL PkgConfig::ZLIB
  dl pthread m)

if(MPV_INCLUDE_DIR AND MPV_LIBRARY)
  message(STATUS "libmpv encontrado: ${MPV_LIBRARY} (player embutido)")
  target_compile_definitions(nuvio-native-legacy PRIVATE NV_TEM_MPV=1)
  target_include_directories(nuvio-native-legacy PRIVATE ${MPV_INCLUDE_DIR})
  target_link_libraries(nuvio-native-legacy PRIVATE ${MPV_LIBRARY})
else()
  message(STATUS "libmpv ausente: reproducao pelo mpv/vlc externo")
endif()

# libmpv/libSDL2 name libs the linker cannot see here (libva, ALSA, X11...).
# They resolve at runtime on the target machine, so undefined refs in shared
# libs are allowed at link time.
target_link_options(nuvio-native-legacy PRIVATE -Wl,--allow-shlib-undefined)

# --- motor P2P embutido (opcional; o pacote exige) ---------------------------
# A .so NAO e ligada: p2pmotor_motor.c a abre por dlopen ao lado do binario.
# Sem o header o app ainda compila (sem P2P), mas build/make-appimage.sh recusa
# empacotar, para nunca publicar um AppImage sem motor.
option(NV_P2P_MOTOR "Compile the embedded P2P engine boundary (dlopen)" OFF)
set(NV_P2P_MOTOR_DIR "" CACHE PATH "Folder with include/ and libnuvio_engine.so")
if(NOT NV_P2P_MOTOR_DIR)
  if(DEFINED ENV{NUVIO_P2P_MOTOR} AND NOT "$ENV{NUVIO_P2P_MOTOR}" STREQUAL "")
    set(NV_P2P_MOTOR_DIR "$ENV{NUVIO_P2P_MOTOR}/linux")
  else()
    set(NV_P2P_MOTOR_DIR "$ENV{HOME}/.nuvio-p2p-motor/linux")
  endif()
endif()
if(NV_P2P_MOTOR)
  if(NOT EXISTS "${NV_P2P_MOTOR_DIR}/include/nuvio_engine/nuvio_engine.h")
    message(FATAL_ERROR
      "NV_P2P_MOTOR: header not found in ${NV_P2P_MOTOR_DIR}; run tools/p2p-motor/build-linux.sh")
  endif()
  message(STATUS "motor P2P: ${NV_P2P_MOTOR_DIR}")
  target_compile_definitions(nuvio-native-legacy PRIVATE NV_P2P_MOTOR=1 NV_P2P_MOTOR_DLOPEN=1)
  target_include_directories(nuvio-native-legacy PRIVATE "${NV_P2P_MOTOR_DIR}/include")
endif()

install(TARGETS nuvio-native-legacy RUNTIME DESTINATION bin)
