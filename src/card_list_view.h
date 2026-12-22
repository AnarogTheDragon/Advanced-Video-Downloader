#pragma once

#include <windows.h>
#include <memory>
#include <vector>
#include <string>
#include "queue_manager.h"

// Card Action Command IDs (sent to parent window via WM_COMMAND)
#define IDC_CARD_PLAY       3001
#define IDC_CARD_OPEN       3002
#define IDC_CARD_RENAME     3003
#define IDC_CARD_INFO       3004
#define IDC_CARD_CANCEL     3005
#define IDC_CARD_RETRY      3006
#define IDC_CARD_DELETE     3007
#define IDC_CARD_COPY_URL   3008
#define IDC_CARD_REMOVE     3009

enum class CardButtonType {
    None = 0,
    Play,
    Open,
    Rename,
    CopyUrl,
    Info,
    CancelRetry,
    Remove,
    Delete
};

struct CardButtonRects {
    RECT rcDelete;
    RECT rcRemove;
    RECT rcCancelRetry;
    RECT rcInfo;
    RECT rcCopyUrl;
    RECT rcRename;
    RECT rcOpen;
    RECT rcPlay;
};

class CardListView {
public:
    CardListView();
    ~CardListView();

    static bool RegisterCardClass(HINSTANCE hInstance);
    HWND Create(HWND hParent, HINSTANCE hInstance, int x, int y, int w, int h, int id);

    void SetQueueManager(QueueManager* pMgr);
    void Refresh();
    void RefreshItem(int itemId);

    HWND GetHwnd() const { return m_hWnd; }

private:
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void OnPaint(HWND hWnd);
    void OnVScroll(HWND hWnd, WPARAM wParam);
    void OnMouseMove(HWND hWnd, int x, int y);
    void OnLButtonDown(HWND hWnd, int x, int y);
    void OnLButtonUp(HWND hWnd, int x, int y);
    void OnLButtonDblClk(HWND hWnd, int x, int y);
    void OnRButtonUp(HWND hWnd, int x, int y);
    void UpdateScrollInfo();
    void UpdateButtonTooltip();

    // Hit-testing & Layout
    int GetItemIndexAt(int y);
    CardButtonRects ComputeButtonRects(const RECT& rcCard, const QueueItemSnapshot& item) const;
    CardButtonType GetButtonAt(int itemIndex, int x, int y, RECT* outBtnRect = nullptr);

    HWND m_hWnd = NULL;
    HWND m_hParent = NULL;
    HINSTANCE m_hInstance = NULL;
    QueueManager* m_pQueueMgr = nullptr;
    HWND m_hTooltip = NULL;

    HFONT m_hFontTitle = NULL;
    HFONT m_hFontSub = NULL;
    HFONT m_hFontBadge = NULL;
    HFONT m_hFontButton = NULL;

    int m_scrollY = 0;
    int m_hoverItemIdx = -1;
    CardButtonType m_hoverBtnType = CardButtonType::None;
    int m_pressedItemIdx = -1;
    CardButtonType m_pressedBtnType = CardButtonType::None;
    int m_copiedItemId = -1;
    DWORD m_copiedTime = 0;
    bool m_trackingMouse = false;

    const int m_cardHeight = 88;
    const int m_cardMargin = 8;
    const int m_rowHeight = 96; // 88 + 8
};
