# AVD Core Engine & Native GUI (`src`)

## Overview
Provides the complete application logic, native Win32 user interface, multi-threaded download queue, dependency inspection, configuration persistence, and path sanitization for AVD (Advanced Video Downloader).

## Interface
- `CardListView`: Double-buffered custom Win32 control displaying download tasks as responsive card items [src/card_list_view.h:CardListView]
  - `RegisterCardClass(HINSTANCE)`: Registers window class `AVD_CardListView` [src/card_list_view.h:CardListView::RegisterCardClass]
  - `Create(HWND, HINSTANCE, int, int, int, int, int)`: Instantiates list window control [src/card_list_view.h:CardListView::Create]
  - `SetQueueManager(QueueManager*)`: Binds the data source for card rendering and hit-testing [src/card_list_view.h:CardListView::SetQueueManager]
  - `Refresh()`: Invalidates control surface for complete redraw [src/card_list_view.h:CardListView::Refresh]
  - `RefreshItem(int)`: Invalidates bounding box of an individual card [src/card_list_view.h:CardListView::RefreshItem]
  - `GetHwnd()`: Returns native handle to list control window [src/card_list_view.h:CardListView::GetHwnd]
  - Action IDs: `IDC_CARD_PLAY` (3001), `IDC_CARD_OPEN` (3002), `IDC_CARD_RENAME` (3003), `IDC_CARD_INFO` (3004), `IDC_CARD_CANCEL` (3005), `IDC_CARD_RETRY` (3006), `IDC_CARD_DELETE` (3007), `IDC_CARD_COPY_URL` (3008) [src/card_list_view.h]
- `ConfigManager`: Manages application settings (`config.ini`) and persistent download history records (`history.ini`) [src/config.h:ConfigManager]
  - `LoadConfig()` / `SaveConfig()`: Serializes and deserializes `AppConfig` [src/config.h:ConfigManager::LoadConfig, src/config.h:ConfigManager::SaveConfig]
  - `GetConfig()`: Returns mutable reference to active configuration [src/config.h:ConfigManager::GetConfig]
  - `LoadHistory()` / `AddHistoryItem(HistoryItem)` / `SaveAllHistory(vector<HistoryItem>)` / `ClearHistory()`: History CRUD operations [src/config.h:ConfigManager]
  - `GetConfigPath()`, `GetHistoryPath()`, `GetAppDir()`, `GetDefaultDownloadFolder()`: Path accessors [src/config.h:ConfigManager]
- `DepChecker`: Asynchronously resolves local binary locations and inspects GitHub API for latest releases [src/dep_checker.h:DepChecker]
  - `Init(HWND, UINT, wstring)`: Configures window notification target and base directory [src/dep_checker.h:DepChecker::Init]
  - `StartCheckAsync(bool)`: Spawns detached inspection thread (local scan and optional online check) [src/dep_checker.h:DepChecker::StartCheckAsync]
  - `GetYtDlp()`, `GetDeno()`, `GetFFmpeg()`: Thread-safe accessors for dependency status [src/dep_checker.h:DepChecker]
  - `RunYtDlpUpdate(wstring&)`: Executes `yt-dlp.exe -U` to update the executable [src/dep_checker.h:DepChecker::RunYtDlpUpdate]
- `Dialogs`: Native modal dialog controllers [src/dialogs.h:Dialogs]
  - `ShowRenameDialog(HWND, HINSTANCE, int, QueueManager&, HFONT)`: Modal rename dialog for downloaded media [src/dialogs.h:Dialogs::ShowRenameDialog]
  - `ShowInfoDialog(HWND, HINSTANCE, int, QueueManager&, DepChecker&, HFONT, HFONT, HFONT)`: Diagnostic log inspection and debug info export [src/dialogs.h:Dialogs::ShowInfoDialog]
  - `ShowComponentStatusDialog(HWND, HINSTANCE, int, DepChecker&, ConfigManager&, HFONT, HFONT)`: Component resolution details and updater dialog [src/dialogs.h:Dialogs::ShowComponentStatusDialog]
- `QueueManager`: Multi-threaded download supervisor orchestrating child processes [src/queue_manager.h:QueueManager]
  - `Init(HWND, wstring)`: Configures notification window handle and working directory [src/queue_manager.h:QueueManager::Init]
  - `SetMaxConcurrent(int)` / `GetMaxConcurrent()`: Adjusts concurrent worker limit [src/queue_manager.h:QueueManager::SetMaxConcurrent]
  - `AddItem(wstring, wstring, int, wstring)`: Enqueues download task and returns item ID [src/queue_manager.h:QueueManager::AddItem]
  - `CancelItem(int)`: Terminates active download process tree [src/queue_manager.h:QueueManager::CancelItem]
  - `RetryItem(int)`: Resets cancelled/failed item back to queued status [src/queue_manager.h:QueueManager::RetryItem]
  - `DeleteItem(int, bool)`: Removes item from queue and optionally deletes file on disk [src/queue_manager.h:QueueManager::DeleteItem]
  - `RenameItem(int, wstring, wstring*)`: Renames downloaded file on disk and updates item metadata [src/queue_manager.h:QueueManager::RenameItem]
  - `ClearCompleted()`: Cleans finished tasks from the active queue [src/queue_manager.h:QueueManager::ClearCompleted]
  - `GetItemById(int)` / `FindExistingItemByUrl(wstring)` / `FindCompletedItemByUrl(wstring)`: Lookup helpers [src/queue_manager.h:QueueManager]
  - `IsUrlActiveOrQueued(wstring)`: Deduplication check preventing re-adding active tasks [src/queue_manager.h:QueueManager::IsUrlActiveOrQueued]
  - `GetAllItems()`: Snapshot of all queue items [src/queue_manager.h:QueueManager::GetAllItems]
  - `GetCounts(int&, int&, int&)`: Tallies active, queued, and completed counts [src/queue_manager.h:QueueManager::GetCounts]
  - `ValidateExistingFiles()`: Verifies that completed files still reside on disk [src/queue_manager.h:QueueManager::ValidateExistingFiles]
  - `LoadInitialHistory(vector<HistoryItem>)`: Populates completed items from persisted history [src/queue_manager.h:QueueManager::LoadInitialHistory]
  - `ProcessQueue()`: Schedules pending queue items into available concurrency slots [src/queue_manager.h:QueueManager::ProcessQueue]
  - Notification Messages: `WM_AVD_ITEM_UPDATE` (`WM_APP + 10`), `WM_AVD_ITEM_FINISHED` (`WM_APP + 11`), `WM_AVD_QUEUE_STATE` (`WM_APP + 12`) [src/queue_manager.h]
- `Utils`: Path validation, URL extraction, autoname sequencing, and subprocess environment helpers [src/utils.h:Utils]
  - `GetAppDir()`, `GetParentDir()`, `FileExists()`, `DirectoryExists()`, `EnsureDirectoryExists()`: Filesystem navigation [src/utils.h:Utils]
  - `NormalizePath()`, `PathsEqual()`, `GetFileExtension()`, `GetFilenameFromPath()`: Path canonicalization [src/utils.h:Utils]
  - `ReadTextFile()`, `BrowseForFile()`, `BrowseForFolder()`: File I/O and standard picker dialogs [src/utils.h:Utils]
  - `Trim()`, `ValidateAndSanitizeUrl()`, `ExtractAllUrls()`: Input parsing and multi-URL batch extraction [src/utils.h:Utils]
  - `SanitizeFilename()`: Strips illegal characters, limits to 150 chars, and prefixes reserved DOS names [src/utils.h:Utils::SanitizeFilename]
  - `PrepareInitialAutoname()`, `IncrementAutoname()`, `IncrementCounter()`: Smart autonaming generator [src/utils.h:Utils]
  - `GetClipboardTextSafe()`, `SetClipboardTextSafe()`: Unicode clipboard access with size caps [src/utils.h:Utils]
  - `BuildChildEnvironmentBlock()`: Generates UTF-8 enabled child environment block isolating `PATH` and `DENO_DIR` [src/utils.h:Utils::BuildChildEnvironmentBlock]
  - `ResolveComponent()`: Scans application folder (depth <= 4) and system PATH for `yt-dlp.exe`, `deno.exe`, and `ffmpeg.exe` [src/utils.h:Utils::ResolveComponent]
  - `CheckPrerequisites()`: Verifies presence of all required external tools [src/utils.h:Utils::CheckPrerequisites]
  - `InspectPathForWindowsBugs()`: Audits paths against Windows MAX_PATH limits, trailing dots/spaces, and reserved DOS names [src/utils.h:Utils::InspectPathForWindowsBugs]
  - `ValidateAppEnvironment()`: Performs comprehensive health audit on application and download directories [src/utils.h:Utils::ValidateAppEnvironment]
- `WinMain` / `MainWndProc`: Application entry point, window message pump, toolbar dispatch, and drag-and-drop processing [src/main.cpp:WinMain, src/main.cpp:MainWndProc]

## Invariants & Architectural Contracts
Component invariants and cross-cutting rules are partitioned according to Single Source of Truth (SSoT):
- Operational agent guardrails, GDI handle destruction rules, and path sanitization limits are formally specified in [AGENTS.md](../AGENTS.md).
- Multi-threaded execution topology, Win32 message flow, subprocess isolation mechanics, and the `QueueItem` state machine are formally specified in [docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md).

## Side Effects
- Spawns child processes (`yt-dlp.exe`, `deno.exe`, `ffmpeg.exe`, `taskkill.exe`) via `CreateProcessW` with redirected anonymous pipes [src/queue_manager.cpp:QueueManager::WorkerThread, src/dep_checker.cpp:DepChecker::RunProcessGetOutput, src/queue_manager.cpp:QueueManager::CancelItem]
- Injects UTF-8 environment variables (`PYTHONIOENCODING=utf-8`, `PYTHONUTF8=1`, `DENO_DIR`) into child environment blocks without mutating host process environment variables [src/utils.cpp:Utils::BuildChildEnvironmentBlock]
- Executes HTTPS requests to `api.github.com` via WinHTTP API when online dependency check is triggered [src/dep_checker.cpp:DepChecker::FetchGitHubLatestTag]
- Modifies `yt-dlp.exe` binary on disk when `RunYtDlpUpdate` executes `yt-dlp.exe -U` [src/dep_checker.cpp:DepChecker::RunYtDlpUpdate]
- Creates, overwrites, and flushes `config.ini` and `history.ini` via Win32 private profile functions [src/config.cpp:ConfigManager::SaveConfig, src/config.cpp:ConfigManager::SaveAllHistory]
- Creates filesystem directories via `SHCreateDirectoryExW` [src/utils.cpp:Utils::EnsureDirectoryExists]
- Renames files on disk via `MoveFileW` [src/queue_manager.cpp:QueueManager::RenameItem]
- Deletes media files on disk via `DeleteFileW` upon user confirmation [src/queue_manager.cpp:QueueManager::DeleteItem]
- Accesses and modifies Windows clipboard (`CF_UNICODETEXT`) via `OpenClipboard`, `EmptyClipboard`, and `SetClipboardData` [src/utils.cpp:Utils::GetClipboardTextSafe, src/utils.cpp:Utils::SetClipboardTextSafe]
- Invokes default media player or highlights files in Windows Explorer via `ShellExecuteW` [src/main.cpp:OnPlayItem, src/main.cpp:OnOpenFolder]
- Registers window class `AVD_CardListView`, creates HWNDs, allocates and deletes GDI font and bitmap handles [src/card_list_view.cpp, src/main.cpp]
- Posts thread messages (`WM_AVD_ITEM_UPDATE`, `WM_AVD_ITEM_FINISHED`, `WM_AVD_QUEUE_STATE`, `WM_AVD_DEP_UPDATE`) across threads to the main window message loop [src/queue_manager.cpp, src/dep_checker.cpp]

## Verification
Run in Windows PowerShell:
```powershell
cmake --build build --config Release
.\build\test_runner.exe
.\build\test_dep_checker.exe
```
