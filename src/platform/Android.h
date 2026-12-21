#pragma once

struct android_app;

namespace pv {

// The running app, from android_main. Call it before the engine is made.
void setAndroidApp(android_app* app);

// True while the player is in another app or the screen is off. The sound stops then.
bool androidInBackground();

}  // namespace pv
