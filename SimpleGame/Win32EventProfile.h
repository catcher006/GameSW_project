#pragma once

#include <Windows.h>
#include <commctrl.h>
#include <array>
#include <cstddef>

#pragma comment(lib, "comctl32.lib")

class Win32EventProfile {
public:
    struct Sample {
        double handledMs = 0.0;
        double slowestMs = 0.0;
        unsigned messageCount = 0;
        unsigned queuedCount = 0;
        unsigned queuedKeys = 0;
        unsigned queuedCharacters = 0;
        UINT slowestMessage = 0;
        unsigned slowestWindow = 0;
        UINT lastQueuedMessage = 0;
    };

    Win32EventProfile() = default;
    Win32EventProfile(const Win32EventProfile&) = delete;
    Win32EventProfile& operator=(const Win32EventProfile&) = delete;

    ~Win32EventProfile() {
        measuring_ = false;
        if (queueHook_) UnhookWindowsHookEx(queueHook_);
        for (std::size_t i = 0; i < windows_.size(); ++i) {
            if (windows_[i]) RemoveWindowSubclass(windows_[i], ObserveWindow, i + 1);
        }
        if (Active() == this) Active() = nullptr;
    }

    void Attach(HWND game, HWND status, HWND equipment, HWND logo, HWND dialogue) {
        if (Active()) return;
        LARGE_INTEGER frequency{};
        if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return;
        millisecondsPerTick_ = 1000.0 / frequency.QuadPart;
        Active() = this;

        const HWND candidates[] = {game, status, equipment, logo, dialogue};
        for (std::size_t i = 0; i < windows_.size(); ++i) {
            const HWND window = candidates[i];
            if (window && SetWindowSubclass(window, ObserveWindow, i + 1, reinterpret_cast<DWORD_PTR>(this)))
                windows_[i] = window;
        }
        queueHook_ = SetWindowsHookExW(WH_GETMESSAGE, ObserveQueue, nullptr, GetCurrentThreadId());
    }

    unsigned AttachedWindows() const {
        unsigned count = 0;
        for (HWND window : windows_) if (window) ++count;
        return count;
    }

    bool HasQueueHook() const { return queueHook_ != nullptr; }

    void Begin() {
        sample_ = {};
        handledTicks_ = nestedTicks_ = longestTicks_ = 0;
        measuring_ = true;
    }

    Sample End() {
        measuring_ = false;
        sample_.handledMs = handledTicks_ * millisecondsPerTick_;
        sample_.slowestMs = longestTicks_ * millisecondsPerTick_;
        return sample_;
    }

private:
    static Win32EventProfile*& Active() {
        static thread_local Win32EventProfile* active = nullptr;
        return active;
    }

    static LONGLONG Clock() {
        LARGE_INTEGER value{};
        QueryPerformanceCounter(&value);
        return value.QuadPart;
    }

    static LRESULT CALLBACK ObserveQueue(int code, WPARAM mode, LPARAM data) {
        if (code == HC_ACTION && mode == PM_REMOVE) {
            auto* self = Active();
            if (self && self->measuring_) {
                ++self->sample_.queuedCount;
                const UINT message = reinterpret_cast<const MSG*>(data)->message;
                self->sample_.lastQueuedMessage = message;
                if (message == WM_KEYDOWN || message == WM_KEYUP ||
                    message == WM_SYSKEYDOWN || message == WM_SYSKEYUP) ++self->sample_.queuedKeys;
                if (message == WM_CHAR || message == WM_SYSCHAR ||
                    message == WM_DEADCHAR || message == WM_SYSDEADCHAR) ++self->sample_.queuedCharacters;
            }
        }
        return CallNextHookEx(nullptr, code, mode, data);
    }

    static LRESULT CALLBACK ObserveWindow(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR id, DWORD_PTR data) {
        auto& self = *reinterpret_cast<Win32EventProfile*>(data);
        if (message == WM_NCDESTROY) {
            RemoveWindowSubclass(window, ObserveWindow, id);
            self.windows_[id - 1] = nullptr;
        }
        if (!self.measuring_) return DefSubclassProc(window, message, wParam, lParam);

        ++self.sample_.messageCount;
        const bool outermost = self.depth_++ == 0;
        const LONGLONG nestedBefore = self.nestedTicks_;
        const LONGLONG start = Clock();
        const LRESULT result = DefSubclassProc(window, message, wParam, lParam);
        const LONGLONG elapsed = Clock() - start;
        --self.depth_;

        // Collapse descendants into their parent so each handler can report
        // its own time and the frame total counts each interval only once.
        const LONGLONG ownTicks = elapsed - (self.nestedTicks_ - nestedBefore);
        self.nestedTicks_ = nestedBefore + elapsed;
        if (outermost) self.handledTicks_ += elapsed;
        if (ownTicks > self.longestTicks_) {
            self.longestTicks_ = ownTicks;
            self.sample_.slowestMessage = message;
            self.sample_.slowestWindow = static_cast<unsigned>(id);
        }
        return result;
    }

    std::array<HWND, 5> windows_{};
    HHOOK queueHook_ = nullptr;
    Sample sample_{};
    double millisecondsPerTick_ = 0.0;
    LONGLONG handledTicks_ = 0;
    LONGLONG nestedTicks_ = 0;
    LONGLONG longestTicks_ = 0;
    unsigned depth_ = 0;
    bool measuring_ = false;
};
