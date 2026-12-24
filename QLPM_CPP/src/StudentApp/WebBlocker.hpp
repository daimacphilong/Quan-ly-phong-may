#pragma once
#include <windows.h>
#include <psapi.h>
#include <string>
#include <vector>
#include <mutex>
#include <thread>
#include <atomic>
#include <functional>
#include <algorithm>

namespace EduLab {

class WebBlocker {
    static inline std::mutex _mtx;
    static inline int _mode = 0; // 0 = Off, 1 = Blacklist + Keywords, 2 = Whitelist Only
    static inline std::vector<std::wstring> _blacklist;
    static inline std::vector<std::wstring> _whitelist;
    static inline std::vector<std::wstring> _keywords;
    static inline std::atomic<bool> _running{ false };
    static inline std::thread _thread;
    static inline DWORD _lastActionTick = 0;
    static inline std::function<void(const std::wstring&)> _onBlocked;

    static std::wstring ToLowerW(std::wstring s) {
        for (size_t i = 0; i < s.size(); ++i) s[i] = towlower(s[i]);
        return s;
    }

    static std::vector<std::wstring> ParseList(const std::wstring& raw) {
        std::vector<std::wstring> res;
        std::wstring cur;
        for (size_t i = 0; i <= raw.size(); ++i) {
            wchar_t c = (i < raw.size()) ? raw[i] : L'\n';
            if (c == L'\r' || c == L'\n' || c == L',' || c == L';') {
                size_t a = 0;
                while (a < cur.size() && (cur[a] == L' ' || cur[a] == L'\t')) a++;
                size_t b = cur.size();
                while (b > a && (cur[b - 1] == L' ' || cur[b - 1] == L'\t')) b--;
                if (b > a) {
                    std::wstring item = ToLowerW(cur.substr(a, b - a));
                    if (item.rfind(L"http://", 0) == 0) item = item.substr(7);
                    if (item.rfind(L"https://", 0) == 0) item = item.substr(8);
                    size_t sl = item.find(L'/');
                    if (sl != std::wstring::npos) item = item.substr(0, sl);
                    if (!item.empty()) res.push_back(item);
                }
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
        return res;
    }

    static std::wstring ExtractBrandToken(const std::wstring& domain) {
        std::wstring s = domain;
        if (s.rfind(L"www.", 0) == 0) s = s.substr(4);
        size_t dot = s.find(L'.');
        if (dot != std::wstring::npos && dot > 1) return s.substr(0, dot);
        return s;
    }

    static bool IsBrowserProcess(DWORD pid) {
        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hProc) return false;
        wchar_t path[MAX_PATH] = {};
        DWORD sz = MAX_PATH;
        bool ok = QueryFullProcessImageNameW(hProc, 0, path, &sz) != FALSE;
        CloseHandle(hProc);
        if (!ok) return false;

        std::wstring p = ToLowerW(path);
        size_t sl = p.find_last_of(L"\\/");
        std::wstring exe = (sl != std::wstring::npos) ? p.substr(sl + 1) : p;

        static const wchar_t* browsers[] = {
            L"chrome.exe", L"msedge.exe", L"firefox.exe", L"browser.exe",
            L"coccoc.exe", L"opera.exe", L"brave.exe", L"iexplore.exe"
        };
        for (const wchar_t* b : browsers) {
            if (exe == b) return true;
        }
        return false;
    }

    struct EnumCtx {
        int mode;
        std::vector<std::wstring> bl;
        std::vector<std::wstring> wl;
        std::vector<std::wstring> kw;
    };

    static BOOL CALLBACK EnumWinProc(HWND hwnd, LPARAM lParam) {
        if (!IsWindowVisible(hwnd)) return TRUE;
        int len = GetWindowTextLengthW(hwnd);
        if (len <= 0 || len > 1024) return TRUE;

        std::wstring title(len + 1, L'\0');
        GetWindowTextW(hwnd, &title[0], len + 1);
        title.resize(wcslen(title.c_str()));
        if (title.empty()) return TRUE;

        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (!IsBrowserProcess(pid)) return TRUE;

        EnumCtx* ctx = reinterpret_cast<EnumCtx*>(lParam);
        std::wstring lowerTitle = ToLowerW(title);
        bool shouldBlock = false;
        std::wstring reason;

        if (ctx->mode == 1) {
            for (const auto& b : ctx->bl) {
                std::wstring tok = ExtractBrandToken(b);
                if (lowerTitle.find(b) != std::wstring::npos || (tok.size() >= 2 && lowerTitle.find(tok) != std::wstring::npos)) {
                    shouldBlock = true;
                    reason = b;
                    break;
                }
            }
            if (!shouldBlock) {
                for (const auto& k : ctx->kw) {
                    if (lowerTitle.find(k) != std::wstring::npos) {
                        shouldBlock = true;
                        reason = k;
                        break;
                    }
                }
            }
        } else if (ctx->mode == 2) {
            static const wchar_t* neutrals[] = {
                L"new tab", L"thẻ mới", L"tab mới", L"about:blank", L"untitled", L"settings", L"cài đặt",
                L"google chrome", L"microsoft edge", L"cốc cốc", L"mozilla firefox", L"downloads", L"tải xuống"
            };
            bool isNeutral = false;
            for (const wchar_t* n : neutrals) {
                std::wstring ns(n);
                if (lowerTitle == ns || lowerTitle.rfind(ns + L" -", 0) == 0) {
                    isNeutral = true;
                    break;
                }
            }
            if (!isNeutral) {
                bool allowed = false;
                for (const auto& w : ctx->wl) {
                    std::wstring tok = ExtractBrandToken(w);
                    if (lowerTitle.find(w) != std::wstring::npos || (tok.size() >= 2 && lowerTitle.find(tok) != std::wstring::npos)) {
                        allowed = true;
                        break;
                    }
                }
                if (!allowed) {
                    shouldBlock = true;
                    reason = L"Không nằm trong danh sách cho phép";
                }
            }
        }

        if (shouldBlock) {
            DWORD now = GetTickCount();
            if (now - _lastActionTick >= 800) {
                _lastActionTick = now;
                ShowWindow(hwnd, SW_MINIMIZE);
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                if (_onBlocked) _onBlocked(reason);
            }
        }
        return TRUE;
    }

    static void MonitorLoop() {
        while (_running.load()) {
            EnumCtx ctx;
            {
                std::lock_guard<std::mutex> lk(_mtx);
                ctx.mode = _mode;
                ctx.bl = _blacklist;
                ctx.wl = _whitelist;
                ctx.kw = _keywords;
            }
            if (ctx.mode != 0) {
                EnumWindows(EnumWinProc, reinterpret_cast<LPARAM>(&ctx));
            }
            Sleep(700);
        }
    }

public:
    static void Start(std::function<void(const std::wstring&)> onBlocked) {
        _onBlocked = onBlocked;
        if (_running.load()) return;
        _running.store(true);
        _thread = std::thread(MonitorLoop);
        _thread.detach();
    }

    static void Stop() {
        _running.store(false);
    }

    static void ApplyPolicy(int mode, const std::wstring& bl, const std::wstring& wl, const std::wstring& kw) {
        std::lock_guard<std::mutex> lk(_mtx);
        _mode = mode;
        _blacklist = ParseList(bl);
        _whitelist = ParseList(wl);
        _keywords = ParseList(kw);
    }
};

} // namespace EduLab
