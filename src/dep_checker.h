#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <mutex>
#include <atomic>

enum class DepState {
    Checking = 0,
    Latest,     // Green (Latest version in use)
    Outdated,   // Yellow (Older version, update available)
    Missing     // Red (Not installed / not found)
};

struct DepItem {
    std::wstring id;            // L"ytdlp", L"deno", L"ffmpeg"
    std::wstring name;          // L"yt-dlp", L"Deno", L"FFmpeg"
    std::wstring localPath;     // Full path to executable
    std::wstring localVersion;  // Parsed local version string
    std::wstring latestVersion; // Fetched latest version string
    DepState state = DepState::Checking;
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
    std::wstring logOutput;       // Timestamped troubleshooting log for checks and updates
    std::wstring lastLogMessage;  // Last raw log message for deduplication
    int repeatCount = 0;          // Consecutive duplicate message count
    size_t lastLineOffset = 0;    // Offset where the current last line starts

    void AppendLog(const std::wstring& line);
};

class DepChecker {
public:
    struct GitHubReleaseResult {
        bool success = false;
        std::string tagName;
        std::wstring errorMessage;
        DWORD httpStatusCode = 0;
    };

    DepChecker();
    ~DepChecker();

    void Init(HWND hNotifyWnd, UINT notifyMsg, const std::wstring& appDir);
    void StartCheckAsync(bool allowOnline = false, HWND hExtraNotifyWnd = NULL);
    void StartCheckSingleAsync(int ctlId, HWND hNotifyWnd = NULL);

    DepItem GetAvd();
    DepItem GetYtDlp();
    DepItem GetDeno();
    DepItem GetFFmpeg();

    bool RunYtDlpUpdate(std::wstring& outOutput);
    void RunYtDlpUpdateAsync(HWND hCallbackWnd, UINT callbackMsg);

    bool RunDenoUpgrade(std::wstring& outOutput);
    void RunDenoUpgradeAsync(HWND hCallbackWnd, UINT callbackMsg);

    std::wstring GetLastUpdateOutput();

    bool IsChecking() const;
    bool IsUpdating() const;

    static GitHubReleaseResult FetchGitHubLatestRelease(const std::wstring& repo, std::vector<std::wstring>* pLogLines = nullptr);
    static std::string FetchGitHubLatestTag(const std::wstring& repo);
    static std::wstring RunProcessGetOutput(const std::wstring& exePath, const std::wstring& args, DWORD timeoutMs = 3000, bool firstLineOnly = true, int* pExitCode = nullptr, const std::wstring& appDir = L"");

    void CheckOnlineAvd();
    void CheckOnlineYtDlp();
    void CheckOnlineDeno();
    void CheckOnlineFFmpeg();

private:
    void CheckLocalAll();
    void CheckLocalAvd();
    void CheckLocalYtDlp();
    void CheckLocalDeno();
    void CheckLocalFFmpeg();
    void FetchOnlineVersions();

    HWND m_hNotifyWnd = NULL;
    UINT m_notifyMsg = 0;
    std::wstring m_appDir;

    std::mutex m_mutex;
    DepItem m_avd;
    DepItem m_ytDlp;
    DepItem m_deno;
    DepItem m_ffmpeg;
    std::wstring m_lastUpdateOutput;
    std::atomic<bool> m_isChecking{false};
    std::atomic<bool> m_isUpdating{false};
    std::atomic<bool> m_isCheckingAvd{false};
    std::atomic<bool> m_isCheckingYtDlp{false};
    std::atomic<bool> m_isCheckingDeno{false};
    std::atomic<bool> m_isCheckingFFmpeg{false};
};
