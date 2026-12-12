# Nuvio Native Legacy — Unofficial Windows 11 Port

This is an **unofficial Windows 11 desktop port** (fork of [`VRF-Tech/nuvio-native-legacy`](https://github.com/VRF-Tech/nuvio-native-legacy)), ported and adapted with AI assistance.

All credit for the original Nuvio client goes to NuvioMedia and the `nuvio-native-legacy` maintainers (`VRF-Tech` / `iqui27`).

---

## Features (Windows 11 Edition)

- **Native C / SDL2 / ANGLE (Direct3D 11 GLES2/3) UI:** Runs at 60 FPS with GPU-accelerated rendering and zero console window (`-mwindows` GUI subsystem).
- **Startup External Player Chooser:** Prompts before opening the app with **VLC media player** selected by default (note: the selected player must be installed on your system). Also supports `mpv`, `MPC-HC`, `PotPlayer`, `Windows Default`, or browsing for any custom `.exe`, with an optional *"Remember my choice"* toggle.
- **External Player Launch + Download Manager Clipboard Copy:** Plays streams in your chosen external player (`VLC` by default, passing `User-Agent`, `Referer`, and title metadata) and automatically copies the stream URL to the Windows clipboard so you can paste it into an external download manager.
- **Desktop Keyboard & Paste Support:** Full physical keyboard typing, `Backspace`/`Delete`, `Ctrl+V` / `Shift+Insert` paste, `Ctrl+C` copy, and `Ctrl+Enter` confirm across Settings fields (including TorBox / Debrid API keys, Seekr, Fanart, P2P, Jellyfin/Emby) and Search.
- **Local Addon Configuration (`art/addons.txt` + `add-addons.bat`):** Includes a helper script (`add-addons.bat`) to append new stream, catalog, or subtitle addons without overwriting existing ones, plus default catalog/subtitle entries (`betterposters`, `open subtitle`) — no personal API keys or credentials are included.
- **Standalone Installer (`installer.exe`):** Bundles `nuvio-native.exe`, all 57 runtime DLLs (SDL2/SDL3, ANGLE `libEGL`/`libGLESv2`, `libcurl`, OpenSSL, `SDL2_image`, `SDL2_ttf`, etc.), `curl-ca-bundle.crt`, shaders/assets (`art/`), and `fonts/`, plus Start Menu/Desktop shortcuts and Add/Remove Programs uninstaller support.

---

## Quick Install (End Users)

1. Download `installer.exe` from the Releases page.
2. Run `installer.exe` (no admin rights required; defaults to `%LOCALAPPDATA%\Programs\Nuvio`).
3. Ensure **VLC** (or your preferred external media player) is installed on Windows 11.
4. Launch **Nuvio** from the Start Menu or Desktop shortcut.

### Adding Addons (Easiest Way)
1. Double-click **`add-addons.bat`** (included in your Nuvio install folder and in the release folder).
2. Enter the **Addon Name**, paste the **Addon URL** (`manifest.json`), and choose:
   - `1` = **Addon** (Streams)
   - `2` = **Catalog** (Home rows / lists)
   - `3` = **Subtitle** (Subtitles)
3. Repeat to add as many addons as you want — it **appends** to `addons.txt` and never overwrites your existing addons.
4. If you ran `add-addons.bat` outside the Nuvio folder and it couldn't auto-detect `%LOCALAPPDATA%\Programs\Nuvio`, copy the generated `addons.txt` into:
   ```text
   <Your Nuvio Folder>\art\addons.txt
   ```
   (Default installer path: `%LOCALAPPDATA%\Programs\Nuvio\art\addons.txt`)
5. Restart Nuvio to load the new addons.

### Adding Debrid / TorBox API Keys
Open **Settings > Integrations > Debrid > TorBox API key**, paste your key with `Ctrl+V`, and press `Enter`. Keys are stored locally on your PC under `%LOCALAPPDATA%\nuvio-native-legacy` and are never bundled in the repository or installer.

---

## Building from Source (Windows 11)

### Prerequisites
- **MSYS2 UCRT64** (`C:\msys64\ucrt64`) with packages:
  ```bash
  pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-SDL2_image mingw-w64-ucrt-x86_64-SDL2_ttf mingw-w64-ucrt-x86_64-angleproject mingw-w64-ucrt-x86_64-curl mingw-w64-ucrt-x86_64-zlib
  ```
- **Python 3.10+** (native Windows Python)
- **WinLibs UCRT GCC** (or MSYS2 UCRT64 GCC) for building `installer.exe`

### Build & Package
```powershell
# 1. Compile nuvio-native.exe and stage all DLLs + assets into build\win\
python win32\build.py

# 2. (Optional) Build standalone compressed installer.exe
python win32\make_installer.py
```

---

## Credits & Disclaimer
- Upstream project: [`VRF-Tech/nuvio-native-legacy`](https://github.com/VRF-Tech/nuvio-native-legacy)
- Windows 11 compatibility layer (`win32/`), external player integration, desktop keyboard/clipboard improvements, and standalone installer were developed with AI assistance.
- This is an unofficial community fork with no affiliation to NuvioMedia.
