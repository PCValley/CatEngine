// Gamepads on macOS, through the Game Controller framework. It finds Xbox, PlayStation and other pads by itself, also
// when they are plugged in later. Built only on macOS, by engine/CMakeLists.txt.
#include "platform/Gamepad.h"

#import <GameController/GameController.h>

#include <string>
#include <vector>

namespace pv {

void Gamepad::pollGameController(Input& input) {
    @autoreleasepool {
        // The pad used last, or else the first one with sticks and four buttons.
        GCController* pad = [GCController current];
        if (![pad extendedGamepad]) {
            pad = nil;
            for (GCController* each in [GCController controllers]) {
                if ([each extendedGamepad]) {
                    pad = each;
                    break;
                }
            }
        }
        if (!pad) {
            // Unplugged, or there never was one: let go of everything it was holding.
            input.padStyle.clear();
            setHeld({}, input);
            return;
        }

        // The kind of pad tells us which glyphs to draw.
        NSString* kind = [pad productCategory];
        const bool sony = [kind containsString:@"DualShock"] || [kind containsString:@"DualSense"];
        input.padStyle = sony ? "playstation" : "xbox";

        // A, B, X and Y are named by their place, so on a PlayStation pad they are cross, circle, square and triangle.
        GCExtendedGamepad* state = [pad extendedGamepad];
        std::vector<std::string> now;
        if ([[state buttonA] isPressed]) now.push_back("a");
        if ([[state buttonB] isPressed]) now.push_back("b");
        if ([[state buttonX] isPressed]) now.push_back("x");
        if ([[state buttonY] isPressed]) now.push_back("y");
        if ([[state leftShoulder] isPressed]) now.push_back("lb");
        if ([[state rightShoulder] isPressed]) now.push_back("rb");
        if ([[state buttonMenu] isPressed]) now.push_back("start");
        // Not every pad has the second small button (Options on PlayStation, View on Xbox).
        if ([state buttonOptions] && [[state buttonOptions] isPressed]) now.push_back("select");
        // The left stick and the D-pad both drive the four directions. The stick runs from -1 to 1, and its up is positive.
        constexpr float kDeadzone = 0.37f;
        const float x = [[[state leftThumbstick] xAxis] value];
        const float y = [[[state leftThumbstick] yAxis] value];
        GCControllerDirectionPad* dpad = [state dpad];
        if (x < -kDeadzone || [[dpad left] isPressed]) now.push_back("left");
        if (x > kDeadzone || [[dpad right] isPressed]) now.push_back("right");
        if (y > kDeadzone || [[dpad up] isPressed]) now.push_back("up");
        if (y < -kDeadzone || [[dpad down] isPressed]) now.push_back("down");
        setHeld(now, input);
    }
}

}  // namespace pv
