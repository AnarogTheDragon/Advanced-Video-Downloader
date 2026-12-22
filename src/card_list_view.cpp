#define UNICODE
#define _UNICODE

#include "card_list_view.h"
#include "utils.h"
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <sstream>

const wchar_t CARD_LIST_CLASS_NAME[] = L"AVD_CardListView";

CardListView::CardListView() {
}

CardListView::~CardListView() {
    if (m_hFontTitle) DeleteObject(m_hFontTitle);
    if (m_hFontSub) DeleteObject(m_hFontSub);
    if (m_hFontBadge) DeleteObject(m_hFontBadge);
    if (m_hFontButton) DeleteObject(m_hFontButton);
    if (m_hTooltip && IsWindow(m_hTooltip)) DestroyWindow(m_hTooltip);
}

bool CardListView::RegisterCardClass(HINSTANCE hInstance) {
    WNDCLASSEXW wc = { 0 };
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = CardListView::WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = NULL; // Handled in WM_PAINT
    wc.lpszClassName = CARD_LIST_CLASS_NAME;

    return (RegisterClassExW(&wc) != 0);
}

HWND CardListView::Create(HWND hParent, HINSTANCE hInstance, int x, int y, int w, int h, int id) {
    m_hParent = hParent;
    m_hInstance = hInstance;

    m_hFontTitle = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    m_hFontSub = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    m_hFontBadge = CreateFontW(-11, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    m_hFontButton = CreateFontW(-12, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    m_hWnd = CreateWindowExW(
        WS_EX_CLIENTEDGE,
        CARD_LIST_CLASS_NAME,
        L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN,
        x, y, w, h,
        hParent,
        (HMENU)(INT_PTR)id,
        hInstance,
        this
    );

    if (m_hWnd) {
        m_hTooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASS, NULL,
                                     WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP | TTS_BALLOON,
                                     CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                     m_hWnd, NULL, hInstance, NULL);
        if (m_hTooltip) {
            SetWindowPos(m_hTooltip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            SendMessageW(m_hTooltip, TTM_SETMAXTIPWIDTH, 0, 380);
            SendMessageW(m_hTooltip, TTM_SETTITLEW, TTI_INFO, (LPARAM)L"AVD Card Action");
            TOOLINFOW ti = { 0 };
            ti.cbSize = sizeof(TOOLINFOW);
            ti.uFlags = TTF_TRACK | TTF_ABSOLUTE;
            ti.hwnd = m_hWnd;
            ti.uId = 1;
            if (!SendMessageW(m_hTooltip, TTM_ADDTOOL, 0, (LPARAM)&ti)) {
                ti.cbSize = TTTOOLINFOW_V1_SIZE;
                SendMessageW(m_hTooltip, TTM_ADDTOOL, 0, (LPARAM)&ti);
            }
        }
    }

    return m_hWnd;
}

void CardListView::SetQueueManager(QueueManager* pMgr) {
    m_pQueueMgr = pMgr;
    Refresh();
}

void CardListView::Refresh() {
    UpdateScrollInfo();
    if (m_hWnd) {
        InvalidateRect(m_hWnd, NULL, FALSE);
    }
}

void CardListView::RefreshItem(int itemId) {
    if (!m_pQueueMgr || !m_hWnd) return;
    auto items = m_pQueueMgr->GetAllItemSnapshots();
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].id == itemId) {
            RECT rcClient;
            GetClientRect(m_hWnd, &rcClient);
            int y = (int)i * m_rowHeight - m_scrollY;
            RECT rcItem = { 0, y, rcClient.right, y + m_rowHeight };
            InvalidateRect(m_hWnd, &rcItem, FALSE);
            return;
        }
    }
    Refresh();
}

LRESULT CALLBACK CardListView::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    CardListView* pThis = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW* pCreate = (CREATESTRUCTW*)lParam;
        pThis = (CardListView*)pCreate->lpCreateParams;
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
        pThis->m_hWnd = hWnd;
    } else {
        pThis = (CardListView*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    }

    if (pThis) {
        return pThis->HandleMessage(hWnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

LRESULT CardListView::HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT:
            OnPaint(hWnd);
            return 0;

        case WM_ERASEBKGND:
            return 1; // Prevent flicker

        case WM_SIZE:
            UpdateScrollInfo();
            InvalidateRect(hWnd, NULL, FALSE);
            return 0;

        case WM_VSCROLL:
            OnVScroll(hWnd, wParam);
            return 0;

        case WM_MOUSEWHEEL: {
            short delta = GET_WHEEL_DELTA_WPARAM(wParam);
            int scrollLines = 3;
            m_scrollY -= (delta / WHEEL_DELTA) * (m_rowHeight / 2) * scrollLines;
            UpdateScrollInfo();
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hWnd, &pt);
            OnMouseMove(hWnd, pt.x, pt.y);
            InvalidateRect(hWnd, NULL, FALSE);
            return 0;
        }

        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            OnMouseMove(hWnd, x, y);
            return 0;
        }

        case WM_MOUSELEAVE: {
            m_trackingMouse = false;
            if (m_hoverItemIdx != -1 || m_hoverBtnType != CardButtonType::None) {
                m_hoverItemIdx = -1;
                m_hoverBtnType = CardButtonType::None;
                UpdateButtonTooltip();
                InvalidateRect(hWnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            OnLButtonDown(hWnd, x, y);
            return 0;
        }

        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            OnLButtonUp(hWnd, x, y);
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            OnLButtonDblClk(hWnd, x, y);
            return 0;
        }

        case WM_RBUTTONUP: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            OnRButtonUp(hWnd, x, y);
            return 0;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                if (m_hoverBtnType != CardButtonType::None) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
            }
            break;
        }

        case WM_DESTROY: {
            if (m_hTooltip && IsWindow(m_hTooltip)) {
                DestroyWindow(m_hTooltip);
            }
            m_hTooltip = NULL;
            m_hWnd = NULL;
            return 0;
        }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

void CardListView::UpdateScrollInfo() {
    if (!m_hWnd) return;

    RECT rcClient;
    GetClientRect(m_hWnd, &rcClient);
    int clientH = rcClient.bottom - rcClient.top;

    int totalItems = m_pQueueMgr ? (int)m_pQueueMgr->GetAllItems().size() : 0;
    int totalH = totalItems * m_rowHeight + m_cardMargin;

    int maxScroll = totalH - clientH;
    if (maxScroll < 0) maxScroll = 0;

    if (m_scrollY > maxScroll) m_scrollY = maxScroll;
    if (m_scrollY < 0) m_scrollY = 0;

    SCROLLINFO si = { 0 };
    si.cbSize = sizeof(si);
    si.fMask = SIF_PAGE | SIF_RANGE | SIF_POS;
    si.nMin = 0;
    si.nMax = totalH;
    si.nPage = clientH;
    si.nPos = m_scrollY;
    SetScrollInfo(m_hWnd, SB_VERT, &si, TRUE);
}

void CardListView::OnVScroll(HWND hWnd, WPARAM wParam) {
    int action = LOWORD(wParam);
    SCROLLINFO si = { 0 };
    si.cbSize = sizeof(si);
    si.fMask = SIF_TRACKPOS;
    GetScrollInfo(hWnd, SB_VERT, &si);
    int pos = si.nTrackPos;

    RECT rcClient;
    GetClientRect(hWnd, &rcClient);
    int clientH = rcClient.bottom - rcClient.top;

    int totalItems = m_pQueueMgr ? (int)m_pQueueMgr->GetAllItemSnapshots().size() : 0;
    int totalH = totalItems * m_rowHeight + m_cardMargin;
    int maxScroll = totalH - clientH;
    if (maxScroll < 0) maxScroll = 0;

    switch (action) {
        case SB_LINEUP: m_scrollY -= m_rowHeight / 2; break;
        case SB_LINEDOWN: m_scrollY += m_rowHeight / 2; break;
        case SB_PAGEUP: m_scrollY -= clientH; break;
        case SB_PAGEDOWN: m_scrollY += clientH; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: m_scrollY = pos; break;
    }

    if (m_scrollY < 0) m_scrollY = 0;
    if (m_scrollY > maxScroll) m_scrollY = maxScroll;

    SetScrollPos(hWnd, SB_VERT, m_scrollY, TRUE);
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hWnd, &pt);
    OnMouseMove(hWnd, pt.x, pt.y);
    InvalidateRect(hWnd, NULL, FALSE);
}

int CardListView::GetItemIndexAt(int y) {
    int virtualY = y + m_scrollY;
    if (virtualY < 0) return -1;
    int idx = virtualY / m_rowHeight;
    if (!m_pQueueMgr) return -1;
    int count = (int)m_pQueueMgr->GetAllItems().size();
    if (idx >= 0 && idx < count) return idx;
    return -1;
}

CardButtonRects CardListView::ComputeButtonRects(const RECT& rcCard, const QueueItemSnapshot& item) const {
    CardButtonRects r = { {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0} };
    int btnTop = rcCard.bottom - 28;
    int btnBottom = rcCard.bottom - 4;
    int curRight = rcCard.right - 10;

    auto AllocBtn = [&](RECT& outRect, int width) {
        outRect = { curRight - width, btnTop, curRight, btnBottom };
        curRight -= (width + 6);
    };

    if (item.status == ItemStatus::Completed) {
        // Completed: Delete (disk+list), Remove (list only), Play, Folder, Rename, Info, Copy
        AllocBtn(r.rcDelete, 62);      // Delete (file + list)
        AllocBtn(r.rcRemove, 68);      // Remove (list only)
        AllocBtn(r.rcPlay, 54);        // Play
        AllocBtn(r.rcOpen, 60);        // Folder
        AllocBtn(r.rcRename, 64);      // Rename
        AllocBtn(r.rcInfo, 50);        // Info
        AllocBtn(r.rcCopyUrl, 58);     // Copy
    } else if (item.status == ItemStatus::Downloading) {
        // Downloading: Cancel, Info, Copy
        AllocBtn(r.rcCancelRetry, 64); // Cancel
        AllocBtn(r.rcInfo, 50);        // Info
        AllocBtn(r.rcCopyUrl, 58);     // Copy
    } else if (item.status == ItemStatus::Queued) {
        // Queued: Remove, Cancel, Copy
        AllocBtn(r.rcRemove, 68);      // Remove
        AllocBtn(r.rcCancelRetry, 64); // Cancel
        AllocBtn(r.rcCopyUrl, 58);     // Copy
    } else {
        // Failed or Canceled: Remove (list only), Retry, Info, Copy
        AllocBtn(r.rcRemove, 68);      // Remove
        AllocBtn(r.rcCancelRetry, 60); // Retry
        AllocBtn(r.rcInfo, 50);        // Info
        AllocBtn(r.rcCopyUrl, 58);     // Copy
    }

    return r;
}

CardButtonType CardListView::GetButtonAt(int itemIndex, int x, int y, RECT* outBtnRect) {
    if (!m_pQueueMgr) return CardButtonType::None;
    auto items = m_pQueueMgr->GetAllItemSnapshots();
    if (itemIndex < 0 || itemIndex >= (int)items.size()) return CardButtonType::None;

    const auto& item = items[itemIndex];
    RECT rcClient;
    GetClientRect(m_hWnd, &rcClient);

    int cardTop = itemIndex * m_rowHeight - m_scrollY + m_cardMargin;
    RECT rcCard = { 10, cardTop, rcClient.right - 10, cardTop + m_cardHeight };

    CardButtonRects rects = ComputeButtonRects(rcCard, item);

    POINT pt = { x, y };
    auto CheckHit = [&](const RECT& rc) {
        return (!IsRectEmpty(&rc) && PtInRect(&rc, pt));
    };

    if (CheckHit(rects.rcDelete)) {
        if (outBtnRect) *outBtnRect = rects.rcDelete;
        return CardButtonType::Delete;
    }
    if (CheckHit(rects.rcRemove)) {
        if (outBtnRect) *outBtnRect = rects.rcRemove;
        return CardButtonType::Remove;
    }
    if (CheckHit(rects.rcCancelRetry)) {
        if (outBtnRect) *outBtnRect = rects.rcCancelRetry;
        return CardButtonType::CancelRetry;
    }
    if (CheckHit(rects.rcInfo)) {
        if (outBtnRect) *outBtnRect = rects.rcInfo;
        return CardButtonType::Info;
    }
    if (CheckHit(rects.rcCopyUrl)) {
        if (outBtnRect) *outBtnRect = rects.rcCopyUrl;
        return CardButtonType::CopyUrl;
    }
    if (CheckHit(rects.rcRename)) {
        if (outBtnRect) *outBtnRect = rects.rcRename;
        return CardButtonType::Rename;
    }
    if (CheckHit(rects.rcOpen)) {
        if (outBtnRect) *outBtnRect = rects.rcOpen;
        return CardButtonType::Open;
    }
    if (CheckHit(rects.rcPlay)) {
        if (outBtnRect) *outBtnRect = rects.rcPlay;
        return CardButtonType::Play;
    }

    return CardButtonType::None;
}

void CardListView::OnMouseMove(HWND hWnd, int x, int y) {
    if (!m_trackingMouse) {
        TRACKMOUSEEVENT tme = { sizeof(tme) };
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hWnd;
        TrackMouseEvent(&tme);
        m_trackingMouse = true;
    }

    int itemIdx = GetItemIndexAt(y);
    CardButtonType btnType = CardButtonType::None;
    if (itemIdx >= 0) {
        btnType = GetButtonAt(itemIdx, x, y);
    }

    if (itemIdx != m_hoverItemIdx || btnType != m_hoverBtnType) {
        m_hoverItemIdx = itemIdx;
        m_hoverBtnType = btnType;
        UpdateButtonTooltip();
        InvalidateRect(hWnd, NULL, FALSE);
    }
}

void CardListView::UpdateButtonTooltip() {
    if (!m_hTooltip) return;
    TOOLINFOW ti = { 0 };
    ti.cbSize = sizeof(TOOLINFOW);
    ti.hwnd = m_hWnd;
    ti.uId = 1;

    if (m_hoverBtnType == CardButtonType::None || m_hoverItemIdx < 0) {
        SendMessageW(m_hTooltip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti);
        ti.cbSize = TTTOOLINFOW_V1_SIZE;
        SendMessageW(m_hTooltip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti);
        return;
    }

    std::wstring tip;
    switch (m_hoverBtnType) {
        case CardButtonType::Play:
            tip = L"Play Video (Default Player)\nOpens this finished video/audio file in your system's default media player (e.g. MPC-HC, VLC).";
            break;
        case CardButtonType::Open:
            tip = L"Open Containing Folder\nOpens Windows Explorer with this video file highlighted.";
            break;
        case CardButtonType::Rename:
            tip = L"Rename File\nSafely renames this file on disk and updates history.";
            break;
        case CardButtonType::CopyUrl:
            tip = L"Copy Video Link\nCopies the original video/audio URL directly to your clipboard.";
            break;
        case CardButtonType::Info:
            tip = L"Info & Activity Log\nView media details, target path, and complete yt-dlp activity log.";
            break;
        case CardButtonType::CancelRetry: {
            if (m_pQueueMgr) {
                auto items = m_pQueueMgr->GetAllItemSnapshots();
                if (m_hoverItemIdx < (int)items.size()) {
                    const auto& item = items[m_hoverItemIdx];
                    if (item.status == ItemStatus::Downloading) {
                        tip = L"Cancel Download\nCancels the active download and marks it as Canceled so you can Retry it later.";
                    } else if (item.status == ItemStatus::Queued) {
                        tip = L"Cancel Download\nMarks this queued item as Canceled without removing it from the list.";
                    } else {
                        tip = L"Retry Download\nRestarts downloading this video link from scratch.";
                    }
                }
            }
            if (tip.empty()) tip = L"Cancel or Retry Download";
            break;
        }
        case CardButtonType::Remove: {
            tip = L"Remove from List\nClears this entry from the list while keeping any downloaded file safely on your device.";
            break;
        }
        case CardButtonType::Delete: {
            tip = L"Delete File & Remove\nPermanently deletes the downloaded file from your device and removes it from the list.";
            break;
        }
        default:
            break;
    }

    if (!tip.empty()) {
        ti.lpszText = (LPWSTR)tip.c_str();
        SendMessageW(m_hTooltip, TTM_UPDATETIPTEXT, 0, (LPARAM)&ti);
        ti.cbSize = TTTOOLINFOW_V1_SIZE;
        SendMessageW(m_hTooltip, TTM_UPDATETIPTEXT, 0, (LPARAM)&ti);

        POINT pt;
        GetCursorPos(&pt);
        SendMessageW(m_hTooltip, TTM_TRACKPOSITION, 0, MAKELPARAM(pt.x + 16, pt.y + 18));
        ti.cbSize = sizeof(TOOLINFOW);
        if (!SendMessageW(m_hTooltip, TTM_TRACKACTIVATE, TRUE, (LPARAM)&ti)) {
            ti.cbSize = TTTOOLINFOW_V1_SIZE;
            SendMessageW(m_hTooltip, TTM_TRACKACTIVATE, TRUE, (LPARAM)&ti);
        }
    } else {
        SendMessageW(m_hTooltip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti);
        ti.cbSize = TTTOOLINFOW_V1_SIZE;
        SendMessageW(m_hTooltip, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti);
    }
}

void CardListView::OnLButtonDown(HWND hWnd, int x, int y) {
    SetFocus(hWnd);
    int itemIdx = GetItemIndexAt(y);
    if (itemIdx >= 0) {
        CardButtonType btnType = GetButtonAt(itemIdx, x, y);
        m_pressedItemIdx = itemIdx;
        m_pressedBtnType = btnType;
        SetCapture(hWnd);
        InvalidateRect(hWnd, NULL, FALSE);
    }
}

void CardListView::OnLButtonUp(HWND hWnd, int x, int y) {
    if (GetCapture() == hWnd) {
        ReleaseCapture();
    }

    int itemIdx = GetItemIndexAt(y);
    CardButtonType btnType = CardButtonType::None;
    if (itemIdx >= 0) {
        btnType = GetButtonAt(itemIdx, x, y);
    }

    int clickedItem = m_pressedItemIdx;
    CardButtonType clickedBtn = m_pressedBtnType;

    m_pressedItemIdx = -1;
    m_pressedBtnType = CardButtonType::None;
    InvalidateRect(hWnd, NULL, FALSE);

    if (clickedItem >= 0 && clickedItem == itemIdx && clickedBtn == btnType && clickedBtn != CardButtonType::None) {
        if (!m_pQueueMgr) return;
        auto items = m_pQueueMgr->GetAllItemSnapshots();
        if (clickedItem >= (int)items.size()) return;
        int itemId = items[clickedItem].id;

        switch (clickedBtn) {
            case CardButtonType::Play:
                SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_PLAY, 0), (LPARAM)itemId);
                break;
            case CardButtonType::Open:
                SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_OPEN, 0), (LPARAM)itemId);
                break;
            case CardButtonType::Rename:
                SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_RENAME, 0), (LPARAM)itemId);
                break;
            case CardButtonType::CopyUrl: {
                const auto& itm = items[clickedItem];
                if (!itm.url.empty()) {
                    Utils::SetClipboardTextSafe(m_hWnd, itm.url);
                    m_copiedItemId = itm.id;
                    m_copiedTime = GetTickCount();
                    InvalidateRect(m_hWnd, NULL, FALSE);
                    MessageBeep(MB_OK);
                    SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_COPY_URL, 0), (LPARAM)itemId);
                }
                break;
            }
            case CardButtonType::Info:
                SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_INFO, 0), (LPARAM)itemId);
                break;
            case CardButtonType::CancelRetry: {
                const auto& itm = items[clickedItem];
                if (itm.status == ItemStatus::Downloading || itm.status == ItemStatus::Queued) {
                    SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_CANCEL, 0), (LPARAM)itemId);
                } else {
                    SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_RETRY, 0), (LPARAM)itemId);
                }
                break;
            }
            case CardButtonType::Remove:
                SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_REMOVE, 0), (LPARAM)itemId);
                break;
            case CardButtonType::Delete:
                SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_DELETE, 0), (LPARAM)itemId);
                break;
            default:
                break;
        }
    }
}

void CardListView::OnLButtonDblClk(HWND, int x, int y) {
    int itemIdx = GetItemIndexAt(y);
    if (itemIdx < 0 || !m_pQueueMgr) return;

    // Make sure not double-clicking on a button
    if (GetButtonAt(itemIdx, x, y) != CardButtonType::None) return;

    auto items = m_pQueueMgr->GetAllItemSnapshots();
    if (itemIdx >= (int)items.size()) return;

    int itemId = items[itemIdx].id;
    const auto& item = items[itemIdx];

    if (item.status == ItemStatus::Completed) {
        SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_PLAY, 0), (LPARAM)itemId);
    } else if (item.status == ItemStatus::Failed || item.status == ItemStatus::Cancelled) {
        SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_RETRY, 0), (LPARAM)itemId);
    } else {
        SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(IDC_CARD_INFO, 0), (LPARAM)itemId);
    }
}

void CardListView::OnRButtonUp(HWND hWnd, int x, int y) {
    int itemIdx = GetItemIndexAt(y);
    if (itemIdx < 0 || !m_pQueueMgr) return;

    auto items = m_pQueueMgr->GetAllItemSnapshots();
    if (itemIdx >= (int)items.size()) return;
    int itemId = items[itemIdx].id;

    POINT pt = { x, y };
    ClientToScreen(hWnd, &pt);

    // Forward to parent window context menu handler
    HMENU hMenu = CreatePopupMenu();
    UINT pos = 0;
    InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_COPY_URL, L"📋 Copy Video Link");
    InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);

    const auto& itm = items[itemIdx];
    if (itm.status == ItemStatus::Completed) {
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_PLAY, L"▶ Play Video");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_OPEN, L"📁 Open Folder");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_RENAME, L"✏ Rename...");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_INFO, L"ℹ Info & Activity Log");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_REMOVE, L"✕ Remove from List");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_DELETE, L"🗑 Delete File from Device...");
    } else if (itm.status == ItemStatus::Downloading) {
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_INFO, L"ℹ Info & Activity Log");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_CANCEL, L"⏹ Cancel Download");
    } else if (itm.status == ItemStatus::Queued) {
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_CANCEL, L"⏹ Cancel Download");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_REMOVE, L"✕ Remove from List");
    } else { // Failed or Canceled
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_RETRY, L"🔄 Retry Download");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_INFO, L"ℹ Info & Activity Log");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_REMOVE, L"✕ Remove from List");
    }

    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hWnd, NULL);
    DestroyMenu(hMenu);

    if (cmd > 0) {
        SendMessageW(m_hParent, WM_COMMAND, MAKEWPARAM(cmd, 0), (LPARAM)itemId);
    }
}

void CardListView::OnPaint(HWND hWnd) {
    PAINTSTRUCT ps;
    HDC hdcScreen = BeginPaint(hWnd, &ps);

    RECT rcClient;
    GetClientRect(hWnd, &rcClient);
    int clientW = rcClient.right - rcClient.left;
    int clientH = rcClient.bottom - rcClient.top;

    if (clientW <= 0 || clientH <= 0) {
        EndPaint(hWnd, &ps);
        return;
    }

    // Double buffer
    HDC hdc = CreateCompatibleDC(hdcScreen);
    HBITMAP hBmp = CreateCompatibleBitmap(hdcScreen, clientW, clientH);
    HBITMAP hOldBmp = (HBITMAP)SelectObject(hdc, hBmp);

    // Background: Modern soft gray
    HBRUSH hBgBrush = CreateSolidBrush(RGB(243, 244, 246));
    FillRect(hdc, &rcClient, hBgBrush);
    DeleteObject(hBgBrush);

    if (!m_pQueueMgr) {
        SelectObject(hdc, hOldBmp);
        DeleteObject(hBmp);
        DeleteDC(hdc);
        EndPaint(hWnd, &ps);
        return;
    }

    auto items = m_pQueueMgr->GetAllItemSnapshots();
    HFONT hOldFont = (HFONT)SelectObject(hdc, m_hFontTitle);
    if (items.empty()) {
        // Empty state watermark
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(156, 163, 175));
        std::wstring emptyMsg = L"No downloads in queue. Paste a URL or import a .txt file above.";
        RECT rcMsg = rcClient;
        DrawTextW(hdc, emptyMsg.c_str(), -1, &rcMsg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        BitBlt(hdcScreen, 0, 0, clientW, clientH, hdc, 0, 0, SRCCOPY);
        SelectObject(hdc, hOldFont);
        SelectObject(hdc, hOldBmp);
        DeleteObject(hBmp);
        DeleteDC(hdc);
        EndPaint(hWnd, &ps);
        return;
    }

    int firstIdx = m_scrollY / m_rowHeight;
    int lastIdx = (m_scrollY + clientH) / m_rowHeight + 1;
    if (firstIdx < 0) firstIdx = 0;
    if (lastIdx > (int)items.size()) lastIdx = (int)items.size();

    SetBkMode(hdc, TRANSPARENT);
    bool isPaused = m_pQueueMgr->IsPaused();
    bool depsReady = m_pQueueMgr->AreComponentsReady();

    for (int i = firstIdx; i < lastIdx; ++i) {
        const auto& item = items[i];

        int cardY = i * m_rowHeight - m_scrollY + m_cardMargin;
        RECT rcCard = { 10, cardY, clientW - 10, cardY + m_cardHeight };

        bool isHovered = (i == m_hoverItemIdx);

        // 1. Draw Card Pill Background & Border
        COLORREF cardBg = RGB(255, 255, 255);
        COLORREF cardBorder = isHovered ? RGB(148, 163, 184) : RGB(226, 232, 240);

        HBRUSH hCardBrush = CreateSolidBrush(cardBg);
        HPEN hCardPen = CreatePen(PS_SOLID, 1, cardBorder);
        HBRUSH hOldBrush = (HBRUSH)SelectObject(hdc, hCardBrush);
        HPEN hOldPen = (HPEN)SelectObject(hdc, hCardPen);

        RoundRect(hdc, rcCard.left, rcCard.top, rcCard.right, rcCard.bottom, 12, 12);

        SelectObject(hdc, hOldBrush);
        SelectObject(hdc, hOldPen);
        DeleteObject(hCardBrush);
        DeleteObject(hCardPen);

        // 2. Media Type Icon / Circle
        bool isAudioItem = (item.isAudioOnly || item.formatCode == 2 || item.formatCode == 3);
        int iconX = rcCard.left + 12;
        int iconY = rcCard.top + 10;
        COLORREF iconBg = RGB(238, 242, 255);
        COLORREF iconText = RGB(79, 70, 229);
        if (isAudioItem) {
            iconBg = RGB(254, 243, 199);
            iconText = RGB(217, 119, 6);
        }
        HBRUSH hIconBrush = CreateSolidBrush(iconBg);
        HPEN hIconPen = CreatePen(PS_SOLID, 1, iconBg);
        SelectObject(hdc, hIconBrush);
        SelectObject(hdc, hIconPen);
        RoundRect(hdc, iconX, iconY, iconX + 22, iconY + 22, 6, 6);
        SelectObject(hdc, hOldBrush);
        SelectObject(hdc, hOldPen);
        DeleteObject(hIconBrush);
        DeleteObject(hIconPen);

        SelectObject(hdc, m_hFontBadge);
        SetTextColor(hdc, iconText);
        RECT rcIconText = { iconX, iconY, iconX + 22, iconY + 22 };
        std::wstring iconStr = isAudioItem ? L"♪" : L"▶";
        DrawTextW(hdc, iconStr.c_str(), -1, &rcIconText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        // 3. Format Badge Pill
        int badgeRight = rcCard.right - 12;
        RECT rcFmtBadge = { badgeRight - 65, rcCard.top + 9, badgeRight, rcCard.top + 27 };
        HBRUSH hFmtBrush = CreateSolidBrush(RGB(241, 245, 249));
        HPEN hFmtPen = CreatePen(PS_SOLID, 1, RGB(203, 213, 225));
        SelectObject(hdc, hFmtBrush);
        SelectObject(hdc, hFmtPen);
        RoundRect(hdc, rcFmtBadge.left, rcFmtBadge.top, rcFmtBadge.right, rcFmtBadge.bottom, 8, 8);
        SelectObject(hdc, hOldBrush);
        SelectObject(hdc, hOldPen);
        DeleteObject(hFmtBrush);
        DeleteObject(hFmtPen);

        SelectObject(hdc, m_hFontBadge);
        SetTextColor(hdc, RGB(51, 65, 85));
        DrawTextW(hdc, item.formatStr.c_str(), -1, &rcFmtBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        // 4. Status Badge Pill
        COLORREF stBg = RGB(241, 245, 249);
        COLORREF stBorder = RGB(203, 213, 225);
        COLORREF stText = RGB(71, 85, 105);

        std::wstring statusLabel = item.statusText;

        if (item.status == ItemStatus::Completed) {
            stBg = RGB(220, 252, 231);
            stBorder = RGB(134, 239, 172);
            stText = RGB(21, 128, 61);
        } else if (item.status == ItemStatus::Downloading) {
            stBg = RGB(219, 234, 254);
            stBorder = RGB(147, 197, 253);
            stText = RGB(29, 78, 216);
        } else if (item.status == ItemStatus::Queued) {
            if (!depsReady) {
                statusLabel = L"Setup...";
                stBg = RGB(219, 234, 254);
                stBorder = RGB(147, 197, 253);
                stText = RGB(29, 78, 216);
            } else if (isPaused) {
                statusLabel = L"⏸ Paused";
                stBg = RGB(254, 243, 199);
                stBorder = RGB(253, 230, 138);
                stText = RGB(180, 83, 9);
            }
        } else if (item.status == ItemStatus::Failed) {
            statusLabel = (item.statusText == L"Missing") ? L"Missing" : L"Failed";
            stBg = RGB(254, 226, 226);
            stBorder = RGB(252, 165, 165);
            stText = RGB(185, 28, 28);
        } else if (item.status == ItemStatus::Cancelled) {
            stBg = RGB(254, 243, 199);
            stBorder = RGB(253, 230, 138);
            stText = RGB(180, 83, 9);
        }

        int statusW = 86;
        RECT rcStatusBadge = { rcFmtBadge.left - statusW - 6, rcCard.top + 9, rcFmtBadge.left - 6, rcCard.top + 27 };
        HBRUSH hStBrush = CreateSolidBrush(stBg);
        HPEN hStPen = CreatePen(PS_SOLID, 1, stBorder);
        SelectObject(hdc, hStBrush);
        SelectObject(hdc, hStPen);
        RoundRect(hdc, rcStatusBadge.left, rcStatusBadge.top, rcStatusBadge.right, rcStatusBadge.bottom, 8, 8);
        SelectObject(hdc, hOldBrush);
        SelectObject(hdc, hOldPen);
        DeleteObject(hStBrush);
        DeleteObject(hStPen);

        SelectObject(hdc, m_hFontBadge);
        SetTextColor(hdc, stText);
        DrawTextW(hdc, statusLabel.c_str(), -1, &rcStatusBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        // 5. Video Title + Optional Active Multi-Video Progress Pill + Colored Media Metadata Bubble
        int titleLeft = iconX + 30;
        int maxTopRight = rcStatusBadge.left - 10;
        std::wstring title = item.displayTitle.empty() ? item.url : item.displayTitle;
        // Completed cards always display the filename with its format extension (e.g. ".mp4")
        if (item.status == ItemStatus::Completed && !item.finalFilename.empty()) {
            std::wstring titleExt = Utils::GetFileExtension(title);
            std::wstring fileExt = Utils::GetFileExtension(item.finalFilename);
            if ((titleExt.empty() || !Utils::IsKnownMediaExtension(titleExt)) &&
                !fileExt.empty() && Utils::IsKnownMediaExtension(fileExt)) {
                title = item.finalFilename;
            }
        }

        int partPillW = 0;
        // Show multi-video progress pill (e.g. "1/2", "777/851") ONLY while actively downloading
        bool showPartPill = (!item.partLabel.empty() && item.status == ItemStatus::Downloading);
        if (showPartPill) {
            SelectObject(hdc, m_hFontBadge);
            RECT rcPartCalc = { 0, 0, 0, 0 };
            DrawTextW(hdc, item.partLabel.c_str(), -1, &rcPartCalc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            partPillW = (int)(rcPartCalc.right - rcPartCalc.left) + 16;
            if (partPillW > 96) partPillW = 96;
        }

        int metaPillW = 0;
        if (!item.mediaInfo.empty()) {
            SelectObject(hdc, m_hFontBadge);
            RECT rcMetaCalc = { 0, 0, 0, 0 };
            DrawTextW(hdc, item.mediaInfo.c_str(), -1, &rcMetaCalc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            metaPillW = (int)(rcMetaCalc.right - rcMetaCalc.left) + 18;
            if (metaPillW > 180) metaPillW = 180;
        }

        SelectObject(hdc, m_hFontTitle);
        SetTextColor(hdc, RGB(15, 23, 42));

        int availTitleW = maxTopRight - titleLeft;
        bool drawPartPill = false;
        bool drawMetaPill = false;
        int totalPillsSpace = 0;
        if (partPillW > 0 && metaPillW > 0 && (availTitleW - partPillW - metaPillW - 16) >= 80) {
            drawPartPill = true;
            drawMetaPill = true;
            totalPillsSpace = partPillW + metaPillW + 16;
        } else if (partPillW > 0 && (availTitleW - partPillW - 10) >= 80) {
            drawPartPill = true;
            totalPillsSpace = partPillW + 10;
        } else if (metaPillW > 0 && (availTitleW - metaPillW - 10) >= 80) {
            drawMetaPill = true;
            totalPillsSpace = metaPillW + 10;
        }

        int maxTitleW = (totalPillsSpace > 0) ? (availTitleW - totalPillsSpace) : availTitleW;
        if (maxTitleW < 40) maxTitleW = 40;

        auto measureTextW = [&](const std::wstring& s) -> int {
            RECT rcCalc = { 0, 0, 0, 0 };
            DrawTextW(hdc, s.c_str(), -1, &rcCalc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            return (int)(rcCalc.right - rcCalc.left);
        };

        std::wstring renderedTitle = title;
        int renderedTitleW = measureTextW(renderedTitle);
        bool useNativeEllipsis = true;

        // If a long filename overflows, truncate only the stem and always keep its extension (e.g. ".mp4") at the end
        if (renderedTitleW > maxTitleW) {
            std::wstring ext = Utils::GetFileExtension(title);
            if (!ext.empty() && Utils::IsKnownMediaExtension(ext) && title.size() > ext.size() + 1) {
                std::wstring stem = title.substr(0, title.size() - ext.size());
                size_t lo = 0;
                size_t hi = stem.size();
                std::wstring bestFit;
                int bestW = 0;

                while (lo <= hi) {
                    size_t mid = lo + (hi - lo) / 2;
                    size_t cut = mid;
                    // Avoid splitting a UTF-16 surrogate pair (e.g. emoji)
                    if (cut > 0 && cut < stem.size() && stem[cut - 1] >= 0xD800 && stem[cut - 1] <= 0xDBFF) {
                        cut--;
                    }
                    std::wstring prefix = stem.substr(0, cut);
                    while (!prefix.empty() && (prefix.back() == L' ' || prefix.back() == L'.')) {
                        prefix.pop_back();
                    }
                    std::wstring cand = prefix + L"\x2026" + ext;
                    int w = measureTextW(cand);
                    if (w <= maxTitleW) {
                        bestFit = cand;
                        bestW = w;
                        lo = mid + 1;
                    } else {
                        if (mid == 0) break;
                        hi = mid - 1;
                    }
                }

                if (!bestFit.empty()) {
                    renderedTitle = bestFit;
                    renderedTitleW = bestW;
                    useNativeEllipsis = false;
                }
            }
        }

        int actualTitleW = (std::min)(renderedTitleW, maxTitleW);
        int titleDrawRight = (totalPillsSpace > 0) ? (titleLeft + actualTitleW) : maxTopRight;

        RECT rcTitle = { titleLeft, rcCard.top + 10, titleDrawRight, rcCard.top + 28 };
        UINT titleFlags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | (useNativeEllipsis ? DT_END_ELLIPSIS : 0);
        DrawTextW(hdc, renderedTitle.c_str(), -1, &rcTitle, titleFlags);

        int nextPillLeft = titleDrawRight + 10;
        if (drawPartPill) {
            RECT rcPartBadge = { nextPillLeft, rcCard.top + 9, nextPillLeft + partPillW, rcCard.top + 27 };
            HBRUSH hPartBrush = CreateSolidBrush(RGB(240, 253, 250));
            HPEN hPartPen = CreatePen(PS_SOLID, 1, RGB(153, 246, 228));
            SelectObject(hdc, hPartBrush);
            SelectObject(hdc, hPartPen);
            RoundRect(hdc, rcPartBadge.left, rcPartBadge.top, rcPartBadge.right, rcPartBadge.bottom, 8, 8);
            SelectObject(hdc, hOldBrush);
            SelectObject(hdc, hOldPen);
            DeleteObject(hPartBrush);
            DeleteObject(hPartPen);

            SelectObject(hdc, m_hFontBadge);
            SetTextColor(hdc, RGB(15, 118, 110));
            DrawTextW(hdc, item.partLabel.c_str(), -1, &rcPartBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            nextPillLeft = rcPartBadge.right + 6;
        }

        if (drawMetaPill) {
            RECT rcMetaBadge = { nextPillLeft, rcCard.top + 9, nextPillLeft + metaPillW, rcCard.top + 27 };
            COLORREF mBg = isAudioItem ? RGB(254, 243, 199) : RGB(238, 242, 255);
            COLORREF mBorder = isAudioItem ? RGB(252, 211, 77) : RGB(165, 180, 252);
            COLORREF mText = isAudioItem ? RGB(146, 64, 14) : RGB(55, 48, 163);

            HBRUSH hMetaBrush = CreateSolidBrush(mBg);
            HPEN hMetaPen = CreatePen(PS_SOLID, 1, mBorder);
            SelectObject(hdc, hMetaBrush);
            SelectObject(hdc, hMetaPen);
            RoundRect(hdc, rcMetaBadge.left, rcMetaBadge.top, rcMetaBadge.right, rcMetaBadge.bottom, 8, 8);
            SelectObject(hdc, hOldBrush);
            SelectObject(hdc, hOldPen);
            DeleteObject(hMetaBrush);
            DeleteObject(hMetaPen);

            SelectObject(hdc, m_hFontBadge);
            SetTextColor(hdc, mText);
            DrawTextW(hdc, item.mediaInfo.c_str(), -1, &rcMetaBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }

        // 6. Middle Section: Progress Bar or Status Summary
        if (item.status == ItemStatus::Downloading) {
            float pct = item.progress;
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;

            wchar_t pctBuf[32];
            swprintf_s(pctBuf, L"%.1f%%", pct);
            std::wstring statsStr = pctBuf;
            if (!item.speedEtaStr.empty() && item.speedEtaStr != L"-") {
                statsStr += L"  •  " + item.speedEtaStr;
            }
            if (!item.sizeStr.empty() && item.sizeStr != L"-") {
                statsStr += L"  •  " + item.sizeStr;
            }

            // Dynamically measure stats text so progress bar shrinks smoothly and stats never truncate with "..."
            SelectObject(hdc, m_hFontSub);
            RECT rcStatsCalc = { 0, 0, 0, 0 };
            DrawTextW(hdc, statsStr.c_str(), -1, &rcStatsCalc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            int cardW = (int)(rcCard.right - rcCard.left);
            int neededStatsW = (int)(rcStatsCalc.right - rcStatsCalc.left) + 8;
            int maxStatsW = cardW - 180;
            int statsW = (std::min)(neededStatsW, maxStatsW);
            if (statsW < 120) statsW = 120;

            int pbLeft = rcCard.left + 14;
            int pbTop = rcCard.top + 36;
            int pbWidth = cardW - 28 - 12 - statsW;
            if (pbWidth < 120) pbWidth = 120;
            RECT rcTrack = { pbLeft, pbTop, pbLeft + pbWidth, pbTop + 8 };

            HBRUSH hTrackBrush = CreateSolidBrush(RGB(226, 232, 240));
            FillRect(hdc, &rcTrack, hTrackBrush);
            DeleteObject(hTrackBrush);

            int fillW = (int)(pbWidth * (pct / 100.0f));
            if (fillW > 0) {
                RECT rcFill = { pbLeft, pbTop, pbLeft + fillW, pbTop + 8 };
                HBRUSH hFillBrush = CreateSolidBrush(RGB(34, 197, 94)); // vibrant emerald
                FillRect(hdc, &rcFill, hFillBrush);
                DeleteObject(hFillBrush);
            }

            SetTextColor(hdc, RGB(71, 85, 105));
            RECT rcStats = { rcTrack.right + 12, pbTop - 4, rcCard.right - 12, pbTop + 14 };
            DrawTextW(hdc, statsStr.c_str(), -1, &rcStats, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        } else if (item.status == ItemStatus::Completed) {
            SelectObject(hdc, m_hFontSub);
            SetTextColor(hdc, RGB(71, 85, 105));
            std::wstring compText = L"✔ Complete  •  Size: " + item.sizeStr + L"  •  Path: " + item.fullPath;
            RECT rcSub = { rcCard.left + 14, rcCard.top + 33, rcCard.right - 14, rcCard.top + 51 };
            DrawTextW(hdc, compText.c_str(), -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        } else if (item.status == ItemStatus::Failed) {
            SelectObject(hdc, m_hFontSub);
            SetTextColor(hdc, RGB(220, 38, 38));
            std::wstring errDetail;
            if (item.statusText == L"Missing") {
                errDetail = L"File not found on disk (moved or deleted outside AVD)";
            } else if (!item.errorReason.empty()) {
                errDetail = item.errorReason;
            } else {
                errDetail = item.statusText;
            }
            std::wstring failText = L"⚠ " + errDetail;
            RECT rcSub = { rcCard.left + 14, rcCard.top + 33, rcCard.right - 14, rcCard.top + 51 };
            DrawTextW(hdc, failText.c_str(), -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        } else if (item.status == ItemStatus::Queued) {
            SelectObject(hdc, m_hFontSub);
            SetTextColor(hdc, RGB(100, 116, 139));
            std::wstring qText;
            if (!depsReady) {
                qText = L"⬇ Installing required components... Download will start automatically  •  " + item.url;
            } else if (isPaused) {
                qText = L"⏸ Queue paused  •  Click Resume to start  •  " + item.url;
            } else {
                qText = L"⏳ In queue  •  Waiting for slot  •  " + item.url;
            }
            RECT rcSub = { rcCard.left + 14, rcCard.top + 33, rcCard.right - 14, rcCard.top + 51 };
            DrawTextW(hdc, qText.c_str(), -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        } else {
            SelectObject(hdc, m_hFontSub);
            SetTextColor(hdc, RGB(180, 83, 9));
            std::wstring cText = L"⏹ Download canceled  •  Click Retry to download again";
            RECT rcSub = { rcCard.left + 14, rcCard.top + 33, rcCard.right - 14, rcCard.top + 51 };
            DrawTextW(hdc, cText.c_str(), -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        // Compute Action buttons layout first so date/URL clips cleanly without overlap
        CardButtonRects rects = ComputeButtonRects(rcCard, item);
        int leftMostBtn = rcCard.right - 10;
        for (const RECT* pR : { &rects.rcDelete, &rects.rcRemove, &rects.rcCancelRetry, &rects.rcInfo, &rects.rcCopyUrl, &rects.rcRename, &rects.rcOpen, &rects.rcPlay }) {
            if (!IsRectEmpty(pR) && pR->left < leftMostBtn) {
                leftMostBtn = pR->left;
            }
        }

        // 7. Bottom Section: Date & URL on left
        SelectObject(hdc, m_hFontSub);
        SetTextColor(hdc, RGB(148, 163, 184));
        int dateRight = (std::max)((int)rcCard.left + 60, leftMostBtn - 12);
        RECT rcDate = { rcCard.left + 14, rcCard.bottom - 26, dateRight, rcCard.bottom - 6 };
        std::wstring dateUrl = item.dateAdded + L"   " + item.url;
        DrawTextW(hdc, dateUrl.c_str(), -1, &rcDate, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // 8. Action Buttons on Bottom Right
        auto DrawCardButton = [&](CardButtonType type, const RECT& rcBtn, const std::wstring& label, bool enabled, bool destructive = false) {
            bool btnHover = (isHovered && m_hoverBtnType == type);
            bool btnPressed = (isHovered && m_pressedBtnType == type);

            COLORREF bg = RGB(248, 250, 252);
            COLORREF border = RGB(203, 213, 225);
            COLORREF text = destructive ? RGB(185, 28, 28) : RGB(51, 65, 85);

            if (!enabled) {
                bg = RGB(248, 250, 252);
                border = RGB(226, 232, 240);
                text = RGB(160, 174, 192);
            } else if (btnPressed) {
                bg = destructive ? RGB(254, 202, 202) : RGB(203, 213, 225);
                border = destructive ? RGB(239, 68, 68) : RGB(148, 163, 184);
                text = destructive ? RGB(153, 27, 27) : RGB(15, 23, 42);
            } else if (btnHover) {
                bg = destructive ? RGB(254, 226, 226) : RGB(226, 232, 240);
                border = destructive ? RGB(248, 113, 113) : RGB(148, 163, 184);
                text = destructive ? RGB(153, 27, 27) : RGB(15, 23, 42);
            }

            HBRUSH hB = CreateSolidBrush(bg);
            HPEN hP = CreatePen(PS_SOLID, 1, border);
            HBRUSH hOldB = (HBRUSH)SelectObject(hdc, hB);
            HPEN hOldP = (HPEN)SelectObject(hdc, hP);

            RoundRect(hdc, rcBtn.left, rcBtn.top, rcBtn.right, rcBtn.bottom, 6, 6);

            SelectObject(hdc, hOldB);
            SelectObject(hdc, hOldP);
            DeleteObject(hB);
            DeleteObject(hP);

            SelectObject(hdc, m_hFontButton);
            SetTextColor(hdc, text);
            RECT rcText = rcBtn;
            DrawTextW(hdc, label.c_str(), -1, &rcText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        };

        // Delete (file from device + list)
        if (!IsRectEmpty(&rects.rcDelete)) {
            DrawCardButton(CardButtonType::Delete, rects.rcDelete, L"🗑 Delete", true, true);
        }

        // Remove (clear from list only, keeps file on disk)
        if (!IsRectEmpty(&rects.rcRemove)) {
            DrawCardButton(CardButtonType::Remove, rects.rcRemove, L"✕ Remove", true);
        }

        // Cancel / Retry
        if (!IsRectEmpty(&rects.rcCancelRetry)) {
            std::wstring crLabel = L"⏹ Cancel";
            if (item.status == ItemStatus::Failed || item.status == ItemStatus::Cancelled) {
                crLabel = L"🔄 Retry";
            }
            DrawCardButton(CardButtonType::CancelRetry, rects.rcCancelRetry, crLabel, true);
        }

        // Info
        if (!IsRectEmpty(&rects.rcInfo)) {
            DrawCardButton(CardButtonType::Info, rects.rcInfo, L"ℹ Info", true);
        }

        // Copy Link
        if (!IsRectEmpty(&rects.rcCopyUrl)) {
            bool isCopied = (m_copiedItemId == item.id && (GetTickCount() - m_copiedTime) < 1800);
            DrawCardButton(CardButtonType::CopyUrl, rects.rcCopyUrl, isCopied ? L"✔ Copied" : L"📋 Copy", true);
        }

        // Rename
        if (!IsRectEmpty(&rects.rcRename)) {
            DrawCardButton(CardButtonType::Rename, rects.rcRename, L"✏ Rename", true);
        }

        // Open Folder
        if (!IsRectEmpty(&rects.rcOpen)) {
            DrawCardButton(CardButtonType::Open, rects.rcOpen, L"📁 Folder", true);
        }

        // Play
        if (!IsRectEmpty(&rects.rcPlay)) {
            DrawCardButton(CardButtonType::Play, rects.rcPlay, L"▶ Play", true);
        }
    }

    BitBlt(hdcScreen, 0, 0, clientW, clientH, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, hOldFont);
    SelectObject(hdc, hOldBmp);
    DeleteObject(hBmp);
    DeleteDC(hdc);

    EndPaint(hWnd, &ps);
}
