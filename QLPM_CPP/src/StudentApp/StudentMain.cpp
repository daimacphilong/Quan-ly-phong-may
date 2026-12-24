#include "../Shared/Protocol.hpp"
#include "../Shared/ModernUI.hpp"
#include "InputBlocker.hpp"
#include "WebBlocker.hpp"

#include <shellapi.h>
#include <commctrl.h>
#include <mutex>
#include <thread>
#include <atomic>
#include <functional>

using namespace EduLab;

constexpr int WM_APP_ACTION = WM_APP + 10;
constexpr int WM_TRAY_ICON  = WM_APP + 11;
constexpr int ID_TRAY_ICON  = 1001;

// Control IDs
enum {
    IDC_BTN_MIN = 201,
    IDC_BTN_SETTINGS,
    IDC_BTN_SUBMIT,
    IDC_BTN_OPEN_FOLDER,
    IDC_BTN_EXIT,
    IDC_LST_FILES,
    IDM_TRAY_TOGGLE = 301,
    IDM_TRAY_SUBMIT,
    IDM_TRAY_FOLDER,
    IDM_TRAY_SETTINGS,
    IDM_TRAY_EXIT,
    IDT_EXAM_TIMER = 401
};

static const wchar_t* DEFAULT_PASSWORD = L"Thvinham@123";

static HINSTANCE g_hInst = nullptr;
static HICON g_appIcon = nullptr;
static HWND g_mainHwnd = nullptr;
static HWND g_lstFiles = nullptr;
static HWND g_btnMin = nullptr, g_btnSettings = nullptr;
static HWND g_btnSubmit = nullptr, g_btnOpen = nullptr, g_btnExit = nullptr;

static HFONT g_fTitle = nullptr, g_fSub = nullptr, g_fCard = nullptr, g_fSmall = nullptr, g_fBtn = nullptr, g_fEmoji = nullptr;
static HBRUSH g_brInput = nullptr, g_brSurface = nullptr, g_brBg = nullptr;

static AppConfig* g_config = nullptr;
static std::mutex g_uiQueueMtx;
static std::vector<std::function<void()>> g_uiQueue;

static std::atomic<bool> g_running{ true };
static std::atomic<bool> g_highQuality{ false };
static bool g_allowExit = false;

static std::mutex g_netMtx;
static std::wstring g_teacherIp;
static int g_teacherPort = DEFAULT_TCP_PORT;
static SOCKET g_tcpSock = INVALID_SOCKET;
static std::mutex g_sendMtx;

static std::wstring g_statusText;
static COLORREF g_statusColor = Theme::C_Amber();
static std::wstring g_classLineText;
static std::wstring g_studentLineText;

// Child windows
static HWND g_lockHwnd = nullptr;
static bool g_lockAllowClose = false;

static HWND g_viewerHwnd = nullptr;
static bool g_viewerAllowClose = false;
static Gdiplus::Bitmap* g_viewerBmp = nullptr;
static std::mutex g_viewerMtx;

static HWND g_examHwnd = nullptr;
static int g_examSecs = 0;
static bool g_examPaused = false;
static std::wstring g_examText;
static COLORREF g_examColor = RGB(56, 189, 248);

static NOTIFYICONDATAW g_nid = {};
static DWORD g_lastWebNotifyTick = 0;

static void PostUiAction(std::function<void()> fn) {
    {
        std::lock_guard<std::mutex> lk(g_uiQueueMtx);
        g_uiQueue.push_back(std::move(fn));
    }
    if (g_mainHwnd && IsWindow(g_mainHwnd)) {
        PostMessageW(g_mainHwnd, WM_APP_ACTION, 0, 0);
    }
}

static void SendPacketSafe(PacketType type, const std::vector<uint8_t>& payload) {
    std::lock_guard<std::mutex> lk(g_sendMtx);
    if (g_tcpSock != INVALID_SOCKET) {
        WritePacket(g_tcpSock, type, payload);
    }
}

static void CloseTcpSocket() {
    std::lock_guard<std::mutex> lk(g_sendMtx);
    if (g_tcpSock != INVALID_SOCKET) {
        shutdown(g_tcpSock, SD_BOTH);
        closesocket(g_tcpSock);
        g_tcpSock = INVALID_SOCKET;
    }
}

static void PositionBottomRight(HWND hwnd) {
    RECT wa = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    RECT wr = {};
    GetWindowRect(hwnd, &wr);
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    int x = (std::max)((int)wa.left, (int)wa.right - w - 2);
    int y = (std::max)((int)wa.top, (int)wa.bottom - h);
    SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void RefreshLabels() {
    std::wstring cls = g_config->Get(L"ClassName", L"Chưa cấu hình");
    std::wstring secret = g_config->Get(L"ClassSecret", L"");
    std::wstring machine = g_config->Get(L"MachineDisplayName", GetMachineNameW());
    std::wstring student = g_config->Get(L"StudentName", GetMachineNameW());

    g_classLineText = L"🏫 Lớp: " + cls + L"  •  💻 Máy: " + machine;
    g_studentLineText = L"👦 Học sinh: " + student;

    std::wstring tip;
    {
        std::lock_guard<std::mutex> lk(g_netMtx);
        tip = g_teacherIp;
    }
    if (secret.empty()) {
        g_statusText = L"⚠️ Chưa nạp file cấu hình lớp (.bmh)";
        g_statusColor = Theme::C_Amber();
    } else if (tip.empty()) {
        g_statusText = L"🟡 Đang tìm máy Giáo viên (Lớp: " + cls + L")...";
        g_statusColor = Theme::C_Amber();
    } else {
        g_statusText = L"🟢 Đã kết nối máy Giáo viên";
        g_statusColor = Theme::C_OnlineFg();
    }
    if (g_mainHwnd) InvalidateRect(g_mainHwnd, nullptr, FALSE);
}

// =========================================================================
// Lock Overlay Banner
// =========================================================================
static LRESULT CALLBACK LockOverlayProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBRUSH br = CreateSolidBrush(Theme::C_HeaderDark());
        FillRect(hdc, &rc, br);
        DeleteObject(br);
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(56, 189, 248));
        HGDIOBJ oldP = SelectObject(hdc, pen);
        HGDIOBJ oldB = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, 0, 0, rc.right, rc.bottom);
        SelectObject(hdc, oldB);
        SelectObject(hdc, oldP);
        DeleteObject(pen);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Theme::C_Amber());
        HGDIOBJ oldF = SelectObject(hdc, g_fCard);
        const wchar_t* txt = L"🔒 Máy đang tạm khóa — Các em chú ý xem thầy/cô hướng dẫn nhé!";
        DrawTextW(hdc, txt, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, oldF);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        if (!g_lockAllowClose) return 0;
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void SetLockedState(bool locked) {
    if (locked) {
        if (!g_lockHwnd || !IsWindow(g_lockHwnd)) {
            int sw = GetSystemMetrics(SM_CXSCREEN);
            int w = 520, h = 38;
            g_lockAllowClose = false;
            g_lockHwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"EduLabLockOverlay", L"",
                                         WS_POPUP | WS_VISIBLE, (sw - w) / 2, 6, w, h, nullptr, nullptr, g_hInst, nullptr);
        }
        InputBlocker::Lock();
    } else {
        InputBlocker::Unlock();
        if (g_lockHwnd && IsWindow(g_lockHwnd)) {
            g_lockAllowClose = true;
            DestroyWindow(g_lockHwnd);
            g_lockHwnd = nullptr;
        }
    }
}

// =========================================================================
// Screen Viewer (Broadcast)
// =========================================================================
static LRESULT CALLBACK ScreenViewerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

        HBRUSH bgBr = CreateSolidBrush(RGB(2, 6, 23));
        FillRect(memDC, &rc, bgBr);
        DeleteObject(bgBr);

        RECT topRc = { 0, 0, w, 32 };
        HBRUSH hdrBr = CreateSolidBrush(Theme::C_HeaderDark());
        FillRect(memDC, &topRc, hdrBr);
        DeleteObject(hdrBr);

        SetBkMode(memDC, TRANSPARENT);
        SetTextColor(memDC, RGB(56, 189, 248));
        HGDIOBJ oldF = SelectObject(memDC, g_fCard);
        DrawTextW(memDC, L"📺 Đang xem màn hình trình chiếu từ lớp học", -1, &topRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(memDC, oldF);

        {
            std::lock_guard<std::mutex> lk(g_viewerMtx);
            if (g_viewerBmp && h > 32) {
                Gdiplus::Graphics g(memDC);
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                float iw = (float)g_viewerBmp->GetWidth();
                float ih = (float)g_viewerBmp->GetHeight();
                float aw = (float)w;
                float ah = (float)(h - 32);
                float sc = (std::min)(aw / iw, ah / ih);
                float dw = iw * sc;
                float dh = ih * sc;
                float ox = (aw - dw) / 2.0f;
                float oy = 32.0f + (ah - dh) / 2.0f;
                g.DrawImage(g_viewerBmp, ox, oy, dw, dh);
            }
        }

        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        if (!g_viewerAllowClose) return 0;
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void ShowBroadcastFrame(const std::vector<uint8_t>& jpgBytes) {
    Gdiplus::Bitmap* bmp = DecodeImageFromBytes(jpgBytes);
    if (!bmp) return;
    {
        std::lock_guard<std::mutex> lk(g_viewerMtx);
        delete g_viewerBmp;
        g_viewerBmp = bmp;
    }
    if (!g_viewerHwnd || !IsWindow(g_viewerHwnd)) {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        g_viewerAllowClose = false;
        g_viewerHwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"EduLabScreenViewer", L"",
                                       WS_POPUP | WS_VISIBLE, 0, 0, sw, sh, nullptr, nullptr, g_hInst, nullptr);
    }
    InvalidateRect(g_viewerHwnd, nullptr, FALSE);
}

static void StopBroadcastViewer() {
    if (g_viewerHwnd && IsWindow(g_viewerHwnd)) {
        g_viewerAllowClose = true;
        DestroyWindow(g_viewerHwnd);
        g_viewerHwnd = nullptr;
    }
    std::lock_guard<std::mutex> lk(g_viewerMtx);
    delete g_viewerBmp;
    g_viewerBmp = nullptr;
}

// =========================================================================
// Exam Timer Banner
// =========================================================================
static void RenderExamBannerText() {
    int m = g_examSecs / 60;
    int s = g_examSecs % 60;
    wchar_t buf[64];
    if (g_examPaused) {
        swprintf(buf, 64, L"⏸️ Tạm dừng: %02d:%02d", m, s);
        g_examColor = Theme::C_Amber();
    } else {
        swprintf(buf, 64, L"⏱️ Thời gian: %02d:%02d", m, s);
        g_examColor = (g_examSecs <= 60) ? Theme::C_LockedFg() : RGB(56, 189, 248);
    }
    g_examText = buf;
    if (g_examHwnd && IsWindow(g_examHwnd)) InvalidateRect(g_examHwnd, nullptr, FALSE);
}

static LRESULT CALLBACK ExamBannerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBRUSH br = CreateSolidBrush(Theme::C_HeaderDark());
        FillRect(hdc, &rc, br);
        DeleteObject(br);
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(56, 189, 248));
        HGDIOBJ oldP = SelectObject(hdc, pen);
        HGDIOBJ oldB = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, 0, 0, rc.right, rc.bottom);
        SelectObject(hdc, oldB);
        SelectObject(hdc, oldP);
        DeleteObject(pen);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, g_examColor);
        HFONT f = MakeFont(10.0f, true);
        HGDIOBJ oldF = SelectObject(hdc, f);
        DrawTextW(hdc, g_examText.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, oldF);
        DeleteObject(f);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wParam == IDT_EXAM_TIMER && !g_examPaused && g_examSecs > 0) {
            g_examSecs--;
            RenderExamBannerText();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void UpdateStudentExamBanner(const std::wstring& state, int secs) {
    if (state == L"stop") {
        if (g_examHwnd && IsWindow(g_examHwnd)) {
            KillTimer(g_examHwnd, IDT_EXAM_TIMER);
            DestroyWindow(g_examHwnd);
            g_examHwnd = nullptr;
        }
        return;
    }
    g_examSecs = (std::max)(0, secs);
    g_examPaused = (state == L"pause");

    if (!g_examHwnd || !IsWindow(g_examHwnd)) {
        RECT wa = {};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int w = 230, h = 36;
        int x = (std::max)((int)wa.left, (int)wa.right - w - 12);
        g_examHwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"EduLabExamBanner", L"",
                                     WS_POPUP | WS_VISIBLE, x, 8, w, h, nullptr, nullptr, g_hInst, nullptr);
    }
    RenderExamBannerText();
    if (g_examPaused) KillTimer(g_examHwnd, IDT_EXAM_TIMER);
    else SetTimer(g_examHwnd, IDT_EXAM_TIMER, 1000, nullptr);
}

// =========================================================================
// Teacher Message Popup (Auto-sizing, max 220px scrollable, "✅ Em đã hiểu ạ!")
// =========================================================================
static LRESULT CALLBACK MsgPopupProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBRUSH br = CreateSolidBrush(Theme::C_HeaderDark());
        FillRect(hdc, &rc, br);
        DeleteObject(br);
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(56, 189, 248));
        HGDIOBJ oldP = SelectObject(hdc, pen);
        HGDIOBJ oldB = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, 0, 0, rc.right, rc.bottom);
        SelectObject(hdc, oldB);
        SelectObject(hdc, oldP);
        DeleteObject(pen);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Theme::C_TitleGold());
        HGDIOBJ oldF = SelectObject(hdc, g_fTitle);
        RECT tr = { 16, 12, rc.right - 16, 36 };
        DrawTextW(hdc, L"💬 TIN NHẮN TỪ GIÁO VIÊN", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, oldF);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, Theme::C_TextMain());
        SetBkColor(hdc, Theme::C_HeaderDark());
        return (LRESULT)g_brBg;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == 1001) {
            DestroyWindow(hwnd);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void ShowTeacherMessagePopup(const std::wstring& msgText) {
    int popupW = 400;
    int textW = popupW - 32;
    HFONT msgFont = MakeFont(11.5f, false);

    HDC hdc = GetDC(nullptr);
    HGDIOBJ oldF = SelectObject(hdc, msgFont);
    RECT calcRc = { 0, 0, textW - 18, 0 };
    DrawTextW(hdc, msgText.c_str(), (int)msgText.size(), &calcRc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(hdc, oldF);
    ReleaseDC(nullptr, hdc);

    int maxBoxH = 220;
    bool needScroll = (calcRc.bottom + 14) > maxBoxH;
    int boxH = needScroll ? maxBoxH : (std::max)(44, (int)calcRc.bottom + 14);
    int popupH = 42 + boxH + 46;

    RECT wa = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = (std::max)((int)wa.left, (int)wa.right - popupW - 10);
    int y = (std::max)((int)wa.top, (int)wa.bottom - popupH - 10);

    HWND pop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"EduLabMsgPopup", L"Tin nhắn từ Giáo viên",
                               WS_POPUP | WS_VISIBLE, x, y, popupW, popupH, nullptr, nullptr, g_hInst, nullptr);

    DWORD editStyle = WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | (needScroll ? WS_VSCROLL : 0);
    HWND hEdit = CreateWindowExW(0, L"EDIT", msgText.c_str(), editStyle,
                                 16, 42, textW, boxH, pop, nullptr, g_hInst, nullptr);
    SendMessageW(hEdit, WM_SETFONT, (WPARAM)msgFont, TRUE);

    int btnW = MeasureButtonWidth(L"✅ Em đã hiểu ạ!", g_fBtn, 22);
    HWND hOk = CreateModernBtn(pop, 1001, L"✅ Em đã hiểu ạ!", popupW - btnW - 16, 42 + boxH + 8, btnW, 30, g_fBtn, Theme::C_HeaderDark());
    SetFocus(hOk);
}

// =========================================================================
// Modal Dialogs: Password Prompt, Settings, Submit Choice
// =========================================================================
struct PwdDlgState {
    HWND txtPwd;
    HWND lblErr;
    std::wstring expectedHash;
    bool ok = false;
};

static LRESULT CALLBACK PwdDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    PwdDlgState* st = reinterpret_cast<PwdDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, g_brBg);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Theme::C_TextMain());
        HGDIOBJ oldF = SelectObject(hdc, g_fCard);
        RECT tr = { 20, 18, 360, 40 };
        DrawTextW(hdc, L"🔐 Nhập mật khẩu giáo viên để tiếp tục:", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, oldF);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, Theme::C_TextMain());
        SetBkColor(hdc, Theme::C_InputBg());
        return (LRESULT)g_brInput;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, Theme::C_LockedFg());
        SetBkColor(hdc, Theme::C_BgMain());
        return (LRESULT)g_brBg;
    }
    case WM_COMMAND:
        if (st && LOWORD(wParam) == 1001) {
            wchar_t buf[256] = {};
            GetWindowTextW(st->txtPwd, buf, 256);
            if (EqualsIgnoreCaseW(SecurityHelper::HashPassword(buf), st->expectedHash)) {
                st->ok = true;
                DestroyWindow(hwnd);
            } else {
                ShowWindow(st->lblErr, SW_SHOW);
                SetFocus(st->txtPwd);
                SendMessageW(st->txtPwd, EM_SETSEL, 0, -1);
            }
        } else if (LOWORD(wParam) == 1002) {
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool ShowPasswordPrompt(HWND owner, const std::wstring& title, const std::wstring& expectedHash) {
    PwdDlgState st;
    st.expectedHash = expectedHash;

    int w = 390, h = 215;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    HWND dlg = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, L"EduLabPwdDlg", title.c_str(),
                               WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               (sw - w) / 2, (sh - h) / 2, w, h, owner, nullptr, g_hInst, nullptr);
    ApplyModernTitleBar(dlg);
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

    st.txtPwd = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_PASSWORD | ES_AUTOHSCROLL,
                                20, 48, 334, 26, dlg, nullptr, g_hInst, nullptr);
    SendMessageW(st.txtPwd, WM_SETFONT, (WPARAM)g_fCard, TRUE);

    st.lblErr = CreateWindowExW(0, L"STATIC", L"❌ Mật khẩu không đúng!", WS_CHILD,
                                20, 82, 260, 20, dlg, nullptr, g_hInst, nullptr);
    SendMessageW(st.lblErr, WM_SETFONT, (WPARAM)g_fSmall, TRUE);

    int wCancel = MeasureButtonWidth(L"Hủy", g_fBtn, 26);
    int wOk = MeasureButtonWidth(L"✅ Xác nhận", g_fBtn, 24);
    CreateModernBtn(dlg, 1002, L"Hủy", 354 - wCancel, 120, wCancel, 34, g_fBtn, Theme::C_BgMain());
    CreateModernBtn(dlg, 1001, L"✅ Xác nhận", 354 - wCancel - wOk - 10, 120, wOk, 34, g_fBtn, Theme::C_BgMain());

    SetFocus(st.txtPwd);
    if (owner) EnableWindow(owner, FALSE);
    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            SendMessageW(dlg, WM_COMMAND, 1001, 0);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            SendMessageW(dlg, WM_COMMAND, 1002, 0);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (owner) EnableWindow(owner, TRUE);
    return st.ok;
}

struct SettingsDlgState {
    HWND txtClass, txtMachine, txtStudent, txtReceive, txtWork, txtNewPwd;
    bool chkStartup = true;
    bool saved = false;
};

static LRESULT CALLBACK SettingsDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsDlgState* st = reinterpret_cast<SettingsDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, g_brBg);
        if (st) {
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, Theme::C_TextMuted());
            HGDIOBJ oldF = SelectObject(hdc, g_fSmall);
            const wchar_t* labels[] = {
                L"🏫 File cấu hình lớp học (.bmh):",
                L"💻 Đặt tên máy (VD: MAY-01, MAY-02):",
                L"👦 Tên học sinh / Tên hiển thị:",
                L"📁 Thư mục lưu bài tập giáo viên gửi:",
                L"📂 Thư mục bài làm của học sinh (để thu bài):",
                L"🔐 Đổi mật khẩu mới (để trống nếu giữ nguyên):"
            };
            int y = 16;
            for (int i = 0; i < 6; ++i) {
                RECT tr = { 22, y, 440, y + 18 };
                DrawTextW(hdc, labels[i], -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                y += (i == 0 ? 58 : 56);
            }
            SelectObject(hdc, oldF);
            DrawDarkCheckBox(hdc, 22, y + 6, st->chkStartup, L"🚀 Tự động khởi động cùng Windows", g_fCard);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (st) {
            int x = (short)LOWORD(lParam), y = (short)HIWORD(lParam);
            int chkY = 16 + 58 + 56 * 5 + 4;
            if (x >= 20 && x <= 340 && y >= chkY && y <= chkY + 26) {
                st->chkStartup = !st->chkStartup;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, Theme::C_TextMain());
        SetBkColor(hdc, Theme::C_InputBg());
        return (LRESULT)g_brInput;
    }
    case WM_COMMAND:
        if (!st) break;
        if (LOWORD(wParam) == 1003) {
            std::wstring path = OpenFileDialogW(hwnd, L"Chọn file cấu hình lớp học (.bmh)", L"BMH Class Config (*.bmh)\0*.bmh\0All files (*.*)\0*.*\0");
            if (!path.empty()) {
                std::wstring cls, secret, pwdHash;
                if (!SecurityHelper::ImportClassConfig(path, cls, secret, pwdHash)) {
                    MessageBoxW(hwnd, L"File cấu hình không hợp lệ hoặc bị hỏng!", L"Lỗi", MB_OK | MB_ICONERROR);
                } else {
                    g_config->Set(L"ClassName", cls);
                    g_config->Set(L"ClassSecret", secret);
                    g_config->Set(L"PasswordHash", pwdHash);
                    SetWindowTextW(st->txtClass, cls.c_str());
                    MessageBoxW(hwnd, (L"Đã nạp cấu hình lớp \"" + cls + L"\"!\nBấm \"Lưu cài đặt\" để hoàn tất.").c_str(), L"Thành công", MB_OK | MB_ICONINFORMATION);
                }
            }
        } else if (LOWORD(wParam) == 1001) {
            auto getTxt = [](HWND h) {
                wchar_t b[512] = {};
                GetWindowTextW(h, b, 512);
                return TrimW(b);
            };
            std::wstring machine = getTxt(st->txtMachine);
            std::wstring student = getTxt(st->txtStudent);
            std::wstring recvDir = getTxt(st->txtReceive);
            std::wstring workDir = getTxt(st->txtWork);
            std::wstring newPwd = getTxt(st->txtNewPwd);

            g_config->Set(L"MachineDisplayName", machine.empty() ? GetMachineNameW() : machine);
            g_config->Set(L"StudentName", student.empty() ? GetMachineNameW() : student);
            g_config->Set(L"ReceiveDir", recvDir);
            g_config->Set(L"WorkDir", workDir);
            if (!newPwd.empty()) g_config->Set(L"PasswordHash", SecurityHelper::HashPassword(newPwd));
            g_config->Save();

            StartupHelper::SetEnabled(L"EduLabStudent", GetExePathW(), st->chkStartup);
            st->saved = true;
            DestroyWindow(hwnd);
        } else if (LOWORD(wParam) == 1002) {
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool ShowStudentSettingsDialog(HWND owner) {
    SettingsDlgState st;
    st.chkStartup = StartupHelper::IsEnabled(L"EduLabStudent");

    int w = 470, h = 505;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    HWND dlg = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, L"EduLabSettingsDlg", L"⚙️ Cài đặt Máy Học Sinh",
                               WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               (sw - w) / 2, (sh - h) / 2, w, h, owner, nullptr, g_hInst, nullptr);
    ApplyModernTitleBar(dlg);
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

    int y = 16;
    st.txtClass = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_config->Get(L"ClassName", L"Chưa nạp").c_str(),
                                  WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL, 22, y + 21, 236, 26, dlg, nullptr, g_hInst, nullptr);
    SendMessageW(st.txtClass, WM_SETFONT, (WPARAM)g_fCard, TRUE);
    int wChoose = MeasureButtonWidth(L"📂 Chọn file (.bmh)", g_fBtn, 18);
    CreateModernBtn(dlg, 1003, L"📂 Chọn file (.bmh)", 266, y + 20, wChoose, 28, g_fBtn, Theme::C_BgMain());
    y += 58;

    auto mkEdit = [&](const std::wstring& val, bool pwd = false) {
        HWND e = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", val.c_str(),
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | (pwd ? ES_PASSWORD : 0),
                                 22, y + 21, 406, 26, dlg, nullptr, g_hInst, nullptr);
        SendMessageW(e, WM_SETFONT, (WPARAM)g_fCard, TRUE);
        y += 56;
        return e;
    };

    st.txtMachine = mkEdit(g_config->Get(L"MachineDisplayName", GetMachineNameW()));
    st.txtStudent = mkEdit(g_config->Get(L"StudentName", GetMachineNameW()));
    st.txtReceive = mkEdit(g_config->Get(L"ReceiveDir", GetDesktopPathW() + L"\\BaiTap_GiaoVien"));
    st.txtWork = mkEdit(g_config->Get(L"WorkDir", GetDesktopPathW() + L"\\BaiLam"));
    st.txtNewPwd = mkEdit(L"", true);

    int wCancel = MeasureButtonWidth(L"Hủy", g_fBtn, 26);
    int wSave = MeasureButtonWidth(L"💾 Lưu cài đặt", g_fBtn, 24);
    CreateModernBtn(dlg, 1002, L"Hủy", 428 - wCancel, y + 40, wCancel, 36, g_fBtn, Theme::C_BgMain());
    CreateModernBtn(dlg, 1001, L"💾 Lưu cài đặt", 428 - wCancel - wSave - 10, y + 40, wSave, 36, g_fBtn, Theme::C_BgMain());

    if (owner) EnableWindow(owner, FALSE);
    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (owner) EnableWindow(owner, TRUE);
    return st.saved;
}

// Submit Choice Dialog
static int ShowSubmitChoiceDialog(HWND owner) {
    struct State { int choice = 0; } st;
    auto proc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        State* s = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_PAINT) {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, g_brBg);
            EndPaint(hwnd, &ps);
            return 0;
        }
        if (msg == WM_COMMAND && s) {
            if (LOWORD(wParam) == 1001) { s->choice = 1; DestroyWindow(hwnd); }
            if (LOWORD(wParam) == 1002) { s->choice = 2; DestroyWindow(hwnd); }
            return 0;
        }
        if (msg == WM_CLOSE) { DestroyWindow(hwnd); return 0; }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    };
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = proc;
        wc.hInstance = g_hInst;
        wc.lpszClassName = L"EduLabSubmitChoiceDlg";
        RegisterClassExW(&wc);
        reg = true;
    }
    int w = 356, h = 165;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    HWND dlg = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, L"EduLabSubmitChoiceDlg", L"📤 Chọn cách nộp bài",
                               WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               (sw - w) / 2, (sh - h) / 2, w, h, owner, nullptr, g_hInst, nullptr);
    ApplyModernTitleBar(dlg);
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
    CreateModernBtn(dlg, 1001, L"📂 Nộp từ thư mục bài làm mặc định", 20, 20, 300, 36, g_fBtn, Theme::C_BgMain());
    CreateModernBtn(dlg, 1002, L"📁 Chọn file từ thư mục bất kỳ...", 20, 68, 300, 36, g_fBtn, Theme::C_BgMain());

    if (owner) EnableWindow(owner, FALSE);
    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (owner) EnableWindow(owner, TRUE);
    return st.choice;
}

// =========================================================================
// Actions & Network Handlers
// =========================================================================
static int SendAllFilesInFolder(const std::wstring& folder) {
    int sent = 0;
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW((folder + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring full = folder + L"\\" + fd.cFileName;
        HANDLE hf = CreateFileW(full.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            DWORD sz = GetFileSize(hf, nullptr);
            if (sz != INVALID_FILE_SIZE && sz < 80 * 1024 * 1024) {
                std::vector<uint8_t> data(sz);
                DWORD rd = 0;
                ReadFile(hf, data.data(), sz, &rd, nullptr);
                SendPacketSafe(PacketType::StudentFileUpload, PackFile(fd.cFileName, data));
                sent++;
            }
            CloseHandle(hf);
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return sent;
}

static void OnSubmitFileClick() {
    {
        std::lock_guard<std::mutex> lk(g_sendMtx);
        if (g_tcpSock == INVALID_SOCKET) {
            MessageBoxW(g_mainHwnd, L"Chưa kết nối được với máy Giáo viên!", L"Thông báo", MB_OK | MB_ICONWARNING);
            return;
        }
    }
    int choice = ShowSubmitChoiceDialog(g_mainHwnd);
    if (choice == 1) {
        std::wstring workDir = g_config->Get(L"WorkDir", GetDesktopPathW() + L"\\BaiLam");
        int count = SendAllFilesInFolder(workDir);
        if (count > 0) {
            MessageBoxW(g_mainHwnd, (L"Đã nộp " + std::to_wstring(count) + L" file từ thư mục bài làm!").c_str(), L"Thành công", MB_OK | MB_ICONINFORMATION);
        } else {
            MessageBoxW(g_mainHwnd, (L"Thư mục bài làm (" + workDir + L") chưa có file nào!").c_str(), L"Thông báo", MB_OK | MB_ICONINFORMATION);
        }
    } else if (choice == 2) {
        std::wstring filePath = OpenFileDialogW(g_mainHwnd, L"Chọn file bài làm để nộp cho Giáo viên", L"All files (*.*)\0*.*\0");
        if (!filePath.empty()) {
            HANDLE hf = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hf != INVALID_HANDLE_VALUE) {
                DWORD sz = GetFileSize(hf, nullptr);
                std::vector<uint8_t> data(sz);
                DWORD rd = 0;
                ReadFile(hf, data.data(), sz, &rd, nullptr);
                CloseHandle(hf);
                size_t sl = filePath.find_last_of(L"\\/");
                std::wstring fname = (sl != std::wstring::npos) ? filePath.substr(sl + 1) : filePath;
                SendPacketSafe(PacketType::StudentFileUpload, PackFile(fname, data));
                MessageBoxW(g_mainHwnd, (L"Đã nộp bài \"" + fname + L"\" thành công!").c_str(), L"Thành công", MB_OK | MB_ICONINFORMATION);
            }
        }
    }
}

static void OnOpenReceiveDirClick() {
    std::wstring dir = g_config->Get(L"ReceiveDir", GetDesktopPathW() + L"\\BaiTap_GiaoVien");
    EnsureDirRecursiveW(dir);
    ShellExecuteW(nullptr, L"open", L"explorer.exe", dir.c_str(), nullptr, SW_SHOW);
}

static void OnSettingsClick() {
    std::wstring hash = g_config->Get(L"PasswordHash", SecurityHelper::HashPassword(DEFAULT_PASSWORD));
    if (ShowPasswordPrompt(g_mainHwnd, L"Xác thực Giáo viên — Cài đặt", hash)) {
        if (ShowStudentSettingsDialog(g_mainHwnd)) {
            CloseTcpSocket();
            {
                std::lock_guard<std::mutex> lk(g_netMtx);
                g_teacherIp.clear();
            }
            RefreshLabels();
        }
    }
}

static void OnRequestExitClick() {
    std::wstring hash = g_config->Get(L"PasswordHash", SecurityHelper::HashPassword(DEFAULT_PASSWORD));
    if (ShowPasswordPrompt(g_mainHwnd, L"Xác thực Giáo viên — Thoát phần mềm", hash)) {
        g_allowExit = true;
        g_running.store(false);
        WebBlocker::Stop();
        SetLockedState(false);
        CloseTcpSocket();
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
    }
}

static void HandleServerPacket(PacketType type, const std::vector<uint8_t>& payload) {
    switch (type) {
    case PacketType::LockInput:
        PostUiAction([]() { SetLockedState(true); });
        break;
    case PacketType::UnlockInput:
        PostUiAction([]() { SetLockedState(false); });
        break;
    case PacketType::SetQuality:
        g_highQuality.store(!payload.empty() && payload[0] == 1);
        break;
    case PacketType::SendFile: {
        std::wstring fname;
        std::vector<uint8_t> fdata;
        if (UnpackFile(payload, fname, fdata)) {
            std::wstring dir = g_config->Get(L"ReceiveDir", GetDesktopPathW() + L"\\BaiTap_GiaoVien");
            EnsureDirRecursiveW(dir);
            size_t sl = fname.find_last_of(L"\\/");
            std::wstring safe = (sl != std::wstring::npos) ? fname.substr(sl + 1) : fname;
            std::wstring full = dir + L"\\" + safe;
            HANDLE hf = CreateFileW(full.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hf != INVALID_HANDLE_VALUE) {
                DWORD w = 0;
                WriteFile(hf, fdata.data(), (DWORD)fdata.size(), &w, nullptr);
                CloseHandle(hf);
            }
            PostUiAction([safe]() {
                std::wstring line = NowTimeStrW() + L" - " + safe;
                SendMessageW(g_lstFiles, LB_INSERTSTRING, 0, (LPARAM)line.c_str());
            });
        }
        break;
    }
    case PacketType::CollectFilesReq: {
        std::wstring recvDir = g_config->Get(L"ReceiveDir", GetDesktopPathW() + L"\\BaiTap_GiaoVien");
        std::wstring workDir = g_config->Get(L"WorkDir", GetDesktopPathW() + L"\\BaiLam");
        SendAllFilesInFolder(recvDir);
        if (!EqualsIgnoreCaseW(recvDir, workDir)) SendAllFilesInFolder(workDir);
        break;
    }
    case PacketType::Ping:
        SendPacketSafe(PacketType::Pong, {});
        break;
    case PacketType::RemoteMouse:
        if (payload.size() >= 7) {
            uint8_t act = payload[0];
            uint16_t nx = 0, ny = 0;
            int16_t wheel = 0;
            memcpy(&nx, payload.data() + 1, 2);
            memcpy(&ny, payload.data() + 3, 2);
            memcpy(&wheel, payload.data() + 5, 2);
            PostUiAction([act, nx, ny, wheel]() { InputBlocker::InjectMouse(act, nx, ny, wheel); });
        }
        break;
    case PacketType::RemoteKey:
        if (payload.size() >= 2) {
            uint8_t vk = payload[0];
            bool isUp = (payload[1] == 1);
            PostUiAction([vk, isUp]() { InputBlocker::InjectKey(vk, isUp); });
        }
        break;
    case PacketType::BroadcastFrame:
        if (!payload.empty()) {
            std::vector<uint8_t> copy = payload;
            PostUiAction([copy]() { ShowBroadcastFrame(copy); });
        }
        break;
    case PacketType::StopBroadcast:
        PostUiAction([]() { StopBroadcastViewer(); });
        break;
    case PacketType::WebFilterPolicy: {
        auto parts = UnpackStrings(payload);
        int mode = (parts.size() > 0) ? _wtoi(parts[0].c_str()) : 0;
        std::wstring bl = parts.size() > 1 ? parts[1] : L"";
        std::wstring wl = parts.size() > 2 ? parts[2] : L"";
        std::wstring kw = parts.size() > 3 ? parts[3] : L"";
        WebBlocker::ApplyPolicy(mode, bl, wl, kw);
        break;
    }
    case PacketType::TeacherMessage: {
        auto parts = UnpackStrings(payload);
        std::wstring msg = parts.size() > 0 ? parts[0] : L"";
        if (!msg.empty()) {
            PostUiAction([msg]() {
                std::wstring line = NowTimeStrW() + L" 💬 GV: " + msg;
                SendMessageW(g_lstFiles, LB_INSERTSTRING, 0, (LPARAM)line.c_str());
                ShowTeacherMessagePopup(msg);
            });
        }
        break;
    }
    case PacketType::RenameMachine: {
        auto parts = UnpackStrings(payload);
        std::wstring newName = parts.size() > 0 ? TrimW(parts[0]) : L"";
        if (!newName.empty()) {
            g_config->Set(L"MachineDisplayName", newName);
            g_config->Save();
            PostUiAction([]() { RefreshLabels(); });
        }
        break;
    }
    case PacketType::ExamTimerSync: {
        auto parts = UnpackStrings(payload);
        std::wstring st = parts.size() > 0 ? parts[0] : L"stop";
        int secs = parts.size() > 1 ? _wtoi(parts[1].c_str()) : 0;
        PostUiAction([st, secs]() { UpdateStudentExamBanner(st, secs); });
        break;
    }
    default:
        break;
    }
}

// =========================================================================
// Background Network & Screen Capture Threads
// =========================================================================
static void UdpDiscoveryLoop() {
    while (g_running.load()) {
        SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (udp == INVALID_SOCKET) { Sleep(2000); continue; }

        BOOL reuse = TRUE;
        setsockopt(udp, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        DWORD timeout = 3000;
        setsockopt(udp, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));

        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(UDP_DISCOVERY_PORT);

        if (bind(udp, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
            while (g_running.load()) {
                char buf[1024] = {};
                sockaddr_in remote = {};
                int rlen = sizeof(remote);
                int recvd = recvfrom(udp, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&remote), &rlen);
                if (recvd > 0) {
                    buf[recvd] = '\0';
                    std::wstring msg = Utf8ToWide(std::string(buf, recvd));
                    std::vector<std::wstring> parts;
                    std::wstringstream ss(msg);
                    std::wstring item;
                    while (std::getline(ss, item, L'|')) parts.push_back(item);
                    if (parts.size() >= 4 && parts[0] == Utf8ToWide(DISCOVERY_MAGIC)) {
                        std::wstring bCls = TrimW(parts[1]);
                        int port = _wtoi(parts[2].c_str());
                        std::wstring bSec = TrimW(parts[3]);
                        std::wstring myCls = TrimW(g_config->Get(L"ClassName", L""));
                        std::wstring mySec = TrimW(g_config->Get(L"ClassSecret", L""));
                        if (!mySec.empty() && EqualsIgnoreCaseW(bCls, myCls) && bSec == mySec && port > 0) {
                            wchar_t ipBuf[64] = {};
                            InetNtopW(AF_INET, &remote.sin_addr, ipBuf, 64);
                            std::lock_guard<std::mutex> lk(g_netMtx);
                            g_teacherIp = ipBuf;
                            g_teacherPort = port;
                        }
                    }
                }
            }
        }
        closesocket(udp);
        Sleep(2000);
    }
}

static void TcpClientLoop() {
    while (g_running.load()) {
        std::wstring tip;
        int tport = DEFAULT_TCP_PORT;
        {
            std::lock_guard<std::mutex> lk(g_netMtx);
            tip = g_teacherIp;
            tport = g_teacherPort;
        }
        if (tip.empty()) { Sleep(1000); continue; }

        SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) { Sleep(2000); continue; }

        sockaddr_in srv = {};
        srv.sin_family = AF_INET;
        srv.sin_port = htons(static_cast<u_short>(tport));
        InetPtonW(AF_INET, tip.c_str(), &srv.sin_addr);

        if (connect(sock, reinterpret_cast<sockaddr*>(&srv), sizeof(srv)) == 0) {
            {
                std::lock_guard<std::mutex> lk(g_sendMtx);
                g_tcpSock = sock;
            }
            std::wstring cls = g_config->Get(L"ClassName", L"");
            std::wstring sec = g_config->Get(L"ClassSecret", L"");
            std::wstring mach = g_config->Get(L"MachineDisplayName", GetMachineNameW());
            std::wstring stu = g_config->Get(L"StudentName", GetMachineNameW());
            SendPacketSafe(PacketType::Hello, PackStrings({ cls, sec, mach, stu }));
            PostUiAction([]() { RefreshLabels(); });

            while (g_running.load()) {
                PacketType ptype;
                std::vector<uint8_t> payload;
                if (!ReadPacket(sock, ptype, payload)) break;
                HandleServerPacket(ptype, payload);
            }
        }

        CloseTcpSocket();
        {
            std::lock_guard<std::mutex> lk(g_netMtx);
            g_teacherIp.clear();
        }
        PostUiAction([]() {
            SetLockedState(false);
            StopBroadcastViewer();
            UpdateStudentExamBanner(L"stop", 0);
            RefreshLabels();
        });
        Sleep(2000);
    }
}

static void ScreenCaptureLoop() {
    while (g_running.load()) {
        bool connected = false;
        {
            std::lock_guard<std::mutex> lk(g_sendMtx);
            connected = (g_tcpSock != INVALID_SOCKET);
        }
        if (connected) {
            bool hq = g_highQuality.load();
            int sw = GetSystemMetrics(SM_CXSCREEN);
            int sh = GetSystemMetrics(SM_CYSCREEN);
            int tw = 360, th = 202;
            ULONG q = 45;
            if (hq && sw > 0 && sh > 0) {
                double sc = (std::min)(1.0, (std::min)(1600.0 / sw, 900.0 / sh));
                tw = (std::max)(320, (int)(sw * sc));
                th = (std::max)(180, (int)(sh * sc));
                q = 85;
            }
            std::vector<uint8_t> jpg = CaptureScreenJpeg(tw, th, q, hq);
            if (!jpg.empty()) SendPacketSafe(PacketType::ScreenFrame, jpg);
        }
        Sleep(g_highQuality.load() ? 120 : 900);
    }
}

// =========================================================================
// Main Student Window Procedure
// =========================================================================
static void ToggleShowWindow() {
    if (IsWindowVisible(g_mainHwnd)) {
        ShowWindow(g_mainHwnd, SW_HIDE);
    } else {
        PositionBottomRight(g_mainHwnd);
        ShowWindow(g_mainHwnd, SW_SHOW);
        SetForegroundWindow(g_mainHwnd);
    }
}

static LRESULT CALLBACK StudentWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_mainHwnd = hwnd;
        HFONT fBtn = g_fBtn;

        g_btnMin = CreateModernBtn(hwnd, IDC_BTN_MIN, L"—", 380 - 68, 13, 28, 28, fBtn, Theme::C_HeaderDark(), false, true);
        g_btnSettings = CreateModernBtn(hwnd, IDC_BTN_SETTINGS, L"⚙️", 380 - 36, 13, 28, 28, g_fEmoji, Theme::C_HeaderDark(), false, true);

        g_lstFiles = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                                     WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT,
                                     24, 134, 332, 78, hwnd, (HMENU)(INT_PTR)IDC_LST_FILES, g_hInst, nullptr);
        SendMessageW(g_lstFiles, WM_SETFONT, (WPARAM)g_fSmall, TRUE);

        int wSub = MeasureButtonWidth(L"📤 Nộp bài", fBtn, 22);
        int wOpen = MeasureButtonWidth(L"📁 Mở bài tập", fBtn, 22);
        int wExit = MeasureButtonWidth(L"🚪 Thoát", fBtn, 22);
        int gap = 10;
        int startX = (380 - (wSub + wOpen + wExit + gap * 2)) / 2;
        int btnY = 232;

        g_btnSubmit = CreateModernBtn(hwnd, IDC_BTN_SUBMIT, L"📤 Nộp bài", startX, btnY, wSub, 32, fBtn, Theme::C_BgMain());
        g_btnOpen = CreateModernBtn(hwnd, IDC_BTN_OPEN_FOLDER, L"📁 Mở bài tập", startX + wSub + gap, btnY, wOpen, 32, fBtn, Theme::C_BgMain());
        g_btnExit = CreateModernBtn(hwnd, IDC_BTN_EXIT, L"🚪 Thoát", startX + wSub + gap + wOpen + gap, btnY, wExit, 32, fBtn, Theme::C_BgMain());
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        FillRect(hdc, &rc, g_brBg);

        // Header
        RECT hdrRc = { 1, 1, w - 1, 55 };
        HBRUSH hBr = CreateSolidBrush(Theme::C_HeaderDark());
        FillRect(hdc, &hdrRc, hBr);
        DeleteObject(hBr);

        if (g_appIcon) DrawIconEx(hdc, 11, 12, g_appIcon, 32, 32, 0, nullptr, DI_NORMAL);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Theme::C_TitleGold());
        HGDIOBJ oldF = SelectObject(hdc, g_fTitle);
        RECT rTitle = { 48, 7, w - 76, 30 };
        DrawTextW(hdc, L"QUẢN LÝ PHÒNG MÁY", -1, &rTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

        SetTextColor(hdc, RGB(255, 255, 255));
        SelectObject(hdc, g_fSmall);
        RECT rCls = { 49, 28, w - 76, 48 };
        DrawTextW(hdc, g_classLineText.c_str(), -1, &rCls, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

        // Status Card
        DrawRoundedBox(hdc, 12, 60, 356, 164, 10.0f, Theme::Surface(), Theme::Border());

        SetTextColor(hdc, g_statusColor);
        SelectObject(hdc, g_fCard);
        RECT rSt = { 24, 70, 356, 90 };
        DrawTextW(hdc, g_statusText.c_str(), -1, &rSt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

        SetTextColor(hdc, Theme::C_TextMuted());
        SelectObject(hdc, g_fSmall);
        RECT rStu = { 24, 92, 356, 110 };
        DrawTextW(hdc, g_studentLineText.c_str(), -1, &rStu, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

        RECT rLblF = { 24, 114, 356, 132 };
        DrawTextW(hdc, L"📄 Bài tập nhận từ Giáo viên:", -1, &rLblF, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(hdc, oldF);

        // Outer 1px border
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(48, 48, 52));
        HGDIOBJ oldP = SelectObject(hdc, pen);
        HGDIOBJ oldB = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, 0, 0, w, h);
        SelectObject(hdc, oldB);
        SelectObject(hdc, oldP);
        DeleteObject(pen);

        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, Theme::C_TextMain());
        SetBkColor(hdc, Theme::C_InputBg());
        return (LRESULT)g_brInput;
    }
    case WM_APP_ACTION: {
        std::vector<std::function<void()>> tasks;
        {
            std::lock_guard<std::mutex> lk(g_uiQueueMtx);
            tasks.swap(g_uiQueue);
        }
        for (auto& fn : tasks) fn();
        return 0;
    }
    case WM_TRAY_ICON:
        if (LOWORD(lParam) == WM_LBUTTONUP) {
            ToggleShowWindow();
        } else if (LOWORD(lParam) == WM_RBUTTONUP) {
            HMENU hMenu = CreatePopupMenu();
            AppendMenuW(hMenu, MF_STRING, IDM_TRAY_TOGGLE, L"🪟 Mở / Ẩn cửa sổ");
            AppendMenuW(hMenu, MF_STRING, IDM_TRAY_SUBMIT, L"📤 Nộp bài");
            AppendMenuW(hMenu, MF_STRING, IDM_TRAY_FOLDER, L"📁 Mở bài tập");
            AppendMenuW(hMenu, MF_STRING, IDM_TRAY_SETTINGS, L"⚙️ Cài đặt");
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMenu, MF_STRING, IDM_TRAY_EXIT, L"🚪 Thoát");
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);
            TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
            DestroyMenu(hMenu);
        }
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BTN_MIN: ShowWindow(hwnd, SW_HIDE); break;
        case IDC_BTN_SETTINGS:
        case IDM_TRAY_SETTINGS: OnSettingsClick(); break;
        case IDC_BTN_SUBMIT:
        case IDM_TRAY_SUBMIT: OnSubmitFileClick(); break;
        case IDC_BTN_OPEN_FOLDER:
        case IDM_TRAY_FOLDER: OnOpenReceiveDirClick(); break;
        case IDC_BTN_EXIT:
        case IDM_TRAY_EXIT: OnRequestExitClick(); break;
        case IDM_TRAY_TOGGLE: ToggleShowWindow(); break;
        }
        return 0;
    case WM_CLOSE:
        if (!g_allowExit) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        break;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void EnsureDefaultConfig() {
    bool ch = false;
    if (g_config->Get(L"PasswordHash", L"").empty()) { g_config->Set(L"PasswordHash", SecurityHelper::HashPassword(DEFAULT_PASSWORD)); ch = true; }
    if (g_config->Get(L"ClassName", L"").empty()) { g_config->Set(L"ClassName", L"Lop3A"); ch = true; }
    if (g_config->Get(L"MachineDisplayName", L"").empty()) { g_config->Set(L"MachineDisplayName", GetMachineNameW()); ch = true; }
    if (g_config->Get(L"StudentName", L"").empty()) { g_config->Set(L"StudentName", GetMachineNameW()); ch = true; }
    if (g_config->Get(L"ReceiveDir", L"").empty()) { g_config->Set(L"ReceiveDir", GetDesktopPathW() + L"\\BaiTap_GiaoVien"); ch = true; }
    if (g_config->Get(L"WorkDir", L"").empty()) { g_config->Set(L"WorkDir", GetDesktopPathW() + L"\\BaiLam"); ch = true; }
    if (ch) g_config->Save();
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"EduLabStudent_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    g_hInst = hInstance;
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    Gdiplus::GdiplusStartupInput gdipIn;
    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartup(&gdipToken, &gdipIn, nullptr);

    INITCOMMONCONTROLSEX icex = { sizeof(icex), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icex);
    RegisterModernControls(hInstance);

    g_appIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    g_fTitle = MakeFont(11.0f, true);
    g_fSub = MakeFont(9.5f, false);
    g_fCard = MakeFont(9.2f, false);
    g_fSmall = MakeFont(8.4f, false);
    g_fBtn = MakeFont(9.2f, false);
    g_fEmoji = MakeFont(10.0f, false, L"Segoe UI Emoji");

    g_brBg = CreateSolidBrush(Theme::C_BgMain());
    g_brSurface = CreateSolidBrush(Theme::C_Surface());
    g_brInput = CreateSolidBrush(Theme::C_InputBg());

    auto regCls = [&](const wchar_t* name, WNDPROC proc) {
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = proc;
        wc.hInstance = hInstance;
        wc.lpszClassName = name;
        wc.hIcon = g_appIcon;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&wc);
    };
    regCls(L"EduLabStudentMain", StudentWndProc);
    regCls(L"EduLabLockOverlay", LockOverlayProc);
    regCls(L"EduLabScreenViewer", ScreenViewerProc);
    regCls(L"EduLabExamBanner", ExamBannerProc);
    regCls(L"EduLabMsgPopup", MsgPopupProc);
    regCls(L"EduLabPwdDlg", PwdDlgProc);
    regCls(L"EduLabSettingsDlg", SettingsDlgProc);

    g_config = new AppConfig(L"student");
    EnsureDefaultConfig();

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"EduLabStudentMain", L"Quản lý phòng máy v1.5",
                                WS_POPUP, 0, 0, 380, 276, nullptr, nullptr, hInstance, nullptr);
    PositionBottomRight(hwnd);
    RefreshLabels();

    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hwnd;
    g_nid.uID = ID_TRAY_ICON;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY_ICON;
    g_nid.hIcon = g_appIcon;
    wcscpy_s(g_nid.szTip, 128, L"Quản lý phòng máy v1.5");
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    std::thread(UdpDiscoveryLoop).detach();
    std::thread(TcpClientLoop).detach();
    std::thread(ScreenCaptureLoop).detach();
    WebBlocker::Start([](const std::wstring& reason) {
        DWORD now = GetTickCount();
        if (now - g_lastWebNotifyTick > 3500) {
            g_lastWebNotifyTick = now;
            PostUiAction([reason]() {
                g_nid.uFlags = NIF_INFO;
                wcscpy_s(g_nid.szInfoTitle, 64, L"Quản lý phòng máy - Chặn web");
                std::wstring info = L"🚫 Trang web bị chặn (" + reason + L")";
                wcsncpy_s(g_nid.szInfo, 256, info.c_str(), 255);
                g_nid.dwInfoFlags = NIIF_WARNING;
                Shell_NotifyIconW(NIM_MODIFY, &g_nid);
            });
        }
    });

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_running.store(false);
    WebBlocker::Stop();
    InputBlocker::Unlock();
    CloseTcpSocket();
    Gdiplus::GdiplusShutdown(gdipToken);
    WSACleanup();
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
