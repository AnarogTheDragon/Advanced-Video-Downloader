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
    CardButtonRects r = { {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0} };
    int btnTop = rcCard.bottom - 28;
    int btnBottom = rcCard.bottom - 4;
    int curRight = rcCard.right - 10;

    auto AllocBtn = [&](RECT& outRect, int width) {
        outRect = { curRight - width, btnTop, curRight, btnBottom };
        curRight -= (width + 6);
    };

    if (item.status == ItemStatus::Completed) {
        // Completed: Delete, Play, Folder, Rename, Info, Copy
        AllocBtn(r.rcDelete, 58);      // 🗑 Delete
        AllocBtn(r.rcPlay, 54);        // ▶ Play
        AllocBtn(r.rcOpen, 60);        // 📁 Folder
        AllocBtn(r.rcRename, 64);      // ✏ Rename
        AllocBtn(r.rcInfo, 50);        // ℹ Info
        AllocBtn(r.rcCopyUrl, 58);     // 📋 Copy
    } else if (item.status == ItemStatus::Downloading) {
        // Downloading: Stop, Info, Copy
        AllocBtn(r.rcCancelRetry, 58); // ⏹ Stop
        AllocBtn(r.rcInfo, 50);        // ℹ Info
        AllocBtn(r.rcCopyUrl, 58);     // 📋 Copy
    } else if (item.status == ItemStatus::Queued) {
        // Queued: Cancel, Copy
        AllocBtn(r.rcCancelRetry, 64); // ⏹ Cancel
        AllocBtn(r.rcCopyUrl, 58);     // 📋 Copy
    } else {
        // Failed or Cancelled: Remove (from list), Retry, Info, Copy
        AllocBtn(r.rcDelete, 64);      // 🗑 Remove
        AllocBtn(r.rcCancelRetry, 60); // 🔄 Retry
        AllocBtn(r.rcInfo, 50);        // ℹ Info
        AllocBtn(r.rcCopyUrl, 58);     // 📋 Copy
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
                        tip = L"Stop Download\nTerminates the active download process.";
                    } else if (item.status == ItemStatus::Queued) {
                        tip = L"Cancel Download\nRemoves this pending download from the queue.";
                    } else {
                        tip = L"Retry Download\nRestarts downloading this video link from scratch.";
                    }
                }
            }
            if (tip.empty()) tip = L"Cancel or Retry Download";
            break;
        }
        case CardButtonType::Delete: {
            if (m_pQueueMgr) {
                auto items = m_pQueueMgr->GetAllItemSnapshots();
                if (m_hoverItemIdx < (int)items.size()) {
                    const auto& item = items[m_hoverItemIdx];
                    if (item.status == ItemStatus::Completed) {
                        tip = L"Delete File\nPermanently delete the downloaded file from disk, or remove from history.";
                    } else {
                        tip = L"Remove from List\nRemoves this entry from the list.";
                    }
                }
            }
            if (tip.empty()) tip = L"Delete / Remove";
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
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_DELETE, L"🗑 Delete File...");
    } else if (itm.status == ItemStatus::Downloading) {
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_INFO, L"ℹ Info & Activity Log");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_CANCEL, L"⏹ Stop Download");
    } else if (itm.status == ItemStatus::Queued) {
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_CANCEL, L"⏹ Cancel");
    } else { // Failed or Cancelled
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_RETRY, L"🔄 Retry Download");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_INFO, L"ℹ Info & Activity Log");
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
        InsertMenuW(hMenu, pos++, MF_BYPOSITION | MF_STRING, IDC_CARD_DELETE, L"🗑 Remove from List");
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
        int iconX = rcCard.left + 12;
        int iconY = rcCard.top + 10;
        COLORREF iconBg = RGB(238, 242, 255);
        COLORREF iconText = RGB(79, 70, 229);
        if (item.formatCode == 2 || item.formatCode == 3) {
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
        std::wstring iconStr = (item.formatCode == 2 || item.formatCode == 3) ? L"♪" : L"▶";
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

        // 5. Video Title (clipped before status badge)
        SelectObject(hdc, m_hFontTitle);
        SetTextColor(hdc, RGB(15, 23, 42));
        RECT rcTitle = { iconX + 30, rcCard.top + 10, rcStatusBadge.left - 10, rcCard.top + 28 };
        std::wstring title = item.displayTitle.empty() ? item.url : item.displayTitle;
        DrawTextW(hdc, title.c_str(), -1, &rcTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // 6. Middle Section: Progress Bar or Status Summary
        if (item.status == ItemStatus::Downloading) {
            int pbLeft = rcCard.left + 14;
            int pbTop = rcCard.top + 36;
            int pbWidth = (rcCard.right - rcCard.left) - 270;
            if (pbWidth < 100) pbWidth = 100;
            RECT rcTrack = { pbLeft, pbTop, pbLeft + pbWidth, pbTop + 8 };

            HBRUSH hTrackBrush = CreateSolidBrush(RGB(226, 232, 240));
            FillRect(hdc, &rcTrack, hTrackBrush);
            DeleteObject(hTrackBrush);

            float pct = item.progress;
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;
            int fillW = (int)(pbWidth * (pct / 100.0f));
            if (fillW > 0) {
                RECT rcFill = { pbLeft, pbTop, pbLeft + fillW, pbTop + 8 };
                HBRUSH hFillBrush = CreateSolidBrush(RGB(34, 197, 94)); // vibrant emerald
                FillRect(hdc, &rcFill, hFillBrush);
                DeleteObject(hFillBrush);
            }

            // Stats text right of progress bar
            wchar_t pctBuf[64];
            swprintf_s(pctBuf, L"%.1f%%", pct);
            std::wstring statsStr = std::wstring(pctBuf) + L"  •  " + item.speedEtaStr + L"  •  " + item.sizeStr;

            SelectObject(hdc, m_hFontSub);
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
            std::wstring failText = L"⚠ " + (item.statusText == L"Missing" ? L"File not found on disk (moved or deleted outside AVD)" : item.statusText);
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
            SetTextColor(hdc, RGB(148, 163, 184));
            std::wstring cText = L"⏹ Cancelled by user";
            RECT rcSub = { rcCard.left + 14, rcCard.top + 33, rcCard.right - 14, rcCard.top + 51 };
            DrawTextW(hdc, cText.c_str(), -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        // Compute Action buttons layout first so date/URL clips cleanly without overlap
        CardButtonRects rects = ComputeButtonRects(rcCard, item);
        int leftMostBtn = rcCard.right - 10;
        for (const RECT* pR : { &rects.rcDelete, &rects.rcCancelRetry, &rects.rcInfo, &rects.rcCopyUrl, &rects.rcRename, &rects.rcOpen, &rects.rcPlay }) {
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
        auto DrawCardButton = [&](CardButtonType type, const RECT& rcBtn, const std::wstring& label, bool enabled) {
            bool btnHover = (isHovered && m_hoverBtnType == type);
            bool btnPressed = (isHovered && m_pressedBtnType == type);

            COLORREF bg = RGB(248, 250, 252);
            COLORREF border = RGB(203, 213, 225);
            COLORREF text = RGB(51, 65, 85);

            if (!enabled) {
                bg = RGB(248, 250, 252);
                border = RGB(226, 232, 240);
                text = RGB(160, 174, 192);
            } else if (btnPressed) {
                bg = RGB(203, 213, 225);
                border = RGB(148, 163, 184);
                text = RGB(15, 23, 42);
            } else if (btnHover) {
                bg = RGB(226, 232, 240);
                border = RGB(148, 163, 184);
                text = RGB(15, 23, 42);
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

        // Delete / Remove
        if (!IsRectEmpty(&rects.rcDelete)) {
            std::wstring delLabel = (item.status == ItemStatus::Completed) ? L"🗑 Delete" : L"🗑 Remove";
            DrawCardButton(CardButtonType::Delete, rects.rcDelete, delLabel, true);
        }

        // Cancel / Retry / Stop
        if (!IsRectEmpty(&rects.rcCancelRetry)) {
            std::wstring crLabel = L"⏹ Cancel";
            if (item.status == ItemStatus::Downloading) {
                crLabel = L"⏹ Stop";
            } else if (item.status == ItemStatus::Failed || item.status == ItemStatus::Cancelled) {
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
