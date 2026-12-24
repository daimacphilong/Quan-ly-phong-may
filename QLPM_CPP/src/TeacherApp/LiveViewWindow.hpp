#pragma once
#include "../Shared/Protocol.hpp"
#include "../Shared/ModernUI.hpp"
#include <mutex>
#include <memory>
#include <functional>

namespace EduLab {

struct StudentSession {
    std::wstring id;
    std::wstring machineName;
    std::wstring studentName;
    std::wstring ipAddress;
    SOCKET sock = INVALID_SOCKET;
    std::mutex sendMtx;
    bool isLocked = false;
    bool isSelected = false;
    Gdiplus::Bitmap* lastFrame = nullptr;

    // Card layout rect in grid
    RECT cardRect = {};

    ~StudentSession() {
        delete lastFrame;
        lastFrame = nullptr;
    }

    void SendPacket(PacketType type, const std::vector<uint8_t>& payload) {
        std::lock_guard<std::mutex> lk(sendMtx);
        if (sock != INVALID_SOCKET) {
            WritePacket(sock, type, payload);
        }
    }

    void Close() {
        std::lock_guard<std::mutex> lk(sendMtx);
        if (sock != INVALID_SOCKET) {
            shutdown(sock, SD_BOTH);
            closesocket(sock);
            sock = INVALID_SOCKET;
        }
    }
};

class LiveViewWindow {
public:
    enum {
        IDC_LV_LOCK = 601,
        IDC_LV_REMOTE,
        IDC_LV_SHARE,
        IDC_LV_MSG,
        IDC_LV_RENAME,
        IDC_LV_SEND,
        IDC_LV_SHOT,
        IDC_LV_CLOSE
    };

    HWND hwnd = nullptr;
    std::shared_ptr<StudentSession> session;
    HFONT fInfo = nullptr, fBtn = nullptr;
    HWND btnLock = nullptr, btnRemote = nullptr, btnShare = nullptr;
    HWND btnMsg = nullptr, btnRename = nullptr, btnSend = nullptr, btnShot = nullptr, btnClose = nullptr;
    bool remoteEnabled = false;
    bool isSharing = false;
    DWORD lastMoveTick = 0;
    int bottomBarH = 52;

    std::mutex frameMtx;
    Gdiplus::Bitmap* liveFrame = nullptr;

    std::function<void(std::shared_ptr<StudentSession>)> onLockToggle;
    std::function<void(std::shared_ptr<StudentSession>)> onSendFile;
    std::function<void(std::shared_ptr<StudentSession>)> onSendMessage;
    std::function<void(std::shared_ptr<StudentSession>)> onRename;
    std::function<void(std::shared_ptr<StudentSession>, bool)> onShareToggle;
    std::function<void()> onClosed;

    static void RegisterClass(HINSTANCE hInst, HICON icon) {
        static bool reg = false;
        if (reg) return;
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = L"EduLabLiveViewWnd";
        wc.hIcon = icon;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&wc);
        reg = true;
    }

    void Create(HWND owner, HINSTANCE hInst, std::shared_ptr<StudentSession> sess, bool initSharing, HFONT fontInfo, HFONT fontBtn) {
        session = sess;
        isSharing = initSharing;
        fInfo = fontInfo;
        fBtn = fontBtn;
        if (sess->lastFrame) {
            liveFrame = sess->lastFrame->Clone(0, 0, sess->lastFrame->GetWidth(), sess->lastFrame->GetHeight(), PixelFormat32bppARGB);
        }

        std::wstring title = L"Live View — " + sess->machineName + L" (" + sess->studentName + L")";
        int w = 1040, h = 640;
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        hwnd = CreateWindowExW(0, L"EduLabLiveViewWnd", title.c_str(),
                               WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               (sw - w) / 2, (sh - h) / 2, w, h, owner, nullptr, hInst, this);
        ApplyModernTitleBar(hwnd);
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
        sess->SendPacket(PacketType::SetQuality, { 1 });
    }

    void UpdateFrame(Gdiplus::Bitmap* bmp) {
        if (!bmp) return;
        Gdiplus::Bitmap* copy = bmp->Clone(0, 0, bmp->GetWidth(), bmp->GetHeight(), PixelFormat32bppARGB);
        if (!copy) return;
        {
            std::lock_guard<std::mutex> lk(frameMtx);
            delete liveFrame;
            liveFrame = copy;
        }
        if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
    }

    void RefreshTitle() {
        if (!hwnd || !IsWindow(hwnd)) return;
        std::wstring title = L"Live View — " + session->machineName + L" (" + session->studentName + L")";
        SetWindowTextW(hwnd, title.c_str());
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void RefreshLockBtn() {
        if (!btnLock) return;
        std::wstring t = session->isLocked ? L"🔓 Mở khóa" : L"🔒 Khóa máy";
        SetWindowTextW(btnLock, t.c_str());
        LayoutButtons();
    }

private:
    void LayoutButtons() {
        if (!hwnd) return;
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        int wClose = MeasureButtonWidth(L"Đóng", fBtn, 22);
        int xClose = (std::max)(12, w - wClose - 12);

        struct BtnItem { HWND h; int w; };
        wchar_t lockTxt[64] = {};
        GetWindowTextW(btnLock, lockTxt, 64);
        wchar_t remTxt[64] = {};
        GetWindowTextW(btnRemote, remTxt, 64);
        wchar_t shTxt[64] = {};
        GetWindowTextW(btnShare, shTxt, 64);

        BtnItem items[] = {
            { btnLock,   MeasureButtonWidth(lockTxt, fBtn, 18) },
            { btnRemote, MeasureButtonWidth(remTxt, fBtn, 18) },
            { btnShare,  MeasureButtonWidth(shTxt, fBtn, 18) },
            { btnMsg,    MeasureButtonWidth(L"💬 Nhắn tin", fBtn, 18) },
            { btnRename, MeasureButtonWidth(L"✏️ Đổi tên", fBtn, 18) },
            { btnSend,   MeasureButtonWidth(L"📤 Gửi file", fBtn, 18) },
            { btnShot,   MeasureButtonWidth(L"📸 Chụp ảnh", fBtn, 18) }
        };

        int maxLeftX = (std::max)(200, xClose - 10);
        int cx = 12, row = 0;
        for (int i = 0; i < 7; ++i) {
            if (cx > 12 && cx + items[i].w > maxLeftX) {
                cx = 12;
                row++;
            }
            items[i].h && MoveWindow(items[i].h, cx, 0, items[i].w, 32, TRUE);
            cx += items[i].w + 6;
        }
        bottomBarH = (row + 1) * 38 + 14;
        int topY = h - bottomBarH + 9;
        // Re-position with exact Y
        cx = 12; row = 0;
        for (int i = 0; i < 7; ++i) {
            if (cx > 12 && cx + items[i].w > maxLeftX) {
                cx = 12;
                row++;
            }
            MoveWindow(items[i].h, cx, topY + row * 38, items[i].w, 32, TRUE);
            cx += items[i].w + 6;
        }
        MoveWindow(btnClose, xClose, topY, wClose, 32, TRUE);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    bool TryMapToNormalized(int px, int py, uint16_t& nx, uint16_t& ny) {
        std::lock_guard<std::mutex> lk(frameMtx);
        if (!liveFrame) return false;
        RECT rc;
        GetClientRect(hwnd, &rc);
        int boxW = rc.right - rc.left;
        int boxH = rc.bottom - rc.top - 52 - bottomBarH;
        if (boxW <= 0 || boxH <= 0) return false;

        float imgW = (float)liveFrame->GetWidth();
        float imgH = (float)liveFrame->GetHeight();
        float scale = (std::min)(boxW / imgW, boxH / imgH);
        float dispW = imgW * scale;
        float dispH = imgH * scale;
        float ox = (boxW - dispW) / 2.0f;
        float oy = 52.0f + (boxH - dispH) / 2.0f;

        float rx = (px - ox) / dispW;
        float ry = (py - oy) / dispH;
        if (rx < 0.0f) rx = 0.0f; if (rx > 1.0f) rx = 1.0f;
        if (ry < 0.0f) ry = 0.0f; if (ry > 1.0f) ry = 1.0f;
        nx = static_cast<uint16_t>(rx * 65535.0f);
        ny = static_cast<uint16_t>(ry * 65535.0f);
        return true;
    }

    void SendMouse(uint8_t act, int x, int y, int16_t wheel) {
        uint16_t nx = 0, ny = 0;
        if (!TryMapToNormalized(x, y, nx, ny)) return;
        std::vector<uint8_t> buf(7);
        buf[0] = act;
        memcpy(buf.data() + 1, &nx, 2);
        memcpy(buf.data() + 3, &ny, 2);
        memcpy(buf.data() + 5, &wheel, 2);
        session->SendPacket(PacketType::RemoteMouse, buf);
    }

    void OnScreenshot() {
        std::lock_guard<std::mutex> lk(frameMtx);
        if (!liveFrame) return;
        std::wstring dir = GetDesktopPathW() + L"\\EduLab_Screenshots";
        EnsureDirRecursiveW(dir);
        std::wstring file = dir + L"\\" + SanitizeFileNameW(session->machineName) + L"_" + NowFileStampW() + L".png";
        CLSID pngClsid;
        if (GetEncoderClsid(L"image/png", &pngClsid) >= 0) {
            if (liveFrame->Save(file.c_str(), &pngClsid, nullptr) == Gdiplus::Ok) {
                MessageBoxW(hwnd, (L"Đã lưu ảnh màn hình tại:\n" + file).c_str(), L"Chụp màn hình", MB_OK | MB_ICONINFORMATION);
            }
        }
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        LiveViewWindow* self = reinterpret_cast<LiveViewWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = reinterpret_cast<LiveViewWindow*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd = hwnd;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        switch (msg) {
        case WM_CREATE:
            ApplyModernTitleBar(hwnd);
            self->btnLock = CreateModernBtn(hwnd, IDC_LV_LOCK, self->session->isLocked ? L"🔓 Mở khóa" : L"🔒 Khóa máy", 0, 0, 100, 32, self->fBtn, Theme::C_HeaderDark());
            self->btnRemote = CreateModernBtn(hwnd, IDC_LV_REMOTE, L"🖱️ Điều khiển: Tắt", 0, 0, 130, 32, self->fBtn, Theme::C_HeaderDark());
            self->btnShare = CreateModernBtn(hwnd, IDC_LV_SHARE, self->isSharing ? L"⏹️ Dừng chiếu" : L"📡 Chiếu cả lớp", 0, 0, 120, 32, self->fBtn, Theme::C_HeaderDark());
            SetModernBtnActive(self->btnShare, self->isSharing);
            self->btnMsg = CreateModernBtn(hwnd, IDC_LV_MSG, L"💬 Nhắn tin", 0, 0, 100, 32, self->fBtn, Theme::C_HeaderDark());
            self->btnRename = CreateModernBtn(hwnd, IDC_LV_RENAME, L"✏️ Đổi tên", 0, 0, 100, 32, self->fBtn, Theme::C_HeaderDark());
            self->btnSend = CreateModernBtn(hwnd, IDC_LV_SEND, L"📤 Gửi file", 0, 0, 100, 32, self->fBtn, Theme::C_HeaderDark());
            self->btnShot = CreateModernBtn(hwnd, IDC_LV_SHOT, L"📸 Chụp ảnh", 0, 0, 110, 32, self->fBtn, Theme::C_HeaderDark());
            self->btnClose = CreateModernBtn(hwnd, IDC_LV_CLOSE, L"Đóng", 0, 0, 70, 32, self->fBtn, Theme::C_HeaderDark());
            self->LayoutButtons();
            return 0;

        case WM_SIZE:
            self->LayoutButtons();
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left, h = rc.bottom - rc.top;
            if (w > 0 && h > 0) {
                HDC memDC = CreateCompatibleDC(hdc);
                HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
                HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

                RECT topRc = { 0, 0, w, 52 };
                HBRUSH hdrBr = CreateSolidBrush(Theme::C_HeaderDark());
                FillRect(memDC, &topRc, hdrBr);
                RECT botRc = { 0, h - self->bottomBarH, w, h };
                FillRect(memDC, &botRc, hdrBr);
                DeleteObject(hdrBr);

                RECT midRc = { 0, 52, w, h - self->bottomBarH };
                HBRUSH midBr = CreateSolidBrush(RGB(2, 6, 23));
                FillRect(memDC, &midRc, midBr);
                DeleteObject(midBr);

                SetBkMode(memDC, TRANSPARENT);
                SetTextColor(memDC, Theme::C_TextMain());
                HGDIOBJ oldF = SelectObject(memDC, self->fInfo);
                std::wstring info = L"🖥️ " + self->session->machineName + L"  •  👦 " + self->session->studentName;
                RECT ir = { 16, 0, w - 16, 52 };
                DrawTextW(memDC, info.c_str(), -1, &ir, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(memDC, oldF);

                {
                    std::lock_guard<std::mutex> lk(self->frameMtx);
                    if (self->liveFrame && (midRc.bottom - midRc.top) > 10) {
                        Gdiplus::Graphics g(memDC);
                        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                        float iw = (float)self->liveFrame->GetWidth();
                        float ih = (float)self->liveFrame->GetHeight();
                        float aw = (float)w;
                        float ah = (float)(midRc.bottom - midRc.top);
                        float sc = (std::min)(aw / iw, ah / ih);
                        float dw = iw * sc, dh = ih * sc;
                        g.DrawImage(self->liveFrame, (aw - dw) / 2.0f, 52.0f + (ah - dh) / 2.0f, dw, dh);
                    }
                }

                BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
                SelectObject(memDC, oldBmp);
                DeleteObject(memBmp);
                DeleteDC(memDC);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_MOUSEMOVE:
            if (self->remoteEnabled) {
                DWORD now = GetTickCount();
                if (now - self->lastMoveTick >= 35) {
                    self->lastMoveTick = now;
                    self->SendMouse(0, (short)LOWORD(lParam), (short)HIWORD(lParam), 0);
                }
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (self->remoteEnabled) {
                SetFocus(hwnd);
                self->SendMouse(1, (short)LOWORD(lParam), (short)HIWORD(lParam), 0);
            }
            return 0;
        case WM_LBUTTONUP:
            if (self->remoteEnabled) self->SendMouse(2, (short)LOWORD(lParam), (short)HIWORD(lParam), 0);
            return 0;
        case WM_RBUTTONDOWN:
            if (self->remoteEnabled) self->SendMouse(3, (short)LOWORD(lParam), (short)HIWORD(lParam), 0);
            return 0;
        case WM_RBUTTONUP:
            if (self->remoteEnabled) self->SendMouse(4, (short)LOWORD(lParam), (short)HIWORD(lParam), 0);
            return 0;
        case WM_MOUSEWHEEL:
            if (self->remoteEnabled) {
                POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                ScreenToClient(hwnd, &pt);
                self->SendMouse(5, pt.x, pt.y, GET_WHEEL_DELTA_WPARAM(wParam));
            }
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (self->remoteEnabled) {
                self->session->SendPacket(PacketType::RemoteKey, { (uint8_t)wParam, 0 });
                return 0;
            }
            break;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (self->remoteEnabled) {
                self->session->SendPacket(PacketType::RemoteKey, { (uint8_t)wParam, 1 });
                return 0;
            }
            break;

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
            case IDC_LV_LOCK:
                if (self->onLockToggle) self->onLockToggle(self->session);
                self->RefreshLockBtn();
                break;
            case IDC_LV_REMOTE:
                self->remoteEnabled = !self->remoteEnabled;
                SetModernBtnActive(self->btnRemote, self->remoteEnabled);
                SetWindowTextW(self->btnRemote, self->remoteEnabled ? L"🖱️ Điều khiển: Bật" : L"🖱️ Điều khiển: Tắt");
                self->LayoutButtons();
                SetFocus(hwnd);
                break;
            case IDC_LV_SHARE:
                self->isSharing = !self->isSharing;
                SetModernBtnActive(self->btnShare, self->isSharing);
                SetWindowTextW(self->btnShare, self->isSharing ? L"⏹️ Dừng chiếu" : L"📡 Chiếu cả lớp");
                self->LayoutButtons();
                if (self->onShareToggle) self->onShareToggle(self->session, self->isSharing);
                break;
            case IDC_LV_MSG:
                if (self->onSendMessage) self->onSendMessage(self->session);
                break;
            case IDC_LV_RENAME:
                if (self->onRename) self->onRename(self->session);
                break;
            case IDC_LV_SEND:
                if (self->onSendFile) self->onSendFile(self->session);
                break;
            case IDC_LV_SHOT:
                self->OnScreenshot();
                break;
            case IDC_LV_CLOSE:
                DestroyWindow(hwnd);
                break;
            }
            return 0;

        case WM_DESTROY:
            self->session->SendPacket(PacketType::SetQuality, { 0 });
            {
                std::lock_guard<std::mutex> lk(self->frameMtx);
                delete self->liveFrame;
                self->liveFrame = nullptr;
            }
            if (self->onClosed) self->onClosed();
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

} // namespace EduLab
