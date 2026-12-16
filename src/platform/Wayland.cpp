#include "platform/Platform.h"

#ifdef PV_HAVE_WAYLAND

#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include <linux/input-event-codes.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

#include "core/GameInfo.h"
#include "platform/Gamepad.h"
#include "platform/KeyPlace.h"
#include "xdg-shell-client-protocol.h"

namespace pv {

namespace {

// Maps an xkb keysym to the engine's key name. `code` is the kernel's code of the same key. Returns "" for keys we
// don't use.
std::string keyName(xkb_keysym_t sym, uint32_t code) {
    switch (sym) {
        case XKB_KEY_Up: return "up";
        case XKB_KEY_Down: return "down";
        case XKB_KEY_Left: return "left";
        case XKB_KEY_Right: return "right";
        case XKB_KEY_space: return "space";
        case XKB_KEY_Tab: return "tab";
        case XKB_KEY_Escape: return "esc";
        case XKB_KEY_Return: return "enter";
        case XKB_KEY_F5: return "f5";
        case XKB_KEY_F6: return "f6";
        case XKB_KEY_F11: return "f11";
        default: break;
    }
    if (sym >= 'A' && sym <= 'Z') sym += 'a' - 'A';
    if ((sym >= 'a' && sym <= 'z') || (sym >= '0' && sym <= '9')) {
        return std::string(1, static_cast<char>(sym));
    }
    if (sym >= 0x80) return keyAtPlace(code);  // not a Latin letter
    return "";
}

// The pointer. A Wayland window has to supply its own, so this is a small arrow: "#" is black, "." is white.
constexpr int kCursorW = 12;
constexpr int kCursorH = 17;
const char* const kCursor[kCursorH] = {
    "#           ", "##          ", "#.#         ", "#..#        ", "#...#       ", "#....#      ",
    "#.....#     ", "#......#    ", "#.......#   ", "#........#  ", "#.........# ", "#......#####",
    "#...#..#    ", "#..# #..#   ", "#.#  #..#   ", "##    #..#  ", "       ##   ",
};

class WaylandPlatform : public Platform {
public:
    WaylandPlatform(int windowW, int windowH, bool fullscreen, const std::string& title)
        : winW_(windowW), winH_(windowH), pendingW_(windowW), pendingH_(windowH) {
        display_ = wl_display_connect(nullptr);
        if (!display_) return;

        registry_ = wl_display_get_registry(display_);
        wl_registry_add_listener(registry_, &kRegistryListener, this);
        wl_display_roundtrip(display_);  // collect the globals
        wl_display_roundtrip(display_);  // and the seat's keyboard
        if (!compositor_ || !shm_ || !wmBase_) return;

        xkbContext_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

        surface_ = wl_compositor_create_surface(compositor_);
        xdgSurface_ = xdg_wm_base_get_xdg_surface(wmBase_, surface_);
        xdg_surface_add_listener(xdgSurface_, &kXdgSurfaceListener, this);
        toplevel_ = xdg_surface_get_toplevel(xdgSurface_);
        xdg_toplevel_add_listener(toplevel_, &kToplevelListener, this);
        xdg_toplevel_set_title(toplevel_, title.c_str());
        // The desktop shows the icon from the .desktop file with this name.
        xdg_toplevel_set_app_id(toplevel_, gameInfo().appId.c_str());
        if (fullscreen) {
            xdg_toplevel_set_fullscreen(toplevel_, nullptr);
            fullscreen_ = true;
        }
        wl_surface_commit(surface_);
        // The compositor answers with the window size. The configure handler acknowledges it.
        wl_display_roundtrip(display_);

        winW_ = pendingW_;
        winH_ = pendingH_;
        allocateBuffers();
        valid_ = true;
    }

    ~WaylandPlatform() override {
        releaseBuffers();
        if (toplevel_) xdg_toplevel_destroy(toplevel_);
        if (xdgSurface_) xdg_surface_destroy(xdgSurface_);
        if (surface_) wl_surface_destroy(surface_);
        if (keyboard_) wl_keyboard_destroy(keyboard_);
        if (pointer_) wl_pointer_destroy(pointer_);
        if (cursorSurface_) wl_surface_destroy(cursorSurface_);
        if (cursorBuffer_) wl_buffer_destroy(cursorBuffer_);
        if (seat_) wl_seat_destroy(seat_);
        if (wmBase_) xdg_wm_base_destroy(wmBase_);
        if (shm_) wl_shm_destroy(shm_);
        if (compositor_) wl_compositor_destroy(compositor_);
        if (registry_) wl_registry_destroy(registry_);
        if (xkbState_) xkb_state_unref(xkbState_);
        if (keymap_) xkb_keymap_unref(keymap_);
        if (xkbContext_) xkb_context_unref(xkbContext_);
        if (display_) wl_display_disconnect(display_);
    }

    bool valid() const { return valid_; }

    bool poll(Input& input) override {
        input_ = &input;
        if (input.mouse.wanted) listenToPointer();
        pumpEvents();
        gamepad_.poll(input);
        // A new window size takes effect before the next frame is drawn.
        if (pendingW_ != winW_ || pendingH_ != winH_) {
            winW_ = pendingW_;
            winH_ = pendingH_;
            allocateBuffers();
        }
        input_ = nullptr;
        return !closed_;
    }

    void windowSize(int& w, int& h) const override {
        w = winW_;
        h = winH_;
    }

    void hidePointer() override { pointerHidden_ = true; }

    void toggleFullscreen() override {
        if (!toplevel_) return;
        if (fullscreen_) {
            xdg_toplevel_unset_fullscreen(toplevel_);
        } else {
            xdg_toplevel_set_fullscreen(toplevel_, nullptr);
        }
        fullscreen_ = !fullscreen_;
        wl_surface_commit(surface_);
    }

    void present(const Canvas& canvas) override {
        // The engine sizes its canvas to windowSize(), so the two always match here.
        if (canvas.width() != winW_ || canvas.height() != winH_) return;
        Frame* frame = freeFrame();
        if (!frame) return;  // the compositor still holds them all, so this picture is skipped
        const std::vector<Color>& src = canvas.pixels();
        std::copy(src.begin(), src.end(), frame->data);
        frame->busy = true;
        wl_surface_attach(surface_, frame->buffer, 0, 0);
        wl_surface_damage_buffer(surface_, 0, 0, winW_, winH_);
        wl_surface_commit(surface_);
        wl_display_flush(display_);
    }

private:
    // Reads and dispatches whatever the compositor has sent, without waiting.
    void pumpEvents() {
        while (wl_display_prepare_read(display_) != 0) {
            wl_display_dispatch_pending(display_);
        }
        wl_display_flush(display_);
        pollfd fd{wl_display_get_fd(display_), POLLIN, 0};
        if (::poll(&fd, 1, 0) > 0) {
            wl_display_read_events(display_);
        } else {
            wl_display_cancel_read(display_);
        }
        wl_display_dispatch_pending(display_);
    }

    // Starts listening to the mouse, if there is one. Nothing happens if it is listening already.
    void listenToPointer() {
        if (pointer_ || !hasPointer_ || !seat_) return;
        if (!pointerHidden_) makeCursor();
        static const wl_pointer_listener kListener = [] {
            wl_pointer_listener l{};  // events from newer protocol versions than the seat's are never sent
            l.enter = onPointerEnter;
            l.leave = onPointerLeave;
            l.motion = onPointerMotion;
            l.button = onPointerButton;
            l.axis = onPointerAxis;
            l.frame = onPointerFrame;
            l.axis_source = [](void*, wl_pointer*, uint32_t) {};
            l.axis_stop = [](void*, wl_pointer*, uint32_t, uint32_t) {};
            l.axis_discrete = onPointerAxisDiscrete;
            return l;
        }();
        pointer_ = wl_seat_get_pointer(seat_);
        wl_pointer_add_listener(pointer_, &kListener, this);
    }

    void makeCursor() {
        if (cursorSurface_) return;
        constexpr size_t bytes = kCursorW * kCursorH * 4;
        const int fd = memfd_create("catengine-cursor", MFD_CLOEXEC);
        if (fd < 0) return;
        void* mem = ftruncate(fd, bytes) == 0 ? mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)
                                              : MAP_FAILED;
        if (mem != MAP_FAILED) {
            auto* pixels = static_cast<uint32_t*>(mem);
            for (int y = 0; y < kCursorH; ++y) {
                for (int x = 0; x < kCursorW; ++x) {
                    const char c = kCursor[y][x];
                    pixels[y * kCursorW + x] = c == '#' ? 0xFF000000u : c == '.' ? 0xFFFFFFFFu : 0u;
                }
            }
            munmap(mem, bytes);
            wl_shm_pool* pool = wl_shm_create_pool(shm_, fd, static_cast<int32_t>(bytes));
            cursorBuffer_ = wl_shm_pool_create_buffer(pool, 0, kCursorW, kCursorH, kCursorW * 4, WL_SHM_FORMAT_ARGB8888);
            wl_shm_pool_destroy(pool);
            cursorSurface_ = wl_compositor_create_surface(compositor_);
            wl_surface_attach(cursorSurface_, cursorBuffer_, 0, 0);
            wl_surface_damage(cursorSurface_, 0, 0, kCursorW, kCursorH);
            wl_surface_commit(cursorSurface_);
        }
        close(fd);
    }

    void movePointer(wl_fixed_t x, wl_fixed_t y) {
        if (!input_) return;
        input_->mouse.x = wl_fixed_to_int(x);
        input_->mouse.y = wl_fixed_to_int(y);
    }

    // One picture in shared memory. From the commit until the compositor releases it, the compositor may be reading it,
    // so it must not be drawn into or sent again. gamescope ignores a buffer that it still holds, so a window with a
    // single buffer would stay on its first picture there.
    struct Frame {
        wl_buffer* buffer = nullptr;
        uint32_t* data = nullptr;
        bool busy = false;
    };

    // The next frame in turn that the compositor is done with, or nullptr.
    Frame* freeFrame() {
        for (int i = 0; i < kFrames; ++i) {
            Frame& frame = frames_[(nextFrame_ + i) % kFrames];
            if (!frame.buffer || frame.busy) continue;
            nextFrame_ = (nextFrame_ + i + 1) % kFrames;
            return &frame;
        }
        return nullptr;
    }

    // All frames share one block of memory, one after the other.
    void allocateBuffers() {
        releaseBuffers();
        const size_t pixels = static_cast<size_t>(winW_) * winH_;
        const size_t bytes = pixels * 4 * kFrames;
        const int fd = memfd_create("catengine-frame", MFD_CLOEXEC);
        if (fd < 0) return;
        void* mem = ftruncate(fd, static_cast<off_t>(bytes)) == 0
                        ? mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)
                        : MAP_FAILED;
        if (mem != MAP_FAILED) {
            shmData_ = static_cast<uint32_t*>(mem);
            shmSize_ = bytes;
            wl_shm_pool* pool = wl_shm_create_pool(shm_, fd, static_cast<int32_t>(bytes));
            for (int i = 0; i < kFrames; ++i) {
                Frame& frame = frames_[i];
                frame.data = shmData_ + pixels * i;
                frame.buffer = wl_shm_pool_create_buffer(pool, static_cast<int32_t>(pixels * 4 * i), winW_, winH_,
                                                         winW_ * 4, WL_SHM_FORMAT_XRGB8888);
                wl_buffer_add_listener(frame.buffer, &kBufferListener, &frame);
            }
            wl_shm_pool_destroy(pool);
        }
        close(fd);
    }

    void releaseBuffers() {
        for (Frame& frame : frames_) {
            if (frame.buffer) wl_buffer_destroy(frame.buffer);
            frame = Frame{};
        }
        nextFrame_ = 0;
        if (shmData_) munmap(shmData_, shmSize_);
        shmData_ = nullptr;
        shmSize_ = 0;
    }

    // ---- listeners (called by the compositor through wl_display_dispatch)

    static void onGlobal(void* data, wl_registry* registry, uint32_t name, const char* iface, uint32_t version) {
        auto* p = static_cast<WaylandPlatform*>(data);
        if (std::strcmp(iface, wl_compositor_interface.name) == 0) {
            p->compositor_ = static_cast<wl_compositor*>(
                wl_registry_bind(registry, name, &wl_compositor_interface, std::min(version, 4u)));
        } else if (std::strcmp(iface, wl_shm_interface.name) == 0) {
            p->shm_ = static_cast<wl_shm*>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
        } else if (std::strcmp(iface, xdg_wm_base_interface.name) == 0) {
            p->wmBase_ = static_cast<xdg_wm_base*>(wl_registry_bind(registry, name, &xdg_wm_base_interface, 1));
            xdg_wm_base_add_listener(p->wmBase_, &kWmBaseListener, p);
        } else if (std::strcmp(iface, wl_seat_interface.name) == 0) {
            p->seat_ = static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface, std::min(version, 5u)));
            wl_seat_add_listener(p->seat_, &kSeatListener, p);
        }
    }
    static void onGlobalRemove(void*, wl_registry*, uint32_t) {}

    static void onBufferRelease(void* data, wl_buffer*) { static_cast<Frame*>(data)->busy = false; }

    static void onPing(void*, xdg_wm_base* base, uint32_t serial) { xdg_wm_base_pong(base, serial); }

    static void onSurfaceConfigure(void* data, xdg_surface* surface, uint32_t serial) {
        xdg_surface_ack_configure(surface, serial);
        (void)data;
    }

    static void onToplevelConfigure(void* data, xdg_toplevel*, int32_t width, int32_t height, wl_array*) {
        auto* p = static_cast<WaylandPlatform*>(data);
        // 0 means the compositor leaves the size to us.
        if (width > 0 && height > 0) {
            p->pendingW_ = width;
            p->pendingH_ = height;
        }
    }
    static void onToplevelClose(void* data, xdg_toplevel*) { static_cast<WaylandPlatform*>(data)->closed_ = true; }
    static void onToplevelBounds(void*, xdg_toplevel*, int32_t, int32_t) {}
    static void onToplevelCapabilities(void*, xdg_toplevel*, wl_array*) {}

    static void onSeatCapabilities(void* data, wl_seat* seat, uint32_t caps) {
        auto* p = static_cast<WaylandPlatform*>(data);
        if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !p->keyboard_) {
            p->keyboard_ = wl_seat_get_keyboard(seat);
            wl_keyboard_add_listener(p->keyboard_, &kKeyboardListener, p);
        }
        p->hasPointer_ = (caps & WL_SEAT_CAPABILITY_POINTER) != 0;
        if (!p->hasPointer_ && p->pointer_) {
            wl_pointer_destroy(p->pointer_);  // unplugged
            p->pointer_ = nullptr;
            if (p->input_) {
                p->input_->mouse.inside = false;
                p->input_->mouse.down.clear();
            }
        }
    }
    static void onSeatName(void*, wl_seat*, const char*) {}

    static void onPointerEnter(void* data, wl_pointer* pointer, uint32_t serial, wl_surface*, wl_fixed_t x,
                               wl_fixed_t y) {
        auto* p = static_cast<WaylandPlatform*>(data);
        // Setting no surface hides the pointer.
        if (p->cursorSurface_ || p->pointerHidden_) wl_pointer_set_cursor(pointer, serial, p->cursorSurface_, 0, 0);
        p->movePointer(x, y);
        if (p->input_) p->input_->mouse.inside = true;
    }
    static void onPointerLeave(void* data, wl_pointer*, uint32_t, wl_surface*) {
        auto* p = static_cast<WaylandPlatform*>(data);
        // While a button is held the window keeps the pointer, so a leave means the buttons are gone too.
        if (!p->input_) return;
        p->input_->mouse.inside = false;
        p->input_->mouse.down.clear();
    }
    static void onPointerMotion(void* data, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
        static_cast<WaylandPlatform*>(data)->movePointer(x, y);
    }
    static void onPointerButton(void* data, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
        auto* p = static_cast<WaylandPlatform*>(data);
        const char* name = button == BTN_LEFT     ? "left"
                           : button == BTN_MIDDLE ? "middle"
                           : button == BTN_RIGHT  ? "right"
                                                  : nullptr;
        if (!p->input_ || !name) return;
        if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
            p->input_->mouse.press(name);
        } else {
            p->input_->mouse.release(name);
        }
    }
    // A wheel sends whole notches (axis_discrete) and a distance (axis) together; a touchpad only sends the
    // distance. The frame event ends the group, and then the notches win.
    static void onPointerAxis(void* data, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t value) {
        if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
            static_cast<WaylandPlatform*>(data)->axisDistance_ += wl_fixed_to_double(value);
        }
    }
    static void onPointerAxisDiscrete(void* data, wl_pointer*, uint32_t axis, int32_t notches) {
        if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) static_cast<WaylandPlatform*>(data)->axisNotches_ += notches;
    }
    static void onPointerFrame(void* data, wl_pointer*) {
        auto* p = static_cast<WaylandPlatform*>(data);
        constexpr double kDistancePerNotch = 15.0;
        const double down = p->axisNotches_ != 0 ? p->axisNotches_ : p->axisDistance_ / kDistancePerNotch;
        if (p->input_) p->input_->mouse.wheel -= down;
        p->axisNotches_ = 0;
        p->axisDistance_ = 0;
    }

    static void onKeymap(void* data, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
        auto* p = static_cast<WaylandPlatform*>(data);
        if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || !p->xkbContext_) {
            close(fd);
            return;
        }
        void* mem = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mem != MAP_FAILED) {
            if (p->keymap_) xkb_keymap_unref(p->keymap_);
            if (p->xkbState_) xkb_state_unref(p->xkbState_);
            p->keymap_ = xkb_keymap_new_from_string(p->xkbContext_, static_cast<const char*>(mem),
                                                    XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            p->xkbState_ = p->keymap_ ? xkb_state_new(p->keymap_) : nullptr;
            munmap(mem, size);
        }
        close(fd);
    }
    static void onEnter(void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {}
    static void onLeave(void* data, wl_keyboard*, uint32_t, wl_surface*) {
        // Keys held when the window loses focus never send a release, so forget them.
        auto* p = static_cast<WaylandPlatform*>(data);
        if (p->input_) p->input_->down.clear();
    }
    static void onKey(void* data, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
        auto* p = static_cast<WaylandPlatform*>(data);
        if (!p->xkbState_ || !p->input_) return;
        // Wayland key codes are offset by 8 from xkb key codes.
        std::string name = keyName(xkb_state_key_get_one_sym(p->xkbState_, key + 8), key);
        if (name.empty()) return;
        if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
            if (p->input_->down.insert(name).second) p->input_->pressed.insert(name);
        } else {
            p->input_->down.erase(name);
        }
    }
    static void onModifiers(void* data, wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched,
                            uint32_t locked, uint32_t group) {
        auto* p = static_cast<WaylandPlatform*>(data);
        if (p->xkbState_) xkb_state_update_mask(p->xkbState_, depressed, latched, locked, 0, 0, group);
    }
    static void onRepeatInfo(void*, wl_keyboard*, int32_t, int32_t) {}

    static inline const wl_registry_listener kRegistryListener{onGlobal, onGlobalRemove};
    static inline const wl_buffer_listener kBufferListener{onBufferRelease};
    static inline const xdg_wm_base_listener kWmBaseListener{onPing};
    static inline const xdg_surface_listener kXdgSurfaceListener{onSurfaceConfigure};
    static inline const xdg_toplevel_listener kToplevelListener{onToplevelConfigure, onToplevelClose,
                                                                onToplevelBounds, onToplevelCapabilities};
    static inline const wl_seat_listener kSeatListener{onSeatCapabilities, onSeatName};
    static inline const wl_keyboard_listener kKeyboardListener{onKeymap, onEnter, onLeave, onKey,
                                                               onModifiers, onRepeatInfo};

    wl_display* display_ = nullptr;
    wl_registry* registry_ = nullptr;
    wl_compositor* compositor_ = nullptr;
    wl_shm* shm_ = nullptr;
    xdg_wm_base* wmBase_ = nullptr;
    wl_seat* seat_ = nullptr;
    wl_keyboard* keyboard_ = nullptr;
    wl_pointer* pointer_ = nullptr;
    wl_surface* cursorSurface_ = nullptr;
    wl_buffer* cursorBuffer_ = nullptr;
    bool hasPointer_ = false;
    bool pointerHidden_ = false;
    int axisNotches_ = 0;
    double axisDistance_ = 0;
    wl_surface* surface_ = nullptr;
    xdg_surface* xdgSurface_ = nullptr;
    xdg_toplevel* toplevel_ = nullptr;
    xkb_context* xkbContext_ = nullptr;
    xkb_keymap* keymap_ = nullptr;
    xkb_state* xkbState_ = nullptr;

    int winW_;
    int winH_;
    int pendingW_;
    int pendingH_;
    bool fullscreen_ = false;
    bool closed_ = false;
    bool valid_ = false;

    // Three: one on screen, one waiting to be shown and one to draw into.
    static constexpr int kFrames = 3;
    Frame frames_[kFrames];
    int nextFrame_ = 0;
    uint32_t* shmData_ = nullptr;
    size_t shmSize_ = 0;

    Input* input_ = nullptr;
    Gamepad gamepad_;
};

}  // namespace

std::unique_ptr<Platform> createWaylandPlatform(int windowW, int windowH, bool fullscreen, const std::string& title) {
    auto platform = std::make_unique<WaylandPlatform>(windowW, windowH, fullscreen, title);
    if (!platform->valid()) return nullptr;
    return platform;
}

}  // namespace pv

#else

namespace pv {

// Built without Wayland support: there is no Wayland window.
std::unique_ptr<Platform> createWaylandPlatform(int, int, bool, const std::string&) {
    return nullptr;
}

}  // namespace pv

#endif
