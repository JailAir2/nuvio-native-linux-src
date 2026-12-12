# Nuvio Native (Windows 11) — Changelog

## 2026-12-07

### P2P Streaming, Auth & Performance
- **Embedded P2P Torrent Streaming (`libsbengine.dll`):** Ported `libsbengine.dll` (`0.1.5 / libtorrent 2.0.12.0`) from `stremio-origin-win11` via an `NV_P2P_SBENGINE` `P2pmOps` adapter in `src/p2pmotor_motor.c`, with non-zero `windowBytes` and `uploadBps` defaults in `sb_criar()`. Verified live peer discovery, metadata resolution, and local HTTP streaming.
- **QR Login Fix:** Updated `TV_LOGIN_WEB_BASE_URL` and `deploy/app/art/nuvem.txt` to `https://nuvio.tv/tv-login` so `start_tv_login_session` returns valid QR login codes and URLs.
- **Auto Memory Profile (Free System RAM):** Replaced the fixed 2 GB memory cap with dynamic scaling from `GlobalMemoryStatusEx` (`ullAvailPhys`) for both `tex_cache.c` (48–256 MB texture budget) and `video.c` (`libmpv` demuxer buffer 24–150 MiB, back-buffer 8–50 MiB, 2–8 decoder threads), plus FBO cleanup on stop.
- **Live RAM Usage Meter:** Fixed `rssMB()` in `src/main.c` using `GetProcessMemoryInfo` (`-lpsapi`) so the top-right performance meter displays actual working-set RAM instead of `0 MB`.

### Playback, UI & Privacy
- **Video Crop / Stretch Fix:** Returned `0` from `video_recorte_fonte()` in `src/video.c` to prevent recursive `video-crop` / `dwidth` feedback loops, letting `player.c` handle aspect fitting cleanly.
- **Internal Player Only:** Removed external player support and startup prompt (`src/main.c`, `src/extplayer.c`, `src/ajustes.c`) to standardize on the built-in `libmpv` player.
- **Cast Click Browser Search:** Clicking or pressing `Enter` on an actor in `detail.c` opens their IMDb search (`https://www.google.com/search?q=<actor>+imdb`) in the default browser via `ShellExecuteA` (with Cinemeta fallback in `src/pessoa.c`).
- **Remote Log & Crash Uploads Disabled:** Disabled `ajustes_envio_auto()`, hid log-upload settings, and guarded `avisos_enviar_*()` under `NV_WINDOWS`.
- **Documentation:** Added `HANDOFF_WIN11.md` (Why / What Changed / How It Works).

---

## 2026-12-04

### Playback & Video Engine (`libmpv`)
- **Built-in `libmpv` Video Player:** Integrated `libmpv` (`vo=libmpv`, ANGLE OpenGL ES 3.0 FBO texture rendering) as the default built-in native player at startup.
- **Hardware Acceleration Enabled by Default:** Enabled hardware-accelerated decoding (`d3d11va,d3d11va-copy,auto-safe` with `hwdec-codecs=all`).
- **Upright Video Orientation:** Fixed inverted video rendering (`MPV_RENDER_PARAM_FLIP_Y = 0`) so playback renders right-side up.
- **Pause / Unpause Fix:** Fixed a freeze/stuck-pause bug where `video_tocando()` ignored `g_mpv_pausado`; `video_tocando()` now checks `!g_mpv_pausado` and `video_pausar()` updates state synchronously.
- **Aspect Ratio & Crop Fix:** Disabled `libmpv`'s internal letterboxing (`keepaspect=no`) and switched observed video dimensions to display size (`dwidth` / `dheight`).

### Windowing, UI & Utilities
- **Borderless Fullscreen Launch & Auto-Hide Controls:** Borderless fullscreen (`SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_BORDERLESS`) with auto-hiding top-right macOS-style Minimize and Exit buttons.
- **Application Icon & Cloud Keys:** Added `win32/nuvio.ico` (`win32/app.rc`), Nuvio Cloud API keys, and `add-addons.bat`.
