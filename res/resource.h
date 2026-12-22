#pragma once

#define AVD_VERSION_MAJOR   1
#define AVD_VERSION_MINOR   0
#define AVD_VERSION_PATCH   3
#define AVD_VERSION_BUILD   0
#define AVD_VERSION_CSV     1,0,3,0
#define AVD_VERSION_FULL    "1.0.3.0"
#define AVD_VERSION_SHORT   "1.0.3"
#define AVD_WIDE_IMPL(x)    L##x
#define AVD_WIDE(x)         AVD_WIDE_IMPL(x)
#define AVD_VERSION_WSTR    AVD_WIDE(AVD_VERSION_SHORT)

#define IDI_APP_ICON        101
#define IDR_ACCELERATOR1    102

#define IDM_ABOUT           103
#define IDM_EXIT            104

#define ID_ACCEL_CTRLV      201

// Shared Component & Application Update Badge IDs
#define IDC_BTN_DEP_YTDLP        1040
#define IDC_BTN_DEP_DENO         1041
#define IDC_BTN_DEP_FFMPEG       1042
#define IDC_BTN_CHECK_UPDATES    1043
#define IDC_BTN_DEP_AVD          1044

// Shared Component & Self-Update Window Messages
#define WM_AVD_DEP_UPDATE        (WM_USER + 104)
#define WM_AVD_COMP_OP_DONE      (WM_USER + 106)
#define WM_AVD_AUTO_INSTALL_DONE (WM_USER + 107)
