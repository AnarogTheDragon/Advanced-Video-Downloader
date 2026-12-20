#include "dialogs.h"
#include "utils.h"
#include "../res/resource.h"
#include <commctrl.h>
#include <shellapi.h>

namespace Dialogs {

HWND g_hActiveDepDlg = NULL;

// ============================================================================
// 1. RENAME DIALOG
// ============================================================================

#define IDC_RENAME_EDIT 201

struct RenameDlgData {
    HWND hDlg = NULL;
    HWND hEdit = NULL;
    HWND hBtnOk = NULL;
    HWND hBtnCancel = NULL;
    QueueManager* pQueueMgr = nullptr;
    int itemId = -1;
    bool confirmed = false;
};

static LRESULT CALLBACK RenameEditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    RenameDlgData* pData = (RenameDlgData*)dwRefData;
    if (uMsg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            if (pData && pData->hDlg) {
                SendMessageW(pData->hDlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), (LPARAM)pData->hBtnOk);
                return 0;
            }
        } else if (wParam == VK_ESCAPE) {
            if (pData && pData->hDlg) {
                SendMessageW(pData->hDlg, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), (LPARAM)pData->hBtnCancel);
                return 0;
            }
        }
    } else if (uMsg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, RenameEditSubclassProc, 1);
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

static LRESULT CALLBACK RenameDlgSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    RenameDlgData* pData = (RenameDlgData*)dwRefData;

    switch (uMsg) {
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);

            if (id == IDOK && (code == BN_CLICKED || code == 0)) {
                if (pData && pData->hEdit && pData->pQueueMgr) {
                    wchar_t buf[1024] = { 0 };
                    GetWindowTextW(pData->hEdit, buf, 1024);
                    std::wstring rawInput = Utils::Trim(buf);
                    if (rawInput.empty()) {
                        MessageBoxW(hWnd, L"Please enter a valid filename.\nThe filename cannot be empty.", L"AVD - Rename", MB_ICONWARNING);
                        SetFocus(pData->hEdit);
                        return 0;
                    }

                    std::wstring errReason;
                    bool ok = pData->pQueueMgr->RenameItem(pData->itemId, rawInput, &errReason);
                    if (ok) {
                        pData->confirmed = true;
                        DestroyWindow(hWnd);
                        return 0;
                    } else {
                        MessageBoxW(hWnd, errReason.c_str(), L"AVD - Rename", MB_ICONWARNING);
                        if (errReason.find(L"Original file was deleted") != std::wstring::npos) {
                            pData->confirmed = false;
                            DestroyWindow(hWnd);
                        } else {
                            SetFocus(pData->hEdit);
                            SendMessageW(pData->hEdit, EM_SETSEL, 0, -1);
                        }
                        return 0;
                    }
                }
                return 0;
            }

            if (id == IDCANCEL && (code == BN_CLICKED || code == 0)) {
                if (pData) pData->confirmed = false;
                DestroyWindow(hWnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE: {
            if (pData) pData->confirmed = false;
            DestroyWindow(hWnd);
            return 0;
        }

        case WM_DESTROY: {
            RemoveWindowSubclass(hWnd, RenameDlgSubclassProc, 2);
            return 0;
        }
    }

    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

bool ShowRenameDialog(HWND hParentWnd, HINSTANCE hInstance, int itemId, QueueManager& queueMgr, HFONT hFontNormal) {
    if (itemId < 0) return false;

    auto item = queueMgr.GetItemById(itemId);
    if (!item) return false;

    if (item->status == ItemStatus::Downloading) {
        MessageBoxW(hParentWnd, L"Cannot rename a file while it is currently downloading.", L"AVD - Rename", MB_ICONWARNING);
        return false;
    }

    if (item->status == ItemStatus::Completed) {
        if (item->fullPath.empty() || !Utils::FileExists(item->fullPath)) {
            item->status = ItemStatus::Failed;
            item->statusText = L"Missing";
            item->speedEtaStr = L"File Missing";
            item->progress = 0.0f;
            item->errorReason = L"File not found on disk";
            MessageBoxW(hParentWnd, L"Cannot rename: the file was moved, renamed, or deleted outside AVD.\nStatus has been set to Missing.", L"AVD - File Missing", MB_ICONWARNING);
            return false;
        }
    }

    std::wstring currentName = item->displayTitle;
    std::wstring ext = L"";
    if (item->status == ItemStatus::Completed && !item->fullPath.empty()) {
        ext = Utils::GetFileExtension(item->fullPath);
    } else {
        std::wstring candExt = Utils::GetFileExtension(currentName);
        if (Utils::IsKnownMediaExtension(candExt)) {
            ext = candExt;
        }
    }

    // Strip trailing extensions from currentName so user edits clean base name
    if (!ext.empty()) {
        while (currentName.length() >= ext.length() &&
               _wcsicmp(currentName.substr(currentName.length() - ext.length()).c_str(), ext.c_str()) == 0) {
            currentName = currentName.substr(0, currentName.length() - ext.length());
        }
    }

    int clientW = 460;
    int clientH = 150;

    RECT rcDlg = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rcDlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
    int winW = rcDlg.right - rcDlg.left;
    int winH = rcDlg.bottom - rcDlg.top;

    RECT rcMain;
    GetWindowRect(hParentWnd, &rcMain);
    int px = rcMain.left + ((rcMain.right - rcMain.left) - winW) / 2;
    int py = rcMain.top + ((rcMain.bottom - rcMain.top) - winH) / 2;

    HWND hPromptWnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"#32770",
        L"AVD - Rename Item",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        px, py, winW, winH,
        hParentWnd, NULL, hInstance, NULL
    );

    HWND hLbl = CreateWindowExW(0, L"STATIC", L"Enter new name:",
                                WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                20, 15, 420, 20, hPromptWnd, NULL, hInstance, NULL);
    SendMessageW(hLbl, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", currentName.c_str(),
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
                                 20, 38, 420, 24, hPromptWnd, (HMENU)IDC_RENAME_EDIT, hInstance, NULL);
    SendMessageW(hEdit, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    std::wstring extNote;
    if (!ext.empty()) {
        extNote = L"Format extension: " + ext + L" (preserved automatically)";
    } else {
        extNote = L"Format extension will be determined upon download.";
    }

    HWND hLblExt = CreateWindowExW(0, L"STATIC", extNote.c_str(),
                                   WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                   20, 68, 420, 18, hPromptWnd, NULL, hInstance, NULL);
    SendMessageW(hLblExt, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnOk = CreateWindowExW(0, L"BUTTON", L"OK",
                                  WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
                                  230, 98, 100, 28, hPromptWnd, (HMENU)IDOK, hInstance, NULL);
    SendMessageW(hBtnOk, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnCancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                      WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                                      340, 98, 100, 28, hPromptWnd, (HMENU)IDCANCEL, hInstance, NULL);
    SendMessageW(hBtnCancel, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    RenameDlgData dlgData;
    dlgData.hDlg = hPromptWnd;
    dlgData.hEdit = hEdit;
    dlgData.hBtnOk = hBtnOk;
    dlgData.hBtnCancel = hBtnCancel;
    dlgData.pQueueMgr = &queueMgr;
    dlgData.itemId = itemId;

    SetWindowSubclass(hPromptWnd, RenameDlgSubclassProc, 2, (DWORD_PTR)&dlgData);
    SetWindowSubclass(hEdit, RenameEditSubclassProc, 1, (DWORD_PTR)&dlgData);

    EnableWindow(hParentWnd, FALSE);
    SetFocus(hEdit);
    SendMessageW(hEdit, EM_SETSEL, 0, -1);

    MSG msg;
    while (IsWindow(hPromptWnd) && GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(hPromptWnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(hParentWnd, TRUE);
    SetForegroundWindow(hParentWnd);

    return dlgData.confirmed;
}

// ============================================================================
// 2. INFO & DIAGNOSTICS DIALOG
// ============================================================================

struct InfoDlgData {
    HWND hDlg = NULL;
    HWND hBtnCopy = NULL;
    HWND hBtnCopyUrl = NULL;
    HWND hBtnCopyDebug = NULL;
    std::wstring logText;
    std::wstring itemUrl;
    std::wstring debugReport;
};

static LRESULT CALLBACK InfoDlgSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    InfoDlgData* pData = (InfoDlgData*)dwRefData;

    switch (uMsg) {
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetBkMode(hdc, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == 102 && (code == BN_CLICKED || code == 0)) { // Copy Full Log
                if (pData) {
                    Utils::SetClipboardTextSafe(hWnd, pData->logText);
                    SetWindowTextW(pData->hBtnCopy, L"✔ Copied Log!");
                }
                return 0;
            }
            if (id == 103 && (code == BN_CLICKED || code == 0)) { // Copy Video URL
                if (pData) {
                    Utils::SetClipboardTextSafe(hWnd, pData->itemUrl);
                    SetWindowTextW(pData->hBtnCopyUrl, L"✔ Copied Link!");
                }
                return 0;
            }
            if (id == 104 && (code == BN_CLICKED || code == 0)) { // Copy Debug Report
                if (pData) {
                    Utils::SetClipboardTextSafe(hWnd, pData->debugReport);
                    SetWindowTextW(pData->hBtnCopyDebug, L"✔ Copied Debug Info!");
                }
                return 0;
            }
            if (id == IDCANCEL || id == IDOK) {
                DestroyWindow(hWnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE: {
            DestroyWindow(hWnd);
            return 0;
        }

        case WM_DESTROY: {
            RemoveWindowSubclass(hWnd, InfoDlgSubclassProc, 1);
            return 0;
        }
    }

    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void ShowInfoDialog(HWND hParentWnd, HINSTANCE hInstance, int itemId, QueueManager& queueMgr, DepChecker& depChecker, HFONT hFontNormal, HFONT hFontBold, HFONT hFontMonospace) {
    if (itemId < 0) return;
    auto item = queueMgr.GetItemById(itemId);
    if (!item) return;

    int clientW = 740;
    int clientH = 560;

    RECT rcDlg = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rcDlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
    int winW = rcDlg.right - rcDlg.left;
    int winH = rcDlg.bottom - rcDlg.top;

    RECT rcMain;
    GetWindowRect(hParentWnd, &rcMain);
    int px = rcMain.left + ((rcMain.right - rcMain.left) - winW) / 2;
    int py = rcMain.top + ((rcMain.bottom - rcMain.top) - winH) / 2;

    HWND hInfoWnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"#32770",
        L"AVD - Download Details & Log",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        px, py, winW, winH,
        hParentWnd, NULL, hInstance, NULL
    );

    // Row 1: Title
    HWND hLblTitle = CreateWindowExW(0, L"STATIC", L"Title:",
                                     WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                     18, 14, 55, 18, hInfoWnd, NULL, hInstance, NULL);
    SendMessageW(hLblTitle, WM_SETFONT, (WPARAM)hFontBold, TRUE);

    HWND hEditTitle = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", item->displayTitle.c_str(),
                                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP,
                                      75, 12, clientW - 95, 23, hInfoWnd, NULL, hInstance, NULL);
    SendMessageW(hEditTitle, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Row 2: URL
    HWND hLblUrl = CreateWindowExW(0, L"STATIC", L"URL:",
                                   WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                   18, 42, 55, 18, hInfoWnd, NULL, hInstance, NULL);
    SendMessageW(hLblUrl, WM_SETFONT, (WPARAM)hFontBold, TRUE);

    HWND hEditUrl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", item->url.c_str(),
                                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP,
                                    75, 40, clientW - 200, 23, hInfoWnd, NULL, hInstance, NULL);
    SendMessageW(hEditUrl, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnCopyUrl = CreateWindowExW(0, L"BUTTON", L"Copy Link",
                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                                       clientW - 118, 40, 100, 24, hInfoWnd, (HMENU)103, hInstance, NULL);
    SendMessageW(hBtnCopyUrl, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Row 3: Metadata
    std::wstring metaText = L"Status: " + item->statusText
                          + L"   |   Format: " + item->formatStr
                          + L"   |   Size: " + item->sizeStr
                          + L"   |   Added: " + item->dateAdded;

    HWND hMeta = CreateWindowExW(0, L"STATIC", metaText.c_str(),
                                 WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                 18, 70, clientW - 36, 18, hInfoWnd, NULL, hInstance, NULL);
    SendMessageW(hMeta, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Row 4: Saved To
    HWND hLblPath = CreateWindowExW(0, L"STATIC", L"Saved To:",
                                    WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                    18, 96, 65, 18, hInfoWnd, NULL, hInstance, NULL);
    SendMessageW(hLblPath, WM_SETFONT, (WPARAM)hFontBold, TRUE);

    std::wstring savePath = item->fullPath.empty() ? L"(Download in progress / not finished)" : item->fullPath;
    HWND hEditPath = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", savePath.c_str(),
                                     WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP,
                                     85, 94, clientW - 105, 23, hInfoWnd, NULL, hInstance, NULL);
    SendMessageW(hEditPath, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Row 5: Log Header
    HWND hStaticLogLbl = CreateWindowExW(0, L"STATIC", L"Activity & yt-dlp Output Log:",
                                         WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                         18, 126, 350, 18, hInfoWnd, NULL, hInstance, NULL);
    SendMessageW(hStaticLogLbl, WM_SETFONT, (WPARAM)hFontBold, TRUE);

    // Multiline Log Box
    std::wstring logText = item->logOutput;
    if (logText.empty()) {
        logText = L"No detailed log output recorded yet.\r\n";
    }

    HWND hEditLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", logText.c_str(),
                                    WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_TABSTOP,
                                    18, 148, clientW - 36, 345, hInfoWnd, (HMENU)101, hInstance, NULL);
    SendMessageW(hEditLog, WM_SETFONT, (WPARAM)hFontMonospace, TRUE);
    int logLen = (int)logText.length();
    SendMessageW(hEditLog, EM_SETSEL, (WPARAM)logLen, (LPARAM)logLen);
    SendMessageW(hEditLog, EM_SCROLLCARET, 0, 0);

    // Bottom Action Buttons
    HWND hBtnCopy = CreateWindowExW(0, L"BUTTON", L"Copy Full Log",
                                    WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                                    18, 510, 130, 32, hInfoWnd, (HMENU)102, hInstance, NULL);
    SendMessageW(hBtnCopy, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnCopyDebug = CreateWindowExW(0, L"BUTTON", L"📋 Copy Debug Info",
                                         WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                                         158, 510, 160, 32, hInfoWnd, (HMENU)104, hInstance, NULL);
    SendMessageW(hBtnCopyDebug, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnClose = CreateWindowExW(0, L"BUTTON", L"Close",
                                     WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
                                     clientW - 138, 510, 120, 32, hInfoWnd, (HMENU)IDCANCEL, hInstance, NULL);
    SendMessageW(hBtnClose, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Build Diagnostic Report for easy bug reporting
    auto avd = depChecker.GetAvd();
    auto ytdlp = depChecker.GetYtDlp();
    auto deno = depChecker.GetDeno();
    auto ffmpeg = depChecker.GetFFmpeg();

    std::wstring debugReport = L"### AVD Diagnostic & Bug Report\n\n";
    debugReport += L"- **AVD Version**: " AVD_VERSION_WSTR L" (Windows Native x64)\n";
    debugReport += L"- **Target URL**: `" + item->url + L"`\n";
    debugReport += L"- **Title**: " + item->displayTitle + L"\n";
    debugReport += L"- **Status**: " + item->statusText + L" (" + item->speedEtaStr + L")\n";
    debugReport += L"- **Format Code**: " + std::to_wstring(item->formatCode) + L" (" + item->formatStr + L")\n";
    debugReport += L"- **Save Path**: `" + (item->fullPath.empty() ? L"(In progress)" : item->fullPath) + L"`\n";
    debugReport += L"- **yt-dlp**: " + (ytdlp.localVersion.empty() ? L"MISSING" : (ytdlp.localVersion + L" (" + ytdlp.localPath + L")")) + L"\n";
    debugReport += L"- **Deno**: " + (deno.localVersion.empty() ? L"MISSING" : (deno.localVersion + L" (" + deno.localPath + L")")) + L"\n";
    debugReport += L"- **FFmpeg**: " + (ffmpeg.localVersion.empty() ? L"MISSING" : (ffmpeg.localVersion + L" (" + ffmpeg.localPath + L")")) + L"\n";
    if (!avd.lastCheckError.empty()) debugReport += L"- **AVD Check Status**: ⚠ " + avd.lastCheckError + L"\n";
    if (!ytdlp.lastCheckError.empty()) debugReport += L"- **yt-dlp Check Status**: ⚠ " + ytdlp.lastCheckError + L"\n";
    if (!deno.lastCheckError.empty()) debugReport += L"- **Deno Check Status**: ⚠ " + deno.lastCheckError + L"\n";
    if (!ffmpeg.lastCheckError.empty()) debugReport += L"- **FFmpeg Check Status**: ⚠ " + ffmpeg.lastCheckError + L"\n";
    if (!ytdlp.lastUpdateError.empty()) debugReport += L"- **yt-dlp Update Error**: ⚠ " + ytdlp.lastUpdateError + L"\n";
    if (!deno.lastUpdateError.empty()) debugReport += L"- **Deno Update Error**: ⚠ " + deno.lastUpdateError + L"\n";
    if (!item->errorReason.empty()) {
        debugReport += L"- **Failure Reason**: " + item->errorReason + L"\n";
    }

    Utils::AppEnvironmentHealth health = Utils::ValidateAppEnvironment(item->fullPath.empty() ? L"" : Utils::GetParentDir(item->fullPath));
    debugReport += L"\n#### Environment & Windows Path Health:\n";
    if (!health.HasErrors() && !health.HasWarnings()) {
        debugReport += L"- Status: All paths healthy (No MAX_PATH, DOS reserved names, trailing spaces/periods, or encoding issues)\n";
    } else {
        if (health.HasErrors()) {
            debugReport += L"- Status: PATH ERRORS DETECTED\n";
        } else {
            debugReport += L"- Status: PATH WARNINGS DETECTED\n";
        }
        debugReport += L"```text\n" + health.FormatCombinedReport() + L"```\n";
    }

    debugReport += L"\n#### Activity Log:\n```text\n";
    if (item->logOutput.size() > 4096) {
        debugReport += item->logOutput.substr(item->logOutput.size() - 4096);
    } else {
        debugReport += item->logOutput;
    }
    debugReport += L"\n```\n";

    debugReport += L"\n#### Component Troubleshooting Logs:\n";
    debugReport += L"- **AVD App Log**:\n```text\n" + (avd.logOutput.empty() ? L"(No log recorded)" : avd.logOutput) + L"```\n";
    debugReport += L"- **yt-dlp Log**:\n```text\n" + (ytdlp.logOutput.empty() ? L"(No log recorded)" : ytdlp.logOutput) + L"```\n";
    debugReport += L"- **Deno Log**:\n```text\n" + (deno.logOutput.empty() ? L"(No log recorded)" : deno.logOutput) + L"```\n";
    debugReport += L"- **FFmpeg Log**:\n```text\n" + (ffmpeg.logOutput.empty() ? L"(No log recorded)" : ffmpeg.logOutput) + L"```\n";

    InfoDlgData dlgData;
    dlgData.hDlg = hInfoWnd;
    dlgData.hBtnCopy = hBtnCopy;
    dlgData.hBtnCopyUrl = hBtnCopyUrl;
    dlgData.hBtnCopyDebug = hBtnCopyDebug;
    dlgData.logText = logText;
    dlgData.itemUrl = item->url;
    dlgData.debugReport = debugReport;

    SetWindowSubclass(hInfoWnd, InfoDlgSubclassProc, 1, (DWORD_PTR)&dlgData);

    EnableWindow(hParentWnd, FALSE);
    SetFocus(hBtnClose);

    MSG msg;
    while (IsWindow(hInfoWnd) && GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(hInfoWnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(hParentWnd, TRUE);
    SetForegroundWindow(hParentWnd);
}

// ============================================================================
// 3. COMPONENT STATUS DIALOG (yt-dlp, Deno, FFmpeg)
// ============================================================================

#define WM_AVD_ASYNC_UPDATE_DONE (WM_USER + 105)

struct DepDlgData {
    HWND hDlg = NULL;
    int ctlId = 0;
    HWND hStatus = NULL;
    HWND hLocVer = NULL;
    HWND hRemVer = NULL;
    HWND hBtnCheck = NULL;
    HWND hBtnAction1 = NULL;
    HWND hBtnAction2 = NULL;
    HWND hBtnCopyLog = NULL;
    HWND hBtnClose = NULL;
    HWND hEditLog = NULL;
    DepChecker* pDepChecker = nullptr;
    QueueManager* pQueueMgr = nullptr;
    ConfigManager* pConfigMgr = nullptr;
    bool isUpdating = false;

    void RefreshDisplay();
};

void DepDlgData::RefreshDisplay() {
    if (!pDepChecker) return;
    DepItem item;
    if (ctlId == IDC_BTN_DEP_AVD) item = pDepChecker->GetAvd();
    else if (ctlId == IDC_BTN_DEP_YTDLP) item = pDepChecker->GetYtDlp();
    else if (ctlId == IDC_BTN_DEP_DENO) item = pDepChecker->GetDeno();
    else item = pDepChecker->GetFFmpeg();

    std::wstring statusStr = L"Status: ";
    if (item.state == DepState::Latest) {
        statusStr += L"Green - Up to date (Latest version in use)";
    } else if (item.state == DepState::Outdated) {
        statusStr += L"Yellow - Update available (New version found)";
    } else if (item.state == DepState::Missing) {
        statusStr += L"Red - Missing! (Action required)";
    } else {
        statusStr += L"Checking version...";
    }
    if (!item.lastCheckError.empty() && item.latestVersion.empty()) {
        statusStr += L" [⚠ Online check failed]";
    }
    if (hStatus) SetWindowTextW(hStatus, statusStr.c_str());

    std::wstring locVer = L"Installed Version:  " + (item.localVersion.empty() ? L"Not installed / Not found" : item.localVersion);
    if (hLocVer) SetWindowTextW(hLocVer, locVer.c_str());

    std::wstring remVer;
    if (!item.latestVersion.empty()) {
        remVer = L"Latest Available:   " + item.latestVersion;
        if (!item.lastCheckError.empty()) {
            remVer += L" (Warning: " + item.lastCheckError + L")";
        }
    } else if (pDepChecker->IsChecking()) {
        remVer = L"Latest Available:   Checking online releases...";
    } else if (!item.lastCheckError.empty()) {
        remVer = L"Latest Available:   ⚠ Check failed: " + item.lastCheckError;
    } else {
        remVer = L"Latest Available:   [Click 'Check for Updates' to verify online]";
    }
    if (hRemVer) SetWindowTextW(hRemVer, remVer.c_str());

    if (hEditLog) {
        SetWindowTextW(hEditLog, item.logOutput.c_str());
        int logLen = (int)item.logOutput.length();
        SendMessageW(hEditLog, EM_SETSEL, (WPARAM)logLen, (LPARAM)logLen);
        SendMessageW(hEditLog, EM_SCROLLCARET, 0, 0);
    }

    if (hBtnAction1 && !isUpdating) {
        if (ctlId == IDC_BTN_DEP_YTDLP) {
            if (item.state == DepState::Outdated) {
                EnableWindow(hBtnAction1, TRUE);
                std::wstring btnText = L"Update to " + item.latestVersion;
                SetWindowTextW(hBtnAction1, btnText.c_str());
            } else if (item.state == DepState::Latest) {
                EnableWindow(hBtnAction1, FALSE);
                SetWindowTextW(hBtnAction1, L"Up to date");
            } else if (item.state == DepState::Missing) {
                EnableWindow(hBtnAction1, FALSE);
                SetWindowTextW(hBtnAction1, L"yt-dlp Missing");
            } else {
                EnableWindow(hBtnAction1, FALSE);
                SetWindowTextW(hBtnAction1, L"Check Updates First");
            }
        } else if (ctlId == IDC_BTN_DEP_DENO) {
            if (item.state == DepState::Outdated) {
                EnableWindow(hBtnAction1, TRUE);
                std::wstring btnText = L"Update to " + item.latestVersion;
                SetWindowTextW(hBtnAction1, btnText.c_str());
            } else if (item.state == DepState::Latest) {
                EnableWindow(hBtnAction1, FALSE);
                SetWindowTextW(hBtnAction1, L"Up to date");
            } else if (item.state == DepState::Missing) {
                EnableWindow(hBtnAction1, TRUE);
                SetWindowTextW(hBtnAction1, L"Deno Website...");
            } else {
                EnableWindow(hBtnAction1, FALSE);
                SetWindowTextW(hBtnAction1, L"Check Updates First");
            }
        } else if (ctlId == IDC_BTN_DEP_AVD) {
            if (item.state == DepState::Outdated) {
                EnableWindow(hBtnAction1, TRUE);
                SetWindowTextW(hBtnAction1, L"Download Latest (GitHub)...");
            } else {
                EnableWindow(hBtnAction1, FALSE);
                SetWindowTextW(hBtnAction1, L"Up to date");
            }
        } else if (ctlId == IDC_BTN_DEP_FFMPEG) {
            if (item.state == DepState::Outdated) {
                EnableWindow(hBtnAction1, TRUE);
                SetWindowTextW(hBtnAction1, L"Download Latest (GitHub)...");
            } else if (item.state == DepState::Latest) {
                EnableWindow(hBtnAction1, FALSE);
                SetWindowTextW(hBtnAction1, L"Up to date");
            } else if (item.state == DepState::Missing) {
                EnableWindow(hBtnAction1, TRUE);
                SetWindowTextW(hBtnAction1, L"Download FFmpeg...");
            } else {
                EnableWindow(hBtnAction1, FALSE);
                SetWindowTextW(hBtnAction1, L"Check Updates First");
            }
        }
    }
}

static LRESULT CALLBACK DepDlgSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    DepDlgData* pData = (DepDlgData*)dwRefData;
    switch (uMsg) {
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDCANCEL || id == IDOK) {
                DestroyWindow(hWnd);
                return 0;
            }
            if (pData) {
                if (id == 203) { // Check for Updates (Check only)
                    if (pData->pDepChecker) {
                        if (pData->hBtnCheck) {
                            EnableWindow(pData->hBtnCheck, FALSE);
                            SetWindowTextW(pData->hBtnCheck, L"Checking...");
                        }
                        if (pData->hRemVer) {
                            SetWindowTextW(pData->hRemVer, L"Latest Available:   Connecting to GitHub...");
                        }
                        // Target strictly this single component for instant response
                        pData->pDepChecker->StartCheckSingleAsync(pData->ctlId, hWnd);
                    }
                    return 0;
                } else if (id == 204) { // Copy Log
                    if (pData->hEditLog) {
                        int len = GetWindowTextLengthW(pData->hEditLog);
                        std::vector<wchar_t> buf(len + 1);
                        GetWindowTextW(pData->hEditLog, buf.data(), len + 1);
                        Utils::SetClipboardTextSafe(hWnd, buf.data());
                    }
                    return 0;
                } else if (id == 201) { // Action 1 (Update / Download)
                    if (pData->ctlId == IDC_BTN_DEP_AVD) {
                        ShellExecuteW(hWnd, L"open", L"https://github.com/AnarogTheDragon/Advanced-Video-Downloader/releases/latest", NULL, NULL, SW_SHOWNORMAL);
                        return 0;
                    } else if (pData->ctlId == IDC_BTN_DEP_FFMPEG) {
                        ShellExecuteW(hWnd, L"open", L"https://github.com/GyanD/codexffmpeg/releases/latest", NULL, NULL, SW_SHOWNORMAL);
                        return 0;
                    }

                    // File-lock defense: check for active downloads before in-place self-updating yt-dlp / Deno!
                    int active = pData->pQueueMgr ? pData->pQueueMgr->GetActiveCount() : 0;
                    if (active > 0) {
                        std::wstring msg = L"Active downloads are currently running (" + std::to_wstring(active) + L" active).\n\n"
                                           L"Updating components while downloads are running can cause Windows file-lock errors ('Access Denied') and corrupt downloads.\n\n"
                                           L"Please pause the queue or wait for active downloads to complete before updating.";
                        MessageBoxW(hWnd, msg.c_str(), L"AVD - Cannot Update During Active Downloads", MB_ICONWARNING);
                        return 0;
                    }

                    if (pData->ctlId == IDC_BTN_DEP_YTDLP) {
                        pData->isUpdating = true;
                        if (pData->hBtnAction1) {
                            EnableWindow(pData->hBtnAction1, FALSE);
                            SetWindowTextW(pData->hBtnAction1, L"Updating in background...");
                        }
                        if (pData->pDepChecker) {
                            pData->pDepChecker->RunYtDlpUpdateAsync(hWnd, WM_AVD_ASYNC_UPDATE_DONE);
                        }
                        return 0;
                    } else if (pData->ctlId == IDC_BTN_DEP_DENO) {
                        auto denoItem = pData->pDepChecker->GetDeno();
                        if (denoItem.state == DepState::Missing) {
                            ShellExecuteW(hWnd, L"open", L"https://deno.com", NULL, NULL, SW_SHOWNORMAL);
                            return 0;
                        }
                        pData->isUpdating = true;
                        if (pData->hBtnAction1) {
                            EnableWindow(pData->hBtnAction1, FALSE);
                            SetWindowTextW(pData->hBtnAction1, L"Updating in background...");
                        }
                        if (pData->pDepChecker) {
                            pData->pDepChecker->RunDenoUpgradeAsync(hWnd, WM_AVD_ASYNC_UPDATE_DONE);
                        }
                        return 0;
                    }
                } else if (id == 202) { // Action 2 (Release pages)
                    if (pData->ctlId == IDC_BTN_DEP_AVD) {
                        ShellExecuteW(hWnd, L"open", L"https://github.com/AnarogTheDragon/Advanced-Video-Downloader/releases", NULL, NULL, SW_SHOWNORMAL);
                        return 0;
                    } else if (pData->ctlId == IDC_BTN_DEP_YTDLP) {
                        ShellExecuteW(hWnd, L"open", L"https://github.com/yt-dlp/yt-dlp/releases", NULL, NULL, SW_SHOWNORMAL);
                        return 0;
                    } else if (pData->ctlId == IDC_BTN_DEP_DENO) {
                        ShellExecuteW(hWnd, L"open", L"https://github.com/denoland/deno/releases", NULL, NULL, SW_SHOWNORMAL);
                        return 0;
                    } else if (pData->ctlId == IDC_BTN_DEP_FFMPEG) {
                        ShellExecuteW(hWnd, L"open", L"https://ffmpeg.org/download.html", NULL, NULL, SW_SHOWNORMAL);
                        return 0;
                    }
                }
            }
            break;
        }

        case (WM_USER + 104): { // WM_AVD_DEP_UPDATE from background check
            if (pData) {
                pData->RefreshDisplay();
                if (pData->hBtnCheck) {
                    EnableWindow(pData->hBtnCheck, TRUE);
                    SetWindowTextW(pData->hBtnCheck, L"Check for Updates");
                }
            }
            return 0;
        }

        case WM_AVD_ASYNC_UPDATE_DONE: {
            if (pData) {
                pData->isUpdating = false;
                bool ok = (wParam != 0);
                std::wstring outStr = pData->pDepChecker ? pData->pDepChecker->GetLastUpdateOutput() : L"";

                if (ok) {
                    std::wstring msg = L"Update finished successfully:\n\n" + outStr;
                    MessageBoxW(hWnd, msg.c_str(), L"AVD - Update Complete", MB_ICONINFORMATION);
                } else {
                    std::wstring msg = L"Update process finished with notice/error:\n\n" + (outStr.empty() ? L"Process returned an error or timed out." : outStr);
                    MessageBoxW(hWnd, msg.c_str(), L"AVD - Update Result", MB_ICONWARNING);
                }
                if (pData->hBtnCheck) {
                    EnableWindow(pData->hBtnCheck, TRUE);
                    SetWindowTextW(pData->hBtnCheck, L"Check for Updates");
                }
                pData->RefreshDisplay();
            }
            return 0;
        }

        case WM_CLOSE: {
            DestroyWindow(hWnd);
            return 0;
        }

        case WM_DESTROY: {
            Dialogs::g_hActiveDepDlg = NULL;
            RemoveWindowSubclass(hWnd, DepDlgSubclassProc, 1);
            return 0;
        }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void ShowComponentStatusDialog(HWND hParentWnd, HINSTANCE hInstance, int ctlId, DepChecker& depChecker, ConfigManager& configMgr, QueueManager& queueMgr, HFONT hFontNormal, HFONT hFontBold, HFONT hFontMonospace) {
    DepItem item;
    std::wstring dlgTitle;
    std::wstring compHeader;
    std::wstring roleDesc;
    std::wstring act1Text;
    std::wstring act2Text;

    if (ctlId == IDC_BTN_DEP_AVD) {
        item = depChecker.GetAvd();
        dlgTitle = L"AVD - Application Version & Update Status";
        compHeader = L"AVD - Advanced Video Downloader (AVD.exe v" AVD_VERSION_WSTR L")";
        roleDesc = L"AVD is a lightweight, portable native Windows GUI frontend built with C++17 and Win32/GDI APIs. Configuration and download history persist strictly to local config.ini and history.ini files next to AVD.exe.\r\n\r\nUse 'Check for Updates' to query GitHub releases for new AVD application builds.";
        act1Text = (item.state == DepState::Outdated) ? L"Download Latest (GitHub)..." : L"Up to date";
        act2Text = L"GitHub Releases...";
    } else if (ctlId == IDC_BTN_DEP_YTDLP) {
        item = depChecker.GetYtDlp();
        dlgTitle = L"AVD - yt-dlp Core Engine Status";
        compHeader = L"yt-dlp Core Downloader Engine (yt-dlp.exe)";
        roleDesc = L"yt-dlp is the main media extraction engine used by AVD. It downloads videos and audio streams from YouTube, Twitter/X, and thousands of supported websites, handling format selection, playlist parsing, and direct video streaming.\r\n\r\nKeeping yt-dlp up to date is critical because streaming services frequently change their anti-bot algorithms and video extraction endpoints.";
        act1Text = (item.state == DepState::Outdated) ? (L"Update to " + item.latestVersion) : L"Up to date";
        act2Text = L"GitHub Releases...";
    } else if (ctlId == IDC_BTN_DEP_DENO) {
        item = depChecker.GetDeno();
        dlgTitle = L"AVD - Deno JavaScript Runtime Status";
        compHeader = L"Deno JavaScript Runtime (deno.exe)";
        roleDesc = L"Deno is required by yt-dlp to solve YouTube's n-sig anti-bot JavaScript challenges. Without Deno or a JavaScript runtime, YouTube may throttle download speeds or block requests with HTTP 403 Forbidden errors.\r\n\r\nDeno should be placed in the AVD folder or in your Windows system PATH.";
        act1Text = (item.state == DepState::Outdated) ? (L"Update to " + item.latestVersion) : ((item.state == DepState::Missing) ? L"Deno Website..." : L"Up to date");
        act2Text = L"GitHub Releases...";
    } else {
        item = depChecker.GetFFmpeg();
        dlgTitle = L"AVD - FFmpeg Media Processor Status";
        compHeader = L"FFmpeg Media Processor (ffmpeg.exe)";
        roleDesc = L"FFmpeg is used by yt-dlp to merge separate high-resolution video streams (1080p, 1440p, 4K) and audio tracks into single MP4 files. It is also used to process .m3u8 HLS streams and extract audio files (MP3, WAV, AAC, OPUS).\r\n\r\nFFmpeg can be placed in the AVD folder or in your Windows system PATH.";
        act1Text = (item.state == DepState::Outdated) ? L"Download Latest (GitHub)..." : ((item.state == DepState::Missing) ? L"Download FFmpeg..." : L"Up to date");
        act2Text = L"FFmpeg Official Site...";
    }

    int clientW = 670;
    int clientH = 515;

    RECT rcDlg = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rcDlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
    int winW = rcDlg.right - rcDlg.left;
    int winH = rcDlg.bottom - rcDlg.top;

    RECT rcMain;
    GetWindowRect(hParentWnd, &rcMain);
    int px = rcMain.left + ((rcMain.right - rcMain.left) - winW) / 2;
    int py = rcMain.top + ((rcMain.bottom - rcMain.top) - winH) / 2;

    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"#32770",
        dlgTitle.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        px, py, winW, winH,
        hParentWnd, NULL, hInstance, NULL
    );
    Dialogs::g_hActiveDepDlg = hDlg;

    // Component Title Header
    HWND hHeader = CreateWindowExW(0, L"STATIC", compHeader.c_str(),
                                  WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                  18, 14, clientW - 36, 22, hDlg, NULL, hInstance, NULL);
    SendMessageW(hHeader, WM_SETFONT, (WPARAM)hFontBold, TRUE);

    // Status Line
    std::wstring statusStr = L"Status: ";
    if (item.state == DepState::Latest) {
        statusStr += L"Green - Up to date (Latest version in use)";
    } else if (item.state == DepState::Outdated) {
        statusStr += L"Yellow - Update available (New version found)";
    } else if (item.state == DepState::Missing) {
        statusStr += L"Red - Missing! (Action required)";
    } else {
        statusStr += L"Checking version...";
    }
    if (!item.lastCheckError.empty() && item.latestVersion.empty()) {
        statusStr += L" [⚠ Online check failed]";
    }
    HWND hStatus = CreateWindowExW(0, L"STATIC", statusStr.c_str(),
                                  WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                  18, 38, clientW - 36, 18, hDlg, NULL, hInstance, NULL);
    SendMessageW(hStatus, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Installed Version
    std::wstring locVer = L"Installed Version:  " + (item.localVersion.empty() ? L"Not installed / Not found" : item.localVersion);
    HWND hLocVer = CreateWindowExW(0, L"STATIC", locVer.c_str(),
                                   WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                   18, 58, clientW - 36, 18, hDlg, NULL, hInstance, NULL);
    SendMessageW(hLocVer, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Latest Remote Version
    std::wstring remVer;
    if (!item.latestVersion.empty()) {
        remVer = L"Latest Available:   " + item.latestVersion;
        if (!item.lastCheckError.empty()) {
            remVer += L" (Warning: " + item.lastCheckError + L")";
        }
    } else if (depChecker.IsChecking()) {
        remVer = L"Latest Available:   Checking online releases...";
    } else if (!item.lastCheckError.empty()) {
        remVer = L"Latest Available:   ⚠ Check failed: " + item.lastCheckError;
    } else {
        remVer = L"Latest Available:   [Click 'Check for Updates' to verify online]";
    }
    HWND hRemVer = CreateWindowExW(0, L"STATIC", remVer.c_str(),
                                   WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                   18, 78, clientW - 36, 18, hDlg, NULL, hInstance, NULL);
    SendMessageW(hRemVer, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Binary Path
    std::wstring locDesc;
    if (item.hasBoth) {
        locDesc = L" [Program Folder (Priority: System PATH ignored)]";
    } else if (item.inProgramFolder) {
        if (item.isSubfolder) {
            locDesc = L" [AVD Subfolder: " + item.parentDir + L"]";
        } else {
            locDesc = L" [Program Folder]";
        }
    } else if (item.inSystemPath) {
        locDesc = L" [System PATH]";
    } else {
        locDesc = L" (Not found in program folder or system PATH)";
    }
    if (item.candidateCount > 1) {
        locDesc += L" (Selected 1 of " + std::to_wstring(item.candidateCount) + L" copies in AVD)";
    }
    std::wstring binPath = L"Location: " + (item.localPath.empty() ? L"(Not found)" : item.localPath) + locDesc;
    HWND hPath = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", binPath.c_str(),
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP,
                                 18, 100, clientW - 36, 23, hDlg, NULL, hInstance, NULL);
    SendMessageW(hPath, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Role Description Group / Edit with vertical scrolling support and full height
    HWND hDesc = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", roleDesc.c_str(),
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_TABSTOP,
                                 18, 126, clientW - 36, 82, hDlg, NULL, hInstance, NULL);
    SendMessageW(hDesc, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Log Section Header
    HWND hLogLbl = CreateWindowExW(0, L"STATIC", L"Activity & Update Troubleshooting Log:",
                                  WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                  18, 216, clientW - 36, 18, hDlg, NULL, hInstance, NULL);
    SendMessageW(hLogLbl, WM_SETFONT, (WPARAM)hFontBold, TRUE);

    // Multiline Log Box
    HWND hEditLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", item.logOutput.c_str(),
                                    WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_TABSTOP,
                                    18, 238, clientW - 36, 218, hDlg, (HMENU)101, hInstance, NULL);
    SendMessageW(hEditLog, WM_SETFONT, (WPARAM)hFontMonospace, TRUE);
    int logLen = (int)item.logOutput.length();
    SendMessageW(hEditLog, EM_SETSEL, (WPARAM)logLen, (LPARAM)logLen);
    SendMessageW(hEditLog, EM_SCROLLCARET, 0, 0);

    // Bottom Action Buttons at y=466, h=32 (Wide buttons with balanced spacing to prevent label truncation)
    HWND hBtnCheck = CreateWindowExW(0, L"BUTTON", L"Check for Updates",
                                     WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                                     18, 466, 130, 32, hDlg, (HMENU)203, hInstance, NULL);
    SendMessageW(hBtnCheck, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnAct1 = CreateWindowExW(0, L"BUTTON", act1Text.c_str(),
                                    WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                                    156, 466, 165, 32, hDlg, (HMENU)201, hInstance, NULL);
    SendMessageW(hBtnAct1, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnAct2 = CreateWindowExW(0, L"BUTTON", act2Text.c_str(),
                                    WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                                    329, 466, 150, 32, hDlg, (HMENU)202, hInstance, NULL);
    SendMessageW(hBtnAct2, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnCopyLog = CreateWindowExW(0, L"BUTTON", L"📋 Copy Log",
                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                                       487, 466, 95, 32, hDlg, (HMENU)204, hInstance, NULL);
    SendMessageW(hBtnCopyLog, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    HWND hBtnClose = CreateWindowExW(0, L"BUTTON", L"Close",
                                     WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
                                     590, 466, 62, 32, hDlg, (HMENU)IDCANCEL, hInstance, NULL);
    SendMessageW(hBtnClose, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

    // Enable/disable Update Button based on state
    if (item.state != DepState::Outdated) {
        if (ctlId == IDC_BTN_DEP_YTDLP || item.state == DepState::Latest) {
            EnableWindow(hBtnAct1, FALSE);
        }
    }

    DepDlgData dlgData;
    dlgData.hDlg = hDlg;
    dlgData.ctlId = ctlId;
    dlgData.hStatus = hStatus;
    dlgData.hLocVer = hLocVer;
    dlgData.hRemVer = hRemVer;
    dlgData.hBtnCheck = hBtnCheck;
    dlgData.hBtnAction1 = hBtnAct1;
    dlgData.hBtnAction2 = hBtnAct2;
    dlgData.hBtnCopyLog = hBtnCopyLog;
    dlgData.hBtnClose = hBtnClose;
    dlgData.hEditLog = hEditLog;
    dlgData.pDepChecker = &depChecker;
    dlgData.pQueueMgr = &queueMgr;
    dlgData.pConfigMgr = &configMgr;

    SetWindowSubclass(hDlg, DepDlgSubclassProc, 1, (DWORD_PTR)&dlgData);

    EnableWindow(hParentWnd, FALSE);
    SetFocus(hBtnClose);

    MSG msg;
    while (IsWindow(hDlg) && GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(hParentWnd, TRUE);
    SetForegroundWindow(hParentWnd);
}

} // namespace Dialogs
