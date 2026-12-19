# System Architecture Specification

## 1. Threading Model & Message Flow

AVD strictly separates UI rendering from background I/O to maintain 0% idle CPU and prevent UI freezing. The UI thread runs a standard blocking Win32 message pump (`GetMessageW` in `src/main.cpp:WinMain`). Background worker threads execute child processes and perform blocking pipe I/O, marshaling state changes back to the UI thread asynchronously via Win32 messages (`PostMessageW`).

```mermaid
sequenceDiagram
    autonumber
    actor User as User / Clipboard
    participant UI as WinMain / MainWndProc (UI Thread)
    participant QM as QueueManager
    participant WT as WorkerThread (Detached)
    participant Sub as yt-dlp.exe / deno.exe
    participant FS as Local Disk / INI

    User->>UI: Pastes URLs / Drops File
    UI->>QM: AddItem(url, autoname, format, saveDir)
    Note over QM: Appends QueueItem to m_items under m_mutex (no I/O)
    UI->>QM: ProcessQueue()
    QM->>WT: Spawns worker thread (capped at m_maxConcurrent [1-8])
    WT->>FS: EnsureDirectoryExists(saveDir) [inside worker thread]
    WT->>WT: BuildChildEnvironmentBlock (isolated UTF-8 PATH & DENO_DIR)
    WT->>Sub: CreateProcessW with redirected anonymous pipe (hStdOutput/hStdError)
    loop Synchronous Pipe Read Loop
        WT->>Sub: ReadFile(hReadPipe, buf, 4096)
        WT->>WT: ParseWorkerLine (progress pct [0-100], ETA, 16KB log truncation)
        WT->>UI: PostMessageW(WM_AVD_ITEM_UPDATE, itemId)
    end
    Sub-->>WT: Process exits (EOF on pipe)
    WT->>UI: PostMessageW(WM_AVD_ITEM_FINISHED, itemId)
    UI->>FS: SyncHistoryFile (SaveAllHistory to history.ini)
```

### Thread Synchronization Rules
* **UI Dispatch**: The main thread (`MainWndProc`) processes UI input, repaints GDI surfaces, and dispatches queue actions.
* **Worker Execution**: `QueueManager::WorkerThread` runs detached, handling child process lifecycle, anonymous pipe reading (`ReadFile`), and log parsing.
* **Mutex Scope**: Shared queue state (`QueueManager::m_items`) and dependency state (`DepChecker`) are protected by `std::mutex` (`m_mutex`). Critical sections are kept minimal.
* **Message Marshaling**: Workers notify UI via registered application messages:
  - `WM_AVD_ITEM_UPDATE` (`WM_APP + 10`): Progress percentage and ETA updates.
  - `WM_AVD_ITEM_FINISHED` (`WM_APP + 11`): Download completion or terminal failure.
  - `WM_AVD_QUEUE_STATE` (`WM_APP + 12`): Queue start, stop, or concurrency slot changes.

## 2. Subprocess Execution & Environment Isolation

### Child Process Spawning
Subprocesses (`yt-dlp.exe`, `deno.exe`, `ffmpeg.exe`) are executed via Win32 `CreateProcessW` with standard handles redirected:
* Anonymous pipes (`CreatePipe`) capture `stdout` and `stderr` combined into a single read handle.
* The write handle is inherited by the child, while the read handle remains in the parent worker thread.
* `STARTUPINFOW` specifies `STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW` with `wShowWindow = SW_HIDE` to prevent console window flashing.

### Isolated Environment Block
`Utils::BuildChildEnvironmentBlock` (`src/utils.cpp:Utils::BuildChildEnvironmentBlock`) constructs an isolated Unicode environment block:
* Injects `PYTHONIOENCODING=utf-8` and `PYTHONUTF8=1` to enforce UTF-8 pipe streaming across Windows console runtimes.
* Injects `DENO_DIR` pointing to the application-local cache directory, ensuring self-contained JavaScript execution.
* Prepends the local application directory (scan depth <= 4) to child `PATH` without modifying the parent process environment variables.

### Process Tree Termination
When cancelling an active task (`src/queue_manager.cpp:QueueManager::CancelItem`):
* `taskkill.exe /F /T /PID <pid>` is executed outside `m_mutex` to terminate the entire process hierarchy (including child `deno.exe` or `ffmpeg.exe` instances).
* Executing `taskkill` outside mutex locks avoids deadlocks if worker threads attempt to acquire `m_mutex` while processing pipe EOF.
* After process termination, pipe handles (`hReadPipe`, `hChildProcess`) are closed.

## 3. QueueItem State Machine

The queue lifecycle is governed by the 5 canonical `ItemStatus` enum states (`src/queue_manager.h:ItemStatus`):

```
       [Queued] ──(ProcessQueue: slot available)──> [Downloading]
          │                                              │
          │                                 ┌────────────┴────────────┐
          │                                 ▼                         ▼
          ├──(Cancel)───────────────> [Cancelled]                [Completed]
          │                                 ▲                         │
          │                                 │ (Cancel)                │ (Disk file deleted)
          ▼                                 │                         ▼
       [Failed] <───────────────────────────┴──────────────────── [Failed]
          │                                                  (statusText = "Missing")
          └──(Retry)──> [Queued]
```

* **`Queued`**: URL validated and task enqueued; waiting for an available concurrency slot.
* **`Downloading`**: Worker thread spawned; child process actively streaming progress.
* **`Completed`**: Child process exited with exit code 0; output file verified.
* **`Failed`**: Child process exited with non-zero code, execution timed out, or pipe errored.
* **`Cancelled`**: User initiated abort; process tree terminated via `taskkill`.
* **Missing File Transition**: During startup or `WM_ACTIVATE` (`src/queue_manager.cpp:QueueManager::ValidateExistingFiles`), completed items whose target file is missing on disk transition to `ItemStatus::Failed` with UI label `statusText = L"Missing"`.

## 4. CardListView Custom Control Architecture

`CardListView` (`src/card_list_view.cpp`) is a lightweight, double-buffered Win32 control (`AVD_CardListView`) rendering download cards without external UI frameworks.

* **Double-Buffered Painting**: Paints off-screen using an in-memory DC (`CreateCompatibleDC`) and bitmap (`CreateCompatibleBitmap`), blitting to the screen DC via `BitBlt` in `WM_PAINT`. This prevents visual tearing and flicker.
* **Virtual Viewport Rendering**: Computes vertical scroll offset and card item dimensions (`rcCard`). Only cards intersecting the visible client viewport (`rcClient`) are painted, reducing GDI workload.
* **Interactive Button Hit-Testing**: `CardListView::ComputeButtonRects` (`src/card_list_view.cpp:CardListView::ComputeButtonRects`) calculates exact bounding boxes for card action pills:
  - `IDC_CARD_PLAY` (3001), `IDC_CARD_OPEN` (3002), `IDC_CARD_RENAME` (3003), `IDC_CARD_INFO` (3004)
  - `IDC_CARD_CANCEL` (3005), `IDC_CARD_RETRY` (3006), `IDC_CARD_DELETE` (3007), `IDC_CARD_COPY_URL` (3008)
* **GDI Handle Lifetime**: Every created GDI object (`HFONT`, `HBRUSH`, `HPEN`, `HBITMAP`) is unselected from the DC and destroyed via `DeleteObject()` / `DeleteDC()` within the painting scope.
* **64-bit MinGW Tooltip Compatibility**: To handle structure size divergence between MinGW-w64 headers and Windows Common Controls v6 runtime, tooltip registration supports dual-size initialization (`sizeof(TOOLINFOW)` with fallback to `TTTOOLINFOW_V1_SIZE`).

## 5. External Integration & Concurrency Boundaries

* **Worker Concurrency Limit**: Active download threads are clamped to `[1, 8]` (default: 2) in `src/config.h:AppConfig` and `src/queue_manager.cpp:QueueManager::SetMaxConcurrent`.
* **GitHub API Boundary**: `DepChecker` (`src/dep_checker.cpp:DepChecker::FetchGitHubLatestTag`) connects to `api.github.com` via WinHTTP API unauthenticated. Rate limiting is bounded by GitHub's unauthenticated limit of 60 requests/hour/IP. Requests are only triggered on demand or on explicit startup check when enabled.
* **Component Resolution Precedence**: External tools (`yt-dlp.exe`, `deno.exe`, `ffmpeg.exe`) are searched within application subdirectories up to 4 directory levels deep before falling back to system `PATH` (`src/utils.cpp:Utils::ResolveComponent`).

## 6. Queue Pause Controller & Component Updates Architecture

* **Queue Pause/Resume Lifecycle**: When paused via `QueueManager::SetPaused(true)`, running tasks finish undisturbed, but no new queued tasks are dispatched. Queued item cards transition visually to status `⏸ Paused`. State is persisted to `config.ini` (`QueuePaused=0/1`) across application restarts.
* **Keyboard Focus Isolation**: The main message pump inspects `GetFocus()`. When an `Edit` control has keyboard focus, `TranslateAcceleratorW` is bypassed for `Ctrl+V`, delivering native text paste directly to the edit control without triggering auto-queue.
* **Non-Freezing Component Updates**: `DepChecker::RunYtDlpUpdateAsync` and `RunDenoUpgradeAsync` run in detached background worker threads, marshaling completion back to the UI thread via `PostMessageW(WM_AVD_ASYNC_UPDATE_DONE)`.
* **Windows File-Lock Defense**: Component updates are blocked while downloads are actively running (`activeCount > 0`), guarding against Windows `ERROR_ACCESS_DENIED` / `ERROR_SHARING_VIOLATION` file locking on active executables.
