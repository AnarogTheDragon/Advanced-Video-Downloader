# Token-Optimized AI Agent Documentation Suite for AVD

*   **Author:** anarogpc
*   **Status:** Approved
*   **Date:** 2026-11-18

--------------------------------------------------------------------------------

## Overview

AVD (Advanced Video Downloader) is an ultra-fast, zero-bloat, portable native Windows 10/11 application acting as an intuitive GUI frontend for `yt-dlp.exe`, `deno.exe`, and `ffmpeg.exe`. Built with modern C++17 and native Win32/GDI APIs, it operates with zero runtime dependencies, zero periodic background disk logging, zero registry modifications, and 0% idle CPU usage.

This project delivers a code-grounded, token-optimized documentation suite tailored for AI coding agents and human contributors. It establishes a strict Single Source of Truth (SSoT) hierarchy across three newly authored documentation files integrated with existing repository contracts:
1. `AGENTS.md`: An ultra-lean root instruction contract (<= 120 lines / <= 1,200 tokens) detailing non-negotiable coding guardrails, thread isolation invariants, and verified build/test commands.
2. `docs/ARCHITECTURE.md`: An on-demand technical specification (<= 180 lines / <= 2,000 tokens) covering Win32 message flow, anonymous pipe IPC, child environment isolation, and subsystem concurrency.
3. `docs/DEVELOPMENT_PLAN.md`: A forward-looking, ephemeral rolling task backlog (<= 50 lines / <= 500 tokens) that strips historical refactoring bloat while tracking active engineering milestones and observability enhancements.

--------------------------------------------------------------------------------

## Problem Statement

AI agents working on AVD encounter severe friction, token waste, and hallucination risks caused by out-of-date and overlapping documentation:
1. **Rule-vs-Code Contradictions**: Legacy rules in archived documents (e.g., claiming the process environment `PATH` is temporarily modified, when code actually builds isolated child environment blocks) cause agents to reject valid bug-fixes or propose breaking refactors.
2. **Completed Work Lingering in Roadmaps**: The previous development plan contained 3 phases of refactoring that are already 100% implemented in the codebase (retiring `downloader.cpp`, unifying card pill geometry, separating modal dialogs, adding debug info copy, hooking `yt-dlp -U`). An agent parsing this plan wastes reasoning tokens on obsolete tasks.
3. **Multi-Master Invariant Drift & Token Tax**: When architectural rules are duplicated across `README.md`, `src/README.md`, `docs/ARCHITECTURE.md`, and `AGENTS.md`, agents must read multiple files to confirm constraints, multiplying token consumption. Furthermore, `AGENTS.md` is ingested into every agent turn by harnesses; an unconstrained document imposes an ongoing prompt token tax.
4. **Volatile Anchoring & Over-Compression**: Citing volatile line numbers causes references to rot on code edits. Conversely, completely banning diagrams forces multi-threaded Win32 IPC descriptions into narrative prose that consumes 3x–5x more tokens than compact Mermaid sequence charts.

--------------------------------------------------------------------------------

## Goals

*   **Goal 1: Establish Strict Single Source of Truth (SSoT)**: Partition documentation roles so zero duplicate invariant tables exist across `AGENTS.md`, `src/README.md`, `README.md`, and `docs/ARCHITECTURE.md`.
*   **Goal 2: Enforce Token Ceilings**:
    - `AGENTS.md`: Hard ceiling of <= 120 lines / <= 1,200 tokens for root prompt efficiency.
    - `README.md`: Hard ceiling of <= 60 lines / <= 800 tokens for repository blueprint.
    - `src/README.md`: Hard ceiling of <= 120 lines / <= 1,500 tokens for component contract.
    - `docs/ARCHITECTURE.md`: Hard ceiling of <= 180 lines / <= 2,000 tokens for on-demand architectural inspection.
    - `docs/DEVELOPMENT_PLAN.md`: Hard ceiling of <= 50 lines / <= 500 tokens for active backlog management.
*   **Goal 3: Code-Grounded Invariant Anchoring**: Every documented invariant and architectural boundary must be audited against current C++ sources in `src/` and anchored to stable symbols (`[src/file.h:Symbol]` or `[src/file.cpp:Class::Method]`) rather than volatile line numbers.
*   **Goal 4: High-Density Structured Topologies**: Permit compact, text-based Mermaid sequence and flowcharts for asynchronous Win32 message lifecycles and anonymous pipe IPC where token density is measurably higher than prose; strictly ban decorative graphics, marketing fluff, and redundant narrative paragraphs.
*   **Goal 5: Ephemeral Active Planning**: Create `docs/DEVELOPMENT_PLAN.md` fresh with strictly actionable engineering milestones (pipe read watchdogs, CLI trace logging, structured test assertions), purging completed refactoring history.

--------------------------------------------------------------------------------

## Non-Goals

*   Writing, modifying, or refactoring functional C++ source files (`src/*.cpp`, `src/*.h`, `res/*`, `tests/*`).
*   Re-documenting internal C++ method signatures, parameter types, or private member variables inside `AGENTS.md` (agents must inspect headers directly).
*   Generating heavy external documentation sites, Doxygen configurations, or HTML manuals.
*   Adding third-party dependencies, logging frameworks, or runtime libraries to the AVD project.
*   Creating speculative multi-harness aliases (`CLAUDE.md`, `.cursorrules`) that duplicate `AGENTS.md`.

--------------------------------------------------------------------------------

## Resolved Decisions & Clarifications

*   **Decision 1: Invariant Verification Strategy (Resolved)**: Invariant verification is strictly an out-of-band documentation audit and static scripting task. C++ test runner source files (`tests/test_history_duplicates.cpp`) will not be modified in this documentation rollout, adhering to project Non-Goals.
*   **Decision 2: Canonical Agent Contract Naming (Resolved)**: `AGENTS.md` is the sole canonical operational contract for AI agents. No alias files (`.cursorrules`, `CLAUDE.md`) will be generated. Modern coding agents and IDEs consume `AGENTS.md` natively, preventing multi-master configuration drift.

--------------------------------------------------------------------------------

## Critical User Journeys (CUJs)

### CUJ 1: New AI Agent Ingestion and Task Execution
*   **Given**: An AI coding agent is initialized in the repository to implement a new feature or fix a bug.
*   **When**: The agent loads `AGENTS.md` into its system context.
*   **Then**: The agent ingests <= 1,200 tokens containing exact non-negotiable coding guardrails (GDI cleanup, thread isolation, subprocess quarantine, MAX_PATH defense) and copy-pasteable build/test verification commands, without encountering conflicting legacy rules or bloated API dumps.

### CUJ 2: Architectural Modification and Deep Subsystem Triage
*   **Given**: An agent or human contributor needs to modify the multi-threaded download pipeline or dependency checker.
*   **When**: The contributor opens `docs/ARCHITECTURE.md` on demand.
*   **Then**: They find a token-dense technical specification with exact Mermaid sequence flows detailing `MainWndProc`, `QueueManager` worker threads, anonymous pipe IPC, and child environment blocks anchored to C++ symbols.

### CUJ 3: Engineering Milestone Planning and Backlog Review
*   **Given**: A contributor reviews upcoming work items and project priorities.
*   **When**: They inspect `docs/DEVELOPMENT_PLAN.md`.
*   **Then**: They see an active, unbloated roadmap (<= 500 tokens) detailing immediate technical milestones with clear verification criteria, free from historical refactoring notes.

--------------------------------------------------------------------------------

## Proposed Architecture

### 1. Document Suite Hierarchy & Token Budget Topology

To eliminate multi-master invariant drift, documentation responsibility is partitioned across a 4-tier Single Source of Truth (SSoT) hierarchy:

```
AVD/
├── AGENTS.md                 [Tier 1: Root Agent Contract]      <= 120 lines / <= 1,200 tokens
├── README.md                 [Tier 2: Repository Entrypoint]    <= 60 lines  / <= 800 tokens
├── docs/
│   ├── ARCHITECTURE.md       [Tier 3: System Architecture Spec] <= 180 lines / <= 2,000 tokens
│   └── DEVELOPMENT_PLAN.md   [Tier 4: Active Rolling Backlog]   <= 50 lines  / <= 500 tokens
└── src/
    └── README.md             [EGM Component Contract]           <= 120 lines / <= 1,500 tokens
```

*   **Tier 1: `AGENTS.md` (Operational Invariant Contract)**:
    - *Scope*: System prompt injection for AI agents.
    - *Contents*: Non-negotiable Win32 coding invariants (GDI resource destruction, handle closing), zero-polling message loop contract, subprocess tree termination rules, Windows MAX_PATH/DOS naming sanitization boundaries, and copy-pasteable build/test commands.
    - *Exclusions*: Does not contain class method signatures, data member definitions, localized GUI struct workarounds, or narrative tutorials.
*   **Tier 2: `README.md` (Repository Blueprint & Human Quickstart)**:
    - *Scope*: Human repository overview and directory index.
    - *Contents*: High-altitude system overview, directory boundaries linking to `docs/ARCHITECTURE.md` and `src/README.md`, and build verification commands.
*   **Tier 3: `docs/ARCHITECTURE.md` (System Architecture Specification)**:
    - *Scope*: On-demand architectural reference loaded when modifying core subsystems.
    - *Contents*: Win32 message pump dispatch, `QueueManager` worker threading, anonymous pipe IPC redirection, `Utils::BuildChildEnvironmentBlock` isolation mechanics, 64-bit MinGW `TOOLINFOW` struct fallback, and `QueueItem` state transitions.
*   **Tier 4: `docs/DEVELOPMENT_PLAN.md` (Forward-Looking Ephemeral Roadmap)**:
    - *Scope*: Active work items and engineering backlog.
    - *Contents*: Strictly pending phases, active backlog items (worker pipe execution watchdogs, structured test failure reporting, CLI trace logging), and verifiable acceptance criteria. All completed refactoring work is purged.

### 2. Subsystem Interaction & Threading Topology

The asynchronous communication flow across threads and processes is formally codified with a high-density Mermaid sequence model reflecting actual C++ execution paths:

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

### 3. Invariant Grounding & Symbol Anchoring Standard

To eliminate volatile line number drift, all documented rules cite exact symbol identifiers:
*   **GDI Handle Lifetime**: All `HDC`, `HBITMAP`, `HFONT`, `HPEN`, and `HBRUSH` handles created during card list painting must be unselected and deleted via `DeleteObject()` / `DeleteDC()` [`src/card_list_view.cpp:CardListView::OnPaint`].
*   **Zero-Polling Invariant**: UI event loops must block on `GetMessageW()` without `SetTimer`, `WM_TIMER`, or polling loops [`src/main.cpp:WinMain`].
*   **Subprocess Tree Quarantine**: Task cancellation must execute `taskkill.exe /F /T /PID` outside `m_mutex` before `TerminateProcess` to avoid orphaned child JS/media processes and prevent thread deadlocks [`src/queue_manager.cpp:QueueManager::CancelItem`].
*   **Child Environment Isolation**: Subprocesses inherit an isolated Unicode environment block setting `PYTHONIOENCODING=utf-8`, `PYTHONUTF8=1`, `DENO_DIR`, and prepending the application directory without modifying the host process `PATH` [`src/utils.cpp:Utils::BuildChildEnvironmentBlock`].
*   **Dependency Resolution Precedence**: `yt-dlp.exe`, `deno.exe`, and `ffmpeg.exe` resolution strictly prioritizes the program directory tree (depth <= 4) over system `PATH` [`src/utils.cpp:Utils::ResolveComponent`].
*   **Path Defense & DOS Device Sanitization**: Paths are audited against `MAX_PATH` limits (directory >= 240, executable >= 256), trailing dots/spaces, and reserved DOS names (`CON`, `PRN`, `AUX`, `NUL`, `COM1-9`, `LPT1-9`) [`src/utils.cpp:Utils::InspectPathForWindowsBugs`, `src/utils.cpp:Utils::SanitizeFilename`].

### 4. Verified Developer & Agent CLI Contract

Every agent and developer must verify code modifications using verified commands:
*   **Build Release Binary**:
    ```powershell
    cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release
    ```
*   **Execute Automated Unit Tests**:
    ```powershell
    .\build\test_runner.exe
    .\build\test_dep_checker.exe
    ```

--------------------------------------------------------------------------------

## Risks & Mitigations

### 1. Invariant Drift on Source Refactoring
*   **Risk**: As C++ source files evolve, rules and symbol citations in documentation could become outdated.
*   **Mitigation**: SSoT architecture concentrates operational rules strictly in `AGENTS.md` and subsystem specifications in `docs/ARCHITECTURE.md`, while `README.md` and `src/README.md` link canonically to these documents instead of maintaining separate invariant tables. All rules cite stable C++ symbol names.

### 2. Prompt Token Budget Exhaustion
*   **Risk**: Loading comprehensive documentation into every AI agent turn increases cost and exhausts context limits.
*   **Mitigation**: Strict token ceilings are enforced across all tiers (`AGENTS.md` <= 1,200 tokens; `README.md` <= 800 tokens; `docs/DEVELOPMENT_PLAN.md` <= 500 tokens). Detailed architecture is segregated into `docs/ARCHITECTURE.md` (<= 2,000 tokens) and only consulted on demand.

### 3. Multi-Harness Instruction Fragmentation
*   **Risk**: Proliferation of harness-specific config files (`.cursorrules`, `CLAUDE.md`, `.github/copilot-instructions.md`) causes desynchronization.
*   **Mitigation**: Standardize exclusively on `AGENTS.md` as the repository root contract. Modern AI development tools natively read `AGENTS.md`.

--------------------------------------------------------------------------------

## Alternatives Considered

### Alternative A: Monolithic Single-File AGENTS.md (All Specs in One File)
*   **Pros**: Single file to navigate on disk.
*   **Cons**: Imposes an ongoing 4,000-token prompt tax on every single agent invocation, degrading reasoning attention for routine coding tasks and exhausting context limits.
*   **Reason for Rejection**: Rejected: severe prompt token tax. Ingesting large monolithic documentation into every agent turn inflates token consumption and degrades prompt cache efficiency.

### Alternative B: Relying Exclusively on Existing EGM Component README Contracts
*   **Pros**: Avoids creating new documentation files.
*   **Cons**: Component READMEs are structural contracts designed for directory discovery and lack operational agent guardrails, CLI test commands, and prohibited code patterns.
*   **Reason for Rejection**: Rejected: component READMEs serve component boundary definitions and cannot substitute for dedicated agent instructions and operational rules of engagement.

### Alternative C: Total Prohibition of All Visual Diagrams (Pure Narrative Prose)
*   **Pros**: Eliminates diagram rendering and parsing concerns.
*   **Cons**: Describing multi-threaded Win32 message dispatch, worker threads, and subprocess pipe IPC purely in prose requires 3x–5x more tokens and increases semantic ambiguity for LLMs.
*   **Reason for Rejection**: Rejected: compact text-based Mermaid sequence models express asynchronous message lifecycles at measurably higher token density than narrative prose.

--------------------------------------------------------------------------------

## Non-Functional Requirements

### 1. Token Budget & Performance
*   `AGENTS.md` must not exceed 120 lines / 1,200 tokens.
*   `README.md` must not exceed 60 lines / 800 tokens.
*   `src/README.md` must not exceed 120 lines / 1,500 tokens.
*   `docs/ARCHITECTURE.md` must not exceed 180 lines / 2,000 tokens.
*   `docs/DEVELOPMENT_PLAN.md` must not exceed 50 lines / 500 tokens.

### 2. Consistency & Anti-Drift
*   All documented invariants must cite existing, real C++ symbols or macros.
*   Zero duplicate invariant tables across `AGENTS.md`, `README.md`, `src/README.md`, and `docs/ARCHITECTURE.md`.
*   All CLI commands must point to canonical build output locations (`.\build\test_runner.exe`, `.\build\test_dep_checker.exe`).

### 3. Atomic Rollout
*   All documentation files (`AGENTS.md`, `docs/ARCHITECTURE.md`, `docs/DEVELOPMENT_PLAN.md`, `README.md`, `src/README.md`) must be updated in a single coordinated operation to ensure all relative links resolve cleanly.

--------------------------------------------------------------------------------

## Detailed Implementation Plan

### Execution Phases & Checkpoints

```
[Phase 1: Deep Reference Specifications]
   ├── Create docs/ARCHITECTURE.md
   └── Create docs/DEVELOPMENT_PLAN.md
              │
              ▼
[Phase 2: Canonical Root & Component Contracts]
   ├── Create AGENTS.md
   ├── Modify README.md
   └── Modify src/README.md
              │
              ▼
[Phase 3: Rollout Verification & Audits]
   ├── Line & Token Budget Verification
   ├── Markdown Link Integrity Check
   └── Clean Release Build & Unit Test Execution
```

---

### Target Files to Create/Modify

#### 1. `docs/ARCHITECTURE.md` (Create)
*   **Type / Scope**: System Architecture Specification (`<= 180 lines` / `<= 2,000 tokens`)
*   **Structural Template**:
    - `# System Architecture Specification`
    - `## 1. Threading Model & Message Flow` (embed verified Mermaid sequence model; document `MainWndProc`, blocking `ReadFile` in `WorkerThread`, UI marshaling via `PostMessageW`).
    - `## 2. Subprocess Execution & Environment Isolation` (document anonymous pipe redirection, Unicode environment block with `PYTHONIOENCODING=utf-8`, `PYTHONUTF8=1`, `DENO_DIR`, and process tree termination via `taskkill.exe /F /T /PID` outside `m_mutex`).
    - `## 3. QueueItem State Machine` (formalize 5 canonical `ItemStatus` enum states: `Queued`, `Downloading`, `Completed`, `Failed`, `Cancelled`; document that missing disk files transition `Completed` -> `Failed` with display label `statusText = L"Missing"`).
    - `## 4. CardListView Custom Control Architecture` (document double-buffered GDI rendering via `BitBlt`, virtual viewport clipping, hit-testing via `CardListView::ComputeButtonRects`, tracking balloon tooltips, and 64-bit MinGW `TOOLINFOW` struct dual-size fallback).
    - `## 5. External Integration & Concurrency Boundaries` (document unauthenticated GitHub API rate boundary of 60 req/hr/IP via WinHTTP in `DepChecker`, worker concurrency pool clamped to `[1, 8]`).

#### 2. `docs/DEVELOPMENT_PLAN.md` (Create)
*   **Type / Scope**: Ephemeral Forward-Looking Engineering Roadmap (`<= 50 lines` / `<= 500 tokens`)
*   **Structural Template**:
    - `# Active Development Plan`
    - `## Active Priorities`
      - *Phase 1: Subprocess Pipe Hang Protection & Concurrency Watchdogs* (Implement execution timeout and pipe read heartbeat to prevent frozen worker threads from permanently holding concurrency slots).
      - *Phase 2: Diagnostic Command-Line & Environment Tracing* (Log synthetic command lines and isolated environment block settings in debug reports to enable reproducible execution).
      - *Phase 3: Structured Test Reporting & Invariant Assertions* (Future C++ backlog: enhance `tests/test_history_duplicates.cpp` or modular test runner with structured failure reporting and automated constant checks).
    - `## Acceptance Criteria` (Each phase requires passing Release build and green test suite).

#### 3. `AGENTS.md` (Create)
*   **Type / Scope**: Root Agent Instruction Contract (`<= 120 lines` / `<= 1,200 tokens`)
*   **Structural Template**:
    - `# AGENTS.md`
    - `## 1. Project Philosophy & Core Invariants` (native Win32/GDI C++17, ~18.5MB RAM, 0% idle CPU, no registry, zero periodic background disk logging).
    - `## 2. Repository & Subsystem Map` (compact table linking to `src/main.cpp`, `src/dialogs.cpp`, `src/card_list_view.cpp`, `src/queue_manager.cpp`, `src/dep_checker.cpp`, `src/config.cpp`, `src/utils.cpp`, `res/resource.rc`, `docs/ARCHITECTURE.md`).
    - `## 3. Non-Negotiable Coding Rules` (GDI handle cleanup, handle destruction, `taskkill` outside mutex lock, zero polling / `GetMessageW`, component resolution precedence, path sanitization).
    - `## 4. Build & Test Commands` (canonical Release CMake build and test runner execution).
    - `## 5. Feature Extension Workflow` (QueueItem model update -> `QueueManager::WorkerThread` argument pass -> UI control hook -> unit test).

#### 4. `README.md` (Modify)
*   **Type / Scope**: Repository Root Blueprint (`<= 60 lines` / `<= 800 tokens`)
*   **Actionable Modifications**:
    - Prune redundant `## Global Invariants` section and replace with canonical link pointing to `AGENTS.md` and `docs/ARCHITECTURE.md`.
    - In `## Subdirectories & System Boundaries`, update documentation paths to point to `docs/ARCHITECTURE.md` and `docs/DEVELOPMENT_PLAN.md`.
    - Update test command from stale `.\tests\test_runner.exe` to canonical `.\build\test_runner.exe` and `.\build\test_dep_checker.exe`.

#### 5. `src/README.md` (Modify)
*   **Type / Scope**: EGM Component Contract (`<= 120 lines` / `<= 1,500 tokens`)
*   **Actionable Modifications**:
    - Prune the 17-bullet `## Invariants` section (lines 61–78) in favor of deep links to `AGENTS.md` (for operational rules) and `docs/ARCHITECTURE.md` (for subsystem invariants).
    - Update test command at line 94 from stale `.\tests\test_runner.exe` to canonical `.\build\test_runner.exe`.

--------------------------------------------------------------------------------

## Verification Plan

### 1. Line Budget Audit
Run in Windows PowerShell:
```powershell
(Get-Content .\AGENTS.md | Measure-Object -Line).Lines -le 120
(Get-Content .\README.md | Measure-Object -Line).Lines -le 60
(Get-Content .\src\README.md | Measure-Object -Line).Lines -le 120
(Get-Content .\docs\ARCHITECTURE.md | Measure-Object -Line).Lines -le 180
(Get-Content .\docs\DEVELOPMENT_PLAN.md | Measure-Object -Line).Lines -le 50
```

### 2. Relative Markdown Link Integrity Audit
Run in Windows PowerShell to verify all referenced markdown links resolve to valid targets:
```powershell
Get-ChildItem -Include *.md, docs\*.md, src\*.md -Recurse | Select-String -Pattern '\[.*?\]\((?!http)(.*?)\)' | ForEach-Object {
    $targetPath = Join-Path $_.Path "..\$($_.Matches.Groups[1].Value)"
    if (-not (Test-Path $targetPath)) {
        Write-Error "Broken relative link '$($_.Matches.Groups[1].Value)' in $($_.Path)"
    }
}
```

### 3. Build & Automated Test Execution
Run the full clean release build and test suite to confirm all automated test assertions pass:
```powershell
cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
.\build\test_runner.exe
.\build\test_dep_checker.exe
```

--------------------------------------------------------------------------------

*Drafted with EGM*
