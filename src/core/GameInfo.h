#pragma once

#include <string>

namespace pv {

// What the engine calls the game. A game sets these in its CMakeLists.txt as definitions on the `catengine`
// target, or at run time through EngineOptions, which wins. See docs/REUSING.md.
//
//   PV_GAME_NAME    "My Game": the window title, messages and --version
//   PV_GAME_LOGO    "MY GAME": the text of the start-up logo. Left out, it is the name in capitals
//   PV_SAVE_FOLDER  "mygame": where settings and saves go, see configDirectory(). Left out, it is the name in
//                   lowercase with only its letters and digits
struct GameInfo {
    std::string name;
    std::string logo;
    std::string saveFolder;         // a folder name, or an absolute path
    std::string appId;              // the name in lowercase with only its letters and digits. Linux desktops match the
                                    // window to the game's .desktop file by it
    bool saveFolderChosen = false;  // false when saveFolder was worked out from the name
};

const GameInfo& gameInfo();

// Replaces the parts that are not empty. Call it before anything reads the settings or the saves. A logo or
// save folder that the game never chose follows the new name. Throws std::invalid_argument for a save folder
// that is neither a plain folder name nor an absolute path.
void setGameInfo(const std::string& name, const std::string& logo, const std::string& saveFolder);

// The name in ASCII capitals, for the loading screen. Other letters stay as they are.
std::string gameNameCapitals();

}  // namespace pv
