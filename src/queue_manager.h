#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <thread>
#include <atomic>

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

struct QueueItem {
    int id = 0;
    std::wstring url;
    std::wstring customFilename;  // If set, base filename for autoname or custom
    std::wstring displayTitle;   // Resolved title or custom name
    std::wstring finalFilename;  // Actual file on disk with extension
    std::wstring fullPath;       // Absolute path in final saveDirectory
    std::wstring stagedPath;     // Intermediate staged path inside temp\job_<id> while downloading
    std::wstring referer;        // Optional HTTP referer passed by external integration
    std::wstring formatStr;      // "Auto", "MP4", "MP3", "Audio"
    int formatCode = 0;          // 0 = Auto, 1 = MP4, 2 = MP3, 3 = Audio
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
    DWORD processId = 0;
    std::atomic<bool> isCancelled{false};
};

class QueueManager {
public:
    QueueManager();
    ~QueueManager();

    void Init(HWND notifyHwnd, const std::wstring& appDir);
    void SetMaxConcurrent(int maxConcurrent);
    int GetMaxConcurrent() const { return m_maxConcurrent; }

    // Queue manipulation
    int AddItem(const std::wstring& url, const std::wstring& customFilename, int formatCode, const std::wstring& saveDir, const std::wstring& referer = L"");
    void CancelItem(int itemId);
    bool RetryItem(int itemId);
    bool DeleteItem(int itemId, bool deleteFileFromDisk);
    bool RenameItem(int itemId, const std::wstring& newName, std::wstring* outErrorReason = nullptr);
    void ClearCompleted();

    // Moves a staged file to saveDir without ever overwriting existing files (renaming with " (1)", " (2)", ... on conflict)
    bool MoveFileWithoutOverwrite(const std::wstring& sourcePath, const std::wstring& saveDir, const std::wstring& preferredFilename, int itemId, std::wstring& outFinalPath, std::wstring& outFinalName, DWORD* outSysError = nullptr);

    // Query
    std::shared_ptr<QueueItem> GetItemById(int itemId);
    std::shared_ptr<QueueItem> FindExistingItemByUrl(const std::wstring& url);
    std::shared_ptr<QueueItem> FindCompletedItemByUrl(const std::wstring& url);
    bool IsUrlActiveOrQueued(const std::wstring& url);
    std::vector<std::shared_ptr<QueueItem>> GetAllItems();
    void GetCounts(int& outActive, int& outQueued, int& outCompleted);
    void ValidateExistingFiles();

    // Initial history
    void LoadInitialHistory(const std::vector<HistoryItem>& histList);

    // Dispatcher & Pause Controller
    void ProcessQueue();
    void SetPaused(bool paused);
    bool IsPaused() const;
    int GetActiveCount();

private:
    void WorkerThread(std::shared_ptr<QueueItem> item);
    void ParseWorkerLine(const std::wstring& line, std::shared_ptr<QueueItem> item);
    void CleanOrphanedTempFiles();
    void CleanJobTempDir(const std::wstring& jobDir);
    bool IsPathOwnedOrReservedLocked(const std::wstring& candidatePath, int excludeItemId) const;

    HWND m_notifyHwnd = NULL;
    std::wstring m_appDir;
    int m_maxConcurrent = 2;
    int m_nextId = 0;
    bool m_isPaused = false;

    mutable std::mutex m_mutex;
    std::vector<std::shared_ptr<QueueItem>> m_items;
    std::vector<std::wstring> m_reservedDestPaths;
};
