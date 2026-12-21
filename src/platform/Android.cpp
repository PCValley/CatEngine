#include "platform/Platform.h"

#ifdef __ANDROID__

// Android: the screen, controllers and keyboards, through the NDK's native activity. Fingers work an
// on-screen gamepad (Touch.cpp). main_android.cpp starts the engine and hands over the app with setAndroidApp.

#include "platform/Android.h"
#include "platform/Touch.h"

#include <android/input.h>
#include <android/keycodes.h>
#include <android/looper.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <jni.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <set>

namespace pv {

namespace {

android_app* theApp = nullptr;
std::atomic<bool> inBackground{true};

// Stick and D-pad axes run from -1 to 1. Smaller movements count as centred.
constexpr float kDeadzone = 0.37f;
constexpr int kSonyVendor = 0x054c;

// Gamepad buttons, by their place on the pad.
const char* padButton(int32_t code) {
    switch (code) {
        case AKEYCODE_BUTTON_A: return "a";
        case AKEYCODE_BUTTON_B: return "b";
        case AKEYCODE_BUTTON_X: return "x";
        case AKEYCODE_BUTTON_Y: return "y";
        case AKEYCODE_BUTTON_L1: return "lb";
        case AKEYCODE_BUTTON_R1: return "rb";
        case AKEYCODE_BUTTON_START: return "start";
        case AKEYCODE_BUTTON_SELECT: return "select";
        default: return nullptr;
    }
}

// The four directions. Keyboards send these for the arrow keys, and some gamepads for the D-pad.
const char* direction(int32_t code) {
    switch (code) {
        case AKEYCODE_DPAD_UP: return "up";
        case AKEYCODE_DPAD_DOWN: return "down";
        case AKEYCODE_DPAD_LEFT: return "left";
        case AKEYCODE_DPAD_RIGHT: return "right";
        default: return nullptr;
    }
}

// Keyboard keys, by the names in Platform.h. Empty for a key the game doesn't use.
std::string keyName(int32_t code) {
    if (code >= AKEYCODE_A && code <= AKEYCODE_Z) return std::string(1, static_cast<char>('a' + code - AKEYCODE_A));
    if (code >= AKEYCODE_0 && code <= AKEYCODE_9) return std::string(1, static_cast<char>('0' + code - AKEYCODE_0));
    if (const char* d = direction(code)) return d;
    switch (code) {
        case AKEYCODE_SPACE: return "space";
        case AKEYCODE_TAB: return "tab";
        case AKEYCODE_ENTER:
        case AKEYCODE_NUMPAD_ENTER: return "enter";
        case AKEYCODE_ESCAPE:
        case AKEYCODE_BACK: return "esc";  // the phone's own Back button or gesture
        case AKEYCODE_F5: return "f5";
        case AKEYCODE_F6: return "f6";
        default: return "";
    }
}

// The maker of an input device, from android.view.InputDevice, or 0.
int vendorOf(int32_t deviceId) {
    JNIEnv* env = nullptr;
    JavaVM* vm = theApp->activity->vm;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return 0;
    int vendor = 0;
    if (jclass cls = env->FindClass("android/view/InputDevice")) {
        jmethodID get = env->GetStaticMethodID(cls, "getDevice", "(I)Landroid/view/InputDevice;");
        jmethodID vendorId = env->GetMethodID(cls, "getVendorId", "()I");
        if (get && vendorId) {
            if (jobject device = env->CallStaticObjectMethod(cls, get, deviceId)) {
                vendor = env->CallIntMethod(device, vendorId);
                env->DeleteLocalRef(device);
            }
        }
        env->DeleteLocalRef(cls);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    return vendor;  // main_android.cpp detaches the thread when the game ends
}

// The edges that the camera covers, in the screen's pixels. GameActivity.java keeps them up to date.
SafeEdges safeEdges() {
    SafeEdges safe;
    JNIEnv* env = nullptr;
    if (theApp->activity->vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return safe;
    jobject activity = theApp->activity->clazz;  // the activity itself, in spite of its name
    jclass cls = env->GetObjectClass(activity);
    auto read = [&](const char* name) {
        jfieldID field = env->GetFieldID(cls, name, "I");
        if (field) return static_cast<int>(env->GetIntField(activity, field));
        env->ExceptionClear();
        return 0;
    };
    safe.left = read("safeLeft");
    safe.top = read("safeTop");
    safe.right = read("safeRight");
    safe.bottom = read("safeBottom");
    env->DeleteLocalRef(cls);
    return safe;
}

class AndroidPlatform : public Platform {
public:
    AndroidPlatform() {
        theApp->userData = this;
        theApp->onAppCmd = [](android_app* app, int32_t cmd) {
            static_cast<AndroidPlatform*>(app->userData)->command(cmd);
        };
        theApp->onInputEvent = [](android_app* app, AInputEvent* event) -> int32_t {
            return static_cast<AndroidPlatform*>(app->userData)->event(event) ? 1 : 0;
        };
        // The game needs the screen's size before it starts.
        while (!theApp->destroyRequested && !visible()) pump(-1);
    }

    ~AndroidPlatform() override {
        inBackground = true;
        theApp->onAppCmd = nullptr;
        theApp->onInputEvent = nullptr;
        theApp->userData = nullptr;
    }

    // While the app is in the background this waits, so the game stands still and uses no power.
    bool poll(Input& input) override {
        input_ = &input;
        input.padPressed = false;
        placeTouchControls();
        input.touch.active = showTouch_;
        touch_.refresh(input);
        updatePad();
        pump(0);
        if (!visible() && !theApp->destroyRequested) {
            inBackground = true;
            releaseAll();
            if (onLeave) onLeave();
            while (!theApp->destroyRequested && !visible()) pump(-1);
        }
        inBackground = false;
        input.touch.active = showTouch_;
        input.padStyle = padStyle_;
        input_ = nullptr;
        return !theApp->destroyRequested;
    }

    void present(const Canvas& canvas) override {
        ANativeWindow* window = theApp->window;
        if (!window) return;
        if (ANativeWindow_getFormat(window) != WINDOW_FORMAT_RGBX_8888) {
            ANativeWindow_setBuffersGeometry(window, 0, 0, WINDOW_FORMAT_RGBX_8888);
        }
        ANativeWindow_Buffer buffer{};
        if (ANativeWindow_lock(window, &buffer, nullptr) != 0) return;
        // The canvas can be a frame behind when the screen changes size, so stay inside both.
        const int k = std::max(1, (buffer.width + canvas.width() - 1) / canvas.width());
        auto* out = static_cast<uint32_t*>(buffer.bits);
        const uint32_t* in = canvas.pixels().data();
        row_.assign(static_cast<size_t>(buffer.width), 0xFF000000u);
        const int drawW = std::min(buffer.width, canvas.width() * k);
        int shown = -1;  // the canvas row that is in row_
        for (int y = 0; y < buffer.height; ++y) {
            const int from = y / k;
            if (from != shown) {
                shown = from;
                if (from < canvas.height()) {
                    const uint32_t* src = in + static_cast<size_t>(from) * canvas.width();
                    for (int x = 0, sx = 0; x < drawW; ++sx) {
                        // 0xAARRGGBB to the screen's R, G, B, X bytes.
                        const uint32_t p = src[sx];
                        const uint32_t v = 0xFF000000u | (p & 0x0000FF00u) | ((p >> 16) & 0xFFu) | ((p & 0xFFu) << 16);
                        for (int i = 0; i < k && x < drawW; ++i) row_[static_cast<size_t>(x++)] = v;
                    }
                } else {
                    std::fill(row_.begin(), row_.end(), 0xFF000000u);
                }
            }
            std::memcpy(out + static_cast<size_t>(y) * buffer.stride, row_.data(), row_.size() * 4);
        }
        ANativeWindow_unlockAndPost(window);
    }

    // Phones have more pixels than a processor can draw 60 times a second. The game draws at a half (or a quarter) of
    // the screen, and present makes each of its pixels 2x2 (or 4x4). The art is scaled by whole numbers anyway.
    void windowSize(int& w, int& h) const override {
        if (ANativeWindow* window = theApp->window) {
            const int fullW = ANativeWindow_getWidth(window);
            const int fullH = ANativeWindow_getHeight(window);
            const int shortSide = std::min(fullW, fullH);
            scale_ = shortSide >= 2160 ? 4 : shortSide >= 1080 ? 2 : 1;
            lastW_ = (fullW + scale_ - 1) / scale_;
            lastH_ = (fullH + scale_ - 1) / scale_;
        }
        w = lastW_;
        h = lastH_;
    }

    void drawControls(Canvas& canvas, const Art& art) override {
        if (showTouch_) touch_.draw(canvas, art, padStyle_);
    }

private:
    // The camera's side changes when the phone is turned around, so this looks again twice a second.
    void placeTouchControls() {
        if (safeCountdown_-- <= 0) {
            safeCountdown_ = 30;
            safe_ = safeEdges();
        }
        int w = 0, h = 0;
        windowSize(w, h);
        touch_.layout(w, h, {safe_.left / scale_, safe_.top / scale_, safe_.right / scale_, safe_.bottom / scale_});
    }

    bool visible() const { return resumed_ && theApp->window != nullptr; }

    // Handles what is waiting. A timeout of -1 waits for something to happen first.
    void pump(int timeout) {
        android_poll_source* source = nullptr;
        while (ALooper_pollOnce(timeout, nullptr, nullptr, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(theApp, source);
            if (theApp->destroyRequested) return;
            timeout = 0;
            source = nullptr;
        }
    }

    void command(int32_t cmd) {
        if (cmd == APP_CMD_RESUME) resumed_ = true;
        if (cmd == APP_CMD_PAUSE) resumed_ = false;
        // The releases of held keys go to whatever is in front of the game, not to the game.
        if (cmd == APP_CMD_PAUSE || cmd == APP_CMD_LOST_FOCUS) releaseAll();
    }

    bool event(AInputEvent* event) {
        if (!input_) return false;
        const int32_t source = AInputEvent_getSource(event);
        if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION &&
            (source & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN) {
            return touch(event);
        }
        if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY) return key(event, source);
        if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION &&
            (source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
            notePad(AInputEvent_getDeviceId(event));
            const float x = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_X, 0);
            const float y = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_Y, 0);
            const float hatX = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_HAT_X, 0);
            const float hatY = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_HAT_Y, 0);
            axes_.clear();
            if (x < -kDeadzone || hatX < -kDeadzone) axes_.insert("left");
            if (x > kDeadzone || hatX > kDeadzone) axes_.insert("right");
            if (y < -kDeadzone || hatY < -kDeadzone) axes_.insert("up");
            if (y > kDeadzone || hatY > kDeadzone) axes_.insert("down");
            if (!axes_.empty()) showTouch_ = false;
            updatePad();
            return true;
        }
        return false;
    }

    bool touch(AInputEvent* event) {
        const int32_t action = AMotionEvent_getAction(event);
        const int32_t kind = action & AMOTION_EVENT_ACTION_MASK;
        const auto changed = static_cast<size_t>((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                                                 AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        std::vector<Finger> fingers;
        if (kind != AMOTION_EVENT_ACTION_UP && kind != AMOTION_EVENT_ACTION_CANCEL) {
            for (size_t i = 0; i < AMotionEvent_getPointerCount(event); ++i) {
                if (kind == AMOTION_EVENT_ACTION_POINTER_UP && i == changed) continue;  // this finger was just lifted
                fingers.push_back({AMotionEvent_getPointerId(event, i),
                                   static_cast<int>(AMotionEvent_getX(event, i)) / scale_,
                                   static_cast<int>(AMotionEvent_getY(event, i)) / scale_});
            }
        }
        // Android took the touch back, such as for its own gesture. Nothing was tapped.
        if (kind == AMOTION_EVENT_ACTION_CANCEL) touch_.cancel(*input_);
        if (kind == AMOTION_EVENT_ACTION_DOWN) input_->tapped = true;
        showTouch_ = true;
        touch_.update(fingers, *input_);
        updatePad();
        return true;
    }

    bool key(AInputEvent* event, int32_t source) {
        const int32_t code = AKeyEvent_getKeyCode(event);
        const bool down = AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN;
        const bool fromPad = (source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD ||
                             (source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK;
        const char* button = padButton(code);
        if (!button && fromPad) button = direction(code);
        if (button) {
            notePad(AInputEvent_getDeviceId(event));
            showTouch_ = false;
            if (down) {
                buttons_.insert(button);
            } else {
                buttons_.erase(button);
            }
            updatePad();
            return true;
        }
        const std::string name = keyName(code);
        if (name.empty()) return false;  // such as the volume keys, which are Android's
        // The phone's Back button isn't a keyboard, so it doesn't turn the hints into keyboard keys.
        set(name, down, code == AKEYCODE_BACK);
        if (code != AKEYCODE_BACK) showTouch_ = false;
        return true;
    }

    // A button is held while the stick, a gamepad's button or a finger holds it.
    void updatePad() {
        std::set<std::string> now = buttons_;
        now.insert(axes_.begin(), axes_.end());
        now.insert(touch_.held().begin(), touch_.held().end());
        for (const std::string& name : padHeld_) {
            if (!now.count(name)) set("pad:" + name, false, true);
        }
        for (const std::string& name : now) set("pad:" + name, true, true);
        padHeld_ = std::move(now);
    }

    void set(const std::string& name, bool down, bool pad) {
        if (!down) {
            input_->down.erase(name);
        } else if (input_->down.insert(name).second) {  // a key that was already held is not pressed again
            input_->pressed.insert(name);
            if (pad) input_->padPressed = true;
        }
    }

    void releaseAll() {
        if (input_) {
            input_->down.clear();
            touch_.cancel(*input_);
        }
        buttons_.clear();
        axes_.clear();
        padHeld_.clear();
    }

    // Sony's controllers are drawn with PlayStation buttons, and all others with Xbox buttons.
    void notePad(int32_t deviceId) {
        if (deviceId == padDevice_) return;
        padDevice_ = deviceId;
        padStyle_ = vendorOf(deviceId) == kSonyVendor ? "playstation" : "xbox";
    }

    Input* input_ = nullptr;  // set while poll runs
    bool resumed_ = theApp->activityState == APP_CMD_RESUME;
    mutable int lastW_ = 960;
    mutable int lastH_ = 540;
    mutable int scale_ = 1;           // screen pixels for each of the game's
    std::set<std::string> buttons_;   // held on a gamepad, and the D-pad when it sends keys
    std::set<std::string> axes_;      // directions held on the stick, or a D-pad that sends axes
    std::set<std::string> padHeld_;   // everything held at the last change, fingers included
    TouchScreen touch_;
    bool showTouch_ = true;           // the last input was a finger. The controls are hidden while a gamepad or keyboard is used, until the next touch
    SafeEdges safe_;
    int safeCountdown_ = 0;
    int32_t padDevice_ = -1;
    std::string padStyle_;
    std::vector<uint32_t> row_;
};

}  // namespace

void setAndroidApp(android_app* app) {
    theApp = app;
}

bool androidInBackground() {
    return inBackground;
}

std::unique_ptr<Platform> createAndroidPlatform() {
    if (!theApp) return nullptr;
    return std::make_unique<AndroidPlatform>();
}

}  // namespace pv

#else

namespace pv {

std::unique_ptr<Platform> createAndroidPlatform() {
    return nullptr;
}

}  // namespace pv

#endif
