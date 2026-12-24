#include "../Shared/Protocol.hpp"
#include "../Shared/ModernUI.hpp"
#include "LiveViewWindow.hpp"
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>
#include <memory>
#include <mutex>

#pragma comment(lib, "comctl32.lib")

using namespace EduLab;

namespace {

enum {
    IDC_NAV_GRID = 101,
    IDC_NAV_CONFIG,
    IDC_NAV_WEBFILTER,
    IDC_NAV_STATS,
    IDC_NAV_LOGS,

    IDC_ACT_SELECT_ALL = 110,
    IDC_ACT_LOCK_SEL,
    IDC_ACT_UNLOCK_ALL,
    IDC_ACT_SHARE_TEACHER,
    IDC_ACT_SHARE_STUDENT,
    IDC_ACT_EXAM_TIMER,

    IDC_ACT_SEND_MSG = 120,
    IDC_ACT_SEND_FILE,
    IDC_ACT_COLLECT_FILES,
    IDC_ACT_OPEN_COLLECT,

    IDC_TOP_PAUSE_EXAM = 130,
    IDC_TOP_CANCEL_EXAM,

    IDC_GRID_CHK_CUSTOM_ORDER = 201,
    IDC_GRID_CHK_HIGH_QUALITY,

    IDC_CFG_ROOM = 301,
    IDC_CFG_TEACHER,
    IDC_CFG_CLASS,
    IDC_CFG_PASS,
    IDC_CFG_COLLECT_DIR,
    IDC_CFG_BROWSE_DIR,
    IDC_CFG_CHK_NEW_SECRET,
    IDC_CFG_BTN_SAVE,
    IDC_CFG_BTN_EXPORT,
    IDC_CFG_BTN_IMPORT,

    IDC_WF_RAD_OFF = 401,
    IDC_WF_RAD_BLACK,
    IDC_WF_RAD_WHITE,
    IDC_WF_RAD_ALL,
    IDC_WF_RAD_SEL,
    IDC_WF_EDIT_BLACK,
    IDC_WF_EDIT_WHITE,
    IDC_WF_EDIT_KEYWORDS,
    IDC_WF_BTN_APPLY,

    IDC_STAT_LIST = 501,
    IDC_STAT_BTN_CLEAR,

    IDC_LOG_EDIT = 551,
    IDC_LOG_BTN_CLEAR,

    WM_APP_REFRESH_GRID = WM_APP + 1,
    WM_APP_STUDENT_LIST_CHANGED = WM_APP + 3,
    WM_APP_ADD_LOG = WM_APP + 4,
    WM_APP_ADD_STAT = WM_APP + 5,
    WM_APP_SHOW_TOAST = WM_APP + 6,

    IDT_EXAM_TICK = 1,
    IDT_TOAST_HIDE = 2
};

struct SubmissionRecord {
    std::wstring machineName;
    std::wstring fileName;
    std::wstring timeStr;
    std::wstring status;
};

struct CardHitRects {
    RECT rcCard{};
    RECT rcHeader{};
    RECT rcScreen{};
    RECT rcBtnMsg{};
    RECT rcBtnLock{};
    RECT rcBtnSend{};
};

struct AppState {
    HINSTANCE hInst = nullptr;
    HICON hIcon = nullptr;
    HWND hwndMain = nullptr;
    HWND hwndGridCanvas = nullptr;
    HWND hwndTabConfig = nullptr;
    HWND hwndTabWebFilter = nullptr;
    HWND hwndTabStats = nullptr;
    HWND hwndTabLogs = nullptr;

    AppConfig cfg{L"teacher"};
    std::wstring roomName;
    std::wstring teacherName;
    std::wstring className;
    std::wstring classSecret;
    std::wstring studentPwdHash;
    std::wstring collectDir;

    int wfMode = 0;
    bool wfAllMachines = true;
    std::wstring wfBlacklist;
    std::wstring wfWhitelist;
    std::wstring wfKeywords;

    int activeTab = 0;
    bool customOrder = false;
    bool highQuality = false;
    bool allSelected = false;
    bool broadcastingTeacher = false;
    std::wstring broadcastingStudentId;

    bool examRunning = false;
    bool examPaused = false;
    int examRemainingSec = 0;
    bool examAutoCollect = true;

    std::wstring toastText;
    bool toastVisible = false;

    HFONT fTitle = nullptr;
    HFONT fAuthor = nullptr;
    HFONT fSection = nullptr;
    HFONT fBtn = nullptr;
    HFONT fBody = nullptr;
    HFONT fBodyBold = nullptr;
    HFONT fSmall = nullptr;
    HFONT fLog = nullptr;

    int sideWidth = 248;
    int groupWidth = 224;
    int btnWidth = 208;
    int g1Y = 68, g1H = 0;
    int g2Y = 0, g2H = 0;
    int g3Y = 0, g3H = 0;

    HWND btnNavGrid = nullptr, btnNavConfig = nullptr, btnNavWeb = nullptr, btnNavStats = nullptr, btnNavLogs = nullptr;
    HWND btnSelectAll = nullptr, btnLockSel = nullptr, btnUnlockAll = nullptr;
    HWND btnShareTeacher = nullptr, btnShareStudent = nullptr, btnExamTimer = nullptr;
    HWND btnSendMsg = nullptr, btnSendFile = nullptr, btnCollect = nullptr, btnOpenCollect = nullptr;
    HWND btnTopPauseExam = nullptr, btnTopCancelExam = nullptr;

    HWND chkCustomOrder = nullptr, chkHighQuality = nullptr;
    int gridScrollY = 0;
    int gridContentH = 0;
    int dragSourceIdx = -1;
    POINT dragStartPt = {};
    bool isDraggingCard = false;
    std::vector<CardHitRects> cardRects;

    HWND edCfgRoom = nullptr, edCfgTeacher = nullptr, edCfgClass = nullptr, edCfgPass = nullptr, edCfgDir = nullptr;
    HWND chkCfgNewSecret = nullptr;

    HWND radWfOff = nullptr, radWfBlack = nullptr, radWfWhite = nullptr;
    HWND radWfAll = nullptr, radWfSel = nullptr;
    HWND edWfBlack = nullptr, edWfWhite = nullptr, edWfKeywords = nullptr;

    HWND lvStats = nullptr;
    HWND edLogs = nullptr;
    std::vector<SubmissionRecord> stats;
    std::wstring logBuffer;

    std::atomic<bool> running{true};
    SOCKET listenSock = INVALID_SOCKET;
    std::mutex sessMtx;
    std::vector<std::shared_ptr<StudentSession>> sessions;
    std::mutex lvMtx;
    std::vector<std::unique_ptr<LiveViewWindow>> liveWindows;
};

AppState g;

int NaturalCompareW(const std::wstring& a, const std::wstring& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (iswdigit(a[i]) && iswdigit(b[j])) {
            unsigned long long na = 0, nb = 0;
            while (i < a.size() && iswdigit(a[i])) { na = na * 10 + (a[i] - L'0'); ++i; }
            while (j < b.size() && iswdigit(b[j])) { nb = nb * 10 + (b[j] - L'0'); ++j; }
            if (na != nb) return (na < nb) ? -1 : 1;
        } else {
            wchar_t ca = towlower(a[i]);
            wchar_t cb = towlower(b[j]);
            if (ca != cb) return (ca < cb) ? -1 : 1;
            ++i; ++j;
        }
    }
    if (i < a.size()) return 1;
    if (j < b.size()) return -1;
    return 0;
}

void PostLog(const std::wstring& msg) {
    auto* p = new std::wstring(L"[" + NowTimeStrW() + L"] " + msg);
    if (g.hwndMain) PostMessageW(g.hwndMain, WM_APP_ADD_LOG, 0, reinterpret_cast<LPARAM>(p));
    else delete p;
}

void PostToast(const std::wstring& msg) {
    auto* p = new std::wstring(msg);
    if (g.hwndMain) PostMessageW(g.hwndMain, WM_APP_SHOW_TOAST, 0, reinterpret_cast<LPARAM>(p));
    else delete p;
}

void PostStat(const SubmissionRecord& rec) {
    auto* p = new SubmissionRecord(rec);
    if (g.hwndMain) PostMessageW(g.hwndMain, WM_APP_ADD_STAT, 0, reinterpret_cast<LPARAM>(p));
    else delete p;
}

void SortSessionsIfNeeded() {
    if (g.customOrder) return;
    std::lock_guard<std::mutex> lk(g.sessMtx);
    std::sort(g.sessions.begin(), g.sessions.end(), [](const auto& a, const auto& b) {
        return NaturalCompareW(a->machineName, b->machineName) < 0;
    });
}

std::vector<std::shared_ptr<StudentSession>> GetSessionsSnapshot() {
    std::lock_guard<std::mutex> lk(g.sessMtx);
    return g.sessions;
}

std::vector<std::shared_ptr<StudentSession>> GetTargetSessions(bool fallbackToAll = false) {
    auto all = GetSessionsSnapshot();
    std::vector<std::shared_ptr<StudentSession>> sel;
    for (auto& s : all) {
        if (s->isSelected) sel.push_back(s);
    }
    if (sel.empty() && fallbackToAll) return all;
    return sel;
}

std::wstring GetWindowTextWStr(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return L"";
    std::wstring buf(len + 1, L'\0');
    GetWindowTextW(h, &buf[0], len + 1);
    buf.resize(wcslen(buf.c_str()));
    return buf;
}

// ============================================================================
// Modal Input Dialogs (Dark Mode)
// ============================================================================
struct InputDialogData {
    std::wstring title;
    std::wstring prompt;
    std::wstring value;
    bool ok = false;
    HWND edInput = nullptr;
};

LRESULT CALLBACK InputDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    InputDialogData* data = reinterpret_cast<InputDialogData*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        data = reinterpret_cast<InputDialogData*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
        ApplyModernTitleBar(hwnd);
        data->edInput = CreateWindowExW(0, L"EDIT", data->value.c_str(),
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 20, 48, 360, 28, hwnd, reinterpret_cast<HMENU>(101), g.hInst, nullptr);
        SendMessageW(data->edInput, WM_SETFONT, reinterpret_cast<WPARAM>(g.fBody), TRUE);
        CreateModernBtn(hwnd, IDOK, L"Xác nhận", 200, 92, 88, 30, g.fBtn, Theme::C_Surface());
        CreateModernBtn(hwnd, IDCANCEL, L"Hủy", 296, 92, 84, 30, g.fBtn, Theme::C_Surface());
        SetFocus(data->edInput);
        SendMessageW(data->edInput, EM_SETSEL, 0, -1);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdc, Theme::C_TextMain());
        SetBkColor(hdc, Theme::C_InputBg());
        static HBRUSH hBr = CreateSolidBrush(Theme::C_InputBg());
        return reinterpret_cast<LRESULT>(hBr);
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(Theme::C_Surface());
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);
        if (data) {
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, Theme::C_TextMain());
            SelectObject(hdc, g.fBody);
            RECT rTxt = {20, 16, 380, 42};
            DrawTextW(hdc, data->prompt.c_str(), -1, &rTxt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK && data) {
            data->value = GetWindowTextWStr(data->edInput);
            data->ok = true;
            DestroyWindow(hwnd);
            return 0;
        } else if (LOWORD(wParam) == IDCANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool ShowTextInputDialog(HWND parent, const std::wstring& title, const std::wstring& prompt, const std::wstring& defVal, std::wstring& outVal) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc = {sizeof(wc)};
        wc.lpfnWndProc = InputDlgProc;
        wc.hInstance = g.hInst;
        wc.hIcon = g.hIcon;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"EduLabInputDlg";
        RegisterClassExW(&wc);
        reg = true;
    }
    InputDialogData data;
    data.title = title;
    data.prompt = prompt;
    data.value = defVal;

    RECT prc; GetWindowRect(parent, &prc);
    int w = 416, h = 172;
    int x = prc.left + (prc.right - prc.left - w) / 2;
    int y = prc.top + (prc.bottom - prc.top - h) / 2;

    EnableWindow(parent, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"EduLabInputDlg", title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, w, h, parent, nullptr, g.hInst, &data);

    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            SendMessageW(dlg, WM_COMMAND, IDOK, 0);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            SendMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
    if (data.ok) outVal = data.value;
    return data.ok;
}

struct ExamDlgData {
    int minutes = 15;
    bool autoCollect = true;
    bool ok = false;
    HWND edMin = nullptr, chkCollect = nullptr;
};

LRESULT CALLBACK ExamDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ExamDlgData* data = reinterpret_cast<ExamDlgData*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        data = reinterpret_cast<ExamDlgData*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
        ApplyModernTitleBar(hwnd);
        data->edMin = CreateWindowExW(0, L"EDIT", L"15",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER | ES_CENTER, 210, 20, 80, 26, hwnd, reinterpret_cast<HMENU>(101), g.hInst, nullptr);
        SendMessageW(data->edMin, WM_SETFONT, reinterpret_cast<WPARAM>(g.fBody), TRUE);
        data->chkCollect = CreateDarkCheckBox(hwnd, 102, L"Tự động khóa & thu bài khi hết giờ", 20, 62, 320, 24, g.fBody, Theme::C_Surface(), true);
        CreateModernBtn(hwnd, IDOK, L"Bắt đầu", 160, 102, 95, 30, g.fBtn, Theme::C_Surface());
        CreateModernBtn(hwnd, IDCANCEL, L"Hủy", 265, 102, 80, 30, g.fBtn, Theme::C_Surface());
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdc, Theme::C_TextMain());
        SetBkColor(hdc, Theme::C_InputBg());
        static HBRUSH hBr = CreateSolidBrush(Theme::C_InputBg());
        return reinterpret_cast<LRESULT>(hBr);
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(Theme::C_Surface());
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Theme::C_TextMain());
        SelectObject(hdc, g.fBody);
        RECT rTxt = {20, 20, 200, 46};
        DrawTextW(hdc, L"Thời gian làm bài (phút):", -1, &rTxt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK && data) {
            int m = _wtoi(GetWindowTextWStr(data->edMin).c_str());
            if (m < 1) m = 1;
            if (m > 180) m = 180;
            data->minutes = m;
            data->autoCollect = IsDarkToggleChecked(data->chkCollect);
            data->ok = true;
            DestroyWindow(hwnd);
            return 0;
        } else if (LOWORD(wParam) == IDCANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool ShowExamTimerDialog(HWND parent, int& outMinutes, bool& outAutoCollect) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc = {sizeof(wc)};
        wc.lpfnWndProc = ExamDlgProc;
        wc.hInstance = g.hInst;
        wc.hIcon = g.hIcon;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"EduLabExamDlg";
        RegisterClassExW(&wc);
        reg = true;
    }
    ExamDlgData data;
    RECT prc; GetWindowRect(parent, &prc);
    int w = 376, h = 180;
    int x = prc.left + (prc.right - prc.left - w) / 2;
    int y = prc.top + (prc.bottom - prc.top - h) / 2;

    EnableWindow(parent, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"EduLabExamDlg", L"Bấm giờ kiểm tra",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, w, h, parent, nullptr, g.hInst, &data);

    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
    if (data.ok) {
        outMinutes = data.minutes;
        outAutoCollect = data.autoCollect;
    }
    return data.ok;
}

// ============================================================================
// Actions
// ============================================================================
void SendFileToSessions(const std::vector<std::shared_ptr<StudentSession>>& targets) {
    if (targets.empty()) {
        MessageBoxW(g.hwndMain, L"Chưa có máy học sinh nào kết nối.", L"Thông báo", MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::wstring filePath = OpenFileDialogW(g.hwndMain, L"Chọn tệp gửi xuống máy học sinh", L"Tất cả tệp (*.*)\0*.*\0");
    if (filePath.empty()) return;

    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        MessageBoxW(g.hwndMain, L"Không thể đọc tệp đã chọn.", L"Lỗi", MB_OK | MB_ICONERROR);
        return;
    }
    DWORD sz = GetFileSize(hFile, nullptr);
    std::vector<uint8_t> data(sz);
    DWORD rd = 0;
    if (sz > 0) ReadFile(hFile, data.data(), sz, &rd, nullptr);
    CloseHandle(hFile);

    size_t slash = filePath.find_last_of(L"\\/");
    std::wstring fileName = (slash != std::wstring::npos) ? filePath.substr(slash + 1) : filePath;
    auto payload = PackFile(fileName, data);

    std::thread([targets, payload, fileName]() {
        for (const auto& s : targets) s->SendPacket(PacketType::SendFile, payload);
        PostLog(L"Đã gửi tệp \"" + fileName + L"\" tới " + std::to_wstring(targets.size()) + L" máy.");
        PostToast(L"Đã gửi tệp " + fileName);
    }).detach();
}

void SendMessageToSessions(const std::vector<std::shared_ptr<StudentSession>>& targets) {
    if (targets.empty()) {
        MessageBoxW(g.hwndMain, L"Chưa có máy học sinh nào kết nối.", L"Thông báo", MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::wstring prompt = (targets.size() == 1)
        ? (L"Nhập tin nhắn gửi tới " + targets[0]->machineName + L":")
        : (L"Nhập tin nhắn gửi tới " + std::to_wstring(targets.size()) + L" máy học sinh:");
    std::wstring msg;
    if (!ShowTextInputDialog(g.hwndMain, L"Gửi tin nhắn", prompt, L"", msg)) return;
    msg = TrimW(msg);
    if (msg.empty()) return;

    auto payload = PackStrings({msg});
    for (const auto& s : targets) s->SendPacket(PacketType::TeacherMessage, payload);
    PostLog(L"Đã gửi tin nhắn tới " + std::to_wstring(targets.size()) + L" máy: " + msg);
}

void RenameStudentSession(std::shared_ptr<StudentSession> s) {
    if (!s) return;
    std::wstring newName;
    if (!ShowTextInputDialog(g.hwndMain, L"Đổi tên máy học sinh", L"Nhập tên mới cho máy " + s->machineName + L":", s->machineName, newName)) return;
    newName = TrimW(newName);
    if (newName.empty()) return;

    s->machineName = newName;
    s->SendPacket(PacketType::RenameMachine, PackStrings({newName}));
    SortSessionsIfNeeded();
    PostLog(L"Đã đổi tên máy thành: " + newName);
    PostMessageW(g.hwndMain, WM_APP_STUDENT_LIST_CHANGED, 0, 0);

    std::lock_guard<std::mutex> lk(g.lvMtx);
    for (auto& lv : g.liveWindows) {
        if (lv->session == s) lv->RefreshTitle();
    }
}

void ToggleLockSession(std::shared_ptr<StudentSession> s) {
    if (!s) return;
    s->isLocked = !s->isLocked;
    s->SendPacket(s->isLocked ? PacketType::LockInput : PacketType::UnlockInput, {});
    PostLog((s->isLocked ? L"Đã khóa máy: " : L"Đã mở khóa máy: ") + s->machineName);
    InvalidateRect(g.hwndGridCanvas, nullptr, FALSE);
    std::lock_guard<std::mutex> lk(g.lvMtx);
    for (auto& lv : g.liveWindows) {
        if (lv->session == s) lv->RefreshLockBtn();
    }
}

void StopAllBroadcasts() {
    bool wasSharing = g.broadcastingTeacher || !g.broadcastingStudentId.empty();
    g.broadcastingTeacher = false;
    g.broadcastingStudentId.clear();
    if (wasSharing) {
        auto all = GetSessionsSnapshot();
        for (auto& s : all) s->SendPacket(PacketType::StopBroadcast, {});
        PostLog(L"Đã dừng trình chiếu màn hình.");
    }
    SetModernBtnActive(g.btnShareTeacher, false);
    SetModernBtnActive(g.btnShareStudent, false);
    std::lock_guard<std::mutex> lk(g.lvMtx);
    for (auto& lv : g.liveWindows) {
        lv->isSharing = false;
        SetModernBtnActive(lv->btnShare, false);
    }
}

void ToggleShareStudent(std::shared_ptr<StudentSession> s) {
    if (!s) return;
    if (g.broadcastingStudentId == s->id) {
        StopAllBroadcasts();
    } else {
        StopAllBroadcasts();
        g.broadcastingStudentId = s->id;
        SetModernBtnActive(g.btnShareStudent, true);
        PostLog(L"Đang chiếu màn hình máy " + s->machineName + L" cho cả lớp.");
        std::lock_guard<std::mutex> lk(g.lvMtx);
        for (auto& lv : g.liveWindows) {
            bool isThis = (lv->session->id == s->id);
            lv->isSharing = isThis;
            SetModernBtnActive(lv->btnShare, isThis);
        }
    }
}

void OpenLiveViewForSession(std::shared_ptr<StudentSession> s) {
    if (!s) return;
    std::lock_guard<std::mutex> lk(g.lvMtx);
    for (auto& lv : g.liveWindows) {
        if (lv->session == s && IsWindow(lv->hwnd)) {
            ShowWindow(lv->hwnd, SW_RESTORE);
            SetForegroundWindow(lv->hwnd);
            return;
        }
    }
    auto lv = std::make_unique<LiveViewWindow>();
    lv->onLockToggle = [](std::shared_ptr<StudentSession> target) { ToggleLockSession(target); };
    lv->onSendFile = [](std::shared_ptr<StudentSession> target) { SendFileToSessions({target}); };
    lv->onSendMessage = [](std::shared_ptr<StudentSession> target) { SendMessageToSessions({target}); };
    lv->onRename = [](std::shared_ptr<StudentSession> target) { RenameStudentSession(target); };
    lv->onShareToggle = [](std::shared_ptr<StudentSession> target, bool) { ToggleShareStudent(target); };
    LiveViewWindow* rawLv = lv.get();
    lv->onClosed = [rawLv]() {
        std::lock_guard<std::mutex> lk2(g.lvMtx);
        g.liveWindows.erase(
            std::remove_if(g.liveWindows.begin(), g.liveWindows.end(),
                [rawLv](const std::unique_ptr<LiveViewWindow>& p) { return p.get() == rawLv; }),
            g.liveWindows.end());
    };
    bool initShare = (g.broadcastingStudentId == s->id);
    lv->Create(g.hwndMain, g.hInst, s, initShare, g.fBody, g.fBtn);
    g.liveWindows.push_back(std::move(lv));
}

void BroadcastExamTimerSync() {
    std::wstring status = g.examRunning ? (g.examPaused ? L"pause" : L"run") : L"stop";
    auto payload = PackStrings({status, std::to_wstring(g.examRemainingSec)});
    for (auto& s : GetSessionsSnapshot()) {
        s->SendPacket(PacketType::ExamTimerSync, payload);
    }
}

void ApplyWebFilterPolicy(bool saveOnly = false) {
    g.wfMode = 0;
    if (IsDarkToggleChecked(g.radWfBlack)) g.wfMode = 1;
    else if (IsDarkToggleChecked(g.radWfWhite)) g.wfMode = 2;
    g.wfAllMachines = IsDarkToggleChecked(g.radWfAll);
    g.wfBlacklist = GetWindowTextWStr(g.edWfBlack);
    g.wfWhitelist = GetWindowTextWStr(g.edWfWhite);
    g.wfKeywords = GetWindowTextWStr(g.edWfKeywords);

    g.cfg.Set(L"WebMode", std::to_wstring(g.wfMode));
    g.cfg.Set(L"WebAllMachines", g.wfAllMachines ? L"1" : L"0");
    g.cfg.Set(L"WebBlacklist", Utf8ToWide(Base64Encode(WideToUtf8(g.wfBlacklist))));
    g.cfg.Set(L"WebWhitelist", Utf8ToWide(Base64Encode(WideToUtf8(g.wfWhitelist))));
    g.cfg.Set(L"WebKeywords", Utf8ToWide(Base64Encode(WideToUtf8(g.wfKeywords))));
    g.cfg.Save();

    if (saveOnly) return;
    auto payload = PackStrings({std::to_wstring(g.wfMode), g.wfBlacklist, g.wfWhitelist, g.wfKeywords});
    auto targets = g.wfAllMachines ? GetSessionsSnapshot() : GetTargetSessions(false);
    for (auto& s : targets) s->SendPacket(PacketType::WebFilterPolicy, payload);
    PostLog(L"Đã áp dụng chính sách chặn web tới " + std::to_wstring(targets.size()) + L" máy.");
    PostToast(L"Đã gửi chính sách chặn web tới " + std::to_wstring(targets.size()) + L" máy");
}

// ============================================================================
// Networking Threads
// ============================================================================
void UdpDiscoveryLoop() {
    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (udp == INVALID_SOCKET) return;
    BOOL bcast = TRUE;
    setsockopt(udp, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));

    while (g.running) {
        std::string msg = std::string(DISCOVERY_MAGIC) + "|" + WideToUtf8(g.className) + "|" +
            std::to_string(DEFAULT_TCP_PORT) + "|" + WideToUtf8(g.classSecret);
        for (uint32_t ip : GetAllBroadcastIPv4s()) {
            sockaddr_in addr = {};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(UDP_DISCOVERY_PORT);
            addr.sin_addr.s_addr = ip;
            sendto(udp, msg.data(), static_cast<int>(msg.size()), 0, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        }
        for (int i = 0; i < 20 && g.running; ++i) Sleep(100);
    }
    closesocket(udp);
}

void TeacherBroadcastLoop() {
    while (g.running) {
        if (g.broadcastingTeacher) {
            auto jpeg = CaptureScreenJpeg(1280, 720, 68, true);
            if (!jpeg.empty()) {
                for (auto& s : GetSessionsSnapshot()) {
                    s->SendPacket(PacketType::BroadcastFrame, jpeg);
                }
            }
            Sleep(110);
        } else {
            Sleep(200);
        }
    }
}

void HandleStudentClient(SOCKET clientSock, std::wstring ipStr) {
    auto session = std::make_shared<StudentSession>();
    session->sock = clientSock;
    session->ipAddress = ipStr;
    session->id = SecurityHelper::RandomToken12();

    PacketType type;
    std::vector<uint8_t> payload;
    if (!ReadPacket(clientSock, type, payload) || type != PacketType::Hello) {
        closesocket(clientSock);
        return;
    }

    auto parts = UnpackStrings(payload);
    std::wstring studentClass = (parts.size() > 0) ? TrimW(parts[0]) : L"";
    std::wstring studentSecret = (parts.size() > 1) ? TrimW(parts[1]) : L"";
    std::wstring machine = (parts.size() > 2 && !parts[2].empty()) ? parts[2] : L"May-HS";
    std::wstring studentName = (parts.size() > 3 && !parts[3].empty()) ? parts[3] : machine;

    if (_wcsicmp(studentClass.c_str(), g.className.c_str()) != 0 || studentSecret != g.classSecret) {
        PostLog(L"⚠️ Từ chối " + machine + L" (sai lớp/mã cấu hình: " + studentClass + L")");
        closesocket(clientSock);
        return;
    }

    session->machineName = machine;
    session->studentName = studentName;

    {
        std::lock_guard<std::mutex> lk(g.sessMtx);
        g.sessions.push_back(session);
    }
    SortSessionsIfNeeded();
    PostLog(L"Máy học sinh kết nối: " + session->machineName);
    PostMessageW(g.hwndMain, WM_APP_STUDENT_LIST_CHANGED, 0, 0);

    session->SendPacket(PacketType::SetQuality, {static_cast<uint8_t>(g.highQuality ? 1 : 0)});
    if (g.wfMode > 0) {
        session->SendPacket(PacketType::WebFilterPolicy, PackStrings({std::to_wstring(g.wfMode), g.wfBlacklist, g.wfWhitelist, g.wfKeywords}));
    }
    if (g.examRunning) {
        session->SendPacket(PacketType::ExamTimerSync, PackStrings({g.examPaused ? L"pause" : L"run", std::to_wstring(g.examRemainingSec)}));
    }

    while (g.running) {
        if (!ReadPacket(clientSock, type, payload)) break;
        if (type == PacketType::ScreenFrame) {
            if (g.broadcastingStudentId == session->id) {
                for (auto& other : GetSessionsSnapshot()) {
                    if (other->id != session->id) other->SendPacket(PacketType::BroadcastFrame, payload);
                }
            }
            Gdiplus::Bitmap* bmp = DecodeImageFromBytes(payload);
            if (bmp) {
                {
                    std::lock_guard<std::mutex> lk(g.sessMtx);
                    delete session->lastFrame;
                    session->lastFrame = bmp;
                }
                {
                    std::lock_guard<std::mutex> lk2(g.lvMtx);
                    for (auto& lv : g.liveWindows) {
                        if (lv->session == session && IsWindow(lv->hwnd)) {
                            lv->UpdateFrame(bmp);
                        }
                    }
                }
                PostMessageW(g.hwndMain, WM_APP_REFRESH_GRID, 0, 0);
            }
        } else if (type == PacketType::StudentFileUpload) {
            std::wstring fName;
            std::vector<uint8_t> fData;
            if (UnpackFile(payload, fName, fData)) {
                std::wstring safeMach = SanitizeFileNameW(session->machineName);
                std::wstring safeFile = SanitizeFileNameW(fName);
                std::wstring destDir = g.collectDir + L"\\" + TodayFolderW() + L"\\" + safeMach;
                EnsureDirRecursiveW(destDir);
                std::wstring destPath = destDir + L"\\" + safeFile;
                HANDLE hf = CreateFileW(destPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (hf != INVALID_HANDLE_VALUE) {
                    DWORD wr = 0;
                    if (!fData.empty()) WriteFile(hf, fData.data(), static_cast<DWORD>(fData.size()), &wr, nullptr);
                    CloseHandle(hf);
                }
                PostLog(L"Đã nhận bài từ " + session->machineName + L": " + safeFile);
                PostToast(L"Học sinh " + session->machineName + L" đã nộp bài: " + safeFile);
                PostStat({session->machineName, safeFile, NowDateTimeStrW(), L"Đã nộp"});
            }
        }
    }

    session->Close();
    if (g.broadcastingStudentId == session->id) {
        StopAllBroadcasts();
    }
    {
        std::lock_guard<std::mutex> lk(g.sessMtx);
        g.sessions.erase(std::remove(g.sessions.begin(), g.sessions.end(), session), g.sessions.end());
    }
    PostLog(L"Máy học sinh ngắt kết nối: " + session->machineName);
    PostMessageW(g.hwndMain, WM_APP_STUDENT_LIST_CHANGED, 0, 0);
}

void TcpAcceptLoop() {
    g.listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g.listenSock == INVALID_SOCKET) return;
    BOOL reuse = TRUE;
    setsockopt(g.listenSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(DEFAULT_TCP_PORT);

    if (bind(g.listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(g.listenSock, SOMAXCONN) != 0) {
        PostLog(L"Lỗi: Không thể mở cổng TCP " + std::to_wstring(DEFAULT_TCP_PORT));
        closesocket(g.listenSock);
        g.listenSock = INVALID_SOCKET;
        return;
    }

    PostLog(L"Máy chủ giáo viên sẵn sàng trên cổng " + std::to_wstring(DEFAULT_TCP_PORT));
    while (g.running) {
        sockaddr_in cliAddr = {};
        int len = sizeof(cliAddr);
        SOCKET cli = accept(g.listenSock, reinterpret_cast<sockaddr*>(&cliAddr), &len);
        if (cli == INVALID_SOCKET) break;
        wchar_t ipBuf[64] = {};
        InetNtopW(AF_INET, &cliAddr.sin_addr, ipBuf, 64);
        std::thread(HandleStudentClient, cli, std::wstring(ipBuf)).detach();
    }
}

// ============================================================================
// Grid Canvas Window (StudentCard-style rounded cards)
// ============================================================================
void DrawMiniCardBtn(HDC hdc, const RECT& r, const std::wstring& txt, HFONT f) {
    DrawRoundedBox(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, 6.0f, Theme::BtnUniform(), Theme::Border());
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, Theme::C_TextMain());
    SelectObject(hdc, f);
    RECT rt = r;
    DrawTextW(hdc, txt.c_str(), -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

LRESULT CALLBACK GridCanvasProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        int W = rc.right - rc.left;
        int H = rc.bottom - rc.top;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, W, H);
        HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, memBmp));

        HBRUSH bgBr = CreateSolidBrush(Theme::C_BgMain());
        FillRect(memDC, &rc, bgBr);
        DeleteObject(bgBr);

        auto list = GetSessionsSnapshot();
        g.cardRects.resize(list.size());

        if (list.empty()) {
            SetBkMode(memDC, TRANSPARENT);
            SetTextColor(memDC, Theme::C_TextMuted());
            SelectObject(memDC, g.fTitle);
            RECT rEmpty = rc;
            DrawTextW(memDC, L"Đang chờ máy học sinh kết nối trong mạng LAN...\n(Mở phần mềm học sinh và nạp tệp cấu hình .bmh)", -1, &rEmpty, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
            g.gridContentH = H;
        } else {
            int pad = 14;
            int cardW = 268;
            int cardH = 244;
            int cols = std::max(1, (W - pad) / (cardW + pad));
            int totalRows = (static_cast<int>(list.size()) + cols - 1) / cols;
            g.gridContentH = pad + totalRows * (cardH + pad);
            int maxScroll = std::max(0, static_cast<int>(g.gridContentH - H));
            if (g.gridScrollY > maxScroll) g.gridScrollY = maxScroll;

            Gdiplus::Graphics gfx(memDC);
            gfx.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
            gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

            for (size_t i = 0; i < list.size(); ++i) {
                int r = static_cast<int>(i) / cols;
                int c = static_cast<int>(i) % cols;
                int x = pad + c * (cardW + pad);
                int y = pad + r * (cardH + pad) - g.gridScrollY;

                auto& s = list[i];
                CardHitRects& hr = g.cardRects[i];
                hr.rcCard = {x, y, x + cardW, y + cardH};
                hr.rcHeader = {x + 2, y + 2, x + cardW - 2, y + 44};
                hr.rcScreen = {x + 6, y + 48, x + cardW - 6, y + cardH - 42};
                hr.rcBtnMsg = {x + 8, y + cardH - 34, x + 90, y + cardH - 8};
                hr.rcBtnLock = {x + 95, y + cardH - 34, x + 177, y + cardH - 8};
                hr.rcBtnSend = {x + 182, y + cardH - 34, x + cardW - 8, y + cardH - 8};
                s->cardRect = hr.rcCard;

                if (y + cardH < 0 || y > H) continue;

                Gdiplus::Color borderCol = s->isSelected ? Theme::BtnGlow() : Theme::Border();
                DrawRoundedBox(memDC, x, y, cardW, cardH, 10.0f, Theme::Surface(), borderCol);

                // Card header strip
                DrawRoundedBox(memDC, x + 2, y + 2, cardW - 4, 42, 8.0f, Theme::SurfaceAlt(), Theme::SurfaceAlt());
                DrawDarkCheckBox(memDC, x + 10, y + 14, s->isSelected, L"", g.fBody);

                SetBkMode(memDC, TRANSPARENT);
                SetTextColor(memDC, Theme::C_TextMain());
                SelectObject(memDC, g.fBody);
                RECT rName = {x + 34, y + 5, x + 176, y + 23};
                DrawTextW(memDC, s->machineName.c_str(), -1, &rName, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                SetTextColor(memDC, Theme::C_TextMuted());
                SelectObject(memDC, g.fSmall);
                RECT rSub = {x + 34, y + 23, x + 176, y + 39};
                DrawTextW(memDC, s->studentName.c_str(), -1, &rSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                // Status badge
                Gdiplus::Color badgeBg = s->isLocked ? Gdiplus::Color(255, 127, 29, 29) : Gdiplus::Color(255, 20, 83, 45);
                DrawRoundedBox(memDC, x + 180, y + 12, 78, 22, 6.0f, badgeBg, badgeBg);
                SetTextColor(memDC, s->isLocked ? Theme::C_LockedFg() : Theme::C_OnlineFg());
                RECT rBadge = {x + 180, y + 12, x + 258, y + 34};
                DrawTextW(memDC, s->isLocked ? L"Đang khóa" : L"Hoạt động", -1, &rBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                // Screen preview
                {
                    std::lock_guard<std::mutex> lk(g.sessMtx);
                    if (s->lastFrame) {
                        gfx.DrawImage(s->lastFrame, (INT)hr.rcScreen.left, (INT)hr.rcScreen.top,
                            (INT)(hr.rcScreen.right - hr.rcScreen.left), (INT)(hr.rcScreen.bottom - hr.rcScreen.top));
                    } else {
                        HBRUSH bDark = CreateSolidBrush(RGB(12, 12, 14));
                        FillRect(memDC, &hr.rcScreen, bDark);
                        DeleteObject(bDark);
                    }
                }

                // Bottom mini buttons
                DrawMiniCardBtn(memDC, hr.rcBtnMsg, L"💬 Nhắn tin", g.fSmall);
                DrawMiniCardBtn(memDC, hr.rcBtnLock, s->isLocked ? L"🔓 Mở khóa" : L"🔒 Khóa", g.fSmall);
                DrawMiniCardBtn(memDC, hr.rcBtnSend, L"📤 Gửi file", g.fSmall);
            }
        }

        BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt = {static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        auto list = GetSessionsSnapshot();
        g.dragSourceIdx = -1;
        g.isDraggingCard = false;
        for (size_t i = 0; i < list.size() && i < g.cardRects.size(); ++i) {
            const auto& hr = g.cardRects[i];
            if (PtInRect(&hr.rcBtnMsg, pt)) {
                SendMessageToSessions({list[i]});
                return 0;
            }
            if (PtInRect(&hr.rcBtnLock, pt)) {
                ToggleLockSession(list[i]);
                return 0;
            }
            if (PtInRect(&hr.rcBtnSend, pt)) {
                SendFileToSessions({list[i]});
                return 0;
            }
            if (PtInRect(&hr.rcCard, pt)) {
                g.dragSourceIdx = static_cast<int>(i);
                g.dragStartPt = pt;
                SetCapture(hwnd);
                break;
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (g.dragSourceIdx >= 0 && g.customOrder && (wParam & MK_LBUTTON)) {
            POINT pt = {static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            if (abs(pt.x - g.dragStartPt.x) > 8 || abs(pt.y - g.dragStartPt.y) > 8) {
                g.isDraggingCard = true;
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
            }
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        ReleaseCapture();
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        POINT pt = {static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        auto list = GetSessionsSnapshot();
        if (g.isDraggingCard && g.customOrder && g.dragSourceIdx >= 0) {
            for (size_t i = 0; i < list.size(); ++i) {
                if (static_cast<int>(i) != g.dragSourceIdx && PtInRect(&list[i]->cardRect, pt)) {
                    std::lock_guard<std::mutex> lk(g.sessMtx);
                    if (g.dragSourceIdx < static_cast<int>(g.sessions.size()) && i < g.sessions.size()) {
                        std::swap(g.sessions[g.dragSourceIdx], g.sessions[i]);
                    }
                    break;
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (g.dragSourceIdx >= 0 && g.dragSourceIdx < static_cast<int>(list.size())) {
            list[g.dragSourceIdx]->isSelected = !list[g.dragSourceIdx]->isSelected;
            InvalidateRect(hwnd, nullptr, FALSE);
            InvalidateRect(g.hwndMain, nullptr, FALSE);
        }
        g.dragSourceIdx = -1;
        g.isDraggingCard = false;
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        POINT pt = {static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        auto list = GetSessionsSnapshot();
        for (size_t i = 0; i < list.size() && i < g.cardRects.size(); ++i) {
            if (PtInRect(&g.cardRects[i].rcScreen, pt)) {
                OpenLiveViewForSession(list[i]);
                break;
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        RECT rc; GetClientRect(hwnd, &rc);
        int maxScroll = std::max(0, static_cast<int>(g.gridContentH - (rc.bottom - rc.top)));
        g.gridScrollY = std::max(0, std::min(maxScroll, g.gridScrollY - delta / 2));
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ============================================================================
// Sub-panel Window Proc (Config, WebFilter, Stats, Logs)
// ============================================================================
LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(Theme::C_BgMain());
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Theme::C_TextMain());
        SelectObject(hdc, g.fBodyBold);

        if (hwnd == g.hwndTabConfig) {
            DrawRoundedBox(hdc, 18, 14, 680, 396, 12.0f, Theme::SurfaceAlt(), Theme::Border());
            RECT rH = {36, 26, 660, 52};
            DrawTextW(hdc, L"⚙️ Cấu hình Lớp học & Xuất tệp (.bmh)", -1, &rH, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, g.fBody);
            SetTextColor(hdc, Theme::C_TextMuted());
            const wchar_t* labels[] = {
                L"Tên phòng máy:", L"Tên giáo viên:", L"Tên lớp học:",
                L"Mật khẩu học sinh (trống = giữ nguyên):", L"Thư mục thu bài:"
            };
            int ys[] = {68, 114, 160, 206, 252};
            for (int i = 0; i < 5; ++i) {
                RECT rL = {36, ys[i], 284, ys[i] + 28};
                DrawTextW(hdc, labels[i], -1, &rL, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            }
        } else if (hwnd == g.hwndTabWebFilter) {
            DrawRoundedBox(hdc, 18, 14, 760, 510, 12.0f, Theme::SurfaceAlt(), Theme::Border());
            RECT rH = {36, 26, 720, 52};
            DrawTextW(hdc, L"🌐 Chặn trang web trên máy học sinh", -1, &rH, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, g.fBody);
            SetTextColor(hdc, Theme::C_TextMuted());
            RECT r1 = {36, 128, 340, 150}; DrawTextW(hdc, L"Danh sách đen (mỗi dòng 1 tên miền):", -1, &r1, DT_LEFT | DT_SINGLELINE);
            RECT r2 = {400, 128, 720, 150}; DrawTextW(hdc, L"Danh sách trắng (chỉ cho phép):", -1, &r2, DT_LEFT | DT_SINGLELINE);
            RECT r3 = {36, 318, 520, 340}; DrawTextW(hdc, L"Từ khóa chặn (tiêu đề trình duyệt):", -1, &r3, DT_LEFT | DT_SINGLELINE);
        } else if (hwnd == g.hwndTabStats) {
            RECT rH = {20, 14, 500, 42};
            DrawTextW(hdc, L"📊 Thống kê học sinh nộp bài", -1, &rH, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        } else if (hwnd == g.hwndTabLogs) {
            RECT rH = {20, 14, 500, 42};
            DrawTextW(hdc, L"📋 Nhật ký hoạt động phòng máy", -1, &rH, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdc, Theme::C_TextMain());
        SetBkColor(hdc, Theme::C_InputBg());
        static HBRUSH hBr = CreateSolidBrush(Theme::C_InputBg());
        return reinterpret_cast<LRESULT>(hBr);
    }
    case WM_COMMAND:
        return SendMessageW(g.hwndMain, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ============================================================================
// Main Window Layout & Creation
// ============================================================================
void SwitchTab(int tab) {
    g.activeTab = tab;
    SetModernBtnActive(g.btnNavGrid, tab == 0);
    SetModernBtnActive(g.btnNavConfig, tab == 1);
    SetModernBtnActive(g.btnNavWeb, tab == 2);
    SetModernBtnActive(g.btnNavStats, tab == 3);
    SetModernBtnActive(g.btnNavLogs, tab == 4);

    ShowWindow(g.hwndGridCanvas, tab == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.chkCustomOrder, tab == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.chkHighQuality, tab == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.hwndTabConfig, tab == 1 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.hwndTabWebFilter, tab == 2 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.hwndTabStats, tab == 3 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.hwndTabLogs, tab == 4 ? SW_SHOW : SW_HIDE);
    InvalidateRect(g.hwndMain, nullptr, FALSE);
}

void LayoutMainWindow() {
    RECT rc; GetClientRect(g.hwndMain, &rc);
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    int topH = 60;
    int pad = 10;

    // Sidebar groups + uniform buttons
    int bx = 19;
    int bh = 28;
    int gap = 4;

    g.g1Y = 68;
    int y = g.g1Y + 26;
    HWND grp1[] = {g.btnNavGrid, g.btnNavConfig, g.btnNavWeb, g.btnNavStats, g.btnNavLogs};
    for (HWND b : grp1) { MoveWindow(b, bx, y, g.btnWidth, bh, TRUE); y += bh + gap; }
    g.g1H = (y - gap + 8) - g.g1Y;

    g.g2Y = g.g1Y + g.g1H + 8;
    y = g.g2Y + 26;
    HWND grp2[] = {g.btnSelectAll, g.btnLockSel, g.btnUnlockAll, g.btnShareTeacher, g.btnShareStudent, g.btnExamTimer};
    for (HWND b : grp2) { MoveWindow(b, bx, y, g.btnWidth, bh, TRUE); y += bh + gap; }
    g.g2H = (y - gap + 8) - g.g2Y;

    g.g3Y = g.g2Y + g.g2H + 8;
    y = g.g3Y + 26;
    HWND grp3[] = {g.btnSendMsg, g.btnSendFile, g.btnCollect, g.btnOpenCollect};
    for (HWND b : grp3) { MoveWindow(b, bx, y, g.btnWidth, bh, TRUE); y += bh + gap; }
    g.g3H = (y - gap + 8) - g.g3Y;

    int contentX = g.sideWidth + pad;
    int contentW = std::max(300, W - contentX - pad);
    int contentY = pad + topH + pad;
    int contentH = std::max(240, H - contentY - pad);

    MoveWindow(g.btnTopPauseExam, W - 196, pad + 15, 92, 28, TRUE);
    MoveWindow(g.btnTopCancelExam, W - 96, pad + 15, 68, 28, TRUE);

    MoveWindow(g.chkCustomOrder, contentX + 14, contentY + 8, 230, 24, TRUE);
    MoveWindow(g.chkHighQuality, contentX + 250, contentY + 8, 200, 24, TRUE);
    MoveWindow(g.hwndGridCanvas, contentX, contentY + 38, contentW, contentH - 38, TRUE);

    MoveWindow(g.hwndTabConfig, contentX, contentY, contentW, contentH, TRUE);
    MoveWindow(g.hwndTabWebFilter, contentX, contentY, contentW, contentH, TRUE);
    MoveWindow(g.hwndTabStats, contentX, contentY, contentW, contentH, TRUE);
    MoveWindow(g.hwndTabLogs, contentX, contentY, contentW, contentH, TRUE);

    MoveWindow(g.lvStats, 20, 52, contentW - 40, contentH - 72, TRUE);
    MoveWindow(g.edLogs, 20, 52, contentW - 40, contentH - 72, TRUE);
}

int DrawStatusChip(HDC hdc, int x, int y, const std::wstring& text, HFONT font, COLORREF fg) {
    HGDIOBJ old = SelectObject(hdc, font);
    SIZE sz = {};
    GetTextExtentPoint32W(hdc, text.c_str(), static_cast<int>(text.size()), &sz);
    SelectObject(hdc, old);
    int cw = sz.cx + 22;
    int ch = 28;
    DrawRoundedBox(hdc, x, y, cw, ch, 8.0f, Theme::Surface(), Theme::Border());
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, fg);
    SelectObject(hdc, font);
    RECT rt = {x, y, x + cw, y + ch};
    DrawTextW(hdc, text.c_str(), -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    return x + cw + 8;
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        ApplyModernTitleBar(hwnd);
        g.hwndMain = hwnd;

        g.fTitle = MakeFont(11.5f, true);
        g.fAuthor = MakeFont(8.5f, false);
        g.fSection = MakeFont(8.0f, true);
        g.fBtn = MakeFont(9.5f, false);
        g.fBody = MakeFont(9.5f, false);
        g.fBodyBold = MakeFont(10.0f, true);
        g.fSmall = MakeFont(8.0f, false);
        g.fLog = MakeFont(10.5f, false, L"Consolas");

        // Create sidebar buttons and measure uniform width
        g.btnNavGrid = CreateModernBtn(hwnd, IDC_NAV_GRID, L"🖥️  Màn hình lớp học", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnNavConfig = CreateModernBtn(hwnd, IDC_NAV_CONFIG, L"⚙️  Cấu hình & Xuất file", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnNavWeb = CreateModernBtn(hwnd, IDC_NAV_WEBFILTER, L"🌐  Chặn trang web", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnNavStats = CreateModernBtn(hwnd, IDC_NAV_STATS, L"📊  Thống kê nộp bài", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnNavLogs = CreateModernBtn(hwnd, IDC_NAV_LOGS, L"📋  Nhật ký phòng máy", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);

        g.btnSelectAll = CreateModernBtn(hwnd, IDC_ACT_SELECT_ALL, L"☑️  Chọn tất cả", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnLockSel = CreateModernBtn(hwnd, IDC_ACT_LOCK_SEL, L"🔒  Khóa chuột & phím", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnUnlockAll = CreateModernBtn(hwnd, IDC_ACT_UNLOCK_ALL, L"🔓  Mở khóa tất cả", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnShareTeacher = CreateModernBtn(hwnd, IDC_ACT_SHARE_TEACHER, L"📺  Chiếu màn hình GV", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnShareStudent = CreateModernBtn(hwnd, IDC_ACT_SHARE_STUDENT, L"📡  Chiếu máy đang chọn", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnExamTimer = CreateModernBtn(hwnd, IDC_ACT_EXAM_TIMER, L"⏱️  Bấm giờ kiểm tra", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);

        g.btnSendMsg = CreateModernBtn(hwnd, IDC_ACT_SEND_MSG, L"💬  Gửi tin nhắn", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnSendFile = CreateModernBtn(hwnd, IDC_ACT_SEND_FILE, L"📤  Gửi file xuống máy", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnCollect = CreateModernBtn(hwnd, IDC_ACT_COLLECT_FILES, L"📥  Thu bài học sinh", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);
        g.btnOpenCollect = CreateModernBtn(hwnd, IDC_ACT_OPEN_COLLECT, L"📁  Mở thư mục thu bài", 0, 0, 200, 28, g.fBtn, Theme::C_SurfaceAlt(), true);

        std::vector<std::wstring> allLabels = {
            L"🖥️  Màn hình lớp học", L"⚙️  Cấu hình & Xuất file", L"🌐  Chặn trang web",
            L"📊  Thống kê nộp bài", L"📋  Nhật ký phòng máy", L"☑️  Chọn tất cả",
            L"🔒  Khóa chuột & phím", L"🔓  Mở khóa tất cả", L"📺  Chiếu màn hình GV",
            L"📡  Chiếu máy đang chọn", L"⏱️  Bấm giờ kiểm tra", L"💬  Gửi tin nhắn",
            L"📤  Gửi file xuống máy", L"📥  Thu bài học sinh", L"📁  Mở thư mục thu bài"
        };
        int maxW = 190;
        for (const auto& lbl : allLabels) {
            int w = MeasureButtonWidth(lbl, g.fBtn, 26);
            if (w > maxW) maxW = w;
        }
        int titleW = MeasureButtonWidth(L"QUẢN LÝ PHÒNG MÁY", g.fTitle, 0) + 48;
        g.btnWidth = maxW;
        g.groupWidth = std::max(g.btnWidth + 16, titleW);
        g.btnWidth = g.groupWidth - 16;
        g.sideWidth = g.groupWidth + 24;

        g.btnTopPauseExam = CreateModernBtn(hwnd, IDC_TOP_PAUSE_EXAM, L"⏸ Tạm dừng", 0, 0, 92, 28, g.fSmall, Theme::C_HeaderDark());
        g.btnTopCancelExam = CreateModernBtn(hwnd, IDC_TOP_CANCEL_EXAM, L"✖ Hủy", 0, 0, 68, 28, g.fSmall, Theme::C_HeaderDark());
        ShowWindow(g.btnTopPauseExam, SW_HIDE);
        ShowWindow(g.btnTopCancelExam, SW_HIDE);

        g.chkCustomOrder = CreateDarkCheckBox(hwnd, IDC_GRID_CHK_CUSTOM_ORDER, L"Tự sắp xếp vị trí (kéo thả)", 0, 0, 230, 24, g.fBody, Theme::C_BgMain(), false);
        g.chkHighQuality = CreateDarkCheckBox(hwnd, IDC_GRID_CHK_HIGH_QUALITY, L"Chất lượng cao (HD)", 0, 0, 200, 24, g.fBody, Theme::C_BgMain(), false);

        g.hwndGridCanvas = CreateWindowExW(0, L"EduLabGridCanvas", L"",
            WS_CHILD | WS_VISIBLE, 0, 0, 400, 400, hwnd, nullptr, g.hInst, nullptr);

        // Config Panel
        g.hwndTabConfig = CreateWindowExW(0, L"EduLabSubPanel", L"", WS_CHILD, 0, 0, 400, 400, hwnd, nullptr, g.hInst, nullptr);
        g.edCfgRoom = CreateWindowExW(0, L"EDIT", g.roomName.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 290, 68, 360, 28, g.hwndTabConfig, reinterpret_cast<HMENU>(IDC_CFG_ROOM), g.hInst, nullptr);
        g.edCfgTeacher = CreateWindowExW(0, L"EDIT", g.teacherName.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 290, 114, 360, 28, g.hwndTabConfig, reinterpret_cast<HMENU>(IDC_CFG_TEACHER), g.hInst, nullptr);
        g.edCfgClass = CreateWindowExW(0, L"EDIT", g.className.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 290, 160, 360, 28, g.hwndTabConfig, reinterpret_cast<HMENU>(IDC_CFG_CLASS), g.hInst, nullptr);
        g.edCfgPass = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_PASSWORD | ES_AUTOHSCROLL, 290, 206, 360, 28, g.hwndTabConfig, reinterpret_cast<HMENU>(IDC_CFG_PASS), g.hInst, nullptr);
        g.edCfgDir = CreateWindowExW(0, L"EDIT", g.collectDir.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 290, 252, 280, 28, g.hwndTabConfig, reinterpret_cast<HMENU>(IDC_CFG_COLLECT_DIR), g.hInst, nullptr);
        CreateModernBtn(g.hwndTabConfig, IDC_CFG_BROWSE_DIR, L"Chọn...", 578, 252, 72, 28, g.fBtn, Theme::C_SurfaceAlt());
        g.chkCfgNewSecret = CreateDarkCheckBox(g.hwndTabConfig, IDC_CFG_CHK_NEW_SECRET, L"Tạo mã khóa bảo mật mới (ngắt kết nối file cũ)", 290, 298, 370, 24, g.fBody, Theme::C_SurfaceAlt(), false);
        CreateModernBtn(g.hwndTabConfig, IDC_CFG_BTN_SAVE, L"💾 Lưu cấu hình", 36, 346, 150, 34, g.fBtn, Theme::C_SurfaceAlt());
        CreateModernBtn(g.hwndTabConfig, IDC_CFG_BTN_EXPORT, L"📤 Lưu & Xuất file (.bmh)", 198, 346, 200, 34, g.fBtn, Theme::C_SurfaceAlt());
        CreateModernBtn(g.hwndTabConfig, IDC_CFG_BTN_IMPORT, L"📥 Nạp file cấu hình (.bmh)", 410, 346, 210, 34, g.fBtn, Theme::C_SurfaceAlt());
        for (HWND h : {g.edCfgRoom, g.edCfgTeacher, g.edCfgClass, g.edCfgPass, g.edCfgDir}) {
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g.fBody), TRUE);
        }

        // WebFilter Panel
        g.hwndTabWebFilter = CreateWindowExW(0, L"EduLabSubPanel", L"", WS_CHILD, 0, 0, 400, 400, hwnd, nullptr, g.hInst, nullptr);
        g.radWfOff = CreateDarkRadio(g.hwndTabWebFilter, IDC_WF_RAD_OFF, 1, L"Tắt chặn web", 36, 62, 150, 24, g.fBody, Theme::C_SurfaceAlt(), g.wfMode == 0);
        g.radWfBlack = CreateDarkRadio(g.hwndTabWebFilter, IDC_WF_RAD_BLACK, 1, L"Chặn Danh sách đen", 196, 62, 180, 24, g.fBody, Theme::C_SurfaceAlt(), g.wfMode == 1);
        g.radWfWhite = CreateDarkRadio(g.hwndTabWebFilter, IDC_WF_RAD_WHITE, 1, L"Chỉ cho phép Danh sách trắng", 386, 62, 240, 24, g.fBody, Theme::C_SurfaceAlt(), g.wfMode == 2);
        g.radWfAll = CreateDarkRadio(g.hwndTabWebFilter, IDC_WF_RAD_ALL, 2, L"Áp dụng tất cả máy", 36, 92, 180, 24, g.fBody, Theme::C_SurfaceAlt(), g.wfAllMachines);
        g.radWfSel = CreateDarkRadio(g.hwndTabWebFilter, IDC_WF_RAD_SEL, 2, L"Chỉ máy đang chọn", 226, 92, 180, 24, g.fBody, Theme::C_SurfaceAlt(), !g.wfAllMachines);

        g.edWfBlack = CreateWindowExW(0, L"EDIT", g.wfBlacklist.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 36, 154, 340, 150, g.hwndTabWebFilter, reinterpret_cast<HMENU>(IDC_WF_EDIT_BLACK), g.hInst, nullptr);
        g.edWfWhite = CreateWindowExW(0, L"EDIT", g.wfWhitelist.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 400, 154, 340, 150, g.hwndTabWebFilter, reinterpret_cast<HMENU>(IDC_WF_EDIT_WHITE), g.hInst, nullptr);
        g.edWfKeywords = CreateWindowExW(0, L"EDIT", g.wfKeywords.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 36, 344, 704, 100, g.hwndTabWebFilter, reinterpret_cast<HMENU>(IDC_WF_EDIT_KEYWORDS), g.hInst, nullptr);
        CreateModernBtn(g.hwndTabWebFilter, IDC_WF_BTN_APPLY, L"✔ Áp dụng & Gửi chính sách", 36, 462, 220, 34, g.fBtn, Theme::C_SurfaceAlt());
        for (HWND h : {g.edWfBlack, g.edWfWhite, g.edWfKeywords}) {
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g.fBody), TRUE);
        }

        // Stats Panel
        g.hwndTabStats = CreateWindowExW(0, L"EduLabSubPanel", L"", WS_CHILD, 0, 0, 400, 400, hwnd, nullptr, g.hInst, nullptr);
        g.lvStats = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL,
            20, 52, 600, 300, g.hwndTabStats, reinterpret_cast<HMENU>(IDC_STAT_LIST), g.hInst, nullptr);
        SetWindowTheme(g.lvStats, L"DarkMode_Explorer", nullptr);
        ListView_SetBkColor(g.lvStats, Theme::C_SurfaceAlt());
        ListView_SetTextBkColor(g.lvStats, Theme::C_SurfaceAlt());
        ListView_SetTextColor(g.lvStats, Theme::C_TextMain());
        SendMessageW(g.lvStats, WM_SETFONT, reinterpret_cast<WPARAM>(g.fBody), TRUE);
        {
            const wchar_t* cols[] = {L"STT", L"Máy học sinh", L"Tên tệp bài làm", L"Thời gian nộp", L"Trạng thái"};
            int widths[] = {60, 160, 260, 160, 110};
            for (int i = 0; i < 5; ++i) {
                LVCOLUMNW lvc = {};
                lvc.mask = LVCF_TEXT | LVCF_WIDTH;
                lvc.cx = widths[i];
                lvc.pszText = const_cast<LPWSTR>(cols[i]);
                ListView_InsertColumn(g.lvStats, i, &lvc);
            }
        }
        CreateModernBtn(g.hwndTabStats, IDC_STAT_BTN_CLEAR, L"🗑 Xóa thống kê", 520, 12, 140, 30, g.fBtn, Theme::C_BgMain());

        // Logs Panel
        g.hwndTabLogs = CreateWindowExW(0, L"EduLabSubPanel", L"", WS_CHILD, 0, 0, 400, 400, hwnd, nullptr, g.hInst, nullptr);
        g.edLogs = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
            20, 52, 600, 300, g.hwndTabLogs, reinterpret_cast<HMENU>(IDC_LOG_EDIT), g.hInst, nullptr);
        SendMessageW(g.edLogs, WM_SETFONT, reinterpret_cast<WPARAM>(g.fLog), TRUE);
        CreateModernBtn(g.hwndTabLogs, IDC_LOG_BTN_CLEAR, L"🗑 Xóa nhật ký", 520, 12, 140, 30, g.fBtn, Theme::C_BgMain());

        SwitchTab(0);
        LayoutMainWindow();
        SetTimer(hwnd, IDT_EXAM_TICK, 1000, nullptr);

        std::thread(UdpDiscoveryLoop).detach();
        std::thread(TcpAcceptLoop).detach();
        std::thread(TeacherBroadcastLoop).detach();
        return 0;
    }
    case WM_SIZE:
        LayoutMainWindow();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize = {1040, 725};
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        int W = rc.right - rc.left;
        int H = rc.bottom - rc.top;
        int pad = 10;
        int topH = 60;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, W, H);
        HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, memBmp));

        // Main dark background
        HBRUSH bgBr = CreateSolidBrush(Theme::C_BgMain());
        FillRect(memDC, &rc, bgBr);
        DeleteObject(bgBr);

        // Sidebar background & right border line
        RECT rSide = {0, 0, g.sideWidth, H};
        HBRUSH sideBr = CreateSolidBrush(Theme::C_HeaderDark());
        FillRect(memDC, &rSide, sideBr);
        DeleteObject(sideBr);
        HPEN linePen = CreatePen(PS_SOLID, 1, RGB(48, 48, 52));
        HGDIOBJ oldPen = SelectObject(memDC, linePen);
        MoveToEx(memDC, g.sideWidth - 1, 0, nullptr);
        LineTo(memDC, g.sideWidth - 1, H);
        SelectObject(memDC, oldPen);
        DeleteObject(linePen);

        // Brand logo + Title + Author
        if (g.hIcon) DrawIconEx(memDC, 14, 16, g.hIcon, 36, 36, 0, nullptr, DI_NORMAL);
        SetBkMode(memDC, TRANSPARENT);
        SetTextColor(memDC, Theme::C_TitleGold());
        SelectObject(memDC, g.fTitle);
        RECT rTitle = {56, 12, g.sideWidth - 8, 36};
        DrawTextW(memDC, L"QUẢN LÝ PHÒNG MÁY", -1, &rTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SetTextColor(memDC, RGB(255, 255, 255));
        SelectObject(memDC, g.fAuthor);
        RECT rAuth = {56, 36, g.sideWidth - 14, 54};
        DrawTextW(memDC, L"Tác giả: Minh Hải", -1, &rAuth, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        // 3 Rounded Sidebar Group Boxes
        DrawRoundedBox(memDC, 11, g.g1Y, g.groupWidth, g.g1H, 10.0f, Theme::SurfaceAlt(), Theme::Border());
        DrawRoundedBox(memDC, 11, g.g2Y, g.groupWidth, g.g2H, 10.0f, Theme::SurfaceAlt(), Theme::Border());
        DrawRoundedBox(memDC, 11, g.g3Y, g.groupWidth, g.g3H, 10.0f, Theme::SurfaceAlt(), Theme::Border());

        SetTextColor(memDC, Theme::C_TextMuted());
        SelectObject(memDC, g.fSection);
        RECT s1 = {21, g.g1Y + 6, g.sideWidth - 14, g.g1Y + 22}; DrawTextW(memDC, L"QUẢN LÝ LỚP HỌC", -1, &s1, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        RECT s2 = {21, g.g2Y + 6, g.sideWidth - 14, g.g2Y + 22}; DrawTextW(memDC, L"ĐIỀU KHIỂN & TRÌNH CHIẾU", -1, &s2, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        RECT s3 = {21, g.g3Y + 6, g.sideWidth - 14, g.g3Y + 22}; DrawTextW(memDC, L"TÀI LIỆU & TRAO ĐỔI", -1, &s3, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

        // Top status bar RoundedPanel + individual status pills
        int contentX = g.sideWidth + pad;
        int contentW = std::max(300, W - contentX - pad);
        DrawRoundedBox(memDC, contentX, pad, contentW, topH, 12.0f, Theme::HeaderDark(), Theme::Border());

        auto allSess = GetSessionsSnapshot();
        int selCnt = 0;
        for (auto& s : allSess) if (s->isSelected) ++selCnt;
        wchar_t examBuf[32] = L"--:--";
        if (g.examRunning) swprintf(examBuf, 32, L"%02d:%02d", g.examRemainingSec / 60, g.examRemainingSec % 60);

        int cx = contentX + 12;
        int cy = pad + 16;
        cx = DrawStatusChip(memDC, cx, cy, L"🏫 " + g.roomName, g.fBody, Theme::C_TextMain());
        cx = DrawStatusChip(memDC, cx, cy, L"👨‍🏫 " + g.teacherName, g.fBody, Theme::C_TextMain());
        cx = DrawStatusChip(memDC, cx, cy, L"🏷️ Lớp: " + g.className, g.fBody, Theme::C_TextMain());
        if (cx + 180 < W - 210) cx = DrawStatusChip(memDC, cx, cy, L"🌐 LAN: Sẵn sàng", g.fBody, Theme::C_TextMain());
        cx = DrawStatusChip(memDC, cx, cy, L"🟢 Trực tuyến: " + std::to_wstring(allSess.size()) + L" máy", g.fBody, Theme::C_OnlineFg());
        cx = DrawStatusChip(memDC, cx, cy, L"☑️ Đã chọn: " + std::to_wstring(selCnt), g.fBody, Theme::C_TextMain());
        DrawStatusChip(memDC, cx, cy, std::wstring(L"⏱️ Kiểm tra: ") + examBuf, g.fBody, g.examRunning ? Theme::C_Amber() : Theme::C_TextMain());

        // Toast notification banner
        if (g.toastVisible && !g.toastText.empty()) {
            int tw = 380, th = 38;
            int tx = W - tw - 24, ty = H - th - 24;
            DrawRoundedBox(memDC, tx, ty, tw, th, 8.0f, Gdiplus::Color(255, 30, 58, 138), Theme::BtnGlow());
            SetTextColor(memDC, Theme::C_TextMain());
            SelectObject(memDC, g.fBodyBold);
            RECT rT = {tx + 12, ty, tx + tw - 12, ty + th};
            DrawTextW(memDC, g.toastText.c_str(), -1, &rT, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }

        BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wParam == IDT_EXAM_TICK && g.examRunning && !g.examPaused) {
            if (g.examRemainingSec > 0) {
                --g.examRemainingSec;
                BroadcastExamTimerSync();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else {
                g.examRunning = false;
                g.examPaused = false;
                ShowWindow(g.btnTopPauseExam, SW_HIDE);
                ShowWindow(g.btnTopCancelExam, SW_HIDE);
                BroadcastExamTimerSync();
                if (g.examAutoCollect) {
                    for (auto& s : GetSessionsSnapshot()) {
                        s->isLocked = true;
                        s->SendPacket(PacketType::LockInput, {});
                        s->SendPacket(PacketType::CollectFilesReq, {});
                    }
                    PostLog(L"Hết giờ kiểm tra! Đã tự động khóa máy và thu bài.");
                    PostToast(L"Hết giờ kiểm tra! Đã thu bài học sinh.");
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                InvalidateRect(g.hwndGridCanvas, nullptr, FALSE);
            }
        } else if (wParam == IDT_TOAST_HIDE) {
            KillTimer(hwnd, IDT_TOAST_HIDE);
            g.toastVisible = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_APP_REFRESH_GRID:
        if (g.activeTab == 0) InvalidateRect(g.hwndGridCanvas, nullptr, FALSE);
        return 0;
    case WM_APP_STUDENT_LIST_CHANGED:
        InvalidateRect(hwnd, nullptr, FALSE);
        if (g.activeTab == 0) InvalidateRect(g.hwndGridCanvas, nullptr, FALSE);
        return 0;
    case WM_APP_ADD_LOG: {
        auto* p = reinterpret_cast<std::wstring*>(lParam);
        if (p) {
            g.logBuffer += *p + L"\r\n";
            SetWindowTextW(g.edLogs, g.logBuffer.c_str());
            int len = GetWindowTextLengthW(g.edLogs);
            SendMessageW(g.edLogs, EM_SETSEL, len, len);
            SendMessageW(g.edLogs, EM_SCROLLCARET, 0, 0);
            delete p;
        }
        return 0;
    }
    case WM_APP_ADD_STAT: {
        auto* p = reinterpret_cast<SubmissionRecord*>(lParam);
        if (p) {
            g.stats.push_back(*p);
            int idx = ListView_GetItemCount(g.lvStats);
            std::wstring stt = std::to_wstring(idx + 1);
            LVITEMW lvi = {};
            lvi.mask = LVIF_TEXT;
            lvi.iItem = idx;
            lvi.pszText = const_cast<LPWSTR>(stt.c_str());
            ListView_InsertItem(g.lvStats, &lvi);
            ListView_SetItemText(g.lvStats, idx, 1, const_cast<LPWSTR>(p->machineName.c_str()));
            ListView_SetItemText(g.lvStats, idx, 2, const_cast<LPWSTR>(p->fileName.c_str()));
            ListView_SetItemText(g.lvStats, idx, 3, const_cast<LPWSTR>(p->timeStr.c_str()));
            ListView_SetItemText(g.lvStats, idx, 4, const_cast<LPWSTR>(p->status.c_str()));
            delete p;
        }
        return 0;
    }
    case WM_APP_SHOW_TOAST: {
        auto* p = reinterpret_cast<std::wstring*>(lParam);
        if (p) {
            g.toastText = *p;
            g.toastVisible = true;
            SetTimer(hwnd, IDT_TOAST_HIDE, 4000, nullptr);
            InvalidateRect(hwnd, nullptr, FALSE);
            delete p;
        }
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        switch (id) {
        case IDC_NAV_GRID: SwitchTab(0); break;
        case IDC_NAV_CONFIG: SwitchTab(1); break;
        case IDC_NAV_WEBFILTER: SwitchTab(2); break;
        case IDC_NAV_STATS: SwitchTab(3); break;
        case IDC_NAV_LOGS: SwitchTab(4); break;

        case IDC_GRID_CHK_CUSTOM_ORDER:
            g.customOrder = IsDarkToggleChecked(g.chkCustomOrder);
            if (!g.customOrder) SortSessionsIfNeeded();
            InvalidateRect(g.hwndGridCanvas, nullptr, FALSE);
            break;
        case IDC_GRID_CHK_HIGH_QUALITY:
            g.highQuality = IsDarkToggleChecked(g.chkHighQuality);
            for (auto& s : GetSessionsSnapshot()) {
                s->SendPacket(PacketType::SetQuality, {static_cast<uint8_t>(g.highQuality ? 1 : 0)});
            }
            break;

        case IDC_ACT_SELECT_ALL: {
            g.allSelected = !g.allSelected;
            for (auto& s : GetSessionsSnapshot()) s->isSelected = g.allSelected;
            SetWindowTextW(g.btnSelectAll, g.allSelected ? L"☐  Bỏ chọn tất cả" : L"☑️  Chọn tất cả");
            InvalidateRect(hwnd, nullptr, FALSE);
            InvalidateRect(g.hwndGridCanvas, nullptr, FALSE);
            break;
        }
        case IDC_ACT_LOCK_SEL: {
            auto targets = GetTargetSessions(true);
            for (auto& s : targets) {
                s->isLocked = true;
                s->SendPacket(PacketType::LockInput, {});
            }
            PostLog(L"Đã khóa chuột & phím " + std::to_wstring(targets.size()) + L" máy.");
            InvalidateRect(g.hwndGridCanvas, nullptr, FALSE);
            break;
        }
        case IDC_ACT_UNLOCK_ALL: {
            for (auto& s : GetSessionsSnapshot()) {
                s->isLocked = false;
                s->SendPacket(PacketType::UnlockInput, {});
            }
            PostLog(L"Đã mở khóa tất cả máy học sinh.");
            InvalidateRect(g.hwndGridCanvas, nullptr, FALSE);
            break;
        }
        case IDC_ACT_SHARE_TEACHER: {
            if (g.broadcastingTeacher) {
                StopAllBroadcasts();
            } else {
                StopAllBroadcasts();
                g.broadcastingTeacher = true;
                SetModernBtnActive(g.btnShareTeacher, true);
                PostLog(L"Đang chiếu màn hình Giáo viên cho cả lớp.");
            }
            break;
        }
        case IDC_ACT_SHARE_STUDENT: {
            if (!g.broadcastingStudentId.empty()) {
                StopAllBroadcasts();
            } else {
                auto targets = GetTargetSessions(false);
                if (targets.empty()) {
                    MessageBoxW(hwnd, L"Vui lòng chọn 1 máy học sinh để chiếu cho cả lớp.", L"Thông báo", MB_OK | MB_ICONINFORMATION);
                } else {
                    ToggleShareStudent(targets[0]);
                }
            }
            break;
        }
        case IDC_ACT_EXAM_TIMER: {
            int mins = 15; bool autoCol = true;
            if (ShowExamTimerDialog(hwnd, mins, autoCol)) {
                g.examRunning = true;
                g.examPaused = false;
                g.examRemainingSec = mins * 60;
                g.examAutoCollect = autoCol;
                SetWindowTextW(g.btnTopPauseExam, L"⏸ Tạm dừng");
                ShowWindow(g.btnTopPauseExam, SW_SHOW);
                ShowWindow(g.btnTopCancelExam, SW_SHOW);
                BroadcastExamTimerSync();
                PostLog(L"Bắt đầu bấm giờ kiểm tra: " + std::to_wstring(mins) + L" phút.");
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        }
        case IDC_TOP_PAUSE_EXAM:
            if (g.examRunning) {
                g.examPaused = !g.examPaused;
                SetWindowTextW(g.btnTopPauseExam, g.examPaused ? L"▶ Tiếp tục" : L"⏸ Tạm dừng");
                BroadcastExamTimerSync();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case IDC_TOP_CANCEL_EXAM:
            g.examRunning = false;
            g.examPaused = false;
            ShowWindow(g.btnTopPauseExam, SW_HIDE);
            ShowWindow(g.btnTopCancelExam, SW_HIDE);
            BroadcastExamTimerSync();
            PostLog(L"Đã hủy bấm giờ kiểm tra.");
            InvalidateRect(hwnd, nullptr, FALSE);
            break;

        case IDC_ACT_SEND_MSG:
            SendMessageToSessions(GetTargetSessions(true));
            break;
        case IDC_ACT_SEND_FILE:
            SendFileToSessions(GetTargetSessions(true));
            break;
        case IDC_ACT_COLLECT_FILES: {
            auto targets = GetTargetSessions(true);
            for (auto& s : targets) s->SendPacket(PacketType::CollectFilesReq, {});
            PostLog(L"Đã gửi yêu cầu thu bài tới " + std::to_wstring(targets.size()) + L" máy.");
            PostToast(L"Đang thu bài từ " + std::to_wstring(targets.size()) + L" máy...");
            break;
        }
        case IDC_ACT_OPEN_COLLECT:
            EnsureDirRecursiveW(g.collectDir);
            ShellExecuteW(hwnd, L"open", g.collectDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;

        case IDC_CFG_BROWSE_DIR: {
            BROWSEINFOW bi = {};
            bi.hwndOwner = hwnd;
            bi.lpszTitle = L"Chọn thư mục lưu bài thu của học sinh";
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t path[MAX_PATH] = {};
                if (SHGetPathFromIDListW(pidl, path)) SetWindowTextW(g.edCfgDir, path);
                CoTaskMemFree(pidl);
            }
            break;
        }
        case IDC_CFG_BTN_SAVE:
        case IDC_CFG_BTN_EXPORT: {
            g.roomName = TrimW(GetWindowTextWStr(g.edCfgRoom));
            g.teacherName = TrimW(GetWindowTextWStr(g.edCfgTeacher));
            g.className = TrimW(GetWindowTextWStr(g.edCfgClass));
            std::wstring newPass = GetWindowTextWStr(g.edCfgPass);
            g.collectDir = TrimW(GetWindowTextWStr(g.edCfgDir));
            if (g.roomName.empty()) g.roomName = L"Phòng Tin học";
            if (g.teacherName.empty()) g.teacherName = L"Giáo viên";
            if (g.className.empty()) g.className = L"LopTinHoc";
            if (!newPass.empty()) g.studentPwdHash = SecurityHelper::HashPassword(newPass);
            if (IsDarkToggleChecked(g.chkCfgNewSecret)) {
                g.classSecret = SecurityHelper::RandomToken12();
                SetDarkToggleChecked(g.chkCfgNewSecret, false);
            }
            g.cfg.Set(L"LabName", g.roomName);
            g.cfg.Set(L"TeacherName", g.teacherName);
            g.cfg.Set(L"ClassName", g.className);
            g.cfg.Set(L"ClassSecret", g.classSecret);
            g.cfg.Set(L"PasswordHash", g.studentPwdHash);
            g.cfg.Set(L"CollectDir", g.collectDir);
            g.cfg.Save();
            SetWindowTextW(g.edCfgPass, L"");
            InvalidateRect(hwnd, nullptr, FALSE);

            if (id == IDC_CFG_BTN_EXPORT) {
                std::wstring outFile = SaveFileDialogW(hwnd, L"Xuất tệp cấu hình lớp học (.bmh)",
                    L"Tệp cấu hình lớp học (*.bmh)\0*.bmh\0", (g.className + L".bmh").c_str(), L"bmh");
                if (!outFile.empty()) {
                    if (SecurityHelper::ExportClassConfig(outFile, g.className, g.classSecret, g.studentPwdHash)) {
                        PostLog(L"Đã xuất file cấu hình lớp học: " + outFile);
                        MessageBoxW(hwnd, L"Đã lưu và xuất tệp cấu hình .bmh thành công!", L"Thành công", MB_OK | MB_ICONINFORMATION);
                    }
                }
            } else {
                PostToast(L"Đã lưu cấu hình phòng máy!");
            }
            break;
        }
        case IDC_CFG_BTN_IMPORT: {
            std::wstring inFile = OpenFileDialogW(hwnd, L"Nạp tệp cấu hình lớp học (.bmh)", L"Tệp cấu hình lớp học (*.bmh)\0*.bmh\0");
            if (!inFile.empty()) {
                std::wstring cName, cSec, pHash;
                if (SecurityHelper::ImportClassConfig(inFile, cName, cSec, pHash)) {
                    g.className = cName;
                    g.classSecret = cSec;
                    g.studentPwdHash = pHash;
                    SetWindowTextW(g.edCfgClass, g.className.c_str());
                    g.cfg.Set(L"ClassName", g.className);
                    g.cfg.Set(L"ClassSecret", g.classSecret);
                    g.cfg.Set(L"PasswordHash", g.studentPwdHash);
                    g.cfg.Save();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    PostLog(L"Đã nạp cấu hình lớp: " + g.className);
                    PostToast(L"Đã nạp lớp " + g.className);
                } else {
                    MessageBoxW(hwnd, L"Tệp cấu hình không hợp lệ hoặc bị hỏng.", L"Lỗi", MB_OK | MB_ICONERROR);
                }
            }
            break;
        }

        case IDC_WF_BTN_APPLY:
            ApplyWebFilterPolicy(false);
            break;
        case IDC_STAT_BTN_CLEAR:
            g.stats.clear();
            ListView_DeleteAllItems(g.lvStats);
            break;
        case IDC_LOG_BTN_CLEAR:
            g.logBuffer.clear();
            SetWindowTextW(g.edLogs, L"");
            break;
        }
        return 0;
    }
    case WM_CLOSE:
        g.running = false;
        if (g.listenSock != INVALID_SOCKET) {
            closesocket(g.listenSock);
            g.listenSock = INVALID_SOCKET;
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void LoadInitialConfig() {
    g.roomName = g.cfg.Get(L"LabName", L"Phòng Tin học 1");
    g.teacherName = g.cfg.Get(L"TeacherName", L"Thầy Minh Hải");
    g.className = g.cfg.Get(L"ClassName", L"Lop3A");
    g.classSecret = g.cfg.Get(L"ClassSecret", L"");
    if (g.classSecret.empty()) {
        g.classSecret = SecurityHelper::RandomToken12();
        g.cfg.Set(L"ClassSecret", g.classSecret);
    }
    g.studentPwdHash = g.cfg.Get(L"PasswordHash", SecurityHelper::HashPassword(L"Thvinham@123"));

    wchar_t desk[MAX_PATH] = {};
    SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desk);
    g.collectDir = g.cfg.Get(L"CollectDir", std::wstring(desk) + L"\\ThuBaiHocSinh");
    g.cfg.Save();

    g.wfMode = _wtoi(g.cfg.Get(L"WebMode", L"0").c_str());
    g.wfAllMachines = (g.cfg.Get(L"WebAllMachines", L"1") == L"1");
    g.wfBlacklist = Utf8ToWide(Base64Decode(WideToUtf8(g.cfg.Get(L"WebBlacklist", L""))));
    g.wfWhitelist = Utf8ToWide(Base64Decode(WideToUtf8(g.cfg.Get(L"WebWhitelist", L""))));
    g.wfKeywords = Utf8ToWide(Base64Decode(WideToUtf8(g.cfg.Get(L"WebKeywords", L""))));
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gdiIn;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdiIn, nullptr);

    g.hInst = hInst;
    g.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    RegisterModernControls(hInst);
    LiveViewWindow::RegisterClass(hInst, g.hIcon);

    WNDCLASSEXW wcGrid = {sizeof(wcGrid)};
    wcGrid.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wcGrid.lpfnWndProc = GridCanvasProc;
    wcGrid.hInstance = hInst;
    wcGrid.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcGrid.lpszClassName = L"EduLabGridCanvas";
    RegisterClassExW(&wcGrid);

    WNDCLASSEXW wcPanel = {sizeof(wcPanel)};
    wcPanel.style = CS_HREDRAW | CS_VREDRAW;
    wcPanel.lpfnWndProc = PanelProc;
    wcPanel.hInstance = hInst;
    wcPanel.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcPanel.lpszClassName = L"EduLabSubPanel";
    RegisterClassExW(&wcPanel);

    WNDCLASSEXW wcMain = {sizeof(wcMain)};
    wcMain.style = CS_HREDRAW | CS_VREDRAW;
    wcMain.lpfnWndProc = MainWndProc;
    wcMain.hInstance = hInst;
    wcMain.hIcon = g.hIcon;
    wcMain.hIconSm = g.hIcon;
    wcMain.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcMain.lpszClassName = L"EduLabTeacherMain";
    RegisterClassExW(&wcMain);

    LoadInitialConfig();

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int w = std::min(1280, sw - 60);
    int h = std::min(760, sh - 60);
    HWND hwnd = CreateWindowExW(0, L"EduLabTeacherMain", L"Quản lý phòng máy v1.5",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, (sw - w) / 2, (sh - h) / 2, w, h,
        nullptr, nullptr, hInst, nullptr);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g.running = false;
    Gdiplus::GdiplusShutdown(gdiToken);
    WSACleanup();
    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
