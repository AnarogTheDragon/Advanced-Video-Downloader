# Active Development Plan

This document tracks immediate engineering priorities and future technical milestones for AVD. Completed refactoring history is archived in `_archived_docs/`.

## Completed Milestones

### GUI Redesign, Asynchronous Updates & Queue Pause Controller (Released)
* **GUI Expansion (1040 × 740 px)**: Expanded autonaming edit box from 110px to 270px (fitting 38+ characters), URL input to 660px, Folder input to 672px, and CardListView to 1008px.
* **Focus-Isolated Ctrl+V**: Message loop checks `GetFocus()` to bypass auto-queue accelerator when focus is inside text edit controls (`IDC_EDIT_AUTONAME`, `IDC_EDIT_FOLDER`, `IDC_EDIT_URL`), allowing standard text paste without accidental queuing.
* **Non-Freezing Background Component Updates**: Refactored component updates (`yt-dlp -U`, `deno upgrade`) into asynchronous background worker threads (`DepChecker::RunYtDlpUpdateAsync`, `RunDenoUpgradeAsync`) using message marshaling.
* **Network & Update Error Intelligence**: Added granular HTTP status code detection (HTTP 403 GitHub unauthenticated API rate limits, HTTP 404, HTTP 5xx outages) and WinHTTP error decoding (DNS failures, connection timeouts, TLS handshake errors). If an update check fails, the user is presented with the explicit reason (e.g. `⚠ Check failed: GitHub API rate limit exceeded (HTTP 403)`) instead of identical or empty text.
* **Fail-Fast Parallel Execution & Single-Component Checking**: Tightened WinHTTP network timeouts (2s resolve, 3s connect, 2s send, 3s receive). Running full checks runs all 3 components concurrently in parallel threads, capping worst-case total execution to ~3-4 seconds. Checking from a component dialog triggers targeted single-component checks (`StartCheckSingleAsync`) that finish in ~300ms.
* **Live Troubleshooting Logs & Dialog UI**: Expanded `ComponentStatusDialog` (620 × 470 px) with a dedicated multiline monospace log window (`hEditLog`) displaying real-time timestamps and milestones, with a `[📋 Copy Log]` button for easy debugging.
* **Non-Blocking Subprocess Timeout Defense**: Replaced synchronous blocking `ReadFile` in `RunProcessGetOutput` with a non-blocking `PeekNamedPipe` polling loop (50ms interval) with strict timeout enforcement (`timeoutMs`), preventing hung child processes from freezing update workflows.
* **Active Download File-Lock Safety Guard**: Added active downloads check (`GetActiveCount() > 0`) blocking component updates while downloads are in flight to prevent Windows file-locking corruption.
* **Persistent Queue Pause / Resume Controller**: Introduced non-destructive music-player style queue pause (`QueueManager::SetPaused`) allowing active downloads to complete while holding pending items, with visual card indicators (`⏸ Paused`) and persistent `QueuePaused=0/1` setting in `config.ini`.

## Active Priorities

### Phase 1: Subprocess Pipe Hang Protection & Concurrency Watchdogs
* **Objective**: Prevent unresponsive child processes from permanently exhausting worker concurrency slots (`m_maxConcurrent`).
* **Implementation Scope**:
  - Add periodic read heartbeat or configurable timeout to `QueueManager::WorkerThread` pipe loop.
  - Automatically terminate stalled child processes via `taskkill.exe` if no progress output or pipe activity occurs within the timeout threshold.
  - Mark stalled items as `ItemStatus::Failed` with diagnostic status text.

### Phase 2: Diagnostic Command-Line & Environment Tracing
* **Objective**: Enable full reproducibility of download execution issues from user bug reports.
* **Implementation Scope**:
  - Extend `Dialogs::ShowInfoDialog` debug export to include the synthetic command line string and environment overrides (`PYTHONIOENCODING`, `PYTHONUTF8`, `DENO_DIR`).
  - Sanitize sensitive token or credential parameters in the diagnostic output.

### Phase 3: Structured Test Reporting & Invariant Assertions
* **Objective**: Establish structured test output and static invariant verification.
* **Implementation Scope**:
  - Extend unit test suite (`tests/test_history_duplicates.cpp`) or introduce a dedicated test harness with structured pass/fail reporting.
  - Introduce automated static checks verifying that documented architectural invariants match C++ header definitions.

## Acceptance Criteria
1. Clean Release build with zero warnings: `cmake --build build --config Release`.
2. All automated tests passing: `.\build\test_runner.exe` and `.\build\test_dep_checker.exe`.
3. Zero memory leaks or unreleased GDI/kernel handles during lifecycle.
