#include "core/GameInfo.h"
#include "platform/Gamepad.h"
#include "platform/KeyPlace.h"
#include "platform/Platform.h"

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <cctype>
#include <cstring>
#include <string>
#include <vector>

namespace pv {

namespace {

// Maps an X key event to the engine's key name. Returns "" for keys we don't use.
std::string keyName(XKeyEvent& ev) {
    KeySym sym = XLookupKeysym(&ev, 0);
    switch (sym) {
        case XK_Up: return "up";
        case XK_Down: return "down";
        case XK_Left: return "left";
        case XK_Right: return "right";
        case XK_space: return "space";
        case XK_Tab: return "tab";
        case XK_Escape: return "esc";
        case XK_Return: return "enter";
        case XK_F5: return "f5";
        case XK_F6: return "f6";
        case XK_F11: return "f11";
        default: break;
    }
    if (sym >= 0x20 && sym < 0x7f && std::isalnum(static_cast<int>(sym))) {
        return std::string(1, static_cast<char>(std::tolower(static_cast<int>(sym))));
    }
    if (sym >= 0x80 && ev.keycode >= 8) return keyAtPlace(ev.keycode - 8);  // not a Latin letter
    return "";
}

// The engine's name for an X mouse button, or "" for the ones it doesn't use.
std::string buttonName(unsigned button) {
    if (button == Button1) return "left";
    if (button == Button2) return "middle";
    if (button == Button3) return "right";
    return "";
}

class X11Platform : public Platform {
public:
    X11Platform(int windowW, int windowH, bool fullscreen, const std::string& title)
        : winW_(windowW), winH_(windowH) {
        display_ = XOpenDisplay(nullptr);
        if (!display_) return;

        int screen = DefaultScreen(display_);
        window_ = XCreateSimpleWindow(display_, RootWindow(display_, screen), 0, 0,
                                      static_cast<unsigned>(winW_), static_cast<unsigned>(winH_), 0,
                                      BlackPixel(display_, screen), BlackPixel(display_, screen));
        XStoreName(display_, window_, title.c_str());
        XSizeHints hints{};
        hints.flags = PMinSize;
        hints.min_width = 320;
        hints.min_height = 180;
        XSetWMNormalHints(display_, window_, &hints);
        // Desktops match the window to the game's .desktop file by this name.
        std::string name = gameInfo().appId;
        XClassHint classHint{name.data(), name.data()};
        XSetClassHint(display_, window_, &classHint);

        XSelectInput(display_, window_,
                     KeyPressMask | KeyReleaseMask | StructureNotifyMask | ExposureMask | FocusChangeMask |
                         ButtonPressMask | ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask);
        wmDelete_ = XInternAtom(display_, "WM_DELETE_WINDOW", False);
        wmState_ = XInternAtom(display_, "_NET_WM_STATE", False);
        wmFullscreen_ = XInternAtom(display_, "_NET_WM_STATE_FULLSCREEN", False);
        XSetWMProtocols(display_, window_, &wmDelete_, 1);
        XMapWindow(display_, window_);

        // Without this, holding a key sends release+press pairs and the game sees flicker.
        Bool supported = False;
        XkbSetDetectableAutoRepeat(display_, True, &supported);

        gc_ = XCreateGC(display_, window_, 0, nullptr);
        visual_ = DefaultVisual(display_, screen);
        depth_ = DefaultDepth(display_, screen);
        allocateBuffer();
        XFlush(display_);

        if (fullscreen) toggleFullscreen();
    }

    ~X11Platform() override {
        if (!display_) return;
        if (image_) {
            image_->data = nullptr;  // buffer_ owns the memory
            XDestroyImage(image_);
        }
        if (gc_) XFreeGC(display_, gc_);
        if (window_) XDestroyWindow(display_, window_);
        XCloseDisplay(display_);
    }

    bool valid() const { return display_ != nullptr; }

    bool poll(Input& input) override {
        while (XPending(display_) > 0) {
            XEvent ev;
            XNextEvent(display_, &ev);
            switch (ev.type) {
                case ClientMessage:
                    if (static_cast<Atom>(ev.xclient.data.l[0]) == wmDelete_) closed_ = true;
                    break;
                case ConfigureNotify:
                    winW_ = ev.xconfigure.width;
                    winH_ = ev.xconfigure.height;
                    break;
                case KeyPress: {
                    std::string key = keyName(ev.xkey);
                    if (!key.empty() && input.down.insert(key).second) input.pressed.insert(key);
                    break;
                }
                case KeyRelease: {
                    std::string key = keyName(ev.xkey);
                    if (!key.empty()) input.down.erase(key);
                    break;
                }
                case FocusOut:
                    // We won't get key releases for keys still held when the window loses focus,
                    // so forget them: the character stops walking.
                    input.down.clear();
                    input.mouse.down.clear();
                    break;
                case MotionNotify:
                    input.mouse.x = ev.xmotion.x;
                    input.mouse.y = ev.xmotion.y;
                    break;
                case EnterNotify:
                case LeaveNotify:
                    input.mouse.x = ev.xcrossing.x;
                    input.mouse.y = ev.xcrossing.y;
                    input.mouse.inside = ev.type == EnterNotify;
                    break;
                case ButtonPress: {
                    input.mouse.x = ev.xbutton.x;
                    input.mouse.y = ev.xbutton.y;
                    // X reports the wheel as presses of buttons 4 (up) and 5 (down).
                    if (ev.xbutton.button == Button4) input.mouse.wheel += 1;
                    if (ev.xbutton.button == Button5) input.mouse.wheel -= 1;
                    std::string button = buttonName(ev.xbutton.button);
                    if (!button.empty()) input.mouse.press(button);
                    break;
                }
                case ButtonRelease: {
                    std::string button = buttonName(ev.xbutton.button);
                    if (!button.empty()) input.mouse.release(button);
                    break;
                }
                default:
                    break;
            }
        }
        gamepad_.poll(input);
        return !closed_;
    }

    void windowSize(int& w, int& h) const override {
        w = winW_;
        h = winH_;
    }

    void hidePointer() override {
        // X has no "no pointer", so this is a pointer with nothing in it.
        const char nothing[1] = {0};
        Pixmap empty = XCreateBitmapFromData(display_, window_, nothing, 1, 1);
        XColor black{};
        Cursor cursor = XCreatePixmapCursor(display_, empty, empty, &black, &black, 0, 0);
        XDefineCursor(display_, window_, cursor);
        XFreeCursor(display_, cursor);  // the window keeps it until it closes
        XFreePixmap(display_, empty);
    }

    void setIcon(const Sprite& icon) override {
        // The width, the height, then the pixels as 0xAARRGGBB. X wants an array of longs, also where a long is 64 bits.
        std::vector<unsigned long> data = {static_cast<unsigned long>(icon.w), static_cast<unsigned long>(icon.h)};
        data.insert(data.end(), icon.pixels.begin(), icon.pixels.end());
        XChangeProperty(display_, window_, XInternAtom(display_, "_NET_WM_ICON", False), XA_CARDINAL, 32,
                        PropModeReplace, reinterpret_cast<const unsigned char*>(data.data()),
                        static_cast<int>(data.size()));
        XFlush(display_);
    }

    void toggleFullscreen() override {
        // _NET_WM_STATE_TOGGLE = 2, sent to the root window so the window manager applies it.
        XEvent ev{};
        ev.xclient.type = ClientMessage;
        ev.xclient.window = window_;
        ev.xclient.message_type = wmState_;
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = 2;
        ev.xclient.data.l[1] = static_cast<long>(wmFullscreen_);
        XSendEvent(display_, RootWindow(display_, DefaultScreen(display_)), False,
                   SubstructureNotifyMask | SubstructureRedirectMask, &ev);
        XFlush(display_);
    }

    void present(const Canvas& canvas) override {
        // The engine resizes the canvas to the window before drawing, so the sizes match
        // except for one frame right after a resize. Skip that frame instead of drawing garbage.
        if (canvas.width() != winW_ || canvas.height() != winH_) return;
        if (buffer_.size() != static_cast<size_t>(winW_) * winH_) allocateBuffer();

        const std::vector<Color>& src = canvas.pixels();
        for (size_t i = 0; i < src.size(); ++i) buffer_[i] = src[i] & 0x00FFFFFFu;  // X wants 0x00RRGGBB
        XPutImage(display_, window_, gc_, image_, 0, 0, 0, 0, static_cast<unsigned>(winW_), static_cast<unsigned>(winH_));
        XFlush(display_);
    }

private:
    void allocateBuffer() {
        if (image_) {
            image_->data = nullptr;
            XDestroyImage(image_);
            image_ = nullptr;
        }
        buffer_.assign(static_cast<size_t>(winW_) * winH_, 0);
        image_ = XCreateImage(display_, visual_, static_cast<unsigned>(depth_), ZPixmap, 0,
                              reinterpret_cast<char*>(buffer_.data()), static_cast<unsigned>(winW_),
                              static_cast<unsigned>(winH_), 32, winW_ * 4);
    }

    int winW_;
    int winH_;
    Display* display_ = nullptr;
    Window window_ = 0;
    GC gc_ = nullptr;
    Visual* visual_ = nullptr;
    int depth_ = 24;
    XImage* image_ = nullptr;
    Atom wmDelete_ = 0;
    Atom wmState_ = 0;
    Atom wmFullscreen_ = 0;
    bool closed_ = false;
    Gamepad gamepad_;
    std::vector<uint32_t> buffer_;
};

}  // namespace

std::unique_ptr<Platform> createX11Platform(int windowW, int windowH, bool fullscreen, const std::string& title) {
    auto platform = std::make_unique<X11Platform>(windowW, windowH, fullscreen, title);
    if (!platform->valid()) return nullptr;
    return platform;
}

}  // namespace pv
