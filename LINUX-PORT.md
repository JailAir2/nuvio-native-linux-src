# Windows 11 fork -> native Linux x86_64 (SteamOS / Steam Deck)

Short notes on what the port changed and where the platform layer lives.

## 1. Audit: what was Windows-only

Sources: `src/*.c` (364 files), `win32/win_sys.c`, `win32/installer_stub.c`,
`win32/win_compat.h`, `win32/compat_inc/`, `win32/Makefile`, `win32/build.py`,
`win32/add-addons.bat`.

| Area | Where | Windows call |
| --- | --- | --- |
| Process / window | `win_sys.c`, `installer_stub.c`, `detail.c` | `windows.h`, `CreateProcessA`, `ShellExecuteA`, `psapi.h` |
| Registry | `win_sys.c` | `RegOpenKeyExA` (player choice) |
| Installer | `installer_stub.c` | `RegSetValueExA` (Add/Remove Programs) |
| Save folder | `win_sys.c`, `dados.c` | `%LOCALAPPDATA%` / `%APPDATA%` / `%USERPROFILE%` |
| Clipboard | `win_sys.c` | `OpenClipboard`, `GetClipboardData`, `GlobalAlloc` |
| Sockets | `win_sys.c` | `winsock2.h`, `-lws2_32` |
| CRT shims | `win_compat.h` | `localtime_s`, `gmtime_s`, `_mkgmtime`, `_putenv_s`, `_chsize`, `direct.h` |
| POSIX header shims | `compat_inc/` | `arpa/inet.h`, `dlfcn.h`, `sys/file.h`, `sys/select.h`, `sys/statvfs.h` |
| Addons helper | `add-addons.bat` | batch script writing `art\addons.txt` |
| Build | `Makefile`, `build.py` | MSYS2 UCRT64, `-lmingw32 -lSDL2main -lws2_32 -lshell32 -ladvapi32` |

Networking and TLS were **not** Windows-specific: the app already used libcurl
(`src/rede.c`), which is why the Linux build reports
`[rede] libcurl=8.5.0 tls_backend=OpenSSL`. No Winsock/WinHTTP/Schannel port
was needed.

## 2. What the Linux build uses instead

- `src/linux_posix.c` + `src/linux_posix.h` replace `win32/win_sys.c`:
  XDG data folder, addons seeding, external player, gamepad bridge.
- Save data: `$XDG_DATA_HOME/nuvio-native-legacy` (default
  `~/.local/share/nuvio-native-legacy`). The AppImage is read-only, so nothing
  is written inside it.
- `addons.txt`: seeded from `art/addons.txt` on first run, then user owned.
  `add-addons.sh` appends to the same file (POSIX port of `add-addons.bat`).
- Playback: embedded libmpv through the render API, into the app's own FBO and
  GLES2 loop (the code path the Windows fork already had, now built on Linux
  with `hwdec=vaapi,vaapi-copy,auto-safe`). If libmpv is missing at build time
  the app still builds and plays through an external player.
- External player: `fork`/`exec` of `mpv`, `vlc`, `flatpak run io.mpv.Mpv`,
  `flatpak run org.videolan.VLC`. URL, `User-Agent`, HTTP headers, media title
  and subtitle URL are passed. The stream URL is copied to the clipboard.
- Clipboard: `SDL_GetClipboardText` / `SDL_SetClipboardText` (`src/teclado.c`),
  so `Ctrl+V` works on X11, Wayland and Gamescope.
- Keys: `Escape` and `Backspace` map to `SDLK_AC_BACK`; the gamepad bridge turns
  d-pad into arrows, A into Enter, B into Back.
- Build: `CMakeLists.txt`. Headers that were missing from the container live in
  `include/` (`include/KHR/khrplatform.h`).

## 3. Not verified in the cloud

- Anything that needs a signed-in account: home rows, catalogue, real playback.
- The embedded libmpv draw path: it compiles and links, but no stream was
  played here.
- SteamOS itself: the AppImage was built on Ubuntu 24.04 (glibc 2.39). SteamOS
  ships a newer glibc and a real GPU stack, but `build/steamos-build.sh` exists
  for a native build on the Deck if the binary refuses to start.
