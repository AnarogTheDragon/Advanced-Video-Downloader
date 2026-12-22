# AVD - Advanced Video Downloader

[![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011%20(x64)-0078d4)](https://github.com/AnarogTheDragon/Advanced-Video-Downloader)
[![Written in C++17](https://img.shields.io/badge/C%2B%2B-17%20%7C%20Win32%20%2F%20GDI-6366f1)](https://github.com/AnarogTheDragon/Advanced-Video-Downloader)
[![Release](https://img.shields.io/github/v/release/AnarogTheDragon/Advanced-Video-Downloader?color=22c55e)](https://github.com/AnarogTheDragon/Advanced-Video-Downloader/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-22c55e.svg)](LICENSE)

A lightweight, portable native **Windows 10 / 11** GUI frontend for **`yt-dlp`**, **`Deno`**, and **`FFmpeg`**.  
Built in **C++17** directly on native **Win32 / GDI APIs** with zero external UI frameworks, zero runtime DLL dependencies, HKCU-only `avd://` browser protocol registration (removable via `--unregister-protocol`), and `0%` idle CPU usage.

---

## Features

### Native Win32 Queue & Card Interface
- **Double-Buffered Card List (`CardListView`)**: Crisp, flicker-free download cards displaying title/source URL (always keeping the file extension like `.mp4` or `.mp3` visible at the end even on long truncated titles), colored media format/resolution/bitrate badge (for example `MP4 • 1080p` or `MP3 • 192 kbps`), live multi-video progress badge (`1/2`, `2/2`) while downloading, dynamically sized progress bar with speed/ETA/fragment stats, exact merged file size on disk, format preset badge, and completion date.
- **Quick Inline Actions & Context Menu**: One-click **Play** (opens in default media player), **Folder** (highlights file in Explorer), **Rename**, **Copy**, **Info** (full yt-dlp log and diagnostic debug export), **Cancel / Retry**, **Remove** (clears entry from the list while keeping the file on disk), and **Delete** (deletes the file from disk and removes it from the list).
- **Multi-Video Post & Playlist Auto-Splitting**: Links containing multiple videos (such as multi-video X/Twitter posts, galleries, or playlists) download all items automatically without skipping same-title entries, number shared-title files cleanly starting from 1 (`Title (1).mp4`, `Title (2).mp4`), and split each finished file into its own independent card with individual Play, Folder, Rename, Remove, and Delete controls.
- **Configurable Concurrency (Sequential Default)**: Defaults to **1 (Sequential)** for anti-bot safety on X/Twitter, Bluesky, and YouTube, with UI options up to **4 Parallel** downloads (`MaxConcurrent` supports `1-8` slots in `config.ini`).
- **Music-Player Style Pause / Resume Queue**: Toggle **`⏸ Pause Queue`** / **`▶ Resume Queue`** to finish currently active downloads undisturbed while holding queued items until resumed (state persists cleanly across restarts via `QueuePaused`).
- **Smart Deduplication & Collision-Free Saving**: Skips URLs already active/queued; downloads inside isolated per-job temp folders before atomic collision-free moves (`video (1).mp4`, `video (2).mp4`) so distinct streams never overwrite or falsely skip existing files. Dotted titles and full format extensions are always preserved, and duplicate URLs support safe in-place renaming.

### Fast URL Ingestion & Smart Autonaming
- **Multi-Source Batch Queueing**: Enter/paste URLs directly, click **Paste**, press `Ctrl+V` outside edit boxes with **Auto-queue on Ctrl+V** enabled (never interferes with normal pasting inside URL, Autoname, or Folder text boxes), drag & drop `.txt` files onto the window, or click **Import .txt...**.
- **Format Presets**:
  - **Auto (Best / Original)**: Original highest-quality stream
  - **Video (MP4)**: Standard H.264/AAC MP4 (`-S "res,ext:mp4:m4a"`)
  - **Audio (MP3)**: Extracted MP3 audio track (`-x --audio-format mp3`)
  - **Audio (Lossless/Best)**: Best native audio track (`-x`)
- **Sequential Autonaming**: Increment patterns automatically (e.g., `video1` → `video2`, `Guide video` → `Guide video 1`, `Episode-01` → `Episode-02`).

### Portable Architecture & Windows Safety
- **Zero-Bloat Portability**: Stores settings and download history locally in `config.ini` and `history.ini` beside `AVD.exe`, and routes temporary fragments and Deno caches into a local `temp/` folder (`DENO_DIR`).
- **Isolated Child Process Environment**: Builds an isolated Unicode environment block (`PYTHONIOENCODING=utf-8`, `PYTHONUTF8=1`, `DENO_DIR`, prepended component directories) without mutating your system `PATH`.
- **Windows Path & Filename Defense**: Inspects application and save folders for `MAX_PATH` hazards, trailing dots/spaces, and reserved DOS device names (`CON`, `PRN`, `AUX`, `NUL`, `COM1-9`, `LPT1-9`), while preserving normal punctuation (`_`, `.`, `'`, `-`, `( )`, `[ ]`, `&`, `%`, Unicode) in filenames and folders.
- **Windows Job Object Process Quarantine**: Canceling an active download terminates `yt-dlp.exe` along with all spawned child processes (`deno.exe`, `ffmpeg.exe`, PyInstaller workers) immediately via Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`, with `System32\taskkill.exe /F /T /PID` fallback), keeping the entry in the list as `Canceled` so you can click **Retry** anytime.

### Browser Extension & External IPC Integration
- **`avd://` Protocol & Loopback HTTP Bridge (`127.0.0.1:45890`)**: Registers per-user `HKCU\Software\Classes\avd` (`--unregister-protocol` to remove) and hosts a local loopback HTTP endpoint (`/ping`, `/download`, `OPTIONS` preflight) strictly trusting Chrome (`chrome-extension://`) and Firefox (`moz-extension://`) extension origins with support for `url`, `title`, `format`, and `referer`.
- **Guest-First Extension Session Cookies & Anti-Bot Protection**: `/ping` advertises `"cookiesSupported": true`, allowing trusted browser extensions to attach optional session cookies (`cookies` array or Netscape `cookiesTxt`) over localhost `POST /download` JSON only (never accepted over `avd://` URIs or CLI flags). AVD validates and strips malformed/expired cookies, **always tries guest mode first**, and retries **at most once** with a temporary per-job cookie file only if the video fails due to a login/age/NSFW restriction (never on `429` rate limits or network errors). Cookie-authenticated downloads are strictly serialized (1 at a time, holding queued slots) with an automatic **5-second cooldown** between them, and cookies are wiped from memory and deleted from disk immediately after use (never saved to `config.ini`, `history.ini`, or logs).

### Component Status, Automatic Setup & Self-Update
- **Status Pills (`AVD`, `yt-dlp`, `Deno`, `FFmpeg`)**: Two-row bottom status bar with live color-coded indicators (**Green** up to date, **Yellow** update available, **Blue** downloading/extracting, **Red** missing). Click any pill to inspect resolved paths, installed vs. latest versions, descriptions, and bounded troubleshooting logs.
- **Zero-Friction First-Run Setup**: When launched in a fresh folder without `yt-dlp.exe`, `deno.exe`, or `ffmpeg.exe`, AVD automatically downloads, unpacks, verifies, and installs the missing tools directly beside `AVD.exe` in the background (never modifying your system `PATH` and letting you queue links immediately).
- **Direct GitHub Release Updates & ZIP Unpacking**: Downloads verified Windows x64 release assets directly over HTTPS from official GitHub hosts (`yt-dlp.exe`, `deno-x86_64-pc-windows-msvc.zip`, `ffmpeg-*-essentials_build.zip` including `ffprobe.exe`), validates ZIP/PE headers, unpacks via native Windows `tar.exe` (with PowerShell fallback), and atomically swaps binaries with rollback protection, plus redirect fallback if the unauthenticated GitHub API hits `HTTP 403` rate limits.
- **Global `PATH` Protection & Local Shadowing**: AVD **never modifies or overwrites** binaries located in your global system `PATH`. If an older tool is detected in `PATH`, clicking **`Install Local`** downloads the newest version next to `AVD.exe` so AVD uses its own up-to-date local copy while leaving system-wide tools untouched.
- **AVD Self-Update**: Clicking **`Update AVD`** downloads the verified x64 `AVD.exe` release, swaps the binary atomically with rollback safety, restarts into the new version, and cleans up `AVD.exe.old` automatically, with zero `.bat` scripts and zero `%TEMP%` litter.
- **Manual Check-Only Control & Anti-MITM Default**: **Auto-check updates** stays disabled by default once tools are installed; click **`🔄 Check Updates`** whenever you want to check versions without auto-modifying files. Updates are safely gated while downloads are active to prevent file-lock corruption.

---

## Prerequisites

`AVD.exe` (~1.7 MB standalone executable) automatically downloads and manages the following tools locally beside `AVD.exe` on first run (or uses existing copies in AVD's folder / Windows `PATH`, with local copies taking strict priority):

| Component | Role | Release Source |
|---|---|---|
| **`yt-dlp.exe`** | Core video & audio extraction engine | [yt-dlp Releases](https://github.com/yt-dlp/yt-dlp/releases) |
| **`deno.exe`** | JavaScript runtime for solving YouTube anti-bot challenges | [Deno Releases](https://github.com/denoland/deno/releases) (`deno-x86_64-pc-windows-msvc.zip`) |
| **`ffmpeg.exe`** (+ `ffprobe.exe`) | Muxing HD video/audio streams & extracting MP3/audio | [GyanD FFmpeg Builds](https://github.com/GyanD/codexffmpeg/releases) (`essentials_build.zip`) |

> [!TIP]
> You can still place your own `yt-dlp.exe`, `deno.exe`, or `ffmpeg.exe` next to `AVD.exe` (or in a subfolder up to 4 levels deep) for completely offline portable use. Local copies always take priority over system `PATH`.

---

## Installation

### Option 1: Download Pre-Built Release (Recommended)
1. Download **`AVD.exe`** from the [**Latest Release**](https://github.com/AnarogTheDragon/Advanced-Video-Downloader/releases/latest).
2. Place it in any portable folder on Windows 10/11 (e.g., `C:\Tools\AVD`).
3. Run **`AVD.exe`**: any missing tools (`yt-dlp.exe`, `deno.exe`, `ffmpeg.exe`) are installed automatically into the same folder without modifying your Windows `PATH`. Downloaded media saves by default to `Downloads\` next to `AVD.exe` unless you choose a custom folder.

### Option 2: Build from Source

#### Requirements
- Windows 10 / 11 (x64)
- **MinGW-w64** (`g++` supporting C++17 & `windres`)
- **CMake >= 3.20** (with `MinGW Makefiles` or `Ninja`)

#### Build Commands (PowerShell)
```powershell
git clone https://github.com/AnarogTheDragon/Advanced-Video-Downloader.git
cd Advanced-Video-Downloader

cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
Alternatively, run `build.bat` (auto-detects CMake/Ninja/MinGW and embeds `res/app.ico`), which compiles statically into `AVD.exe` in the repository root.

#### Run Unit Tests
```powershell
.\build\test_runner.exe
.\build\test_dep_checker.exe
```
*(Note: `test_dep_checker.cpp` includes environment resolution checks targeting a local workspace setup by default.)*

---

## Project Structure

```text
Advanced-Video-Downloader/
├── src/
│   ├── main.cpp              # WinMain, message loop, UI layout, drag-and-drop, Ctrl+V handling
│   ├── card_list_view.cpp    # Custom double-buffered GDI card list control (AVD_CardListView)
│   ├── queue_manager.cpp     # Worker pool, Job Object cancel, multi-video split & 1-shot session retry
│   ├── dep_checker.cpp       # Component resolver, WinHTTP GitHub checks, async self-updaters
│   ├── dialogs.cpp           # Rename, Download Info/Debug export & Component Status dialogs
│   ├── external_ipc.cpp      # Loopback HTTP server (127.0.0.1:45890), cookie sanitizer & avd:// parser
│   ├── config.cpp            # Portable config.ini & history.ini serialization
│   └── utils.cpp             # Path audit (MAX_PATH/DOS checks), sanitization, isolated env blocks
├── res/
│   ├── resource.rc           # App icon, accelerators, manifest & Win32 VS_VERSION_INFO
│   ├── resource.h            # Resource identifiers
│   ├── app.manifest          # PerMonitorV2 DPI awareness & Common Controls v6 manifest
│   └── app.ico               # Application icon
├── tests/
│   ├── test_history_duplicates.cpp  # Queue, config recovery, autonaming & path defense unit tests
│   └── test_dep_checker.cpp         # Component resolution, timeout & log cap tests
├── docs/
│   ├── ARCHITECTURE.md       # Threading topology, IPC & state machine specification
│   └── DEVELOPMENT_PLAN.md   # Engineering milestones & backlog
├── CMakeLists.txt            # Static CMake build configuration
├── build.bat                 # Convenience MinGW/CMake Windows build script
└── LICENSE                   # MIT License
```

---

## Documentation

- [System Architecture Specification](docs/ARCHITECTURE.md): Threading topology, anonymous pipe IPC, child environment isolation, and queue state machine.
- [Active Development Plan](docs/DEVELOPMENT_PLAN.md): Completed milestones and upcoming priorities.
- [Core Engine Reference (`src/README.md`)](src/README.md): Class interfaces and invariants.

---

## License

Released under the [MIT License](LICENSE).  
`AVD` invokes third-party executables ([`yt-dlp`](https://github.com/yt-dlp/yt-dlp), [`Deno`](https://github.com/denoland/deno), and [`FFmpeg`](https://ffmpeg.org/)) separately as child processes; those tools remain subject to their respective licenses.
