#pragma once

namespace pv {

// In debug builds, prints a stack trace to the terminal if the game crashes.
// Does nothing in other builds, and nothing happens while the game runs normally.
void installCrashTrace();

}  // namespace pv
