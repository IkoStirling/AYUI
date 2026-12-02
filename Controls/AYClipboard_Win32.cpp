// AYClipboard_Win32.cpp — Windows clipboard implementation of IClipboard.
// Header-only <Windows.h> use; gated by _WIN32 to keep the rest of the
// codebase free of platform headers.

#include "AYUI/Clipboard.h"

#include <cstring>

#if defined(_WIN32)

#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <Windows.h>

namespace ayt::ui {

namespace {

class Win32Clipboard : public IClipboard {
public:
    bool setText(const std::wstring& text) override {
        const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (mem == nullptr) return false;
        void* locked = ::GlobalLock(mem);
        if (locked == nullptr) {
            ::GlobalFree(mem);
            return false;
        }
        std::memcpy(locked, text.c_str(), bytes);
        ::GlobalUnlock(mem);

        // EmptyClipboard assigns ownership to the window used to open it.
        // A message-only window supplies that owner even in a headless host.
        const HWND owner = ::CreateWindowExW(0, L"STATIC", nullptr, 0,
            0, 0, 0, 0, HWND_MESSAGE, nullptr, ::GetModuleHandleW(nullptr), nullptr);
        if (owner == nullptr) {
            ::GlobalFree(mem);
            return false;
        }
        bool written = false;
        if (::OpenClipboard(owner)) {
            written = ::EmptyClipboard() && ::SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
            ::CloseClipboard();
        }
        ::DestroyWindow(owner);
        // The clipboard owns the memory after a successful SetClipboardData.
        if (!written) ::GlobalFree(mem);
        return written;
    }

    bool getText(std::wstring& out) override {
        out.clear();
        if (!::OpenClipboard(nullptr)) return false;
        HANDLE mem = ::GetClipboardData(CF_UNICODETEXT);
        if (mem == nullptr) {
            ::CloseClipboard();
            return false;
        }
        const wchar_t* locked = static_cast<const wchar_t*>(::GlobalLock(mem));
        if (locked == nullptr) {
            ::CloseClipboard();
            return false;
        }
        out.assign(locked);
        ::GlobalUnlock(mem);
        ::CloseClipboard();
        return true;
    }
};

}  // namespace

// Factory called by getClipboard()'s lazy-init path.
IClipboard* createWin32Clipboard() {
    return new Win32Clipboard();
}

}  // namespace ayt::ui

#endif  // _WIN32
