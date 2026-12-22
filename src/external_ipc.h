#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <thread>
#include <cstdint>

#define AVD_IPC_HTTP_PORT     45890
#define AVD_COPYDATA_MAGIC    0x41564431UL  // "AVD1"
#define WM_AVD_EXTERNAL_ADD   (WM_APP + 20)

class QueueManager;

struct ExternalDownloadRequest {
    std::wstring url;
    std::wstring title;
    std::wstring referer;
    int formatCode = -1; // -1 = keep AVD's selected UI format, 0=Auto, 1=MP4, 2=MP3, 3=Audio
    std::string cookiesNetscape;       // Validated Netscape cookies.txt payload (strictly in-memory, HTTP bridge only)
    bool hadInvalidOrExpiredCookies = false; // True if caller supplied cookies but all were malformed/expired
};

struct ExternalQueueResult {
    int queuedCount = 0;
    int duplicateCount = 0;
    int invalidCount = 0;
    bool paused = false;
    bool missingPrereqs = false;
    std::wstring errorMessage;
};

struct ExternalDispatchTask {
    std::vector<ExternalDownloadRequest> requests;
    ExternalQueueResult result;
    std::mutex mutex;
    std::condition_variable cv;
    bool completed = false;
};

namespace ExternalIPC {

    // Decodes UTF-8 URL percent-encoding (%XX, optionally '+' as space) into wide string
    std::wstring PercentDecodeUtf8(const std::wstring& input, bool plusAsSpace = true);
    std::wstring PercentDecodeUtf8Bytes(const std::string& input, bool plusAsSpace = true);

    // Maps format strings ("auto", "mp4", "mp3", "audio", "0".."3") to format codes (-1 if invalid/unspecified)
    int ParseFormatCode(const std::wstring& fmtStr);

    // Parses an avd:// URI (e.g. avd://download?url=...&title=...&format=mp4&referer=...)
    bool ParseAvdUri(const std::wstring& rawUri, ExternalDownloadRequest& outReq);

    // Parses raw argv tokens (skipping argv[0]) from Win32 CLI / protocol invocation
    bool ParseExternalArgs(const std::vector<std::wstring>& args, std::vector<ExternalDownloadRequest>& outRequests, bool& outUnregister);

    // Parses UTF-8 JSON body: {"url":"...", ...} or {"urls":[...]} or {"items":[...]}
    bool ParseDownloadJson(const std::string& jsonBody, std::vector<ExternalDownloadRequest>& outRequests);

    // Serializes requests to UTF-8 JSON for WM_COPYDATA single-instance forwarding
    std::string SerializeRequestsJson(const std::vector<ExternalDownloadRequest>& requests);

    // Registers/Unregisters "avd://" custom URL protocol in per-user HKCU\Software\Classes\avd (no Admin needed)
    bool RegisterAvdProtocolInHKCU(const std::wstring& exePath);
    bool UnregisterAvdProtocolInHKCU();

    // Validates HTTP Origin header for 127.0.0.1 loopback IPC:
    // matches Chrome (^chrome-extension://[a-p]{32}$) or Firefox (^moz-extension://UUID$) case-insensitively.
    bool IsAllowedHttpOrigin(const std::string& originHeader);

    // Validates and normalizes Netscape cookies.txt text, filtering out malformed lines and expired cookies.
    // Returns normalized "# Netscape HTTP Cookie File\n..." string (empty if zero valid cookies remain).
    std::string NormalizeNetscapeCookies(const std::string& rawNetscape, int* outValidCount = nullptr, int* outExpiredCount = nullptr, int64_t nowEpoch = 0);

} // namespace ExternalIPC

class ExternalHttpServer {
public:
    ExternalHttpServer();
    ~ExternalHttpServer();

    bool Start(HWND hMainWnd, QueueManager* pQueueMgr, unsigned short port = AVD_IPC_HTTP_PORT);
    void Stop();
    bool IsRunning() const { return m_running.load(); }
    unsigned short GetPort() const { return m_port; }

    // Called on UI thread when handling WM_AVD_EXTERNAL_ADD (wParam = taskId)
    std::shared_ptr<ExternalDispatchTask> TakePendingTask(uint64_t taskId);

private:
    void ServerLoop();
    void HandleClient(uintptr_t clientSocket);
    std::shared_ptr<ExternalDispatchTask> DispatchToUiAndWait(std::vector<ExternalDownloadRequest> requests, DWORD waitMs = 2500);

    HWND m_hMainWnd = NULL;
    QueueManager* m_pQueueMgr = nullptr;
    unsigned short m_port = AVD_IPC_HTTP_PORT;
    uintptr_t m_listenSocket = ~(uintptr_t)0; // INVALID_SOCKET
    bool m_wsaInitialized = false;
    std::atomic<bool> m_running{false};
    std::thread m_acceptThread;

    std::mutex m_tasksMutex;
    uint64_t m_nextTaskId = 1;
    std::vector<std::pair<uint64_t, std::shared_ptr<ExternalDispatchTask>>> m_pendingTasks;
};
