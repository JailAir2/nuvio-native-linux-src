# Nuvio Native (Legacy) — Windows 11 Port Handoff (`HANDOFF_WIN11.md`)

Technical handoff for `nuvio-native-legacy` ported to **Windows 11** (`C / SDL2 / ANGLE GLES3 / libmpv / libsbengine`). Written in **Why / What Changed / How It Works** format so another developer or agent can pick up immediately.

---

## 1. Workspace & Toolchain

- **Repository Root**: `<repo-root>` (`src/`, `win32/`, `deploy/`, `build/win/`)
- **Compiler & Runtime**: MSYS2 UCRT64 (`C:\msys64\ucrt64\bin`)
  - `gcc`, `windres`, `objdump`
  - `SDL2` (`sdl2-compat` + `SDL3.dll`), `SDL2_image`, `SDL2_ttf`
  - `angleproject` (`libEGL.dll`, `libGLESv2.dll`)
  - `mpv` (`libmpv-2.dll`), `curl`, `openssl`, `zlib`
- **Python**: Python 3.10+

### Build Commands
```powershell
# 1. Build executable & stage runtime DLLs
Stop-Process -Name nuvio-native -Force -ErrorAction SilentlyContinue
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
python win32/build.py

# 2. Build standalone LZMS GUI installer (optional)
python win32/make_installer.py
```
- `win32/build.py` outputs `build/win/nuvio-native.exe` and stages ~153 runtime DLLs (including `libmpv-2.dll`, `libsbengine.dll`, `libEGL.dll`, `libGLESv2.dll`, `SDL3.dll`, `libcurl-4.dll`), `curl-ca-bundle.crt`, `add-addons.bat`, and `art/` + `fonts/` junctions.
- In restricted sandboxes where `gcc.exe` returns `WinError 5 (Access is denied)`, run `win32/build.py` and `win32/make_installer.py` outside the sandbox.
- `installer.exe` (> 100 MB) is tracked with Git LFS via `.gitattributes`.

---

## 2. Changes — Why, What Changed & How It Works

### A. Built-in `libmpv` Video Player (`src/video.c`, `src/video.h`, `src/gfx.c`, `src/gfx.h`)
- **Why**: Upstream targeted webOS/Tizen/Android media pipelines. Windows needed a zero-external-dependency, hardware-accelerated player embedded inside the SDL/ANGLE window.
- **What Changed**:
  - Implemented `_WIN32` `libmpv` backend (`vo=libmpv`, `hwdec=d3d11va,d3d11va-copy,auto-safe`, `hwdec-codecs=all`).
  - Added `video_gl_preparar()`, `video_gl_tex()`, and `gfx_restaurar_gl()`.
  - Set `MPV_RENDER_PARAM_FLIP_Y = 0` (fixes inverted video), `keepaspect = "no"` (prevents double black bars), observed `"dwidth"`/`"dheight"` (true display aspect), and set `video_recorte_fonte()` to `0` (prevents recursive `video-crop` feedback loops).
  - Updated `video_tocando()` to return `g_mpv_tocando && !g_mpv_pausado` and `video_pausar()` to set `"pause"` synchronously via `mpv_set_property`.
- **How It Works**: `main.c` calls `video_gl_preparar()` each frame before UI drawing; `libmpv` renders decoded frames into an ANGLE GLES FBO texture (`g_mpv_tex`), `gfx_restaurar_gl()` restores ANGLE GL state, and `player.c` draws the texture via `gfx_furo*` fitted to `aspectoVisivel()`. Because `keepaspect=no` and `video_recorte_fonte()==0`, `libmpv` fills `0..1` UV space and `player.c` handles all aspect ratios cleanly. Synchronizing `g_mpv_pausado` inside `video_tocando()` prevents `player.c`'s per-frame `tocando = video_tocando()` check from overwriting paused state and locking out unpause.

### B. External Player Removed (`src/main.c`, `src/extplayer.c`, `src/ajustes.c`)
- **Why**: External player launching caused hangs/issues and was redundant once built-in `libmpv` stabilized.
- **What Changed**:
  - Removed the startup external player prompt in `src/main.c` and forced `ajustes_aplicar_player_startup("internal")`.
  - Guarded `extplayer_tentar()` in `src/extplayer.c` under `#ifdef _WIN32` to return `0`.
  - Hid `AJ_PLAYER_EXTERNO` and `AJ_PLAYER_ANIME` in `foraDestaPlataforma()` (`src/ajustes.c`).
- **How It Works**: All playback routes directly through the internal `libmpv` pipeline regardless of any legacy saved settings.

### C. Auto Memory Profile Based on Free System RAM (`src/tex_cache.c`, `src/video.c`)
- **Why**: Fixed desktop `libmpv` defaults (`150 MiB + 50 MiB` demuxer cache) and `/proc/meminfo` (missing on Windows) caused high RAM usage (> 600 MB–1.3 GB) on low-RAM systems, while a fixed 2 GB cap under-utilized high-RAM PCs.
- **What Changed**:
  - `src/tex_cache.c`: Implemented `memTotalMB()` and `memLivreMB()` via `GlobalMemoryStatusEx` (`ullTotalPhys` / `ullAvailPhys`). In `orcamentoMB()`, `orcFixo == 0` auto-selects texture cache budget from free RAM: `<768 MB -> 48 MB`, `<1280 MB -> 64 MB`, `<2048 MB -> 96 MB`, `<4096 MB -> 160 MB`, `>=4096 MB -> 256 MB`.
  - `src/video.c`: `video_iniciar()` reads `ullAvailPhys` and scales `demuxer-max-bytes` / `demuxer-max-back-bytes` / `vd-lavc-threads` across 4 tiers (`24/8 MiB, 2 threads` -> `48/16 MiB, 4` -> `96/32 MiB, 6` -> `150/50 MiB, 8`), sets `demuxer-donate-buffer=yes`, `icc-profile-auto=no`, and frees `g_mpv_fbo`/`g_mpv_tex` in `video_parar()`.
- **How It Works**: Both the UI texture cache and `libmpv` demuxer/decoder pools automatically tighten on memory-constrained devices and expand when ample free RAM is available, preserving 60 FPS UI and smooth playback.

### D. Nuvio Cloud & QR Login (`win32/client_secrets.json`, `deploy/app/art/nuvem.txt`)
- **Why**: `start_tv_login_session` RPC requires the exact `/tv-login` redirect base URL; `"https://nuvio.tv"` caused HTTP 400 `"Invalid TV login redirect base URL"`, breaking QR generation while email/password still worked.
- **What Changed**: Set `TV_LOGIN_WEB_BASE_URL` (and line 3 of `deploy/app/art/nuvem.txt`) to `"https://nuvio.tv/tv-login"`, alongside `https://api.nuvio.tv` and the Supabase publishable key.
- **How It Works**: `nuvem.c` loads compile-time defines (and `art/nuvem.txt`), `sessao.c` calls `start_tv_login_session` with `p_redirect_base_url = "https://nuvio.tv/tv-login"`, receives `code` + `web_url`, and `login.c` renders the scannable QR code.

### E. Embedded P2P Torrent Streaming (`src/p2pmotor_motor.c`, `win32/libsbengine.dll`, `win32/build.py`)
- **Why**: `nuvio-legacy` had `P2pmOps` (`p2pmotor.c`) but no compiled `nuvio-engine` binary on Windows.
- **What Changed**:
  - Copied `libsbengine.dll` (`sbe_api` v3, `libtorrent 2.0.12` with Windows `last_write_time` fix) into `win32/libsbengine.dll`.
  - Added `#elif defined(NV_P2P_SBENGINE)` in `src/p2pmotor_motor.c` and enabled `-DNV_P2P_MOTOR -DNV_P2P_SBENGINE` + DLL staging in `win32/build.py`.
- **How It Works**: `p2pmotor_ops_reais()` lazily loads `libsbengine.dll` via `LoadLibraryA` + `GetProcAddress("sbe_get")`, translating `sbe_api` polling (`files`/`stream`/`error`/`stats`) into `P2pmEvento` events (`P2PM_EV_ADDED`, `P2PM_EV_META`, `P2PM_EV_PREPARADO`, `P2PM_EV_ERRO`) and serving torrents over local HTTP Range URLs to `libmpv`. `sb_criar()` ensures non-zero `windowBytes` (falling back to `c->disco` / 256 MiB) and `uploadBps` (128 KiB/s) because `libsbengine` requires `upload_limit_bytes_per_second > 0` under `UPLOAD_LIMITED`.

### F. Borderless Fullscreen, Auto-Hide Controls & RAM Meter (`src/main.c`)
- **Why**: Windowed startup/titlebar clipped or obstructed video, and `/proc/self/statm` returned `0 MB` in the top-right performance meter on Windows.
- **What Changed**:
  - Window created with `SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_BORDERLESS`.
  - Added auto-hiding top-right macOS-style Minimize/Exit buttons (`winControlsEvent`/`winControlsDraw`) that hide during active video playback and reappear on mouse/keyboard activity.
  - Updated `rssMB()` to call `GetProcessMemoryInfo` (`<psapi.h>`, linked `-lpsapi`).
- **How It Works**: `rssMB()` reports live `WorkingSetSize` in MB to the performance HUD and logs.

### G. Cast Click Action (`src/detail.c`, `src/pessoa.c`)
- **Why**: Without a TMDB API key (`art/tmdb.txt` absent), clicking cast cards did nothing.
- **What Changed**:
  - Added `abrirAtorNavegador()` and `ponteiroAtivarElenco()` in `src/detail.c` wired to both mouse click (`SEC_ELENCO` `ponteiro_alvo`) and `Enter`.
  - Also added `buscarCinemeta()` fallback in `src/pessoa.c`.
- **How It Works**: Clicking or pressing `Enter` on an actor opens `https://www.google.com/search?q=<actor>+imdb` in the default Windows browser via `ShellExecuteA`.

### H. Privacy: Remote Log & Crash Uploads Disabled (`src/ajustes.c`, `src/avisos.c`)
- **Why**: Prevent automatic or manual log/crash uploads to external developer endpoints on Windows.
- **What Changed**: Under `#ifdef NV_WINDOWS`, `ajustes_envio_auto()` returns `0`, `ajustes_definir_envio_auto()` is a no-op, `AJ_ENVIO_AUTO`/`AJ_ENVIAR_LOG` are hidden from Settings, and `avisos_enviar_diagnostico()`, `avisos_enviar_arranque()`, and `avisos_enviar_registro_atual()` return immediately.
- **How It Works**: All diagnostic/session logs remain strictly local.
