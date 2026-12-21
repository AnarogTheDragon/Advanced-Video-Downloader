# AVD — Advanced Video Downloader

[![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011%20(x64)-0078d4)](https://github.com/AnarogTheDragon/Advanced-Video-Downloader)
[![Written in C++17](https://img.shields.io/badge/C%2B%2B-17%20%7C%20Win32%20%2F%20GDI-6366f1)](https://github.com/AnarogTheDragon/Advanced-Video-Downloader)
[![Release](https://img.shields.io/github/v/release/AnarogTheDragon/Advanced-Video-Downloader?color=22c55e)](https://github.com/AnarogTheDragon/Advanced-Video-Downloader/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-22c55e.svg)](LICENSE)

A lightweight, portable native **Windows 10 / 11** GUI frontend for **`yt-dlp`**, **`Deno`**, and **`FFmpeg`**.  
Built in **C++17** directly on native **Win32 / GDI APIs** with zero external UI frameworks, zero runtime DLL dependencies, HKCU-only `avd://` browser protocol registration (removable via `--unregister-protocol`), and `0%` idle CPU usage.

---

## Features

### Native Win32 Queue & Card Interface
- **Double-Buffered Card List (`CardListView`)**: Crisp, flicker-free download cards displaying title/source URL, live progress bar, download speed & ETA, file size, format badge, and completion date.
- **Quick Inline Actions & Context Menu**: One-click **Play** (opens in default media player), **Open** (highlights file in Explorer), **Rename**, **Copy Link**, **Info** (full yt-dlp log & diagnostic debug export), **Cancel / Retry**, and **Delete**.
- **Configurable Concurrency**: Select **1 (Sequential)** up to **4 Parallel** downloads from the UI (`MaxConcurrent` supports `1–8` slots in `config.ini`).
- **Music-Player Style Pause / Resume Queue**: Toggle **`⏸ Pause Queue`** / **`▶ Resume Queue`** to finish currently active downloads undisturbed while holding queued items until resumed—state persists cleanly across restarts (`QueuePaused`).
- **Smart Deduplication & Collision-Free Saving**: Skips URLs already active/queued; downloads inside isolated per-job temp folders before atomic collision-free moves (`video (1).mp4`, `video (2).mp4`) so distinct streams never overwrite or falsely skip existing files. Dotted titles and full format extensions are always preserved, and duplicate URLs support safe in-place renaming.

### Fast URL Ingestion & Smart Autonaming
- **Multi-Source Batch Queueing**: Enter/paste URLs directly, click **Paste**, press `Ctrl+V` outside edit boxes with **Auto-queue on Ctrl+V** enabled (never interferes with normal pasting inside URL, Autoname, or Folder text boxes), drag & drop `.txt` files onto the window, or click **Import .txt...**.
- **Format Presets**:
  - **Auto (Best / Original)** — Original highest-quality stream
  - **Video (MP4)** — Standard H.264/AAC MP4 (`-S "res,ext:mp4:m4a"`)
  - **Audio (MP3)** — Extracted MP3 audio track (`-x --audio-format mp3`)
  - **Audio (Lossless/Best)** — Best native audio track (`-x`)
- **Sequential Autonaming**: Increment patterns automatically (e.g., `video1` → `video2`, `Guide video` → `Guide video 1`, `Episode-01` → `Episode-02`).

### Portable Architecture & Windows Safety
- **Zero-Bloat Portability**: Stores settings and download history locally in `config.ini` and `history.ini` beside `AVD.exe`, and routes temporary fragments and Deno caches into a local `temp/` folder (`DENO_DIR`).
- **Isolated Child Process Environment**: Builds an isolated Unicode environment block (`PYTHONIOENCODING=utf-8`, `PYTHONUTF8=1`, `DENO_DIR`, prepended component directories) without mutating your system `PATH`.
- **Windows Path & Filename Defense**: Inspects application and save folders for `MAX_PATH` hazards, trailing dots/spaces, and reserved DOS device names (`CON`, `PRN`, `AUX`, `NUL`, `COM1–9`, `LPT1–9`), while preserving normal punctuation (`_`, `.`, `'`, `-`, `( )`, `[ ]`, `&`, `%`, Unicode) in filenames and folders.
- **Process Tree Quarantine**: Cancelling an item terminates `yt-dlp.exe` along with spawned `deno.exe` / `ffmpeg.exe` child processes cleanly via `taskkill /F /T /PID`.

### Browser Extension & External IPC Integration
- **`avd://` Protocol & Loopback HTTP Bridge (`127.0.0.1:45890`)**: Registers per-user `HKCU\Software\Classes\avd` (`--unregister-protocol` to remove) and hosts a local loopback HTTP endpoint (`/ping`, `/download`, `OPTIONS` preflight) trusting Chrome (`chrome-extension://`) and Firefox (`moz-extension://`) extension origins with support for `url`, `title`, `format`, and `referer`.

### Component Status, Asynchronous Updates & Diagnostics
- **Status Pills (`AVD`, `yt-dlp`, `Deno`, `FFmpeg`)**: Two-row bottom status bar with dedicated version pill for AVD itself plus live color-coded indicators (**Green** up to date, **Yellow** update available, **Red** missing). Click any pill to inspect resolved paths, installed vs. latest versions, descriptions, and troubleshooting logs.
- **Manual Check-Only Control & Anti-MITM Default**: **Auto-check updates** is disabled by default; click **`🔄 Check Updates`** (or **Check for Updates** inside a component dialog) to query GitHub Releases via WinHTTP with fail-fast timeouts and explicit diagnostics for HTTP `403` rate limits, `404`, `5xx`, DNS, or timeouts.
- **Non-Freezing Updates with File-Lock Protection**: Runs `yt-dlp -U` and `deno upgrade` asynchronously in background threads (blocks updates while downloads are active to prevent Windows file-lock corruption) and maintains bounded per-component logs with one-click copy.

---

## Prerequisites

`AVD.exe` (~1.6 MB standalone executable) orchestrates the following external command-line tools. Place them in the **same folder as `AVD.exe`** (or a subfolder up to 4 levels deep—local copies take strict priority) or ensure they are available in your Windows **`PATH`**:

| Component | Role | Where to Get |
|---|---|---|
| **`yt-dlp.exe`** | Core video & audio extraction engine | [yt-dlp Releases](https://github.com/yt-dlp/yt-dlp/releases) |
| **`deno.exe`** | JavaScript runtime for solving YouTube anti-bot challenges | [Deno Releases](https://github.com/denoland/deno/releases) |
| **`ffmpeg.exe`** | Muxing HD video/audio streams & extracting MP3/audio | [GyanD FFmpeg Builds](https://github.com/GyanD/codexffmpeg/releases) / [ffmpeg.org](https://ffmpeg.org/download.html) |

> [!TIP]
> On startup, AVD checks for `yt-dlp.exe`, `deno.exe`, and `ffmpeg.exe` locally first (scanning up to 4 directory levels under AVD's folder) before falling back to system `PATH`.

---

## Installation

### Option 1: Download Pre-Built Release (Recommended)
1. Download **`AVD.exe`** from the [**Latest Release**](https://github.com/AnarogTheDragon/Advanced-Video-Downloader/releases/latest).
2. Place it in any portable folder on Windows 10/11 (e.g., `C:\Tools\AVD`).
3. Ensure **`yt-dlp.exe`**, **`deno.exe`**, and **`ffmpeg.exe`** are placed next to `AVD.exe` or accessible in your Windows `PATH`.
4. Run **`AVD.exe`**. Downloaded media saves by default to `Downloads\` next to `AVD.exe` unless you choose a custom folder.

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
│   ├── queue_manager.cpp     # Concurrent worker pool, pipe parsing, pause & taskkill cancellation
│   ├── dep_checker.cpp       # Component resolver, WinHTTP GitHub checks, async self-updaters
│   ├── dialogs.cpp           # Rename, Download Info/Debug export & Component Status dialogs
│   ├── external_ipc.cpp      # Loopback HTTP server (127.0.0.1:45890), avd:// parser & HKCU keys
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
├── AGENTS.md                 # AI coding agent operational contract & invariants
└── LICENSE                   # MIT License
```

---

## Documentation

- [System Architecture Specification](docs/ARCHITECTURE.md) — Threading topology, anonymous pipe IPC, child environment isolation, and queue state machine.
- [Active Development Plan](docs/DEVELOPMENT_PLAN.md) — Completed milestones and upcoming priorities.
- [Core Engine Reference (`src/README.md`)](src/README.md) — Class interfaces and invariants.

---

## License

Released under the [MIT License](LICENSE).  
`AVD` invokes third-party executables ([`yt-dlp`](https://github.com/yt-dlp/yt-dlp), [`Deno`](https://github.com/denoland/deno), and [`FFmpeg`](https://ffmpeg.org/)) separately as child processes; those tools remain subject to their respective licenses.
