#define UNICODE
#define _UNICODE

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <memory>

#include "utils.h"
#include "config.h"
#include "queue_manager.h"
#include "card_list_view.h"
#include "dep_checker.h"
#include "dialogs.h"
#include "external_ipc.h"
#include "../res/resource.h"

// Control IDs
#define IDC_EDIT_URL            1001
#define IDC_BTN_PASTE           1002
#define IDC_BTN_ADD_QUEUE       1003
#define IDC_CHK_ACCEPT_CTRLV    1004

#define IDC_COMBO_FORMAT        1005
#define IDC_CHK_AUTONAME        1006
#define IDC_EDIT_AUTONAME       1007
#define IDC_EDIT_FOLDER         1008
#define IDC_BTN_BROWSE          1009
#define IDC_COMBO_CONCURRENT    1010
#define IDC_BTN_IMPORT_TXT      1011
#define IDC_CHK_DEFAULT_FOLDER  1012
#define IDC_CHK_AUTO_UPDATES    1013
#define IDC_BTN_PAUSE_QUEUE     1014

#define IDC_LIST_QUEUE          1020

// Action Toolbar IDs
#define IDC_BTN_PLAY            1030
#define IDC_BTN_CANCEL          1031
#define IDC_BTN_RENAME          1032
#define IDC_BTN_INFO            1033
#define IDC_BTN_OPEN_DIR        1034
#define IDC_BTN_DELETE          1035
#define IDC_BTN_CLEAR_DONE      1036
#define IDC_STATIC_SUMMARY      1037
#define IDC_BTN_RETRY           1038

// Component & Update IDs and messages are defined in res/resource.h

// Context Menu IDs
#define IDM_CTX_PLAY            2001
#define IDM_CTX_CANCEL          2002
#define IDM_CTX_RENAME          2003
#define IDM_CTX_INFO            2004
#define IDM_CTX_OPEN_DIR        2005
#define IDM_CTX_COPY_URL        2006
#define IDM_CTX_DELETE          2007
#define IDM_CTX_RETRY           2008
#define IDM_CTX_REMOVE          2009

// Global State
static HINSTANCE g_hInstance = NULL;
static HWND g_hMainWnd = NULL;
static HFONT g_hFontNormal = NULL;
static HFONT g_hFontBold = NULL;
static HFONT g_hFontMonospace = NULL;

static ConfigManager g_configMgr;
static QueueManager g_queueMgr;
static CardListView g_cardListView;
static DepChecker g_depChecker;
static ExternalHttpServer g_httpServer;
static HANDLE g_hInstanceMutex = NULL;
static bool g_pendingSelfRestart = false;

// Control Handles
static HWND g_hTooltip = NULL;
static HWND g_hBtnDepAvd = NULL;
static HWND g_hBtnDepYtDlp = NULL;
static HWND g_hBtnDepDeno = NULL;
static HWND g_hBtnDepFFmpeg = NULL;

static HWND g_hStaticUrl = NULL;
static HWND g_hEditUrl = NULL;
static HWND g_hBtnPaste = NULL;
static HWND g_hBtnImportTxt = NULL;
static HWND g_hBtnAddQueue = NULL;
static HWND g_hChkAcceptCtrlV = NULL;

static HWND g_hStaticFormat = NULL;
static HWND g_hComboFormat = NULL;
static HWND g_hChkAutoname = NULL;
static HWND g_hEditAutoname = NULL;
static HWND g_hStaticFolder = NULL;
static HWND g_hChkDefaultFolder = NULL;
static HWND g_hEditFolder = NULL;
static HWND g_hBtnBrowse = NULL;
static HWND g_hStaticConcurrent = NULL;
static HWND g_hComboConcurrent = NULL;

static HWND g_hBtnClearDone = NULL;
static HWND g_hBtnPauseQueue = NULL;
static HWND g_hBtnCheckUpdates = NULL;
static HWND g_hChkAutoUpdates = NULL;
static HWND g_hStaticSummary = NULL;

// Forward Declarations
void CreateControls(HWND hWnd);
void PerformSelfUpdateRestart();
void HandleCtrlVPressed();
void AddUrlsFromInput();
ExternalQueueResult EnqueueDownloadRequests(const std::vector<ExternalDownloadRequest>& requests, bool interactiveWarnings);
void UpdateSummaryBar();
void SyncHistoryFile();

// Action Handlers
void OnPlayItem(int itemId);
void OnCancelItem(int itemId);
void OnRetryItem(int itemId);
void OnRenameItem(int itemId);
void OnInfoItem(int itemId);
void OnOpenFolder(int itemId);
void OnRemoveItem(int itemId);
void OnDeleteItem(int itemId);
void OnClearDone();
void ShowComponentStatusDialog(int ctlId);

// Tooltip Helpers
static void AddControlTooltip(HWND hTooltip, HWND hCtrl, const wchar_t* text) {
    if (!hTooltip || !hCtrl) return;
    TOOLINFOW ti = { 0 };
    ti.cbSize = sizeof(TOOLINFOW);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = GetParent(hCtrl);
    ti.uId = (UINT_PTR)hCtrl;
    ti.lpszText = (LPWSTR)text;
    if (!SendMessageW(hTooltip, TTM_ADDTOOL, 0, (LPARAM)&ti)) {
        ti.cbSize = TTTOOLINFOW_V1_SIZE;
        SendMessageW(hTooltip, TTM_ADDTOOL, 0, (LPARAM)&ti);
    }
}

static void UpdateControlTooltip(HWND hTooltip, HWND hCtrl, const wchar_t* text) {
    if (!hTooltip || !hCtrl) return;
    TOOLINFOW ti = { 0 };
    ti.cbSize = sizeof(TOOLINFOW);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = GetParent(hCtrl);
    ti.uId = (UINT_PTR)hCtrl;
    ti.lpszText = (LPWSTR)text;
    SendMessageW(hTooltip, TTM_UPDATETIPTEXT, 0, (LPARAM)&ti);
    ti.cbSize = TTTOOLINFOW_V1_SIZE;
    SendMessageW(hTooltip, TTM_UPDATETIPTEXT, 0, (LPARAM)&ti);
}

// Subclass for URL Edit box (Enter key = Add)
LRESULT CALLBACK EditUrlSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
void CheckWindowsPathBugs();

static void CleanupOldUpdatedExecutable(DWORD waitOldPid) {
    if (waitOldPid != 0 && waitOldPid != GetCurrentProcessId()) {
        HANDLE hOld = OpenProcess(SYNCHRONIZE, FALSE, waitOldPid);
        if (hOld) {
            WaitForSingleObject(hOld, 5000);
            CloseHandle(hOld);
        }
    }
    std::wstring currentExe = Utils::GetCurrentExePath();
    if (currentExe.empty()) return;
    std::wstring oldExe = currentExe + L".old";
    if (!Utils::FileExists(oldExe)) return;

    for (int attempt = 0; attempt < 15; ++attempt) {
        SetFileAttributesW(oldExe.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (DeleteFileW(oldExe.c_str()) || !Utils::FileExists(oldExe)) {
            break;
        }
        Sleep(100);
    }
}

static void GentleNotifyTaskbar(HWND hWnd) {
    if (!hWnd) return;
    FLASHWINFO fwi = { sizeof(FLASHWINFO) };
    fwi.hwnd = hWnd;
    fwi.dwFlags = FLASHW_TRAY;
    fwi.uCount = 2;
    fwi.dwTimeout = 0;
    FlashWindowEx(&fwi);
}

// WinMain
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    g_hInstance = hInstance;

    const wchar_t CLASS_NAME[] = L"AVD_MainWindowClass";

    // Parse command line arguments (supports avd:// protocol URIs, --url, --cleanup-old-exe, and direct links)
    std::vector<ExternalDownloadRequest> startupRequests;
    bool unregisterProtocol = false;
    DWORD cleanupOldPid = 0;
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            std::vector<std::wstring> rawArgs;
            for (int i = 1; i < argc; ++i) {
                rawArgs.emplace_back(argv[i]);
                if (_wcsicmp(argv[i], L"--cleanup-old-exe") == 0 && i + 1 < argc) {
                    try {
                        cleanupOldPid = (DWORD)std::stoul(argv[i + 1]);
                    } catch (...) {
                        cleanupOldPid = 0;
                    }
                }
            }
            LocalFree(argv);
            ExternalIPC::ParseExternalArgs(rawArgs, startupRequests, unregisterProtocol);
        }
    }

    // Clean up backup AVD.exe.old left by an atomic self-update before proceeding
    CleanupOldUpdatedExecutable(cleanupOldPid);

    if (unregisterProtocol) {
        ExternalIPC::UnregisterAvdProtocolInHKCU();
        if (startupRequests.empty()) {
            return 0;
        }
    }

    // Single-instance check: forward incoming external links to existing AVD window instead of spawning duplicates
    g_hInstanceMutex = CreateMutexW(NULL, FALSE, L"Local\\AVD_SingleInstance_Mutex");
    if (g_hInstanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hExistingWnd = NULL;
        for (int attempt = 0; attempt < 20; ++attempt) {
            hExistingWnd = FindWindowW(CLASS_NAME, NULL);
            if (hExistingWnd) break;
            Sleep(100);
        }
        if (hExistingWnd) {
            if (!startupRequests.empty()) {
                std::string jsonPayload = ExternalIPC::SerializeRequestsJson(startupRequests);
                COPYDATASTRUCT cds = { 0 };
                cds.dwData = AVD_COPYDATA_MAGIC;
                cds.cbData = (DWORD)jsonPayload.size();
                cds.lpData = (PVOID)jsonPayload.data();
                SendMessageTimeoutW(hExistingWnd, WM_COPYDATA, (WPARAM)NULL, (LPARAM)&cds, SMTO_ABORTIFHUNG, 3000, NULL);
            } else {
                if (IsIconic(hExistingWnd)) {
                    ShowWindow(hExistingWnd, SW_RESTORE);
                }
                SetForegroundWindow(hExistingWnd);
            }
        }
        CloseHandle(g_hInstanceMutex);
        g_hInstanceMutex = NULL;
        return 0;
    }

    // Register per-user avd:// URL protocol automatically in HKCU so Chrome/Windows launch links work immediately
    {
        std::wstring exePath = Utils::GetCurrentExePath();
        if (!exePath.empty()) {
            ExternalIPC::RegisterAvdProtocolInHKCU(exePath);
        }
    }

    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icex);

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    WNDCLASSEXW wc = { 0 };
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = [](HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        extern LRESULT CALLBACK MainWndProc(HWND, UINT, WPARAM, LPARAM);
        return MainWndProc(hWnd, msg, wParam, lParam);
    };
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_APP_ICON));
    wc.hIconSm = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_APP_ICON));

    RegisterClassExW(&wc);
    CardListView::RegisterCardClass(hInstance);

    g_configMgr.LoadConfig();

    RECT rcMain = { 0, 0, 1040, 740 };
    AdjustWindowRectEx(&rcMain, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
    int w = rcMain.right - rcMain.left;
    int h = rcMain.bottom - rcMain.top;
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

    g_hMainWnd = CreateWindowExW(
        0,
        CLASS_NAME,
        L"AVD - Advanced Video Downloader v" AVD_VERSION_WSTR,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        x, y, w, h,
        NULL,
        NULL,
        hInstance,
        NULL
    );

    if (!g_hMainWnd) {
        CoUninitialize();
        return 0;
    }

    ShowWindow(g_hMainWnd, nCmdShow);
    UpdateWindow(g_hMainWnd);

    // Initialize Queue Manager
    g_queueMgr.Init(g_hMainWnd, g_configMgr.GetAppDir());
    g_queueMgr.SetMaxConcurrent(g_configMgr.GetConfig().maxConcurrent);
    g_queueMgr.SetPaused(g_configMgr.GetConfig().queuePaused);

    // Load initial history into queue manager
    auto hist = g_configMgr.LoadHistory();
    g_queueMgr.LoadInitialHistory(hist);

    g_cardListView.Refresh();

    // Check for Windows Path & Naming Bugs (MAX_PATH, reserved DOS names, trailing dots/spaces)
    CheckWindowsPathBugs();

    // Initialize dependency & AVD release checker (AVD, yt-dlp, deno, ffmpeg)
    g_depChecker.Init(g_hMainWnd, WM_AVD_DEP_UPDATE, g_configMgr.GetAppDir());

    // First-run / missing components: NEVER scream with a scary error dialog!
    // Automatically download & install any missing tools into AVD's own folder (never modifying system PATH).
    std::wstring missingOnStart;
    bool allDepsReady = Utils::CheckPrerequisites(g_configMgr.GetAppDir(), missingOnStart);
    g_queueMgr.SetComponentsReady(allDepsReady);

    if (!allDepsReady) {
        g_depChecker.AutoInstallMissingAsync(WM_AVD_AUTO_INSTALL_DONE);
    } else {
        // Only connect online if autoCheckUpdates is explicitly enabled (disabled by default for anti-MITM security)
        if (g_configMgr.GetConfig().autoCheckUpdates && g_hBtnCheckUpdates) {
            EnableWindow(g_hBtnCheckUpdates, FALSE);
            SetWindowTextW(g_hBtnCheckUpdates, L"Checking...");
        }
        g_depChecker.StartCheckAsync(g_configMgr.GetConfig().autoCheckUpdates);
    }
    UpdateSummaryBar();

    // Start local loopback HTTP bridge (127.0.0.1:45890) for zero-popup browser extension & external tool integration
    g_httpServer.Start(g_hMainWnd, &g_queueMgr, AVD_IPC_HTTP_PORT);

    // Enqueue any URLs passed on startup CLI / avd:// protocol launch
    if (!startupRequests.empty()) {
        auto startupRes = EnqueueDownloadRequests(startupRequests, false);
        if (startupRes.queuedCount > 0) {
            GentleNotifyTaskbar(g_hMainWnd);
        }
    }

    HACCEL hAccel = LoadAccelerators(hInstance, MAKEINTRESOURCE(IDR_ACCELERATOR1));

    MSG msg;
    BOOL bRet;
    while ((bRet = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        HWND hFocus = GetFocus();
        bool isEditBox = false;
        if (hFocus) {
            wchar_t clsName[32] = { 0 };
            GetClassNameW(hFocus, clsName, 32);
            if (_wcsicmp(clsName, L"Edit") == 0) {
                isEditBox = true;
            }
        }

        // If an Edit control has keyboard focus, bypass the accelerator so Ctrl+V performs standard paste into the edit box
        if (isEditBox && msg.message == WM_KEYDOWN && msg.wParam == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            continue;
        }

        if (!TranslateAcceleratorW(g_hMainWnd, hAccel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    g_httpServer.Stop();
    g_depChecker.Stop();
    g_queueMgr.Shutdown();
    CoUninitialize();
    if (g_hInstanceMutex) {
        CloseHandle(g_hInstanceMutex);
        g_hInstanceMutex = NULL;
    }
    return (bRet == 0) ? (int)msg.wParam : 0;
}

void PerformSelfUpdateRestart() {
    if (Dialogs::g_hActiveDepDlg && IsWindow(Dialogs::g_hActiveDepDlg)) {
        DestroyWindow(Dialogs::g_hActiveDepDlg);
    }

    g_configMgr.SaveConfig();
    SyncHistoryFile();

    // Release port 45890, single-instance mutex, and background workers BEFORE starting the new AVD.exe
    g_httpServer.Stop();
    g_depChecker.Stop();
    g_queueMgr.Shutdown();
    if (g_hInstanceMutex) {
        CloseHandle(g_hInstanceMutex);
        g_hInstanceMutex = NULL;
    }

    std::wstring exePath = Utils::GetCurrentExePath();
    std::wstring cmd = L"\"" + exePath + L"\" --cleanup-old-exe " + std::to_wstring(GetCurrentProcessId());
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };
    if (CreateProcessW(exePath.c_str(), cmdBuf.data(), NULL, NULL, FALSE, 0, NULL, g_configMgr.GetAppDir().c_str(), &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        g_pendingSelfRestart = true;
        if (g_hMainWnd && IsWindow(g_hMainWnd)) {
            DestroyWindow(g_hMainWnd);
        }
    } else {
        DWORD err = GetLastError();
        // Restore mutex and HTTP server if relaunch failed
        g_hInstanceMutex = CreateMutexW(NULL, FALSE, L"Local\\AVD_SingleInstance_Mutex");
        g_httpServer.Start(g_hMainWnd, &g_queueMgr, AVD_IPC_HTTP_PORT);
        std::wstring msg = L"AVD was updated on disk, but could not relaunch automatically (error " + std::to_wstring(err) + L").\nPlease close and reopen AVD manually.";
        MessageBoxW(g_hMainWnd, msg.c_str(), L"AVD - Restart Required", MB_ICONWARNING);
    }
}

void CheckWindowsPathBugs() {
    Utils::AppEnvironmentHealth health = Utils::ValidateAppEnvironment(g_configMgr.GetConfig().downloadFolder);
    if (health.HasErrors()) {
        std::wstring msg = health.FormatCombinedReport();
        MessageBoxW(g_hMainWnd, msg.c_str(), L"AVD - Path & Naming Error Detected", MB_ICONERROR | MB_OK);
    } else if (health.HasWarnings()) {
        std::wstring msg = health.FormatCombinedReport();
        MessageBoxW(g_hMainWnd, msg.c_str(), L"AVD - Path & Naming Notice", MB_ICONWARNING | MB_OK);
    }
}

void CreateControls(HWND hWnd) {
    g_hFontNormal = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    g_hFontBold = CreateFontW(-13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    g_hFontMonospace = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    // ==========================================
    // TOOLTIPS MANAGER
    // ==========================================
    g_hTooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASS, NULL,
                                 WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP | TTS_BALLOON,
                                 CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                 hWnd, NULL, g_hInstance, NULL);
    if (g_hTooltip) {
        SetWindowPos(g_hTooltip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SendMessageW(g_hTooltip, TTM_SETMAXTIPWIDTH, 0, 440);
        SendMessageW(g_hTooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 250);
        SendMessageW(g_hTooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
        SendMessageW(g_hTooltip, TTM_SETDELAYTIME, TTDT_RESHOW, 100);
        SendMessageW(g_hTooltip, TTM_SETTITLEW, TTI_INFO, (LPARAM)L"AVD Hint & Advice");
    }

    // ==========================================
    // ROW 1: Target URL Input
    // ==========================================
    g_hStaticUrl = CreateWindowExW(0, L"STATIC", L"Enter URL, paste links, or import from .txt file:",
                                  WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                  16, 12, 600, 18, hWnd, NULL, g_hInstance, NULL);
    SendMessageW(g_hStaticUrl, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    g_hEditUrl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 16, 32, 660, 26, hWnd, (HMENU)IDC_EDIT_URL, g_hInstance, NULL);
    SendMessageW(g_hEditUrl, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    SetWindowSubclass(g_hEditUrl, EditUrlSubclassProc, 1, 0);

    AddControlTooltip(g_hTooltip, g_hEditUrl,
        L"Download Link / Stream URL / File Path\n"
        L"Enter or paste video/audio links here.\n\n"
        L"Examples:\n"
        L"• YouTube: https://www.youtube.com/watch?v=...\n"
        L"• Twitter/X: https://x.com/user/status/...\n"
        L"• HLS stream: https://.../playlist.m3u8\n"
        L"• Batch List: Drag & drop a .txt file here or paste its path to queue all links automatically.");

    g_hBtnPaste = CreateWindowExW(0, L"BUTTON", L"Paste",
                                  WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  684, 31, 64, 28, hWnd, (HMENU)IDC_BTN_PASTE, g_hInstance, NULL);
    SendMessageW(g_hBtnPaste, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    AddControlTooltip(g_hTooltip, g_hBtnPaste,
        L"Paste URL from Clipboard\n"
        L"Pastes links from your Windows clipboard into the URL input box.\n\n"
        L"Advice: Enable 'Auto-queue on Ctrl+V' below to automatically add copied links the moment you copy them!");

    g_hBtnImportTxt = CreateWindowExW(0, L"BUTTON", L"Import .txt...",
                                      WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                      754, 31, 106, 28, hWnd, (HMENU)IDC_BTN_IMPORT_TXT, g_hInstance, NULL);
    SendMessageW(g_hBtnImportTxt, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    AddControlTooltip(g_hTooltip, g_hBtnImportTxt,
        L"Import .txt File...\n"
        L"Opens a file picker to select a text (.txt) file containing multiple video/audio URLs (one URL per line).\n\n"
        L"Advice: Great for mass-downloading playlist links or large collections saved in a text file.");

    g_hBtnAddQueue = CreateWindowExW(0, L"BUTTON", L"+ Add to Queue",
                                     WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                     866, 31, 158, 28, hWnd, (HMENU)IDC_BTN_ADD_QUEUE, g_hInstance, NULL);
    SendMessageW(g_hBtnAddQueue, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);

    AddControlTooltip(g_hTooltip, g_hBtnAddQueue,
        L"+ Add to Queue\n"
        L"Validates the entered URL(s) and queues them for download.\n\n"
        L"Advice: Duplicate downloads in queue are safely ignored to prevent downloading the same video multiple times.");

    // ==========================================
    // ROW 2: Toggles & Options
    // ==========================================
    g_hChkAcceptCtrlV = CreateWindowExW(0, L"BUTTON", L"Auto-queue on Ctrl+V",
                                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                        16, 68, 170, 22, hWnd, (HMENU)IDC_CHK_ACCEPT_CTRLV, g_hInstance, NULL);
    SendMessageW(g_hChkAcceptCtrlV, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    Button_SetCheck(g_hChkAcceptCtrlV, g_configMgr.GetConfig().acceptCtrlV ? BST_CHECKED : BST_UNCHECKED);

    AddControlTooltip(g_hTooltip, g_hChkAcceptCtrlV,
        L"Auto-queue on Ctrl+V (Clipboard Auto-Paste)\n"
        L"When checked, pressing Ctrl+V outside edit boxes automatically parses links from your clipboard and queues them immediately.\n\n"
        L"Note: Inside text boxes, Ctrl+V always performs standard text pasting without adding to queue.");

    // Format selection dropdown
    g_hStaticFormat = CreateWindowExW(0, L"STATIC", L"Format:",
                                     WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                     198, 70, 50, 18, hWnd, NULL, g_hInstance, NULL);
    SendMessageW(g_hStaticFormat, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);

    g_hComboFormat = CreateWindowExW(0, WC_COMBOBOXW, L"",
                                     WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                     250, 66, 156, 140, hWnd, (HMENU)IDC_COMBO_FORMAT, g_hInstance, NULL);
    SendMessageW(g_hComboFormat, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    ComboBox_AddString(g_hComboFormat, L"Auto (Best / Original)");
    ComboBox_AddString(g_hComboFormat, L"Video (MP4)");
    ComboBox_AddString(g_hComboFormat, L"Audio (MP3)");
    ComboBox_AddString(g_hComboFormat, L"Audio (Lossless/Best)");
    ComboBox_SetCurSel(g_hComboFormat, g_configMgr.GetConfig().format);

    AddControlTooltip(g_hTooltip, g_hComboFormat,
        L"Download Format Selection\n"
        L"• Auto (Best): Downloads original stream source (fastest & highest quality)\n"
        L"• Video (MP4): Converts/formats into standard H.264/AAC MP4 playable everywhere\n"
        L"• Audio (MP3): Extracts the audio track into high-quality MP3\n"
        L"• Audio (Lossless/Best): Extracts native best audio stream (FLAC, Opus, AAC, WAV)");

    // Autonaming toggle and counter
    g_hChkAutoname = CreateWindowExW(0, L"BUTTON", L"Autonaming:",
                                     WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                     422, 68, 96, 20, hWnd, (HMENU)IDC_CHK_AUTONAME, g_hInstance, NULL);
    SendMessageW(g_hChkAutoname, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    Button_SetCheck(g_hChkAutoname, g_configMgr.GetConfig().autonaming ? BST_CHECKED : BST_UNCHECKED);

    AddControlTooltip(g_hTooltip, g_hChkAutoname,
        L"Autonaming Toggle\n"
        L"When checked, downloaded files are automatically named sequentially counting upwards.\n\n"
        L"Example: Setting 'video1' will name files video1.mp4, video2.mp4, video3.mp4...");

    if (g_configMgr.GetConfig().autonameValue.empty()) {
        g_configMgr.GetConfig().autonameValue = L"video1";
    }

    g_hEditAutoname = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_configMgr.GetConfig().autonameValue.c_str(),
                                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                      520, 66, 270, 24, hWnd, (HMENU)IDC_EDIT_AUTONAME, g_hInstance, NULL);
    SendMessageW(g_hEditAutoname, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    AddControlTooltip(g_hTooltip, g_hEditAutoname,
        L"Autoname Pattern / Counter\n"
        L"Starting name and number for sequential autonaming (Default: video1).\n\n"
        L"Examples:\n"
        L"• video1 -> video1, video2, video3...\n"
        L"• Guide video -> Guide video 1, Guide video 2...\n"
        L"• Episode-01 -> Episode-01, Episode-02...\n"
        L"• 64 -> 64, 65, 66...");

    // Simultaneous downloads
    g_hStaticConcurrent = CreateWindowExW(0, L"STATIC", L"Parallel:",
                                         WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                         808, 70, 50, 18, hWnd, NULL, g_hInstance, NULL);
    SendMessageW(g_hStaticConcurrent, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    g_hComboConcurrent = CreateWindowExW(0, WC_COMBOBOXW, L"",
                                         WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                         860, 66, 164, 140, hWnd, (HMENU)IDC_COMBO_CONCURRENT, g_hInstance, NULL);
    SendMessageW(g_hComboConcurrent, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    ComboBox_AddString(g_hComboConcurrent, L"1 (Sequential)");
    ComboBox_AddString(g_hComboConcurrent, L"2 Parallel");
    ComboBox_AddString(g_hComboConcurrent, L"3 Parallel");
    ComboBox_AddString(g_hComboConcurrent, L"4 Parallel");
    int selConcurrent = g_configMgr.GetConfig().maxConcurrent - 1;
    if (selConcurrent < 0 || selConcurrent > 3) selConcurrent = 1;
    ComboBox_SetCurSel(g_hComboConcurrent, selConcurrent);

    AddControlTooltip(g_hTooltip, g_hComboConcurrent,
        L"Parallel / Simultaneous Downloads\n"
        L"• 1 (Sequential - Default): Safest mode for X/Twitter, Bluesky, and YouTube. Avoids anti-bot rate limits and throttling.\n"
        L"• 2 to 4 Parallel: Faster downloads for public links on non-throttling servers.\n\n"
        L"Anti-bot protection: Downloads using browser session cookies are always automatically limited to 1 at a time with a 5-second cooldown between them.");

    // ==========================================
    // ROW 3: Save Folder
    // ==========================================
    g_hStaticFolder = CreateWindowExW(0, L"STATIC", L"Save Folder:",
                                      WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                      16, 104, 76, 18, hWnd, NULL, g_hInstance, NULL);
    SendMessageW(g_hStaticFolder, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    g_hChkDefaultFolder = CreateWindowExW(0, L"BUTTON", L"Use default folder",
                                          WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                          96, 103, 144, 20, hWnd, (HMENU)IDC_CHK_DEFAULT_FOLDER, g_hInstance, NULL);
    SendMessageW(g_hChkDefaultFolder, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    Button_SetCheck(g_hChkDefaultFolder, g_configMgr.GetConfig().useDefaultFolder ? BST_CHECKED : BST_UNCHECKED);

    AddControlTooltip(g_hTooltip, g_hChkDefaultFolder,
        L"Use Default Download Folder\n"
        L"When checked, downloads are always saved to the 'downloads' folder next to AVD.exe.\n\n"
        L"Advice: Keeps AVD fully portable so you can move the AVD folder anywhere on any Windows 10/11 PC.");

    g_hEditFolder = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_configMgr.GetConfig().downloadFolder.c_str(),
                                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                    248, 101, 672, 24, hWnd, (HMENU)IDC_EDIT_FOLDER, g_hInstance, NULL);
    SendMessageW(g_hEditFolder, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    AddControlTooltip(g_hTooltip, g_hEditFolder,
        L"Current Save Folder\n"
        L"Destination folder where finished video and audio files will be moved upon completion.");

    g_hBtnBrowse = CreateWindowExW(0, L"BUTTON", L"Browse...",
                                   WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                   928, 100, 96, 26, hWnd, (HMENU)IDC_BTN_BROWSE, g_hInstance, NULL);
    SendMessageW(g_hBtnBrowse, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    AddControlTooltip(g_hTooltip, g_hBtnBrowse,
        L"Browse Folder...\n"
        L"Select a custom destination folder on your computer to save downloaded files.");

    if (g_configMgr.GetConfig().useDefaultFolder) {
        EnableWindow(g_hEditFolder, FALSE);
        EnableWindow(g_hBtnBrowse, FALSE);
    }

    // Enable drag-and-drop of .txt files
    DragAcceptFiles(hWnd, TRUE);

    // ==========================================
    // MAIN AREA: Card / Pill Queue & History View
    // ==========================================
    g_cardListView.Create(hWnd, g_hInstance, 16, 136, 1008, 492, IDC_LIST_QUEUE);
    g_cardListView.SetQueueManager(&g_queueMgr);

    // ==========================================
    // BOTTOM PANEL (Two Clear Rows: Queue Controls + App/Engine Versions)
    // ==========================================
    CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
                    16, 636, 1008, 2, hWnd, NULL, g_hInstance, NULL);

    // --- Row 1 (y=646): Queue Management & Live Status Summary ---
    g_hBtnClearDone = CreateWindowExW(0, L"BUTTON", L"Clear Finished",
                                      WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                      16, 646, 122, 28, hWnd, (HMENU)IDC_BTN_CLEAR_DONE, g_hInstance, NULL);
    SendMessageW(g_hBtnClearDone, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    AddControlTooltip(g_hTooltip, g_hBtnClearDone,
        L"Clear Finished\n"
        L"Clears completed, failed, and cancelled download cards from this list.\n\n"
        L"Note: This only cleans up the list view. Downloaded files are kept safely on your disk.");

    std::wstring pauseBtnText = g_configMgr.GetConfig().queuePaused ? L"▶ Resume Queue" : L"⏸ Pause Queue";
    g_hBtnPauseQueue = CreateWindowExW(0, L"BUTTON", pauseBtnText.c_str(),
                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                       146, 646, 134, 28, hWnd, (HMENU)IDC_BTN_PAUSE_QUEUE, g_hInstance, NULL);
    SendMessageW(g_hBtnPauseQueue, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    AddControlTooltip(g_hTooltip, g_hBtnPauseQueue,
        L"Pause / Resume Queue\n"
        L"When paused, currently active downloads finish normally, but no new downloads from the queue will start until you resume.\n\n"
        L"Advice: Useful when you need bandwidth or want to update yt-dlp/Deno safely without stopping active downloads.");

    g_hStaticSummary = CreateWindowExW(0, L"STATIC", L"Queue: Running   |   Active: 0   |   Queued: 0   |   Completed: 0",
                                       WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_NOPREFIX,
                                       504, 651, 520, 20, hWnd, (HMENU)IDC_STATIC_SUMMARY, g_hInstance, NULL);
    SendMessageW(g_hStaticSummary, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);

    CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
                    16, 682, 1008, 2, hWnd, NULL, g_hInstance, NULL);

    // --- Row 2 (y=692): App & Component Versions + Update Controls ---
    HWND hStaticVers = CreateWindowExW(0, L"STATIC", L"Versions:",
                                       WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                       16, 697, 62, 18, hWnd, NULL, g_hInstance, NULL);
    SendMessageW(hStaticVers, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);

    g_hBtnDepAvd = CreateWindowExW(0, L"BUTTON", L"AVD",
                                   WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                   82, 692, 124, 28, hWnd, (HMENU)IDC_BTN_DEP_AVD, g_hInstance, NULL);

    AddControlTooltip(g_hTooltip, g_hBtnDepAvd,
        L"AVD - Advanced Video Downloader (v" AVD_VERSION_WSTR L")\n"
        L"Current version of AVD itself:\n"
        L"• Green: Latest version (or not yet checked online)\n"
        L"• Yellow: Newer AVD release available on GitHub\n\n"
        L"Click to view release status and check for AVD updates.");

    g_hBtnDepYtDlp = CreateWindowExW(0, L"BUTTON", L"yt-dlp",
                                     WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                     214, 692, 160, 28, hWnd, (HMENU)IDC_BTN_DEP_YTDLP, g_hInstance, NULL);

    AddControlTooltip(g_hTooltip, g_hBtnDepYtDlp,
        L"yt-dlp Core Engine\n"
        L"Status of yt-dlp.exe:\n"
        L"• Green: Up to date (latest version in use)\n"
        L"• Yellow: Update available (not last version)\n"
        L"• Red: Missing! Required for AVD to work\n\n"
        L"Click to view details or update yt-dlp.");

    g_hBtnDepDeno = CreateWindowExW(0, L"BUTTON", L"Deno",
                                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                    382, 692, 132, 28, hWnd, (HMENU)IDC_BTN_DEP_DENO, g_hInstance, NULL);

    AddControlTooltip(g_hTooltip, g_hBtnDepDeno,
        L"Deno JavaScript Runtime\n"
        L"Status of deno.exe:\n"
        L"• Used by yt-dlp to solve YouTube n-sig anti-bot JS challenges.\n"
        L"• Green: Up to date\n"
        L"• Yellow: Update available\n"
        L"• Red: Missing! Required for YouTube\n\n"
        L"Click to view details or update Deno.");

    g_hBtnDepFFmpeg = CreateWindowExW(0, L"BUTTON", L"FFmpeg",
                                      WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                      522, 692, 142, 28, hWnd, (HMENU)IDC_BTN_DEP_FFMPEG, g_hInstance, NULL);

    AddControlTooltip(g_hTooltip, g_hBtnDepFFmpeg,
        L"FFmpeg Media Processor\n"
        L"Status of ffmpeg.exe:\n"
        L"• Merges separate video and audio streams (1080p, 4K) into MP4 and extracts MP3 audio.\n"
        L"• Green: Installed in folder or system PATH\n"
        L"• Yellow: Outdated version\n"
        L"• Red: Missing in system\n\n"
        L"Click to view details or download updates.");

    // Check Updates Button (Check only)
    g_hBtnCheckUpdates = CreateWindowExW(0, L"BUTTON", L"🔄 Check Updates",
                                         WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                         688, 692, 136, 28, hWnd, (HMENU)IDC_BTN_CHECK_UPDATES, g_hInstance, NULL);
    SendMessageW(g_hBtnCheckUpdates, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);

    AddControlTooltip(g_hTooltip, g_hBtnCheckUpdates,
        L"Check for Updates\n"
        L"Queries GitHub releases online to check if newer versions of AVD, yt-dlp, Deno, or FFmpeg are available.\n\n"
        L"Note: This only checks versions and highlights outdated badges in yellow; it does not download or modify any files.");

    // Auto-check updates checkbox (disabled by default for security / MITM protection)
    g_hChkAutoUpdates = CreateWindowExW(0, L"BUTTON", L"Auto-check updates",
                                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                        834, 696, 190, 20, hWnd, (HMENU)IDC_CHK_AUTO_UPDATES, g_hInstance, NULL);
    SendMessageW(g_hChkAutoUpdates, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    Button_SetCheck(g_hChkAutoUpdates, g_configMgr.GetConfig().autoCheckUpdates ? BST_CHECKED : BST_UNCHECKED);

    AddControlTooltip(g_hTooltip, g_hChkAutoUpdates,
        L"Auto-Check Updates (Disabled by default for security)\n"
        L"When enabled, AVD automatically checks GitHub releases on startup for newer versions of AVD, yt-dlp, Deno, and FFmpeg.\n\n"
        L"Security note: Kept disabled by default to protect against MITM (man-in-the-middle) attacks on untrusted networks.\n\n"
        L"Advice: Leave unchecked for zero startup network requests and click 'Check Updates' whenever you want.");
}

void UpdateListViewRow(int itemId) {
    g_cardListView.RefreshItem(itemId);
}

void UpdateSummaryBar() {
    if (!g_hStaticSummary) return;
    std::wstring installSummary = g_depChecker.GetActiveInstallSummary();
    if (!installSummary.empty()) {
        SetWindowTextW(g_hStaticSummary, installSummary.c_str());
        return;
    }
    int active = 0, queued = 0, completed = 0;
    g_queueMgr.GetCounts(active, queued, completed);
    wchar_t buf[180];
    if (!g_queueMgr.AreComponentsReady()) {
        swprintf_s(buf, L"⬇ Setting up components   |   Queued: %d   |   Completed: %d", queued, completed);
    } else if (g_queueMgr.IsPaused()) {
        swprintf_s(buf, L"⏸ Queue Paused   |   Active: %d   |   Queued: %d   |   Completed: %d", active, queued, completed);
    } else {
        swprintf_s(buf, L"Queue: Running   |   Active: %d   |   Queued: %d   |   Completed: %d", active, queued, completed);
    }
    SetWindowTextW(g_hStaticSummary, buf);
}

void SyncHistoryFile() {
    auto all = g_queueMgr.GetAllItemSnapshots();
    std::vector<HistoryItem> histList;
    for (const auto& item : all) {
        if (item.status == ItemStatus::Completed || (item.status == ItemStatus::Failed && item.statusText == L"Missing")) {
            HistoryItem h;
            h.date = item.dateAdded;
            h.filename = item.finalFilename.empty() ? item.displayTitle : item.finalFilename;
            h.format = item.formatStr;
            h.mediaInfo = item.mediaInfo;
            h.status = item.statusText;
            h.url = item.url;
            h.fullPath = item.fullPath;
            h.sizeStr = item.sizeStr;
            histList.push_back(h);
        }
    }
    g_configMgr.SaveAllHistory(histList);
}

ExternalQueueResult EnqueueDownloadRequests(const std::vector<ExternalDownloadRequest>& requests, bool interactiveWarnings) {
    ExternalQueueResult result;
    result.paused = g_queueMgr.IsPaused();

    if (requests.empty()) {
        return result;
    }

    // Check required tools: if currently auto-installing, accept links smoothly into queue so they start automatically!
    std::wstring missing;
    if (!Utils::CheckPrerequisites(g_configMgr.GetAppDir(), missing)) {
        if (g_depChecker.IsAutoInstalling() || g_depChecker.IsUpdating()) {
            g_queueMgr.SetComponentsReady(false);
        } else if (interactiveWarnings) {
            std::wstring msg = L"Some required components are not installed yet:\n" + missing +
                               L"\nDownload and install them automatically into AVD's folder now?\n"
                               L"(Your global system PATH will not be modified, and your download will start automatically once ready.)";
            if (MessageBoxW(g_hMainWnd, msg.c_str(), L"AVD - Install Missing Components", MB_ICONINFORMATION | MB_YESNO) == IDYES) {
                g_queueMgr.SetComponentsReady(false);
                g_depChecker.AutoInstallMissingAsync(WM_AVD_AUTO_INSTALL_DONE);
            } else {
                result.missingPrereqs = true;
                result.errorMessage = missing;
                return result;
            }
        } else {
            // Non-interactive (browser extension / CLI): kick off automatic install and hold queue until ready!
            g_queueMgr.SetComponentsReady(false);
            g_depChecker.AutoInstallMissingAsync(WM_AVD_AUTO_INSTALL_DONE);
        }
    } else {
        g_queueMgr.SetComponentsReady(true);
    }

    // Read Save Folder (case-insensitive & default toggle aware)
    std::wstring saveFolder;
    if (Button_GetCheck(g_hChkDefaultFolder) == BST_CHECKED) {
        saveFolder = g_configMgr.GetDefaultDownloadFolder();
    } else {
        wchar_t folderBuf[MAX_PATH] = { 0 };
        GetWindowTextW(g_hEditFolder, folderBuf, MAX_PATH);
        saveFolder = Utils::NormalizePath(folderBuf);
        if (saveFolder.empty() || Utils::PathsEqual(saveFolder, g_configMgr.GetDefaultDownloadFolder())) {
            saveFolder = g_configMgr.GetDefaultDownloadFolder();
        }
    }
    Utils::EnsureDirectoryExists(saveFolder);
    g_configMgr.GetConfig().downloadFolder = saveFolder;

    // Read UI default Format
    int uiFormatCode = ComboBox_GetCurSel(g_hComboFormat);
    if (uiFormatCode < 0) uiFormatCode = 0;
    g_configMgr.GetConfig().format = uiFormatCode;

    // Read Autonaming
    bool autonaming = (Button_GetCheck(g_hChkAutoname) == BST_CHECKED);
    g_configMgr.GetConfig().autonaming = autonaming;

    wchar_t autoBuf[256] = { 0 };
    GetWindowTextW(g_hEditAutoname, autoBuf, 256);
    std::wstring autonameVal = Utils::Trim(autoBuf);
    if (autonameVal.empty()) {
        autonameVal = L"video1";
        SetWindowTextW(g_hEditAutoname, L"video1");
    }
    if (autonaming) {
        autonameVal = Utils::PrepareInitialAutoname(autonameVal);
    }

    for (const auto& req : requests) {
        std::wstring url = Utils::ValidateAndSanitizeUrl(req.url);
        if (url.empty()) {
            result.invalidCount++;
            continue;
        }

        // 1. Check if already active or queued
        if (g_queueMgr.IsUrlActiveOrQueued(url)) {
            result.duplicateCount++;
            continue;
        }

        // 2. Check if already downloaded on disk
        auto existingPtr = g_queueMgr.FindExistingItemByUrl(url);
        if (existingPtr) {
            QueueItemSnapshot existing;
            if (g_queueMgr.GetItemSnapshot(existingPtr->id, existing) &&
                !existing.fullPath.empty() && Utils::FileExists(existing.fullPath)) {
                std::wstring desiredName;
                if (autonaming) {
                    desiredName = Utils::SanitizeFilename(autonameVal);
                    autonameVal = Utils::IncrementAutoname(autonameVal);
                } else if (!req.title.empty()) {
                    // Preserve numbered multi-video filenames like "Title (1).mp4" instead of renaming them
                    std::wstring candBase = Utils::SanitizeFilename(req.title);
                    std::wstring numberedPrefix = candBase + L" (";
                    if (existing.finalFilename.size() <= numberedPrefix.size() ||
                        _wcsnicmp(existing.finalFilename.c_str(), numberedPrefix.c_str(), numberedPrefix.size()) != 0) {
                        desiredName = candBase;
                    }
                }

                std::wstring updatedFullPath;
                std::wstring updatedFinalName;
                std::wstring updatedDisplayTitle;

                if (!desiredName.empty()) {
                    std::wstring ext = Utils::GetFileExtension(existing.fullPath);
                    if (ext.empty()) {
                        std::wstring fallbackExt = Utils::GetFileExtension(existing.finalFilename);
                        if (!fallbackExt.empty() && Utils::IsKnownMediaExtension(fallbackExt)) {
                            ext = fallbackExt;
                        } else {
                            ext = (existing.formatCode == 2) ? L".mp3" : L".mp4";
                        }
                    }

                    std::wstring baseStem = Utils::StripFileExtension(desiredName, ext);
                    while (!baseStem.empty() && (baseStem.back() == L'.' || baseStem.back() == L' ')) {
                        baseStem.pop_back();
                    }
                    if (baseStem.empty()) baseStem = desiredName;

                    std::wstring newStem = baseStem;
                    std::wstring newFinalName = newStem + ext;
                    std::wstring newFullPath = existing.saveDirectory + L"\\" + newFinalName;

                    int dupIndex = 1;
                    while (GetFileAttributesW(newFullPath.c_str()) != INVALID_FILE_ATTRIBUTES &&
                           _wcsicmp(newFullPath.c_str(), existing.fullPath.c_str()) != 0) {
                        newStem = baseStem + L" (" + std::to_wstring(dupIndex++) + L")";
                        newFinalName = newStem + ext;
                        newFullPath = existing.saveDirectory + L"\\" + newFinalName;
                    }

                    if (_wcsicmp(newFullPath.c_str(), existing.fullPath.c_str()) != 0) {
                        if (MoveFileExW(existing.fullPath.c_str(), newFullPath.c_str(), MOVEFILE_COPY_ALLOWED)) {
                            updatedFullPath = newFullPath;
                            updatedFinalName = newFinalName;
                            updatedDisplayTitle = newStem;
                        }
                    } else {
                        updatedDisplayTitle = newStem;
                    }
                }

                g_queueMgr.UpdateCompletedItemAfterRename(existing.id, updatedFullPath, updatedFinalName, updatedDisplayTitle, Utils::GetCurrentDateTimeString());

                UpdateListViewRow(existing.id);
                result.duplicateCount++;
                continue;
            } else {
                int deadId = existingPtr->id;
                g_queueMgr.DeleteItem(deadId, false);
                SyncHistoryFile();
            }
        }

        // 3. Add fresh download item to queue
        std::wstring customName;
        if (autonaming) {
            customName = Utils::SanitizeFilename(autonameVal);
            autonameVal = Utils::IncrementAutoname(autonameVal);
        } else if (!req.title.empty()) {
            customName = Utils::SanitizeFilename(req.title);
        } else {
            customName = Utils::ExtractCleanTitleFromUrl(url);
        }

        int effectiveFormat = (req.formatCode >= 0 && req.formatCode <= 3) ? req.formatCode : uiFormatCode;
        g_queueMgr.AddItem(url, customName, effectiveFormat, saveFolder, req.referer, req.cookiesNetscape, req.hadInvalidOrExpiredCookies);
        result.queuedCount++;
    }

    g_cardListView.Refresh();

    if (autonaming) {
        SetWindowTextW(g_hEditAutoname, autonameVal.c_str());
        g_configMgr.GetConfig().autonameValue = autonameVal;
    }

    g_configMgr.SaveConfig();
    SyncHistoryFile();

    g_queueMgr.ProcessQueue();
    UpdateSummaryBar();
    return result;
}

void AddUrlsFromInput() {
    int textLen = GetWindowTextLengthW(g_hEditUrl);
    if (textLen > 2000000) textLen = 2000000;
    std::vector<wchar_t> urlBuf((size_t)textLen + 2, L'\0');
    if (textLen > 0) {
        GetWindowTextW(g_hEditUrl, urlBuf.data(), textLen + 1);
    }
    std::wstring text = Utils::Trim(urlBuf.data());

    if (text.empty()) {
        SetWindowTextW(g_hStaticSummary, L"Please enter or paste a video link.");
        SetFocus(g_hEditUrl);
        return;
    }

    // Direct support if user typed or pasted the path to a .txt file
    if (Utils::FileExists(text)) {
        if (text.length() >= 4 && _wcsicmp(text.substr(text.length() - 4).c_str(), L".txt") == 0) {
            std::wstring fileText = Utils::ReadTextFile(text);
            if (!fileText.empty()) {
                text = fileText;
            }
        }
    }

    std::vector<std::wstring> urls = Utils::ExtractAllUrls(text);
    if (urls.empty()) {
        MessageBoxW(g_hMainWnd, L"No valid video URLs found.\nPlease enter or paste valid URLs (e.g. https://...)\nor import a .txt file containing links.", L"AVD", MB_ICONWARNING);
        SetFocus(g_hEditUrl);
        return;
    }

    std::vector<ExternalDownloadRequest> requests;
    requests.reserve(urls.size());
    for (const auto& u : urls) {
        ExternalDownloadRequest req;
        req.url = u;
        requests.push_back(std::move(req));
    }

    ExternalQueueResult res = EnqueueDownloadRequests(requests, true);
    if (!res.missingPrereqs) {
        SetWindowTextW(g_hEditUrl, L"");
    }
}

void HandleCtrlVPressed() {
    HWND hFocus = GetFocus();
    if (hFocus) {
        wchar_t clsName[32] = { 0 };
        GetClassNameW(hFocus, clsName, 32);
        if (_wcsicmp(clsName, L"Edit") == 0) {
            SendMessageW(hFocus, WM_PASTE, 0, 0);
            return;
        }
    }

    bool acceptCtrlV = (Button_GetCheck(g_hChkAcceptCtrlV) == BST_CHECKED);
    if (!acceptCtrlV) {
        return;
    }

    std::wstring clipText = Utils::GetClipboardTextSafe(g_hMainWnd, 65536);
    std::vector<std::wstring> urls = Utils::ExtractAllUrls(clipText);
    if (urls.empty()) {
        return;
    }

    SetWindowTextW(g_hEditUrl, clipText.c_str());
    AddUrlsFromInput();
}

void OnPlayItem(int itemId) {
    if (itemId < 0) return;

    QueueItemSnapshot item;
    if (!g_queueMgr.GetItemSnapshot(itemId, item)) return;

    if (item.status == ItemStatus::Downloading || item.status == ItemStatus::Queued) {
        MessageBoxW(g_hMainWnd, L"This file is still downloading or queued.\nPlease wait until it finishes.", L"AVD", MB_ICONINFORMATION);
        return;
    }

    // Check if file actually exists on disk before attempting to play
    if (item.fullPath.empty() || !Utils::FileExists(item.fullPath)) {
        g_queueMgr.MarkItemMissing(itemId);
        g_cardListView.RefreshItem(itemId);
        UpdateSummaryBar();
        SyncHistoryFile();
        MessageBoxW(g_hMainWnd, L"The file was moved, renamed, or deleted outside AVD.\nStatus has been set to Missing.", L"File Missing", MB_ICONWARNING);
        return;
    }

    // Opens the file with the default media player (e.g. MPC-HC, VLC)
    ShellExecuteW(g_hMainWnd, L"open", item.fullPath.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void OnCancelItem(int itemId) {
    if (itemId < 0) return;
    g_queueMgr.CancelItem(itemId);
    g_cardListView.RefreshItem(itemId);
    UpdateSummaryBar();
}

void OnRetryItem(int itemId) {
    if (itemId < 0) return;
    g_queueMgr.RetryItem(itemId);
    g_cardListView.RefreshItem(itemId);
    UpdateSummaryBar();
}

void OnRenameItem(int itemId) {
    if (Dialogs::ShowRenameDialog(g_hMainWnd, g_hInstance, itemId, g_queueMgr, g_hFontNormal)) {
        g_cardListView.RefreshItem(itemId);
        SyncHistoryFile();
    }
}

void OnInfoItem(int itemId) {
    Dialogs::ShowInfoDialog(g_hMainWnd, g_hInstance, itemId, g_queueMgr, g_depChecker, g_hFontNormal, g_hFontBold, g_hFontMonospace);
}

void OnOpenFolder(int itemId) {
    if (itemId >= 0) {
        QueueItemSnapshot item;
        if (g_queueMgr.GetItemSnapshot(itemId, item)) {
            if (item.status == ItemStatus::Completed) {
                if (!item.fullPath.empty() && Utils::FileExists(item.fullPath)) {
                    std::wstring param = L"/select,\"" + item.fullPath + L"\"";
                    ShellExecuteW(g_hMainWnd, L"open", L"explorer.exe", param.c_str(), NULL, SW_SHOWNORMAL);
                    return;
                } else {
                    g_queueMgr.MarkItemMissing(itemId);
                    g_cardListView.RefreshItem(itemId);
                    UpdateSummaryBar();
                    SyncHistoryFile();
                    MessageBoxW(g_hMainWnd, L"The file was moved, renamed, or deleted outside AVD.\nStatus has been set to Missing.\nOpening download folder instead.", L"File Missing", MB_ICONWARNING);
                }
            }
        }
    }
    // Open save folder
    ShellExecuteW(g_hMainWnd, L"open", g_configMgr.GetConfig().downloadFolder.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void OnRemoveItem(int itemId) {
    if (itemId < 0) return;

    QueueItemSnapshot item;
    if (!g_queueMgr.GetItemSnapshot(itemId, item)) return;

    // Remove strictly clears the entry from the list (never deletes files from disk)
    g_queueMgr.DeleteItem(itemId, false);
    g_cardListView.Refresh();
    SyncHistoryFile();
    UpdateSummaryBar();
}

void OnDeleteItem(int itemId) {
    if (itemId < 0) return;

    QueueItemSnapshot item;
    if (!g_queueMgr.GetItemSnapshot(itemId, item)) return;

    bool fileExistsOnDisk = (item.status == ItemStatus::Completed && !item.fullPath.empty() && Utils::FileExists(item.fullPath));
    bool deleteFromDisk = false;

    if (fileExistsOnDisk) {
        std::wstring msg = L"Permanently delete this file from your device and remove it from the list?\n\n"
                           L"File: " + item.fullPath + L"\n\n"
                           L"This cannot be undone. Use 'Remove' if you only want to clear it from the list.";
        int res = MessageBoxW(g_hMainWnd, msg.c_str(), L"AVD - Delete File from Device", MB_YESNO | MB_ICONWARNING);
        if (res != IDYES) return;
        deleteFromDisk = true;
    } else {
        deleteFromDisk = false;
    }

    g_queueMgr.DeleteItem(itemId, deleteFromDisk);

    if (deleteFromDisk && !item.fullPath.empty() && Utils::FileExists(item.fullPath)) {
        MessageBoxW(g_hMainWnd,
            L"The entry was removed from the list, but Windows could not delete the file on disk.\n"
            L"Make sure it is not open in another program (such as a media player).",
            L"AVD - Could Not Delete File", MB_OK | MB_ICONWARNING);
    }

    g_cardListView.Refresh();
    SyncHistoryFile();
    UpdateSummaryBar();
}

void OnClearDone() {
    g_queueMgr.ClearCompleted();
    g_cardListView.Refresh();
    SyncHistoryFile();
    UpdateSummaryBar();
}

void DrawDepBadge(DRAWITEMSTRUCT* pDIS) {
    if (!pDIS) return;
    HDC hDC = pDIS->hDC;
    RECT rc = pDIS->rcItem;

    DepItem item;
    if (pDIS->CtlID == IDC_BTN_DEP_AVD) {
        item = g_depChecker.GetAvd();
    } else if (pDIS->CtlID == IDC_BTN_DEP_YTDLP) {
        item = g_depChecker.GetYtDlp();
    } else if (pDIS->CtlID == IDC_BTN_DEP_DENO) {
        item = g_depChecker.GetDeno();
    } else if (pDIS->CtlID == IDC_BTN_DEP_FFMPEG) {
        item = g_depChecker.GetFFmpeg();
    } else {
        return;
    }

    // Fill button background with dialog face color so rounded corners look clean
    FillRect(hDC, &rc, GetSysColorBrush(COLOR_BTNFACE));

    // Determine colors
    COLORREF dotColor = RGB(156, 163, 175); // Gray for checking
    COLORREF dotBorder = RGB(107, 114, 128);
    COLORREF bgColor = (pDIS->itemState & ODS_SELECTED) ? RGB(232, 237, 243) : RGB(255, 255, 255);
    COLORREF borderColor = RGB(209, 217, 224);
    COLORREF textColor = RGB(36, 41, 47);

    switch (item.state) {
        case DepState::Latest:
            dotColor = RGB(34, 197, 94);     // Green #22c55e
            dotBorder = RGB(22, 163, 74);    // #16a34a
            break;

        case DepState::Outdated:
            dotColor = RGB(234, 179, 8);     // Yellow #eab308
            dotBorder = RGB(202, 138, 4);    // #ca8a04
            break;

        case DepState::Missing:
            dotColor = RGB(239, 68, 68);     // Red #ef4444
            dotBorder = RGB(220, 38, 38);    // #dc2626
            textColor = RGB(185, 28, 28);
            break;

        case DepState::Updating:
            dotColor = RGB(59, 130, 246);    // Blue #3b82f6
            dotBorder = RGB(37, 99, 235);    // #2563eb
            textColor = RGB(29, 78, 216);
            break;

        case DepState::Checking:
        default:
            break;
    }

    // Draw rounded background pill
    HBRUSH hBgBrush = CreateSolidBrush(bgColor);
    HPEN hBorderPen = CreatePen(PS_SOLID, 1, borderColor);
    HBRUSH hOldBrush = (HBRUSH)SelectObject(hDC, hBgBrush);
    HPEN hOldPen = (HPEN)SelectObject(hDC, hBorderPen);

    RoundRect(hDC, rc.left, rc.top, rc.right, rc.bottom, 10, 10);

    SelectObject(hDC, hOldBrush);
    SelectObject(hDC, hOldPen);
    DeleteObject(hBgBrush);
    DeleteObject(hBorderPen);

    // Draw colorful dot (10x10 circle)
    int cy = (rc.top + rc.bottom) / 2;
    int dotX = rc.left + 14;
    int dotR = 4;

    HBRUSH hDotBrush = CreateSolidBrush(dotColor);
    HPEN hDotPen = CreatePen(PS_SOLID, 1, dotBorder);
    hOldBrush = (HBRUSH)SelectObject(hDC, hDotBrush);
    hOldPen = (HPEN)SelectObject(hDC, hDotPen);

    Ellipse(hDC, dotX - dotR, cy - dotR, dotX + dotR + 1, cy + dotR + 1);

    SelectObject(hDC, hOldBrush);
    SelectObject(hDC, hOldPen);
    DeleteObject(hDotBrush);
    DeleteObject(hDotPen);

    // Draw Text
    HFONT hOldFont = (HFONT)SelectObject(hDC, g_hFontNormal);
    SetBkMode(hDC, TRANSPARENT);
    SetTextColor(hDC, textColor);

    RECT textRc = rc;
    textRc.left = dotX + dotR + 7;
    textRc.right = rc.right - 6;

    DrawTextW(hDC, item.badgeText.c_str(), -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    SelectObject(hDC, hOldFont);
}

void UpdateDepTooltips() {
    auto avd = g_depChecker.GetAvd();
    auto ytdlp = g_depChecker.GetYtDlp();
    auto deno = g_depChecker.GetDeno();
    auto ffmpeg = g_depChecker.GetFFmpeg();

    UpdateControlTooltip(g_hTooltip, g_hBtnDepAvd, avd.tooltipText.c_str());
    UpdateControlTooltip(g_hTooltip, g_hBtnDepYtDlp, ytdlp.tooltipText.c_str());
    UpdateControlTooltip(g_hTooltip, g_hBtnDepDeno, deno.tooltipText.c_str());
    UpdateControlTooltip(g_hTooltip, g_hBtnDepFFmpeg, ffmpeg.tooltipText.c_str());
}

void ShowComponentStatusDialog(int ctlId) {
    Dialogs::ShowComponentStatusDialog(g_hMainWnd, g_hInstance, ctlId, g_depChecker, g_configMgr, g_queueMgr, g_hFontNormal, g_hFontBold, g_hFontMonospace);
}

LRESULT CALLBACK EditUrlSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) {
    if (uMsg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            AddUrlsFromInput();
            return 0;
        }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

// Main Window Procedure
LRESULT CALLBACK MainWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            CreateControls(hWnd);
            return 0;
        }

        case WM_ACTIVATE: {
            if (LOWORD(wParam) != WA_INACTIVE && HIWORD(wParam) == 0) {
                g_queueMgr.ValidateExistingFiles();
                g_cardListView.Refresh();
            }
            return DefWindowProcW(hWnd, msg, wParam, lParam);
        }

        case WM_DRAWITEM: {
            DRAWITEMSTRUCT* pDIS = (DRAWITEMSTRUCT*)lParam;
            if (pDIS && (pDIS->CtlID == IDC_BTN_DEP_AVD || pDIS->CtlID == IDC_BTN_DEP_YTDLP || pDIS->CtlID == IDC_BTN_DEP_DENO || pDIS->CtlID == IDC_BTN_DEP_FFMPEG)) {
                DrawDepBadge(pDIS);
                return TRUE;
            }
            break;
        }

        case WM_SETCURSOR: {
            HWND hCtrl = (HWND)wParam;
            if (hCtrl == g_hBtnDepAvd || hCtrl == g_hBtnDepYtDlp || hCtrl == g_hBtnDepDeno || hCtrl == g_hBtnDepFFmpeg) {
                SetCursor(LoadCursor(NULL, IDC_HAND));
                return TRUE;
            }
            break;
        }

        case WM_NOTIFY: {
            return DefWindowProcW(hWnd, msg, wParam, lParam);
        }

        case WM_DROPFILES: {
            HDROP hDrop = (HDROP)wParam;
            wchar_t szFile[MAX_PATH];
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);
            std::wstring accumulatedText;
            for (UINT i = 0; i < count; ++i) {
                if (DragQueryFileW(hDrop, i, szFile, MAX_PATH)) {
                    std::wstring fpath = szFile;
                    if (Utils::FileExists(fpath)) {
                        if (fpath.length() >= 4 && _wcsicmp(fpath.substr(fpath.length() - 4).c_str(), L".txt") == 0) {
                            std::wstring fileContent = Utils::ReadTextFile(fpath);
                            accumulatedText += fileContent + L"\n";
                        }
                    }
                }
            }
            DragFinish(hDrop);
            if (!accumulatedText.empty()) {
                SetWindowTextW(g_hEditUrl, accumulatedText.c_str());
                AddUrlsFromInput();
            }
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);

            if (id == ID_ACCEL_CTRLV) {
                HandleCtrlVPressed();
                return 0;
            }

            switch (id) {
                case IDC_BTN_PASTE: {
                    std::wstring clipText = Utils::GetClipboardTextSafe(hWnd, 65536);
                    if (!clipText.empty()) {
                        SetWindowTextW(g_hEditUrl, clipText.c_str());
                    }
                    break;
                }

                case IDC_BTN_IMPORT_TXT: {
                    static const wchar_t kTxtFilter[] = L"Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
                    std::wstring path = Utils::BrowseForFile(hWnd, kTxtFilter, L"Select Text File with Video Links");
                    if (!path.empty() && Utils::FileExists(path)) {
                        std::wstring fileContent = Utils::ReadTextFile(path);
                        if (!fileContent.empty()) {
                            SetWindowTextW(g_hEditUrl, fileContent.c_str());
                            AddUrlsFromInput();
                        } else {
                            MessageBoxW(hWnd, L"The selected file is empty or contains no readable text.", L"Import .txt", MB_ICONWARNING);
                        }
                    }
                    break;
                }

                case IDC_BTN_ADD_QUEUE: {
                    AddUrlsFromInput();
                    break;
                }

                case IDC_CHK_ACCEPT_CTRLV: {
                    bool checked = (Button_GetCheck(g_hChkAcceptCtrlV) == BST_CHECKED);
                    g_configMgr.GetConfig().acceptCtrlV = checked;
                    g_configMgr.SaveConfig();
                    break;
                }

                case IDC_COMBO_FORMAT: {
                    if (code == CBN_SELCHANGE) {
                        g_configMgr.GetConfig().format = ComboBox_GetCurSel(g_hComboFormat);
                        g_configMgr.SaveConfig();
                    }
                    break;
                }

                case IDC_CHK_AUTONAME: {
                    bool checked = (Button_GetCheck(g_hChkAutoname) == BST_CHECKED);
                    g_configMgr.GetConfig().autonaming = checked;
                    g_configMgr.SaveConfig();
                    break;
                }

                case IDC_EDIT_AUTONAME: {
                    if (code == EN_CHANGE) {
                        wchar_t buf[256];
                        GetWindowTextW(g_hEditAutoname, buf, 256);
                        std::wstring val = Utils::Trim(buf);
                        if (!val.empty()) {
                            g_configMgr.GetConfig().autonameValue = val;
                            g_configMgr.SaveConfig();
                        }
                    } else if (code == EN_KILLFOCUS) {
                        wchar_t buf[256];
                        GetWindowTextW(g_hEditAutoname, buf, 256);
                        std::wstring val = Utils::SanitizeFilename(buf);
                        if (val.empty()) {
                            val = L"video1";
                        }
                        SetWindowTextW(g_hEditAutoname, val.c_str());
                        g_configMgr.GetConfig().autonameValue = val;
                        g_configMgr.SaveConfig();
                    }
                    break;
                }

                case IDC_COMBO_CONCURRENT: {
                    if (code == CBN_SELCHANGE) {
                        int sel = ComboBox_GetCurSel(g_hComboConcurrent);
                        int maxConc = sel + 1;
                        g_configMgr.GetConfig().maxConcurrent = maxConc;
                        g_configMgr.SaveConfig();
                        g_queueMgr.SetMaxConcurrent(maxConc);
                    }
                    break;
                }

                case IDC_CHK_DEFAULT_FOLDER: {
                    bool checked = (Button_GetCheck(g_hChkDefaultFolder) == BST_CHECKED);
                    g_configMgr.GetConfig().useDefaultFolder = checked;
                    if (checked) {
                        std::wstring defFolder = g_configMgr.GetDefaultDownloadFolder();
                        g_configMgr.GetConfig().downloadFolder = defFolder;
                        SetWindowTextW(g_hEditFolder, defFolder.c_str());
                        EnableWindow(g_hEditFolder, FALSE);
                        EnableWindow(g_hBtnBrowse, FALSE);
                    } else {
                        EnableWindow(g_hEditFolder, TRUE);
                        EnableWindow(g_hBtnBrowse, TRUE);
                    }
                    g_configMgr.SaveConfig();
                    break;
                }

                case IDC_EDIT_FOLDER: {
                    if (code == EN_KILLFOCUS) {
                        wchar_t buf[MAX_PATH];
                        GetWindowTextW(g_hEditFolder, buf, MAX_PATH);
                        std::wstring entered = Utils::Trim(buf);
                        if (!entered.empty()) {
                            Utils::PathValidationResult res = Utils::InspectPathForWindowsBugs(entered, true);
                            if (res.HasErrors()) {
                                std::wstring msg = L"The entered download folder contains critical Windows naming or path errors:\n\n"
                                                   + res.FormatReport() +
                                                   L"Please fix the path manually.";
                                MessageBoxW(hWnd, msg.c_str(), L"AVD - Invalid Folder Path", MB_ICONERROR | MB_OK);
                            } else if (res.HasWarnings()) {
                                std::wstring msg = L"The entered download folder has potential Windows compatibility warnings:\n\n"
                                                   + res.FormatReport();
                                MessageBoxW(hWnd, msg.c_str(), L"AVD - Folder Path Notice", MB_ICONWARNING | MB_OK);
                            }
                            g_configMgr.GetConfig().downloadFolder = entered;
                            g_configMgr.SaveConfig();
                        }
                    }
                    break;
                }

                case IDC_BTN_BROWSE: {
                    wchar_t currentFolder[MAX_PATH];
                    GetWindowTextW(g_hEditFolder, currentFolder, MAX_PATH);
                    std::wstring selected = Utils::BrowseForFolder(hWnd, currentFolder);
                    if (!selected.empty()) {
                        Utils::PathValidationResult res = Utils::InspectPathForWindowsBugs(selected, true);
                        if (res.HasErrors()) {
                            std::wstring msg = L"The selected download folder contains critical Windows naming or path errors:\n\n"
                                               + res.FormatReport() +
                                               L"AVD will not automatically modify your paths. Please select or rename this folder manually.";
                            MessageBoxW(hWnd, msg.c_str(), L"AVD - Invalid Download Folder", MB_ICONERROR | MB_OK);
                            break;
                        }
                        if (res.HasWarnings()) {
                            std::wstring msg = L"The selected download folder has potential Windows compatibility warnings:\n\n"
                                               + res.FormatReport();
                            MessageBoxW(hWnd, msg.c_str(), L"AVD - Download Folder Notice", MB_ICONWARNING | MB_OK);
                        }

                        selected = Utils::NormalizePath(selected);
                        if (Utils::PathsEqual(selected, g_configMgr.GetDefaultDownloadFolder())) {
                            selected = g_configMgr.GetDefaultDownloadFolder();
                            Button_SetCheck(g_hChkDefaultFolder, BST_CHECKED);
                            g_configMgr.GetConfig().useDefaultFolder = true;
                            EnableWindow(g_hEditFolder, FALSE);
                            EnableWindow(g_hBtnBrowse, FALSE);
                        } else {
                            Button_SetCheck(g_hChkDefaultFolder, BST_UNCHECKED);
                            g_configMgr.GetConfig().useDefaultFolder = false;
                            EnableWindow(g_hEditFolder, TRUE);
                            EnableWindow(g_hBtnBrowse, TRUE);
                        }
                        SetWindowTextW(g_hEditFolder, selected.c_str());
                        g_configMgr.GetConfig().downloadFolder = selected;
                        g_configMgr.SaveConfig();
                    }
                    break;
                }

                // Card Actions & Toolbar Actions
                case IDC_CARD_PLAY:
                case IDC_BTN_PLAY:
                case IDM_CTX_PLAY:
                    OnPlayItem((int)lParam);
                    break;

                case IDC_CARD_CANCEL:
                case IDC_BTN_CANCEL:
                case IDM_CTX_CANCEL:
                    OnCancelItem((int)lParam);
                    break;

                case IDC_CARD_RETRY:
                case IDC_BTN_RETRY:
                case IDM_CTX_RETRY:
                    OnRetryItem((int)lParam);
                    break;

                case IDC_CARD_RENAME:
                case IDC_BTN_RENAME:
                case IDM_CTX_RENAME:
                    OnRenameItem((int)lParam);
                    break;

                case IDC_CARD_INFO:
                case IDC_BTN_INFO:
                case IDM_CTX_INFO:
                    OnInfoItem((int)lParam);
                    break;

                case IDC_CARD_OPEN:
                case IDC_BTN_OPEN_DIR:
                case IDM_CTX_OPEN_DIR:
                    OnOpenFolder((int)lParam);
                    break;

                case IDC_CARD_REMOVE:
                case IDM_CTX_REMOVE:
                    OnRemoveItem((int)lParam);
                    break;

                case IDC_CARD_DELETE:
                case IDC_BTN_DELETE:
                case IDM_CTX_DELETE:
                    OnDeleteItem((int)lParam);
                    break;

                case IDC_BTN_CLEAR_DONE:
                    OnClearDone();
                    break;

                case IDC_BTN_PAUSE_QUEUE: {
                    bool paused = !g_queueMgr.IsPaused();
                    g_queueMgr.SetPaused(paused);
                    g_configMgr.GetConfig().queuePaused = paused;
                    g_configMgr.SaveConfig();
                    SetWindowTextW(g_hBtnPauseQueue, paused ? L"▶ Resume Queue" : L"⏸ Pause Queue");
                    UpdateSummaryBar();
                    g_cardListView.Refresh();
                    break;
                }

                case IDC_BTN_CHECK_UPDATES: {
                    if (g_hBtnCheckUpdates) {
                        EnableWindow(g_hBtnCheckUpdates, FALSE);
                        SetWindowTextW(g_hBtnCheckUpdates, L"Checking...");
                    }
                    g_depChecker.StartCheckAsync(true);
                    break;
                }

                case IDC_BTN_DEP_AVD:
                case IDC_BTN_DEP_YTDLP:
                case IDC_BTN_DEP_DENO:
                case IDC_BTN_DEP_FFMPEG:
                    ShowComponentStatusDialog(id);
                    break;

                case IDC_CARD_COPY_URL:
                case IDM_CTX_COPY_URL: {
                    int itemId = (int)lParam;
                    if (itemId >= 0) {
                        QueueItemSnapshot item;
                        if (g_queueMgr.GetItemSnapshot(itemId, item)) {
                            Utils::SetClipboardTextSafe(hWnd, item.url);
                        }
                    }
                    break;
                }

                case IDC_CHK_AUTO_UPDATES: {
                    bool checked = (Button_GetCheck(g_hChkAutoUpdates) == BST_CHECKED);
                    g_configMgr.GetConfig().autoCheckUpdates = checked;
                    g_configMgr.SaveConfig();
                    if (checked) {
                        if (g_hBtnCheckUpdates) {
                            EnableWindow(g_hBtnCheckUpdates, FALSE);
                            SetWindowTextW(g_hBtnCheckUpdates, L"Checking...");
                        }
                        g_depChecker.StartCheckAsync(true);
                    }
                    break;
                }
            }
            return 0;
        }

        case WM_AVD_DEP_UPDATE: {
            if (g_hBtnDepAvd) InvalidateRect(g_hBtnDepAvd, NULL, TRUE);
            if (g_hBtnDepYtDlp) InvalidateRect(g_hBtnDepYtDlp, NULL, TRUE);
            if (g_hBtnDepDeno) InvalidateRect(g_hBtnDepDeno, NULL, TRUE);
            if (g_hBtnDepFFmpeg) InvalidateRect(g_hBtnDepFFmpeg, NULL, TRUE);
            UpdateDepTooltips();
            if (g_hBtnCheckUpdates && !g_depChecker.IsChecking()) {
                EnableWindow(g_hBtnCheckUpdates, TRUE);
                SetWindowTextW(g_hBtnCheckUpdates, L"🔄 Check Updates");
            }
            std::wstring missing;
            if (Utils::CheckPrerequisites(g_configMgr.GetAppDir(), missing)) {
                if (!g_queueMgr.AreComponentsReady()) {
                    g_queueMgr.SetComponentsReady(true);
                    g_cardListView.Refresh();
                }
            }
            UpdateSummaryBar();
            if (Dialogs::g_hActiveDepDlg && IsWindow(Dialogs::g_hActiveDepDlg)) {
                PostMessageW(Dialogs::g_hActiveDepDlg, WM_AVD_DEP_UPDATE, wParam, lParam);
            }
            return 0;
        }

        case WM_AVD_COMP_OP_DONE: {
            int ctlId = (int)wParam;
            LPARAM resCode = lParam;

            if (g_hBtnDepAvd) InvalidateRect(g_hBtnDepAvd, NULL, TRUE);
            if (g_hBtnDepYtDlp) InvalidateRect(g_hBtnDepYtDlp, NULL, TRUE);
            if (g_hBtnDepDeno) InvalidateRect(g_hBtnDepDeno, NULL, TRUE);
            if (g_hBtnDepFFmpeg) InvalidateRect(g_hBtnDepFFmpeg, NULL, TRUE);
            UpdateDepTooltips();

            std::wstring missing;
            if (Utils::CheckPrerequisites(g_configMgr.GetAppDir(), missing)) {
                g_queueMgr.SetComponentsReady(true);
                g_cardListView.Refresh();
            }
            UpdateSummaryBar();

            if (ctlId == IDC_BTN_DEP_AVD && resCode == 2) {
                PerformSelfUpdateRestart();
                return 0;
            }

            if (Dialogs::g_hActiveDepDlg && IsWindow(Dialogs::g_hActiveDepDlg)) {
                PostMessageW(Dialogs::g_hActiveDepDlg, WM_AVD_COMP_OP_DONE, wParam, lParam);
            } else if (resCode == 0) {
                std::wstring errMsg = g_depChecker.GetLastOpMessage(ctlId);
                if (!errMsg.empty()) {
                    MessageBoxW(hWnd, errMsg.c_str(), L"AVD - Update Failed", MB_ICONWARNING);
                }
            }
            return 0;
        }

        case WM_AVD_AUTO_INSTALL_DONE: {
            if (g_hBtnDepAvd) InvalidateRect(g_hBtnDepAvd, NULL, TRUE);
            if (g_hBtnDepYtDlp) InvalidateRect(g_hBtnDepYtDlp, NULL, TRUE);
            if (g_hBtnDepDeno) InvalidateRect(g_hBtnDepDeno, NULL, TRUE);
            if (g_hBtnDepFFmpeg) InvalidateRect(g_hBtnDepFFmpeg, NULL, TRUE);
            UpdateDepTooltips();

            std::wstring missing;
            bool ready = Utils::CheckPrerequisites(g_configMgr.GetAppDir(), missing);
            g_queueMgr.SetComponentsReady(ready);
            g_cardListView.Refresh();
            UpdateSummaryBar();

            if (Dialogs::g_hActiveDepDlg && IsWindow(Dialogs::g_hActiveDepDlg)) {
                PostMessageW(Dialogs::g_hActiveDepDlg, WM_AVD_DEP_UPDATE, 2, 0);
            }

            if (ready && g_configMgr.GetConfig().autoCheckUpdates) {
                g_depChecker.StartCheckAsync(true);
            }
            return 0;
        }

        case WM_AVD_ITEM_UPDATE: {
            int itemId = (int)wParam;
            UpdateListViewRow(itemId);
            UpdateSummaryBar();
            return 0;
        }

        case WM_AVD_ITEM_FINISHED: {
            int itemId = (int)wParam;
            int extraCards = (int)lParam;
            if (extraCards > 0) {
                g_cardListView.Refresh();
            } else {
                UpdateListViewRow(itemId);
            }
            SyncHistoryFile();
            UpdateSummaryBar();
            return 0;
        }

        case WM_AVD_QUEUE_STATE: {
            UpdateSummaryBar();
            return 0;
        }

        case WM_COPYDATA: {
            const COPYDATASTRUCT* pCds = (const COPYDATASTRUCT*)lParam;
            if (pCds && pCds->dwData == AVD_COPYDATA_MAGIC && pCds->lpData && pCds->cbData > 0 && pCds->cbData <= 1048576) {
                std::string payload((const char*)pCds->lpData, (size_t)pCds->cbData);
                std::vector<ExternalDownloadRequest> reqs;
                if (ExternalIPC::ParseDownloadJson(payload, reqs) && !reqs.empty()) {
                    auto res = EnqueueDownloadRequests(reqs, false);
                    if (res.queuedCount > 0) {
                        GentleNotifyTaskbar(hWnd);
                    }
                }
                return TRUE;
            }
            return FALSE;
        }

        case WM_AVD_EXTERNAL_ADD: {
            auto task = g_httpServer.TakePendingTask((uint64_t)wParam);
            if (task) {
                ExternalQueueResult res = EnqueueDownloadRequests(task->requests, false);
                bool shouldNotify = (res.queuedCount > 0);
                {
                    std::lock_guard<std::mutex> lock(task->mutex);
                    task->result = std::move(res);
                    task->completed = true;
                }
                task->cv.notify_one();
                if (shouldNotify) {
                    GentleNotifyTaskbar(hWnd);
                }
            }
            return 0;
        }

        case WM_CLOSE: {
            if (!g_pendingSelfRestart) {
                int active = 0, queued = 0, completed = 0;
                g_queueMgr.GetCounts(active, queued, completed);
                if (active > 0) {
                    if (MessageBoxW(hWnd, L"Downloads are currently active. Do you really want to exit?", L"AVD Exit", MB_YESNO | MB_ICONQUESTION) != IDYES) {
                        return 0;
                    }
                } else if (g_depChecker.IsUpdating()) {
                    if (MessageBoxW(hWnd, L"Components are currently being installed or updated. Do you really want to cancel and exit?", L"AVD Exit", MB_YESNO | MB_ICONQUESTION) != IDYES) {
                        return 0;
                    }
                }
            }
            g_configMgr.SaveConfig();
            SyncHistoryFile();
            DestroyWindow(hWnd);
            return 0;
        }

        case WM_DESTROY: {
            g_httpServer.Stop();
            g_depChecker.Stop();
            g_queueMgr.Shutdown();
            if (g_hEditUrl) {
                RemoveWindowSubclass(g_hEditUrl, EditUrlSubclassProc, 1);
            }
            if (g_hFontNormal) { DeleteObject(g_hFontNormal); g_hFontNormal = NULL; }
            if (g_hFontBold) { DeleteObject(g_hFontBold); g_hFontBold = NULL; }
            if (g_hFontMonospace) { DeleteObject(g_hFontMonospace); g_hFontMonospace = NULL; }
            g_hMainWnd = NULL;
            PostQuitMessage(0);
            return 0;
        }
    }

    return DefWindowProcW(hWnd, msg, wParam, lParam);
}
