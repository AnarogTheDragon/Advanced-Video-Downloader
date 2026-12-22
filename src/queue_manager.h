#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>
#include <chrono>

#include "config.h"

#define WM_AVD_ITEM_UPDATE    (WM_APP + 10)  // wParam = itemId
#define WM_AVD_ITEM_FINISHED  (WM_APP + 11)  // wParam = itemId
#define WM_AVD_QUEUE_STATE    (WM_APP + 12)  // wParam = activeCount, lParam = queuedCount

enum class ItemStatus {
    Queued,
    Downloading,
    Completed,
    Failed,
    Cancelled
};

struct QueueItemSnapshot {
    int id = 0;
    std::wstring url;
    std::wstring customFilename;
    std::wstring displayTitle;
    std::wstring finalFilename;
    std::wstring fullPath;
    std::wstring referer;
    std::wstring formatStr;
    int formatCode = 0;
    std::wstring mediaInfo;      // e.g. "MP4 • 1080p" or "MP3 • 192 kbps"
    std::wstring partLabel;      // Optional multi-video badge (e.g. "1/2", "2/2")
    bool isAudioOnly = false;
    std::wstring saveDirectory;
    std::wstring sizeStr = L"-";
    std::wstring speedEtaStr = L"-";
    float progress = 0.0f;
    ItemStatus status = ItemStatus::Queued;
    std::wstring statusText = L"Queued";
    std::wstring errorReason;
    std::wstring dateAdded;
    std::wstring logOutput;
};

struct QueueItem {
    int id = 0;
    std::wstring url;
    std::wstring customFilename;  // If set, base filename for autoname or custom
    std::wstring displayTitle;   // Resolved title or custom name
    std::wstring finalFilename;  // Actual file on disk with extension
    std::wstring fullPath;       // Absolute path in final saveDirectory
    std::wstring stagedPath;     // Intermediate staged path inside temp\job_<id> while downloading
    std::vector<std::wstring> stagedFiles; // Ordered staged files emitted by yt-dlp for multi-video posts/playlists
    std::wstring referer;        // Optional HTTP referer passed by external integration
    std::string sessionCookiesNetscape; // Validated Netscape cookies (strictly in-memory; used at most once on restricted retry)
    bool hadInvalidOrExpiredCookies = false; // Extension sent cookies but all were malformed/expired
    bool cookieRetryAttempted = false; // Hard 1-shot safety guard: never retry with session cookies more than once
    std::wstring formatStr;      // "Auto", "MP4", "MP3", "Audio"
    int formatCode = 0;          // 0 = Auto, 1 = MP4, 2 = MP3, 3 = Audio
    std::wstring mediaInfo;      // Container + resolution/bitrate badge (e.g. "MP4 • 1080p", "MP3 • 192 kbps")
    std::wstring partLabel;      // Optional multi-video badge (e.g. "1/2", "2/2")
    int playlistIndex = 0;       // Live current item index for multi-video downloads
    int playlistCount = 0;       // Live total item count for multi-video downloads
    bool isAudioOnly = false;
    std::wstring saveDirectory;
    std::wstring sizeStr = L"-";
    std::wstring speedEtaStr = L"-";
    float progress = 0.0f;       // 0 to 100
    ItemStatus status = ItemStatus::Queued;
    std::wstring statusText = L"Queued";
    std::wstring errorReason;    // Short error summary (e.g. "429 Too Many Requests", "Connection lost")
    std::wstring dateAdded;
    std::wstring logOutput;

    HANDLE hProcess = NULL;
    HANDLE hJob = NULL;
    DWORD processId = 0;
    std::atomic<bool> isCancelled{false};
};

class QueueManager {
public:
    QueueManager();
    ~QueueManager();

    void Init(HWND notifyHwnd, const std::wstring& appDir);
    void Shutdown();
    void SetMaxConcurrent(int maxConcurrent);
    int GetMaxConcurrent() const;

    // Queue manipulation
    int AddItem(const std::wstring& url, const std::wstring& customFilename, int formatCode, const std::wstring& saveDir, const std::wstring& referer = L"", const std::string& sessionCookiesNetscape = "", bool hadInvalidOrExpiredCookies = false);
    void CancelItem(int itemId);
    bool RetryItem(int itemId);
    bool DeleteItem(int itemId, bool deleteFileFromDisk);
    bool RenameItem(int itemId, const std::wstring& newName, std::wstring* outErrorReason = nullptr);
    bool MarkItemMissing(int itemId);
    bool UpdateCompletedItemAfterRename(int itemId, const std::wstring& newFullPath, const std::wstring& newFinalName, const std::wstring& newDisplayTitle, const std::wstring& newDateAdded);
    void ClearCompleted();

    // Moves a staged file to saveDir without ever overwriting existing files (renaming with " (1)", " (2)", ... on conflict)
    bool MoveFileWithoutOverwrite(const std::wstring& sourcePath, const std::wstring& saveDir, const std::wstring& preferredFilename, int itemId, std::wstring& outFinalPath, std::wstring& outFinalName, DWORD* outSysError = nullptr);

    // Query (thread-safe snapshots preferred for UI; shared_ptr APIs preserved for tests)
    bool GetItemSnapshot(int itemId, QueueItemSnapshot& outSnap);
    std::vector<QueueItemSnapshot> GetAllItemSnapshots();
    std::shared_ptr<QueueItem> GetItemById(int itemId);
    std::shared_ptr<QueueItem> FindExistingItemByUrl(const std::wstring& url);
    std::shared_ptr<QueueItem> FindCompletedItemByUrl(const std::wstring& url);
    bool IsUrlActiveOrQueued(const std::wstring& url);
    std::vector<std::shared_ptr<QueueItem>> GetAllItems();
    void GetCounts(int& outActive, int& outQueued, int& outCompleted);
    void ValidateExistingFiles();

    // Initial history
    void LoadInitialHistory(const std::vector<HistoryItem>& histList);

    // Dispatcher, Pause & Component Readiness Controller
    void ProcessQueue();
    void SetPaused(bool paused);
    bool IsPaused() const;
    void SetComponentsReady(bool ready);
    bool AreComponentsReady() const;
    int GetActiveCount();

    // Anti-bot protection for cookie-authenticated downloads (strict 1-at-a-time + cooldown)
    void SetCookieCooldownMs(int cooldownMs);
    int GetCookieCooldownMs() const;
    bool IsCookieDownloadActive() const;
    bool AcquireCookieSessionSlot(const std::shared_ptr<QueueItem>& item);
    void ReleaseCookieSessionSlot();

    // Media metadata & multi-video helpers (unit-testable)
    static std::wstring FormatMediaInfoBadge(const std::wstring& ext, int width, int height, const std::wstring& resolutionHint, double audioBitrateKbps, bool isAudioOnly);
    static bool ParseYtDlpMetaLine(const std::wstring& payload, int formatCode, std::wstring& outMediaInfo, bool& outIsAudioOnly);
    static bool ProbeFileMediaInfo(const std::wstring& filePath, int formatCode, const std::wstring& appDir, std::wstring& outMediaInfo, bool& outIsAudioOnly);
    static std::wstring StripStagingAutonumberPrefix(const std::wstring& filename);
    static std::vector<std::wstring> BuildMultiFilePreferredNames(const std::vector<std::wstring>& stagedFilenames, const std::wstring& safeCustomBase, int formatCode);
    static std::wstring FormatYtDlpErrorReason(const std::wstring& errorLine);
    static bool IsAuthOrRestrictionFailure(const std::wstring& logOutput, const std::wstring& errorReason);

    // Finalizes 1 or more staged files for a completed job, moving them collision-free and splitting extra videos into adjacent cards
    bool FinalizeJobFiles(int itemId, const std::vector<std::wstring>& stagedPaths, const std::wstring& safeCustomBase, const std::wstring& saveDir, const std::wstring& appDir, int* outExtraCardsCreated = nullptr, DWORD* outSysError = nullptr);

private:
    struct YtDlpAttemptResult {
        bool pipeError = false;
        bool launchError = false;
        bool cancelled = false;
        DWORD exitCode = 1;
        std::wstring stagedCandidate;
        std::vector<std::wstring> recordedStagedFiles;
        std::wstring errorReason;
        std::wstring logOutput;
    };

    static QueueItemSnapshot MakeSnapshotLocked(const QueueItem& item);
    static void TerminateProcessTreeExternal(DWORD pid, HANDLE hDupProcess, HANDLE hDupJob);
    YtDlpAttemptResult RunYtDlpAttempt(const std::shared_ptr<QueueItem>& item, const std::wstring& cmdLine, const std::vector<wchar_t>& envBlock, const std::wstring& appDir);
    void WorkerThread(std::shared_ptr<QueueItem> item);
    void ParseWorkerLine(const std::wstring& line, std::shared_ptr<QueueItem> item);
    void CleanOrphanedTempFiles();
    void CleanJobTempDir(const std::wstring& jobDir);
    bool IsPathOwnedOrReservedLocked(const std::wstring& candidatePath, int excludeItemId) const;

    HWND m_notifyHwnd = NULL;
    std::wstring m_appDir;
    int m_maxConcurrent = 1;
    int m_nextId = 0;
    bool m_isPaused = false;
    bool m_componentsReady = true;
    std::atomic<bool> m_shuttingDown{false};

    mutable std::mutex m_mutex;
    std::condition_variable m_workerCv;
    std::condition_variable m_cookieCv;
    int m_activeWorkers = 0;
    bool m_cookieDownloadActive = false;
    int m_cookieCooldownMs = 5000; // 5-second anti-bot cooldown between cookie-authenticated downloads
    std::chrono::steady_clock::time_point m_nextCookieAllowedTime = std::chrono::steady_clock::time_point::min();
    std::vector<std::shared_ptr<QueueItem>> m_items;
    std::vector<std::wstring> m_reservedDestPaths;
};
