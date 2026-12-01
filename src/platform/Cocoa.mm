// The macOS window: one Cocoa window whose view shows the engine's canvas, and the keyboard.
// Sound is in audio/AudioOutput.cpp (Core Audio). Built only on macOS, by engine/CMakeLists.txt.
#include "platform/Gamepad.h"
#include "platform/Platform.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

#include <string>
#include <vector>

namespace pv {
namespace {

// A key that went down or up, in the order it arrived. poll() moves these into the game's Input.
struct KeyEvent {
    std::string key;
    bool down;
};

// Shared by the window's view and delegate, and read by the platform in poll().
struct WindowState {
    std::vector<KeyEvent> keys;
    bool closed = false;
    bool focusLost = false;
};

// Maps a macOS key event to the engine's key name. Returns "" for keys the game doesn't use.
// The codes are the Carbon virtual key codes, which macOS still uses for keyCode.
std::string keyName(NSEvent* ev) {
    switch ([ev keyCode]) {
        case 126: return "up";
        case 125: return "down";
        case 123: return "left";
        case 124: return "right";
        case 49: return "space";
        case 48: return "tab";
        case 53: return "esc";
        case 36:  // Return
        case 76:  // Enter on the keypad
            return "enter";
        case 96: return "f5";
        case 97: return "f6";
        case 103: return "f11";
        default: break;
    }
    NSString* chars = [ev charactersIgnoringModifiers];
    if ([chars length] == 1) {
        unichar c = [chars characterAtIndex:0];
        if (c >= 'A' && c <= 'Z') c = static_cast<unichar>(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return std::string(1, static_cast<char>(c));
    }
    return "";
}

}  // namespace
}  // namespace pv

// The view that shows the canvas. It also receives the keyboard, since it is the window's first responder.
@interface PVView : NSView
- (instancetype)initWithFrame:(NSRect)frame state:(pv::WindowState*)state;
@end

@implementation PVView {
    pv::WindowState* state_;
}

- (instancetype)initWithFrame:(NSRect)frame state:(pv::WindowState*)state {
    self = [super initWithFrame:frame];
    if (self) {
        state_ = state;
        [self setWantsLayer:YES];
    }
    return self;
}

- (BOOL)acceptsFirstResponder {
    return YES;
}

- (void)keyDown:(NSEvent*)event {
    std::string key = pv::keyName(event);
    if (!key.empty()) state_->keys.push_back({key, true});
}

- (void)keyUp:(NSEvent*)event {
    std::string key = pv::keyName(event);
    if (!key.empty()) state_->keys.push_back({key, false});
}

@end

// Tells the platform when the window is closed or loses focus.
@interface PVWindowDelegate : NSObject <NSWindowDelegate>
- (instancetype)initWithState:(pv::WindowState*)state;
@end

@implementation PVWindowDelegate {
    pv::WindowState* state_;
}

- (instancetype)initWithState:(pv::WindowState*)state {
    self = [super init];
    if (self) state_ = state;
    return self;
}

- (BOOL)windowShouldClose:(NSWindow*)sender {
    // Don't close the window here: the game closes it when poll() reports the close.
    state_->closed = true;
    return NO;
}

- (void)windowDidResignKey:(NSNotification*)notification {
    state_->focusLost = true;
}

@end

namespace pv {
namespace {

class CocoaPlatform : public Platform {
public:
    CocoaPlatform(int windowW, int windowH, bool fullscreen, const std::string& title) {
        @autoreleasepool {
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
            const NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                            NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
            window_ = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, windowW, windowH)
                                                  styleMask:style
                                                    backing:NSBackingStoreBuffered
                                                      defer:NO];
            if (!window_) return;
            [window_ setTitle:[NSString stringWithUTF8String:title.c_str()]];
            delegate_ = [[PVWindowDelegate alloc] initWithState:&state_];
            [window_ setDelegate:delegate_];
            view_ = [[PVView alloc] initWithFrame:[[window_ contentView] bounds] state:&state_];
            [window_ setContentView:view_];
            [window_ makeFirstResponder:view_];
            [window_ center];
            [NSApp finishLaunching];
            [window_ makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
            if (fullscreen) toggleFullscreen();
        }
    }

    ~CocoaPlatform() override {
        if (window_) {
            [window_ setDelegate:nil];
            [window_ close];
        }
    }

    bool valid() const { return window_ != nil; }

    bool poll(Input& input) override {
        @autoreleasepool {
            // Run the event loop until there is nothing left, which hands key presses to the view.
            NSEvent* event;
            while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                              untilDate:nil
                                                 inMode:NSDefaultRunLoopMode
                                                dequeue:YES])) {
                [NSApp sendEvent:event];
            }
        }
        if (state_.focusLost) {
            // No key-up arrives for keys still held when the window loses focus, so forget them.
            input.down.clear();
            state_.focusLost = false;
        }
        for (const KeyEvent& key : state_.keys) {
            if (key.down) {
                if (input.down.insert(key.key).second) input.pressed.insert(key.key);
            } else {
                input.down.erase(key.key);
            }
        }
        state_.keys.clear();
        gamepad_.poll(input);
        return !state_.closed;
    }

    void windowSize(int& w, int& h) const override {
        // The size in pixels, so the canvas is sharp on Retina screens.
        const NSRect bounds = [view_ bounds];
        const CGFloat scale = [window_ backingScaleFactor];
        w = static_cast<int>(bounds.size.width * scale);
        h = static_cast<int>(bounds.size.height * scale);
        if (w < 1) w = 1;
        if (h < 1) h = 1;
    }

    void toggleFullscreen() override {
        [window_ toggleFullScreen:nil];
    }

    void present(const Canvas& canvas) override {
        // The engine resizes the canvas to the window before drawing, so the sizes match except for
        // one frame right after a resize. Skip that frame instead of drawing garbage.
        int w = 0;
        int h = 0;
        windowSize(w, h);
        if (canvas.width() != w || canvas.height() != h) return;

        // Colors are 0xAARRGGBB. On a little-endian Mac the byte order below reads them back as
        // XRGB, which is what the image asks for.
        const std::vector<Color>& src = canvas.pixels();
        NSData* data = [NSData dataWithBytes:src.data() length:src.size() * sizeof(Color)];
        CGDataProviderRef provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGImageRef image = CGImageCreate(static_cast<size_t>(w), static_cast<size_t>(h), 8, 32,
                                         static_cast<size_t>(w) * 4, space,
                                         kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst, provider,
                                         nullptr, false, kCGRenderingIntentDefault);
        CGColorSpaceRelease(space);
        CGDataProviderRelease(provider);
        if (!image) return;
        CALayer* layer = [view_ layer];
        layer.contentsScale = [window_ backingScaleFactor];
        layer.magnificationFilter = kCAFilterNearest;  // pixel art stays crisp
        layer.contents = (__bridge id)image;
        CGImageRelease(image);
    }

private:
    WindowState state_;
    NSWindow* window_ = nil;
    PVView* view_ = nil;
    PVWindowDelegate* delegate_ = nil;
    Gamepad gamepad_;
};

}  // namespace

std::unique_ptr<Platform> createCocoaPlatform(int windowW, int windowH, bool fullscreen, const std::string& title) {
    auto platform = std::make_unique<CocoaPlatform>(windowW, windowH, fullscreen, title);
    if (!platform->valid()) return nullptr;
    return platform;
}

}  // namespace pv
