#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>

namespace EduLab {

namespace Theme {
    inline Gdiplus::Color BgMain()      { return Gdiplus::Color(255, 18, 18, 18); }
    inline Gdiplus::Color HeaderDark()  { return Gdiplus::Color(255, 24, 24, 24); }
    inline Gdiplus::Color Surface()     { return Gdiplus::Color(255, 37, 37, 38); }
    inline Gdiplus::Color SurfaceAlt()  { return Gdiplus::Color(255, 30, 30, 30); }
    inline Gdiplus::Color Border()      { return Gdiplus::Color(255, 48, 48, 52); }
    inline Gdiplus::Color TextMain()    { return Gdiplus::Color(255, 228, 228, 231); }
    inline Gdiplus::Color TextMuted()   { return Gdiplus::Color(255, 145, 145, 152); }
    inline Gdiplus::Color InputBg()     { return Gdiplus::Color(255, 20, 20, 20); }
    inline Gdiplus::Color TitleGold()   { return Gdiplus::Color(255, 250, 204, 21); }

    inline Gdiplus::Color BtnUniform()  { return Gdiplus::Color(255, 42, 45, 46); }
    inline Gdiplus::Color BtnHover()    { return Gdiplus::Color(255, 53, 57, 59); }
    inline Gdiplus::Color BtnPressed()  { return Gdiplus::Color(255, 34, 37, 38); }
    inline Gdiplus::Color BtnDisabled() { return Gdiplus::Color(255, 36, 36, 38); }
    inline Gdiplus::Color BtnGlow()     { return Gdiplus::Color(255, 56, 189, 248); }

    inline COLORREF C_BgMain()     { return RGB(18, 18, 18); }
    inline COLORREF C_HeaderDark() { return RGB(24, 24, 24); }
    inline COLORREF C_Surface()    { return RGB(37, 37, 38); }
    inline COLORREF C_SurfaceAlt() { return RGB(30, 30, 30); }
    inline COLORREF C_InputBg()    { return RGB(20, 20, 20); }
    inline COLORREF C_TextMain()   { return RGB(228, 228, 231); }
    inline COLORREF C_TextMuted()  { return RGB(145, 145, 152); }
    inline COLORREF C_TitleGold()  { return RGB(250, 204, 21); }
    inline COLORREF C_OnlineFg()   { return RGB(74, 222, 128); }
    inline COLORREF C_OnlineBg()   { return RGB(20, 83, 45); }
    inline COLORREF C_LockedFg()   { return RGB(248, 113, 113); }
    inline COLORREF C_LockedBg()   { return RGB(127, 29, 29); }
    inline COLORREF C_Amber()      { return RGB(251, 191, 36); }
}

inline void ApplyModernTitleBar(HWND hwnd) {
    BOOL useDark = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &useDark, sizeof(useDark));
    DwmSetWindowAttribute(hwnd, 19, &useDark, sizeof(useDark));
}

inline HFONT MakeFont(float pt, bool bold = false, const wchar_t* face = L"Segoe UI") {
    HDC hdc = GetDC(nullptr);
    int height = -MulDiv((int)std::round(pt * 10.0f), GetDeviceCaps(hdc, LOGPIXELSY), 720);
    ReleaseDC(nullptr, hdc);
    return CreateFontW(height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

inline void AddRoundedRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

inline int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<uint8_t> buf(size);
    Gdiplus::ImageCodecInfo* info = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    Gdiplus::GetImageEncoders(num, size, info);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(info[j].MimeType, format) == 0) {
            *pClsid = info[j].Clsid;
            return (int)j;
        }
    }
    return -1;
}

inline std::vector<uint8_t> CaptureScreenJpeg(int targetW, int targetH, ULONG quality, bool highQuality) {
    std::vector<uint8_t> out;
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    if (screenW <= 0 || screenH <= 0) return out;

    HDC hdcScreen = GetDC(nullptr);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hBmp = CreateCompatibleBitmap(hdcScreen, screenW, screenH);
    HGDIOBJ oldObj = SelectObject(hdcMem, hBmp);
    BitBlt(hdcMem, 0, 0, screenW, screenH, hdcScreen, 0, 0, SRCCOPY);
    SelectObject(hdcMem, oldObj);

    Gdiplus::Bitmap fullBmp(hBmp, nullptr);
    Gdiplus::Bitmap scaled(targetW, targetH, PixelFormat24bppRGB);
    {
        Gdiplus::Graphics g(&scaled);
        g.SetInterpolationMode(highQuality ? Gdiplus::InterpolationModeHighQualityBicubic : Gdiplus::InterpolationModeBilinear);
        g.DrawImage(&fullBmp, 0, 0, targetW, targetH);
    }

    CLSID jpgClsid;
    if (GetEncoderClsid(L"image/jpeg", &jpgClsid) >= 0) {
        IStream* pStream = nullptr;
        if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &pStream))) {
            Gdiplus::EncoderParameters ep;
            ep.Count = 1;
            ep.Parameter[0].Guid = Gdiplus::EncoderQuality;
            ep.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
            ep.Parameter[0].NumberOfValues = 1;
            ep.Parameter[0].Value = &quality;
            if (scaled.Save(pStream, &jpgClsid, &ep) == Gdiplus::Ok) {
                STATSTG stat = {};
                if (SUCCEEDED(pStream->Stat(&stat, STATFLAG_NONAME))) {
                    ULONG sz = static_cast<ULONG>(stat.cbSize.QuadPart);
                    out.resize(sz);
                    LARGE_INTEGER zero = {};
                    pStream->Seek(zero, STREAM_SEEK_SET, nullptr);
                    ULONG read = 0;
                    pStream->Read(out.data(), sz, &read);
                }
            }
            pStream->Release();
        }
    }

    DeleteObject(hBmp);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
    return out;
}

inline Gdiplus::Bitmap* DecodeImageFromBytes(const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) return nullptr;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
    if (!hMem) return nullptr;
    void* ptr = GlobalLock(hMem);
    memcpy(ptr, bytes.data(), bytes.size());
    GlobalUnlock(hMem);
    IStream* pStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hMem, TRUE, &pStream))) {
        GlobalFree(hMem);
        return nullptr;
    }
    Gdiplus::Bitmap* raw = Gdiplus::Bitmap::FromStream(pStream);
    Gdiplus::Bitmap* copy = nullptr;
    if (raw && raw->GetLastStatus() == Gdiplus::Ok) {
        copy = raw->Clone(0, 0, raw->GetWidth(), raw->GetHeight(), PixelFormat32bppARGB);
    }
    delete raw;
    pStream->Release();
    return copy;
}

inline COLORREF GetEmojiColor(const std::wstring& prefix, COLORREF fallback) {
    if (prefix.find(L"🔒") != std::wstring::npos || prefix.find(L"🚪") != std::wstring::npos || prefix.find(L"🔴") != std::wstring::npos) return RGB(248, 113, 113);
    if (prefix.find(L"🔓") != std::wstring::npos || prefix.find(L"✅") != std::wstring::npos || prefix.find(L"🟢") != std::wstring::npos) return RGB(74, 222, 128);
    if (prefix.find(L"🖥") != std::wstring::npos || prefix.find(L"🔍") != std::wstring::npos || prefix.find(L"📤") != std::wstring::npos) return RGB(56, 189, 248);
    if (prefix.find(L"⚙") != std::wstring::npos || prefix.find(L"🌐") != std::wstring::npos) return RGB(148, 163, 184);
    if (prefix.find(L"📊") != std::wstring::npos || prefix.find(L"🎲") != std::wstring::npos) return RGB(167, 139, 250);
    if (prefix.find(L"📋") != std::wstring::npos || prefix.find(L"💾") != std::wstring::npos || prefix.find(L"📂") != std::wstring::npos) return RGB(96, 165, 250);
    if (prefix.find(L"☑") != std::wstring::npos || prefix.find(L"📥") != std::wstring::npos) return RGB(52, 211, 153);
    if (prefix.find(L"⏱") != std::wstring::npos || prefix.find(L"📁") != std::wstring::npos || prefix.find(L"📸") != std::wstring::npos) return RGB(251, 191, 36);
    if (prefix.find(L"🖱") != std::wstring::npos || prefix.find(L"▶") != std::wstring::npos) return RGB(244, 114, 182);
    return fallback;
}

inline int MeasureButtonWidth(const std::wstring& text, HFONT font, int pad = 24) {
    HDC hdc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(hdc, font);
    RECT rc = { 0, 0, 0, 0 };
    DrawTextW(hdc, text.c_str(), (int)text.size(), &rc, DT_CALCRECT | DT_NOPREFIX | DT_SINGLELINE);
    SelectObject(hdc, old);
    ReleaseDC(nullptr, hdc);
    return (rc.right - rc.left) + pad;
}

// Custom Button Control
struct ModernBtnState {
    bool hovered = false;
    bool pressed = false;
    bool isActive = false;
    bool alignLeft = false;
    bool isFlatHeader = false;
    COLORREF bgParent = Theme::C_HeaderDark();
    HFONT font = nullptr;
};

inline LRESULT CALLBACK ModernBtnProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ModernBtnState* st = reinterpret_cast<ModernBtnState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_MOUSEMOVE:
        if (st && !st->hovered) {
            st->hovered = true;
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (st) {
            st->hovered = false;
            st->pressed = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (st && IsWindowEnabled(hwnd)) {
            st->pressed = true;
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (st) {
            bool wasPressed = st->pressed;
            st->pressed = false;
            ReleaseCapture();
            InvalidateRect(hwnd, nullptr, FALSE);
            if (wasPressed && IsWindowEnabled(hwnd)) {
                POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                RECT rc;
                GetClientRect(hwnd, &rc);
                if (PtInRect(&rc, pt)) {
                    SendMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
                }
            }
        }
        return 0;
    case WM_SETCURSOR:
        if (IsWindowEnabled(hwnd)) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w > 0 && h > 0 && st) {
            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

            HBRUSH bgBr = CreateSolidBrush(st->bgParent);
            FillRect(memDC, &rc, bgBr);
            DeleteObject(bgBr);

            bool enabled = IsWindowEnabled(hwnd) != FALSE;
            {
                Gdiplus::Graphics g(memDC);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                if (st->isFlatHeader) {
                    if ((st->hovered || st->pressed) && enabled) {
                        Gdiplus::GraphicsPath path;
                        AddRoundedRectPath(path, 1.0f, 1.0f, (float)w - 3.0f, (float)h - 3.0f, 6.0f);
                        Gdiplus::SolidBrush b(st->pressed ? Gdiplus::Color(60, 255, 255, 255) : Gdiplus::Color(32, 255, 255, 255));
                        g.FillPath(&b, &path);
                    }
                } else {
                    Gdiplus::GraphicsPath path;
                    AddRoundedRectPath(path, 1.0f, 1.0f, (float)w - 3.0f, (float)h - 3.0f, 8.0f);
                    Gdiplus::Color fill = Theme::BtnUniform();
                    if (!enabled) fill = Theme::BtnDisabled();
                    else if (st->pressed) fill = Theme::BtnPressed();
                    else if (st->hovered) fill = Theme::BtnHover();

                    Gdiplus::SolidBrush brush(fill);
                    g.FillPath(&brush, &path);
                    if ((st->hovered || st->isActive) && enabled) {
                        Gdiplus::Pen pen(Theme::BtnGlow(), 1.0f);
                        g.DrawPath(&pen, &path);
                    } else {
                        Gdiplus::Pen pen(Gdiplus::Color(35, 255, 255, 255), 1.0f);
                        g.DrawPath(&pen, &path);
                    }
                }
            }

            wchar_t txt[256] = {};
            GetWindowTextW(hwnd, txt, 256);
            std::wstring wtxt(txt);
            SetBkMode(memDC, TRANSPARENT);
            HFONT f = st->font ? st->font : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            HGDIOBJ oldFont = SelectObject(memDC, f);
            COLORREF textCol = enabled ? Theme::C_TextMain() : Theme::C_TextMuted();

            RECT tr = { st->alignLeft ? 12 : 4, 0, w - 6, h };
            size_t sp = wtxt.find(L' ');
            if (sp != std::wstring::npos && sp > 0 && sp <= 4 && !st->isFlatHeader) {
                std::wstring prefix = wtxt.substr(0, sp);
                std::wstring rest = wtxt.substr(sp);
                SIZE szP = {}, szR = {};
                GetTextExtentPoint32W(memDC, prefix.c_str(), (int)prefix.size(), &szP);
                GetTextExtentPoint32W(memDC, rest.c_str(), (int)rest.size(), &szR);
                int startX = st->alignLeft ? tr.left : (std::max)(4, static_cast<int>((w - (szP.cx + szR.cx)) / 2));
                RECT rP = { startX, 0, startX + szP.cx + 4, h };
                RECT rR = { startX + szP.cx, 0, w - 6, h };
                SetTextColor(memDC, enabled ? GetEmojiColor(prefix, textCol) : textCol);
                DrawTextW(memDC, prefix.c_str(), (int)prefix.size(), &rP, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SetTextColor(memDC, textCol);
                DrawTextW(memDC, rest.c_str(), (int)rest.size(), &rR, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            } else {
                SetTextColor(memDC, textCol);
                UINT fmt = (st->alignLeft ? DT_LEFT : DT_CENTER) | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;
                DrawTextW(memDC, wtxt.c_str(), (int)wtxt.size(), &tr, fmt);
            }

            SelectObject(memDC, oldFont);
            BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, oldBmp);
            DeleteObject(memBmp);
            DeleteDC(memDC);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_NCDESTROY:
        delete st;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

inline void RegisterModernControls(HINSTANCE hInst) {
    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = ModernBtnProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"EduLabModernBtn";
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    RegisterClassExW(&wc);
}

inline HWND CreateModernBtn(HWND parent, int id, const std::wstring& text, int x, int y, int w, int h,
                            HFONT font, COLORREF bgParent, bool alignLeft = false, bool flatHeader = false) {
    HWND hwnd = CreateWindowExW(0, L"EduLabModernBtn", text.c_str(), WS_CHILD | WS_VISIBLE,
                                x, y, w, h, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    ModernBtnState* st = new ModernBtnState();
    st->font = font;
    st->bgParent = bgParent;
    st->alignLeft = alignLeft;
    st->isFlatHeader = flatHeader;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    return hwnd;
}

inline void SetModernBtnActive(HWND hwnd, bool active) {
    ModernBtnState* st = reinterpret_cast<ModernBtnState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (st && st->isActive != active) {
        st->isActive = active;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

inline void DrawRoundedBox(HDC hdc, int x, int y, int w, int h, float r, Gdiplus::Color fill, Gdiplus::Color border) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath path;
    AddRoundedRectPath(path, (float)x, (float)y, (float)(w - 1), (float)(h - 1), r);
    Gdiplus::SolidBrush b(fill);
    Gdiplus::Pen p(border, 1.0f);
    g.FillPath(&b, &path);
    g.DrawPath(&p, &path);
}

inline void DrawDarkCheckBox(HDC hdc, int x, int y, bool checked, const std::wstring& label, HFONT font) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath path;
    AddRoundedRectPath(path, (float)x, (float)y, 17.0f, 17.0f, 4.0f);
    Gdiplus::SolidBrush b(checked ? Gdiplus::Color(255, 2, 132, 199) : Theme::InputBg());
    Gdiplus::Pen p(checked ? Theme::BtnGlow() : Gdiplus::Color(255, 100, 116, 139), 1.4f);
    g.FillPath(&b, &path);
    g.DrawPath(&p, &path);
    if (checked) {
        Gdiplus::Pen cp(Gdiplus::Color(255, 255, 255, 255), 2.0f);
        cp.SetStartCap(Gdiplus::LineCapRound);
        cp.SetEndCap(Gdiplus::LineCapRound);
        Gdiplus::PointF pts[3] = {
            Gdiplus::PointF((float)x + 3.5f, (float)y + 8.5f),
            Gdiplus::PointF((float)x + 7.5f, (float)y + 12.5f),
            Gdiplus::PointF((float)x + 13.5f, (float)y + 4.5f)
        };
        g.DrawLines(&cp, pts, 3);
    }
    if (!label.empty()) {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Theme::C_TextMain());
        HGDIOBJ old = SelectObject(hdc, font);
        RECT rc = { x + 24, y - 2, x + 520, y + 20 };
        DrawTextW(hdc, label.c_str(), (int)label.size(), &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, old);
    }
}

inline void DrawDarkRadioButton(HDC hdc, int x, int y, bool checked, const std::wstring& label, HFONT font, COLORREF textColor) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush bg(Theme::InputBg());
    Gdiplus::Pen p(checked ? Theme::BtnGlow() : Gdiplus::Color(255, 100, 116, 139), 1.5f);
    g.FillEllipse(&bg, x, y, 17, 17);
    g.DrawEllipse(&p, x, y, 17, 17);
    if (checked) {
        Gdiplus::SolidBrush dot(Theme::BtnGlow());
        g.FillEllipse(&dot, x + 4, y + 4, 9, 9);
    }
    if (!label.empty()) {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, textColor);
        HGDIOBJ old = SelectObject(hdc, font);
        RECT rc = { x + 24, y - 2, x + 420, y + 20 };
        DrawTextW(hdc, label.c_str(), (int)label.size(), &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, old);
    }
}

struct DarkToggleState {
    HFONT font = nullptr;
    COLORREF bgParent = RGB(30, 30, 30);
    bool checked = false;
    bool isRadio = false;
    int groupId = 0;
};

inline LRESULT CALLBACK DarkToggleProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DarkToggleState* st = reinterpret_cast<DarkToggleState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(st ? st->bgParent : Theme::C_SurfaceAlt());
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);
        if (st) {
            int len = GetWindowTextLengthW(hwnd);
            std::wstring text(len + 1, L'\0');
            if (len > 0) GetWindowTextW(hwnd, &text[0], len + 1);
            text.resize(wcslen(text.c_str()));
            int cy = (rc.bottom - 17) / 2;
            if (st->isRadio) DrawDarkRadioButton(hdc, 2, cy, st->checked, text, st->font, Theme::C_TextMain());
            else DrawDarkCheckBox(hdc, 2, cy, st->checked, text, st->font);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (st) {
            if (st->isRadio) {
                HWND parent = GetParent(hwnd);
                for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                    wchar_t cls[32] = {};
                    GetClassNameW(child, cls, 32);
                    if (wcscmp(cls, L"EduLabDarkToggle") == 0) {
                        auto* cst = reinterpret_cast<DarkToggleState*>(GetWindowLongPtrW(child, GWLP_USERDATA));
                        if (cst && cst->isRadio && cst->groupId == st->groupId) {
                            cst->checked = (child == hwnd);
                            InvalidateRect(child, nullptr, FALSE);
                        }
                    }
                }
            } else {
                st->checked = !st->checked;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SendMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), reinterpret_cast<LPARAM>(hwnd));
        }
        return 0;
    }
    case WM_NCDESTROY:
        delete st;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

inline void RegisterDarkToggleControl(HINSTANCE hInst) {
    static bool reg = false;
    if (reg) return;
    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = DarkToggleProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"EduLabDarkToggle";
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    RegisterClassExW(&wc);
    reg = true;
}

inline HWND CreateDarkCheckBox(HWND parent, int id, const std::wstring& text, int x, int y, int w, int h,
                               HFONT font, COLORREF bgParent, bool checked = false) {
    RegisterDarkToggleControl(GetModuleHandleW(nullptr));
    HWND hwnd = CreateWindowExW(0, L"EduLabDarkToggle", text.c_str(), WS_CHILD | WS_VISIBLE,
                                x, y, w, h, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    auto* st = new DarkToggleState();
    st->font = font;
    st->bgParent = bgParent;
    st->checked = checked;
    st->isRadio = false;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    return hwnd;
}

inline HWND CreateDarkRadio(HWND parent, int id, int groupId, const std::wstring& text, int x, int y, int w, int h,
                            HFONT font, COLORREF bgParent, bool checked = false) {
    RegisterDarkToggleControl(GetModuleHandleW(nullptr));
    HWND hwnd = CreateWindowExW(0, L"EduLabDarkToggle", text.c_str(), WS_CHILD | WS_VISIBLE,
                                x, y, w, h, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    auto* st = new DarkToggleState();
    st->font = font;
    st->bgParent = bgParent;
    st->checked = checked;
    st->isRadio = true;
    st->groupId = groupId;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    return hwnd;
}

inline bool IsDarkToggleChecked(HWND hwnd) {
    auto* st = reinterpret_cast<DarkToggleState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return st ? st->checked : false;
}

inline void SetDarkToggleChecked(HWND hwnd, bool checked) {
    auto* st = reinterpret_cast<DarkToggleState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (st) {
        st->checked = checked;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

inline std::wstring OpenFileDialogW(HWND owner, const wchar_t* title, const wchar_t* filter) {
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) return std::wstring(file);
    return L"";
}

inline std::wstring SaveFileDialogW(HWND owner, const wchar_t* title, const wchar_t* filter, const wchar_t* defName, const wchar_t* defExt) {
    wchar_t file[MAX_PATH] = {};
    if (defName) wcscpy_s(file, MAX_PATH, defName);
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = title;
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (GetSaveFileNameW(&ofn)) return std::wstring(file);
    return L"";
}

} // namespace EduLab
