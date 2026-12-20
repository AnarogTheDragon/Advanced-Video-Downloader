# AGENTS.md

Instructions and non-negotiable operational invariants for AI coding agents working on AVD (Advanced Video Downloader).

## 1. Project Philosophy & Core Invariants

AVD is an ultra-fast, zero-bloat, portable native Windows 10/11 application acting as a GUI frontend for `yt-dlp.exe`, `deno.exe`, and `ffmpeg.exe`. Built with modern C++17 and native Win32/GDI APIs with zero runtime dependencies.
* **Footprint**: ~18.5MB working RAM, 0% idle CPU usage.
* **Portability**: Pure portable app. Zero `%TEMP%` littering and zero background periodic disk logging. Configuration and download history persist strictly to local `config.ini` and `history.ini`. Only the per-user browser protocol key `HKEY_CURRENT_USER\Software\Classes\avd` (`avd://`) is maintained on startup (`HKCU` only, no Admin rights, removable via `--unregister-protocol`).

## 2. Repository & Subsystem Map

| Subsystem / File | Role & Primary Symbols |
| :--- | :--- |
| `src/main.cpp` | `WinMain`, `MainWndProc`, message loop (`GetMessageW`), single-instance forwarding, drag-and-drop. |
| `src/external_ipc.cpp` | `ExternalHttpServer` (`127.0.0.1:45890`), `avd://` URI & JSON parser, HKCU protocol registration. |
| `src/card_list_view.cpp` | Custom control `AVD_CardListView`, double-buffered GDI painting, `CardListView::ComputeButtonRects`. |
| `src/queue_manager.cpp` | `QueueManager`, concurrency slots `[1, 8]`, `WorkerThread` pipe loop, cancellation via `taskkill`. |
| `src/dep_checker.cpp` | `DepChecker`, asynchronous local binary resolution, unauthenticated GitHub API (WinHTTP). |
| `src/dialogs.cpp` | Modal dialog controllers: Rename, Diagnostic Info/Log, Component Status & Updater. |
| `src/config.cpp` | `ConfigManager`, serialization of `config.ini` and `history.ini`. |
| `src/utils.cpp` | `Utils`, path sanitization, DOS device checks, `Utils::BuildChildEnvironmentBlock`. |
| `res/resource.rc` | Windows resources, icons, menu accelerators, DPI & Common Controls v6 manifest. |
| `docs/ARCHITECTURE.md` | Deep architectural reference: threading topology, message flow, state machine, GDI double-buffering. |
| `docs/DEVELOPMENT_PLAN.md`| Ephemeral rolling backlog for active engineering priorities. |

## 3. Non-Negotiable Coding Rules

1. **GDI Resource Management**:
   Every created GDI handle (`HDC`, `HBITMAP`, `HFONT`, `HPEN`, `HBRUSH`) must be unselected from device contexts and explicitly deleted via `DeleteObject()` / `DeleteDC()` within painting scope (`src/card_list_view.cpp:CardListView::OnPaint`).
2. **Zero-Polling Message Loop**:
   The UI message loop must block on `GetMessageW()` without `SetTimer`, `WM_TIMER`, or polling loops for background tasks (`src/main.cpp:WinMain`). Background events must dispatch to UI asynchronously via `PostMessageW`.
3. **Subprocess Tree Quarantine & Deadlock Prevention**:
   Process cancellation must invoke `taskkill.exe /F /T /PID` outside `m_mutex` to kill child process trees (`deno.exe`, `ffmpeg.exe`) before handle destruction (`src/queue_manager.cpp:QueueManager::CancelItem`). Never execute `taskkill` while holding `m_mutex`.
4. **Child Environment Isolation**:
   Subprocesses must inherit an isolated Unicode environment block setting `PYTHONIOENCODING=utf-8`, `PYTHONUTF8=1`, `DENO_DIR`, and prepending the application folder without modifying the host process `PATH` (`src/utils.cpp:Utils::BuildChildEnvironmentBlock`).
5. **Component Resolution Precedence**:
   External tools (`yt-dlp.exe`, `deno.exe`, `ffmpeg.exe`) in the application directory tree (scan depth <= 4) take strict precedence over system `PATH` (`src/utils.cpp:Utils::ResolveComponent`).
6. **Windows Path Defense**:
   Sanitize filenames against `MAX_PATH` limits (dir >= 240, file >= 256), trailing dots/spaces, and reserved DOS device names (`CON`, `PRN`, `AUX`, `NUL`, `COM1-9`, `LPT1-9`) (`src/utils.cpp:Utils::InspectPathForWindowsBugs`, `src/utils.cpp:Utils::SanitizeFilename`).

## 4. Build & Test Commands

Run in Windows PowerShell from repository root:
* **Build Release**:
  ```powershell
  cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
  cmake --build build --config Release
  ```
* **Run Unit Tests**:
  ```powershell
  .\build\test_runner.exe
  .\build\test_dep_checker.exe
  ```

## 5. Feature Extension Workflow

When implementing new features or bug fixes:
1. **Model**: Update data structures in `src/queue_manager.h` or `src/config.h`.
2. **Worker Logic**: Pass parameters through `QueueManager::WorkerThread` in `src/queue_manager.cpp`.
3. **UI Hook**: Bind new UI controls in `src/main.cpp` or action pills in `src/card_list_view.cpp`.
4. **Verification**: Run Release build and unit tests to confirm zero regressions.
