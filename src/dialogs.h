#pragma once

#include <windows.h>
#include <string>
#include "queue_manager.h"
#include "dep_checker.h"
#include "config.h"

namespace Dialogs {

extern HWND g_hActiveDepDlg;

// Displays modal Rename dialog. Returns true if user confirmed and item was renamed.
bool ShowRenameDialog(HWND hParentWnd, HINSTANCE hInstance, int itemId, QueueManager& queueMgr, HFONT hFontNormal);

// Displays modal Download Details & Activity Log window.
void ShowInfoDialog(HWND hParentWnd, HINSTANCE hInstance, int itemId, QueueManager& queueMgr, DepChecker& depChecker, HFONT hFontNormal, HFONT hFontBold, HFONT hFontMonospace);

// Displays modal Component Status dialog (yt-dlp, deno, ffmpeg).
void ShowComponentStatusDialog(HWND hParentWnd, HINSTANCE hInstance, int ctlId, DepChecker& depChecker, ConfigManager& configMgr, QueueManager& queueMgr, HFONT hFontNormal, HFONT hFontBold, HFONT hFontMonospace);

} // namespace Dialogs
