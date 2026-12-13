#pragma once

#include <set>
#include <string>
#include <unordered_map>

#include "render/Canvas.h"

namespace pv {

// Procedurally generated pixel art, looked up by name from scripts.
// Files in game/assets/sprites/ override these by name (see loadDirectory).
class Art {
public:
    Art();

    // The sprite with that name. A name with no sprite gets the built-in placeholder (a magenta and black
    // checkerboard) and a warning, once per name, so the game keeps running with a visible gap.
    const Sprite* find(const std::string& name) const;

    // True if there is a sprite with that name.
    bool has(const std::string& name) const { return sprites_.count(name) > 0; }

    // Loads every .png in `dir` as a sprite named after its file (without extension).
    // These replace the generated sprite with the same name. Returns how many were loaded.
    int loadDirectory(const std::string& dir);

    // Writes every sprite (generated and loaded) as an editable PNG. Returns how many were written.
    int exportAll(const std::string& dir) const;

private:
    std::unordered_map<std::string, Sprite> sprites_;
    Sprite placeholder_;
    mutable std::set<std::string> reported_;  // names already warned about
};

}  // namespace pv
