#pragma once
#include <windows.h>
#include <atomic>
#include <cmath>

namespace EduLab {

class InputBlocker {
    static inline HHOOK _kbdHook = nullptr;
    static inline HHOOK _mouseHook = nullptr;
    static inline std::atomic<bool> _locked{ false };

    static LRESULT CALLBACK KeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
        if (nCode >= 0 && _locked.load()) {
            KBDLLHOOKSTRUCT* kb = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
            if (kb && (kb->flags & LLKHF_INJECTED)) {
                return CallNextHookEx(_kbdHook, nCode, wParam, lParam);
            }
            return 1;
        }
        return CallNextHookEx(_kbdHook, nCode, wParam, lParam);
    }

    static LRESULT CALLBACK MouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
        if (nCode >= 0 && _locked.load()) {
            MSLLHOOKSTRUCT* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
            if (ms && (ms->flags & LLMHF_INJECTED)) {
                return CallNextHookEx(_mouseHook, nCode, wParam, lParam);
            }
            return 1;
        }
        return CallNextHookEx(_mouseHook, nCode, wParam, lParam);
    }

public:
    static bool IsLocked() { return _locked.load(); }

    static void Lock() {
        if (_locked.load()) return;
        HMODULE hMod = GetModuleHandleW(nullptr);
        _kbdHook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, hMod, 0);
        _mouseHook = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, hMod, 0);
        _locked.store(true);
    }

    static void Unlock() {
        if (!_locked.load()) return;
        if (_kbdHook) { UnhookWindowsHookEx(_kbdHook); _kbdHook = nullptr; }
        if (_mouseHook) { UnhookWindowsHookEx(_mouseHook); _mouseHook = nullptr; }
        _locked.store(false);
    }

    static void InjectMouse(uint8_t action, uint16_t normX, uint16_t normY, int16_t wheelDelta) {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        int px = static_cast<int>(std::round(normX / 65535.0 * (sw > 1 ? sw - 1 : 1)));
        int py = static_cast<int>(std::round(normY / 65535.0 * (sh > 1 ? sh - 1 : 1)));
        SetCursorPos(px, py);

        DWORD flags = 0;
        DWORD data = 0;
        switch (action) {
        case 1: flags = MOUSEEVENTF_LEFTDOWN; break;
        case 2: flags = MOUSEEVENTF_LEFTUP; break;
        case 3: flags = MOUSEEVENTF_RIGHTDOWN; break;
        case 4: flags = MOUSEEVENTF_RIGHTUP; break;
        case 5: flags = MOUSEEVENTF_WHEEL; data = static_cast<DWORD>(static_cast<int>(wheelDelta)); break;
        }
        if (flags == 0) return;

        INPUT inp = {};
        inp.type = INPUT_MOUSE;
        inp.mi.dwFlags = flags;
        inp.mi.mouseData = data;
        SendInput(1, &inp, sizeof(INPUT));
    }

    static void InjectKey(uint8_t vkCode, bool isUp) {
        INPUT inp = {};
        inp.type = INPUT_KEYBOARD;
        inp.ki.wVk = vkCode;
        inp.ki.dwFlags = isUp ? KEYEVENTF_KEYUP : 0;
        SendInput(1, &inp, sizeof(INPUT));
    }
};

} // namespace EduLab
