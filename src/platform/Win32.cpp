#include "platform/Platform.h"

#ifdef _WIN32

#include <windows.h>

#include <string>

#include "platform/Gamepad.h"
#include "render/Canvas.h"

namespace pv {

namespace {

const char kClassName[] = "PCValleyWindow";
constexpr DWORD kWindowStyle = WS_OVERLAPPEDWINDOW;

// The game's key name for a Windows virtual key code, or "" for keys the game doesn't use.
std::string keyName(WPARAM vk) {
    switch (vk) {
        case VK_UP: return "up";
        case VK_DOWN: return "down";
        case VK_LEFT: return "left";
        case VK_RIGHT: return "right";
        case VK_SPACE: return "space";
        case VK_TAB: return "tab";
        case VK_ESCAPE: return "esc";
        case VK_RETURN: return "enter";
        case VK_F5: return "f5";
        case VK_F6: return "f6";
        case VK_F11: return "f11";
        default: break;
    }
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>('a' + (vk - 'A')));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    return "";
}

class Win32Platform : public Platform {
public:
    Win32Platform(int w, int h, bool fullscreen, const std::string& title) {
        WNDCLASSA cls{};
        cls.lpfnWndProc = &Win32Platform::wndProc;
        cls.hInstance = GetModuleHandleA(nullptr);
        cls.lpszClassName = kClassName;
        cls.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        // Registering twice fails, which is harmless: the class is already there.
        RegisterClassA(&cls);

        // The size asked for is the drawing area, so the frame is added around it.
        RECT rect{0, 0, w, h};
        AdjustWindowRect(&rect, kWindowStyle, FALSE);
        hwnd_ = CreateWindowExA(0, kClassName, title.c_str(), kWindowStyle, CW_USEDEFAULT, CW_USEDEFAULT,
                                rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr, cls.hInstance, this);
        if (!hwnd_) return;
        ShowWindow(hwnd_, SW_SHOW);

        RECT client{};
        GetClientRect(hwnd_, &client);
        winW_ = client.right - client.left;
        winH_ = client.bottom - client.top;
        if (fullscreen) toggleFullscreen();
    }

    ~Win32Platform() override {
        if (hwnd_) DestroyWindow(hwnd_);
    }

    bool valid() const { return hwnd_ != nullptr; }

    bool poll(Input& input) override {
        input_ = &input;
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) closed_ = true;
            DispatchMessageA(&msg);
        }
        gamepad_.poll(input);
        input_ = nullptr;
        return !closed_;
    }

    void present(const Canvas& canvas) override {
        // The engine resizes the canvas to the window before drawing. Skip the frame in between.
        if (!hwnd_ || canvas.width() != winW_ || canvas.height() != winH_) return;

        // Canvas pixels are 0xAARRGGBB, which is the order a 32-bit BI_RGB bitmap uses in memory.
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = canvas.width();
        info.bmiHeader.biHeight = -canvas.height();  // negative: the first row is at the top
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        HDC dc = GetDC(hwnd_);
        StretchDIBits(dc, 0, 0, winW_, winH_, 0, 0, canvas.width(), canvas.height(), canvas.pixels().data(), &info,
                      DIB_RGB_COLORS, SRCCOPY);
        ReleaseDC(hwnd_, dc);
    }

    void toggleFullscreen() override {
        if (!hwnd_) return;
        if (!fullscreen_) {
            GetWindowRect(hwnd_, &savedRect_);
            SetWindowLongA(hwnd_, GWL_STYLE, static_cast<LONG>(WS_POPUP | WS_VISIBLE));
            MONITORINFO mi{};
            mi.cbSize = sizeof mi;
            GetMonitorInfoA(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
            SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED);
        } else {
            SetWindowLongA(hwnd_, GWL_STYLE, static_cast<LONG>(kWindowStyle | WS_VISIBLE));
            SetWindowPos(hwnd_, nullptr, savedRect_.left, savedRect_.top, savedRect_.right - savedRect_.left,
                         savedRect_.bottom - savedRect_.top, SWP_FRAMECHANGED | SWP_NOZORDER);
        }
        fullscreen_ = !fullscreen_;
    }

    void windowSize(int& w, int& h) const override {
        w = winW_;
        h = winH_;
    }

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            // The platform object passed to CreateWindowEx is kept on the window for later messages.
            auto* cs = reinterpret_cast<CREATESTRUCTA*>(lp);
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto* self = reinterpret_cast<Win32Platform*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
        if (self == nullptr) return DefWindowProcA(hwnd, msg, wp, lp);
        return self->handle(hwnd, msg, wp, lp);
    }

    LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_KEYDOWN: {
                std::string key = keyName(wp);
                // Auto-repeat keeps the key down but is not a new press.
                if (!key.empty() && input_ && input_->down.insert(key).second) input_->pressed.insert(key);
                return 0;
            }
            case WM_KEYUP: {
                std::string key = keyName(wp);
                if (!key.empty() && input_) input_->down.erase(key);
                return 0;
            }
            case WM_KILLFOCUS:
                // Key releases don't arrive while another window has focus, so forget held keys.
                if (input_) input_->down.clear();
                return 0;
            case WM_SIZE:
                winW_ = LOWORD(lp);
                winH_ = HIWORD(lp);
                return 0;
            case WM_ERASEBKGND:
                return 1;  // present() paints the whole client area
            case WM_DESTROY:
                hwnd_ = nullptr;
                PostQuitMessage(0);
                return 0;
            default:
                return DefWindowProcA(hwnd, msg, wp, lp);
        }
    }

    HWND hwnd_ = nullptr;
    int winW_ = 0;
    int winH_ = 0;
    bool closed_ = false;
    bool fullscreen_ = false;
    RECT savedRect_{};
    Input* input_ = nullptr;  // set only while poll() dispatches messages
    Gamepad gamepad_;
};

}  // namespace

std::unique_ptr<Platform> createWin32Platform(int windowW, int windowH, bool fullscreen, const std::string& title) {
    auto win = std::make_unique<Win32Platform>(windowW, windowH, fullscreen, title);
    if (!win->valid()) return nullptr;
    return win;
}

}  // namespace pv

#else

namespace pv {

// Not a Windows build: there is no Win32 window.
std::unique_ptr<Platform> createWin32Platform(int, int, bool, const std::string&) {
    return nullptr;
}

}  // namespace pv

#endif
