// The macOS window: one Cocoa window whose view shows the engine's canvas, and the keyboard.
// Sound is in audio/AudioOutput.cpp (Core Audio). Built only on macOS, by engine/CMakeLists.txt.
#include "core/GameInfo.h"
#include "platform/Gamepad.h"
#include "platform/Platform.h"

#import <Cocoa/Cocoa.h>
#import <CoreServices/CoreServices.h>  // the reasons a quit request can have
#import <QuartzCore/QuartzCore.h>

#include <cmath>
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
    Mouse mouse;  // poll() hands this to the game's Input
    bool closed = false;
    bool focusLost = false;
};

// The letter or digit printed on a US keyboard at this key's place, or 0. Same codes as in keyName().
char keyAtPlace(unsigned short code) {
    switch (code) {
        case 0: return 'a';
        case 11: return 'b';
        case 8: return 'c';
        case 2: return 'd';
        case 14: return 'e';
        case 3: return 'f';
        case 5: return 'g';
        case 4: return 'h';
        case 34: return 'i';
        case 38: return 'j';
        case 40: return 'k';
        case 37: return 'l';
        case 46: return 'm';
        case 45: return 'n';
        case 31: return 'o';
        case 35: return 'p';
        case 12: return 'q';
        case 15: return 'r';
        case 1: return 's';
        case 17: return 't';
        case 32: return 'u';
        case 9: return 'v';
        case 13: return 'w';
        case 7: return 'x';
        case 16: return 'y';
        case 6: return 'z';
        case 29: return '0';
        case 18: return '1';
        case 19: return '2';
        case 20: return '3';
        case 21: return '4';
        case 23: return '5';
        case 22: return '6';
        case 26: return '7';
        case 28: return '8';
        case 25: return '9';
        default: return 0;
    }
}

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
        // A Cyrillic or Greek layout has no Latin letters, so there the key's place decides.
        if (c >= 0x80) {
            if (char place = keyAtPlace([ev keyCode])) return std::string(1, place);
        }
    }
    return "";
}

}  // namespace
}  // namespace pv

// The view that shows the canvas. It also receives the keyboard, since it is the window's first responder.
@interface PVView : NSView
- (instancetype)initWithFrame:(NSRect)frame state:(pv::WindowState*)state;
- (void)hidePointer;
@end

@implementation PVView {
    pv::WindowState* state_;
    NSCursor* blank_;  // set once the game draws its own pointer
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

- (void)hidePointer {
    // A pointer with nothing in it, shown over the view only.
    blank_ = [[NSCursor alloc] initWithImage:[[NSImage alloc] initWithSize:NSMakeSize(16, 16)] hotSpot:NSZeroPoint];
    [[self window] invalidateCursorRectsForView:self];
}

- (void)resetCursorRects {
    if (blank_) [self addCursorRect:[self bounds] cursor:blank_];
}

// Asks for a message when the pointer enters or leaves the view.
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea* area in [[self trackingAreas] copy]) [self removeTrackingArea:area];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
                                                       options:NSTrackingMouseEnteredAndExited |
                                                               NSTrackingActiveAlways | NSTrackingInVisibleRect
                                                         owner:self
                                                      userInfo:nil]];
}

// Cocoa counts in points from the bottom left. The game counts in pixels from the top left.
- (void)moveMouse:(NSEvent*)event {
    const NSPoint at = [self convertPoint:[event locationInWindow] fromView:nil];
    const CGFloat scale = [[self window] backingScaleFactor];
    state_->mouse.x = static_cast<int>(std::floor(at.x * scale));
    state_->mouse.y = static_cast<int>(std::floor(([self bounds].size.height - at.y) * scale));
}

- (void)mouseEntered:(NSEvent*)event {
    [self moveMouse:event];
    state_->mouse.inside = true;
}

- (void)mouseExited:(NSEvent*)event {
    [self moveMouse:event];
    state_->mouse.inside = false;
}

- (void)mouseMoved:(NSEvent*)event {
    [self moveMouse:event];
    // A window that opens under the pointer gets no "entered" message.
    state_->mouse.inside = NSPointInRect([self convertPoint:[event locationInWindow] fromView:nil], [self bounds]);
}
- (void)mouseDragged:(NSEvent*)event { [self moveMouse:event]; }
- (void)rightMouseDragged:(NSEvent*)event { [self moveMouse:event]; }
- (void)otherMouseDragged:(NSEvent*)event { [self moveMouse:event]; }

- (void)mouseDown:(NSEvent*)event {
    [self moveMouse:event];
    state_->mouse.press("left");
}

- (void)mouseUp:(NSEvent*)event {
    [self moveMouse:event];
    state_->mouse.release("left");
}

- (void)rightMouseDown:(NSEvent*)event {
    [self moveMouse:event];
    state_->mouse.press("right");
}

- (void)rightMouseUp:(NSEvent*)event {
    [self moveMouse:event];
    state_->mouse.release("right");
}

- (void)otherMouseDown:(NSEvent*)event {
    [self moveMouse:event];
    if ([event buttonNumber] == 2) state_->mouse.press("middle");
}

- (void)otherMouseUp:(NSEvent*)event {
    [self moveMouse:event];
    if ([event buttonNumber] == 2) state_->mouse.release("middle");
}

- (void)scrollWheel:(NSEvent*)event {
    // A trackpad reports points, a wheel reports lines. Ten points count as one notch.
    const double turned = [event scrollingDeltaY];
    state_->mouse.wheel += [event hasPreciseScrollingDeltas] ? turned / 10.0 : turned;
}

- (void)keyDown:(NSEvent*)event {
    // Cmd with a key is a menu shortcut. macOS sends no key-up for it, so the game would think the key stays held.
    if ([event modifierFlags] & NSEventModifierFlagCommand) return;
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

// Hears about Quit: from the menu, Cmd+Q or the Dock.
@interface PVAppDelegate : NSObject <NSApplicationDelegate>
- (instancetype)initWithState:(pv::WindowState*)state;
@end

@implementation PVAppDelegate {
    pv::WindowState* state_;
}

- (instancetype)initWithState:(pv::WindowState*)state {
    self = [super init];
    if (self) state_ = state;
    return self;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender {
    // Logging out, restarting or shutting down asks every app to quit. An app that refuses stops the whole logout,
    // so then the game lets macOS end it now.
    NSAppleEventDescriptor* event = [[NSAppleEventManager sharedAppleEventManager] currentAppleEvent];
    switch ([[event attributeDescriptorForKeyword:keyAEQuitReason] enumCodeValue]) {
        case kAELogOut:
        case kAEReallyLogOut:
        case kAEShowRestartDialog:
        case kAERestart:
        case kAEShowShutdownDialog:
        case kAEShutDown:
            return NSTerminateNow;
        default:
            break;
    }
    // Quit from the menu, Cmd+Q or the Dock: like the close button, the game stops by itself, which closes its window
    // and sound in order.
    state_->closed = true;
    return NSTerminateCancel;
}

- (BOOL)applicationSupportsSecureRestorableState:(NSApplication*)app {
    return YES;
}

@end

namespace pv {
namespace {

// The menu bar: the game's own menu with Hide and Quit, and a Window menu. macOS takes Cmd+Q and the rest from here.
void makeMenus() {
    NSString* name = [NSString stringWithUTF8String:gameInfo().name.c_str()];
    NSMenu* bar = [[NSMenu alloc] init];

    NSMenu* app = [[NSMenu alloc] initWithTitle:name];
    [app addItemWithTitle:[@"Hide " stringByAppendingString:name] action:@selector(hide:) keyEquivalent:@"h"];
    NSMenuItem* others = [app addItemWithTitle:@"Hide Others"
                                        action:@selector(hideOtherApplications:)
                                 keyEquivalent:@"h"];
    [others setKeyEquivalentModifierMask:NSEventModifierFlagOption | NSEventModifierFlagCommand];
    [app addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
    [app addItem:[NSMenuItem separatorItem]];
    [app addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(terminate:) keyEquivalent:@"q"];
    NSMenuItem* appItem = [[NSMenuItem alloc] init];
    [appItem setSubmenu:app];
    [bar addItem:appItem];

    NSMenu* window = [[NSMenu alloc] initWithTitle:@"Window"];
    [window addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [window addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    NSMenuItem* windowItem = [[NSMenuItem alloc] init];
    [windowItem setSubmenu:window];
    [bar addItem:windowItem];

    [NSApp setMainMenu:bar];
    [NSApp setWindowsMenu:window];
}

class CocoaPlatform : public Platform {
public:
    CocoaPlatform(int windowW, int windowH, bool fullscreen, const std::string& title) {
        @autoreleasepool {
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
            appDelegate_ = [[PVAppDelegate alloc] initWithState:&state_];
            [NSApp setDelegate:appDelegate_];
            makeMenus();
            const NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                            NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
            window_ = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, windowW, windowH)
                                                  styleMask:style
                                                    backing:NSBackingStoreBuffered
                                                      defer:NO];
            if (!window_) return;
            // window_ owns the window. Without this, closing it would release it a second time.
            [window_ setReleasedWhenClosed:NO];
            [window_ setTitle:[NSString stringWithUTF8String:title.c_str()]];
            delegate_ = [[PVWindowDelegate alloc] initWithState:&state_];
            [window_ setDelegate:delegate_];
            view_ = [[PVView alloc] initWithFrame:[[window_ contentView] bounds] state:&state_];
            [window_ setContentView:view_];
            [window_ makeFirstResponder:view_];
            [window_ setAcceptsMouseMovedEvents:YES];
            [window_ center];
            [NSApp finishLaunching];
            [window_ makeKeyAndOrderFront:nil];
            if (@available(macOS 14.0, *)) {
                [NSApp activate];
            } else {
                [NSApp activateIgnoringOtherApps:YES];
            }
            if (fullscreen) toggleFullscreen();
        }
    }

    ~CocoaPlatform() override {
        [NSApp setDelegate:nil];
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
            state_.mouse.down.clear();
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
        // The game may not have looked at the last changes yet, so the new ones are added to them.
        Mouse& mouse = input.mouse;
        mouse.x = state_.mouse.x;
        mouse.y = state_.mouse.y;
        mouse.inside = state_.mouse.inside;
        mouse.down = state_.mouse.down;
        mouse.wheel += state_.mouse.wheel;
        mouse.pressed.insert(state_.mouse.pressed.begin(), state_.mouse.pressed.end());
        mouse.released.insert(state_.mouse.released.begin(), state_.mouse.released.end());
        state_.mouse.clearChanges();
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

    void hidePointer() override {
        [view_ hidePointer];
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
    PVAppDelegate* appDelegate_ = nil;  // NSApp doesn't keep it alive
    Gamepad gamepad_;
};

}  // namespace

std::unique_ptr<Platform> createCocoaPlatform(int windowW, int windowH, bool fullscreen, const std::string& title) {
    auto platform = std::make_unique<CocoaPlatform>(windowW, windowH, fullscreen, title);
    if (!platform->valid()) return nullptr;
    return platform;
}

}  // namespace pv
