#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <functional>
#include "utils.h"

enum class DepState {
    Checking = 0,
    Latest,     // Green (Latest version in use)
    Outdated,   // Yellow (Older version, update available)
    Missing,    // Red (Not installed / not found)
    Updating    // Blue (Downloading / extracting / installing)
};

struct DepItem {
    std::wstring id;            // L"avd", L"ytdlp", L"deno", L"ffmpeg"
    std::wstring name;          // L"AVD", L"yt-dlp", L"Deno", L"FFmpeg"
    std::wstring localPath;     // Full path to executable
    std::wstring localVersion;  // Parsed local version string
    std::wstring latestVersion; // Fetched latest version string
    std::wstring latestAssetName;
    std::wstring latestAssetUrl;
    unsigned long long latestAssetSize = 0;
    DepState state = DepState::Checking;
    int updateProgress = -1;    // -1 = indeterminate, 0..100 = download percent
    std::wstring updatePhase;   // e.g. L"Downloading 42%", L"Extracting..."
    std::wstring badgeText;     // Text shown on button badge
    std::wstring tooltipText;   // Rich multi-line tooltip
    std::wstring description;   // Role / Purpose description
    bool inProgramFolder = false; // Found in current program folder
    bool isSubfolder = false;     // Found inside subfolder of program folder
    bool inSystemPath = false;    // Found in system PATH
    bool hasBoth = false;         // Found in both (program folder wins, system PATH ignored)
    int candidateCount = 0;       // Count of candidates found inside program folder hierarchy
    std::wstring parentDir;       // Containing directory of the chosen binary
    std::wstring locationDesc;    // Formatted location & multi-copy description
    std::wstring lastCheckError;  // Explanatory error message if last online check failed (HTTP 403, 404, DNS, Timeout)
    DWORD lastCheckTime = 0;      // Timestamp (GetTickCount) of last online check attempt
    std::wstring lastUpdateError; // Explanatory error message if update process failed or timed out
    std::wstring lastOpMessage;   // Summary message of last install/update attempt
    std::wstring logOutput;       // Timestamped troubleshooting log for checks and updates
    std::wstring lastLogMessage;  // Last raw log message for deduplication
    int repeatCount = 0;          // Consecutive duplicate message count
    size_t lastLineOffset = 0;    // Offset where the current last line starts

    void AppendLog(const std::wstring& line);
};

class DepChecker {
public:
    struct GitHubAsset {
        std::string name;
        std::string downloadUrl;
        unsigned long long size = 0;
    };

    struct GitHubReleaseResult {
        bool success = false;
        std::string tagName;
        std::vector<GitHubAsset> assets;
        std::wstring errorMessage;
        DWORD httpStatusCode = 0;
    };

    DepChecker();
    ~DepChecker();

    void Init(HWND hNotifyWnd, UINT notifyMsg, const std::wstring& appDir);
    void Stop();

    void StartCheckAsync(bool allowOnline = false, HWND hExtraNotifyWnd = NULL);
    void StartCheckSingleAsync(int ctlId, HWND hNotifyWnd = NULL);

    // Unified install / update pipeline for AVD, yt-dlp, Deno, and FFmpeg
    // Never modifies global system PATH binaries; always installs/updates locally inside appDir.
    bool InstallOrUpdateComponent(int ctlId, std::wstring& outMessage, bool* outRestartRequired = nullptr);
    void InstallOrUpdateComponentAsync(int ctlId, UINT doneMsg = 0);

    // Automatically downloads & installs any missing required components (yt-dlp, deno, ffmpeg) into appDir
    void AutoInstallMissingAsync(UINT doneMsg = 0);

    // Legacy compatibility wrappers forwarding to InstallOrUpdateComponent
    bool RunYtDlpUpdate(std::wstring& outOutput);
    void RunYtDlpUpdateAsync(HWND hCallbackWnd, UINT callbackMsg);
    bool RunDenoUpgrade(std::wstring& outOutput);
    void RunDenoUpgradeAsync(HWND hCallbackWnd, UINT callbackMsg);

    DepItem GetAvd();
    DepItem GetYtDlp();
    DepItem GetDeno();
    DepItem GetFFmpeg();
    DepItem GetByCtlId(int ctlId);

    std::wstring GetLastUpdateOutput();
    std::wstring GetLastOpMessage(int ctlId);
    std::wstring GetActiveInstallSummary();

    bool IsChecking() const;
    bool IsCheckingSingle(int ctlId) const;
    bool IsUpdating() const;
    bool IsUpdatingComponent(int ctlId) const;
    bool IsAutoInstalling() const;

    // Public testable static helpers
    static GitHubReleaseResult FetchGitHubLatestRelease(const std::wstring& repo, std::vector<std::wstring>* pLogLines = nullptr, const std::atomic<bool>* pCancelFlag = nullptr);
    static std::string FetchGitHubLatestTag(const std::wstring& repo);
    static bool SelectReleaseAsset(int ctlId, const GitHubReleaseResult& release, GitHubAsset& outAsset);
    static bool IsTrustedDownloadUrl(const std::wstring& url);
    static std::wstring ResolveLocalInstallPath(const std::wstring& appDir, const Utils::ResolvedComponent& comp, const std::wstring& exeName);
    static bool ExtractZipArchive(const std::wstring& zipPath, const std::wstring& destDir, std::wstring& outError, std::vector<std::wstring>* pLogs = nullptr, const std::atomic<bool>* pCancelFlag = nullptr);
    static bool FindFileRecursive(const std::wstring& dir, const std::wstring& fileName, std::wstring& outPath);
    static bool AtomicReplaceLocalBinary(const std::wstring& stagedExe, const std::wstring& targetPath, const std::wstring& appDir, bool requireX64, bool keepOldBackup, std::wstring& outError);
    static std::wstring RunProcessGetOutput(const std::wstring& exePath, const std::wstring& args, DWORD timeoutMs = 3000, bool firstLineOnly = true, int* pExitCode = nullptr, const std::wstring& appDir = L"", const std::atomic<bool>* pCancelFlag = nullptr);

    void CheckOnlineAvd();
    void CheckOnlineYtDlp();
    void CheckOnlineDeno();
    void CheckOnlineFFmpeg();

private:
    struct WorkerGuard {
        DepChecker* self;
        explicit WorkerGuard(DepChecker* s);
        ~WorkerGuard();
    };

    void CheckLocalAll();
    void CheckLocalAvd();
    void CheckLocalYtDlp();
    void CheckLocalDeno();
    void CheckLocalFFmpeg();
    void FetchOnlineVersions();

    bool DownloadFileSecure(const std::wstring& url,
                            const std::wstring& destPath,
                            unsigned long long expectedSize,
                            const std::function<void(unsigned long long, unsigned long long)>& onProgress,
                            std::wstring& outError,
                            std::vector<std::wstring>* pLogs = nullptr);

    DepItem* GetItemPtrLocked(int ctlId);
    void SetComponentUpdatingState(int ctlId, const std::wstring& phase, int progressPct, const std::wstring& logLine = L"");
    void NotifyUi(WPARAM wp = 2, LPARAM lp = 0);

    HWND m_hNotifyWnd = NULL;
    UINT m_notifyMsg = 0;
    std::wstring m_appDir;

    mutable std::mutex m_mutex;
    DepItem m_avd;
    DepItem m_ytDlp;
    DepItem m_deno;
    DepItem m_ffmpeg;
    std::wstring m_lastUpdateOutput;

    std::atomic<bool> m_shuttingDown{false};
    std::atomic<bool> m_isChecking{false};
    std::atomic<bool> m_isCheckingAvd{false};
    std::atomic<bool> m_isCheckingYtDlp{false};
    std::atomic<bool> m_isCheckingDeno{false};
    std::atomic<bool> m_isCheckingFFmpeg{false};

    std::atomic<bool> m_isUpdatingAvd{false};
    std::atomic<bool> m_isUpdatingYtDlp{false};
    std::atomic<bool> m_isUpdatingDeno{false};
    std::atomic<bool> m_isUpdatingFFmpeg{false};
    std::atomic<bool> m_isAutoInstalling{false};

    std::mutex m_workerMutex;
    std::condition_variable m_workerCv;
    int m_activeWorkers = 0;
};
