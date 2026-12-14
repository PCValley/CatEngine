#include "core/GameInfo.h"

#include <cctype>
#include <filesystem>
#include <stdexcept>

// Without a name of its own, a game is PCValley, the game the engine was written for.
#ifndef PV_GAME_NAME
#define PV_GAME_NAME "PCValley"
#ifndef PV_GAME_LOGO
#define PV_GAME_LOGO "PC VALLEY"
#endif
#endif
#ifndef PV_GAME_LOGO
#define PV_GAME_LOGO ""
#endif
#ifndef PV_SAVE_FOLDER
#define PV_SAVE_FOLDER ""
#endif

namespace pv {

namespace {

std::string capitals(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return text;
}

// "My Game 2" -> "mygame2". A name with no ASCII letters or digits gets a fixed folder.
std::string folderFor(const std::string& name) {
    std::string out;
    for (unsigned char c : name) {
        if (c < 128 && std::isalnum(c)) out += static_cast<char>(std::tolower(c));
    }
    return out.empty() ? "catengine-game" : out;
}

// A plain name can't climb out of the home folder.
void checkFolder(const std::string& folder) {
    if (std::filesystem::path(folder).is_absolute()) return;
    if (folder == "." || folder == ".." || folder.find_first_of("/\\:") != std::string::npos) {
        throw std::invalid_argument("the save folder must be a plain folder name or an absolute path: " + folder);
    }
}

struct Chosen {
    std::string name = PV_GAME_NAME;
    std::string logo = PV_GAME_LOGO;
    std::string folder = PV_SAVE_FOLDER;
};

GameInfo resolve(const Chosen& c) {
    checkFolder(c.folder);
    GameInfo info;
    info.name = c.name;
    info.logo = c.logo.empty() ? capitals(c.name) : c.logo;
    info.appId = folderFor(c.name);
    info.saveFolder = c.folder.empty() ? info.appId : c.folder;
    info.saveFolderChosen = !c.folder.empty();
    return info;
}

GameInfo& current() {
    static GameInfo info = resolve(Chosen{});
    return info;
}

}  // namespace

const GameInfo& gameInfo() {
    return current();
}

void setGameInfo(const std::string& name, const std::string& logo, const std::string& saveFolder) {
    Chosen c;
    if (!name.empty() && name != c.name) {
        c.name = name;
        c.logo.clear();  // the built-in logo belongs to the built-in name
    }
    if (!logo.empty()) c.logo = logo;
    if (!saveFolder.empty()) c.folder = saveFolder;
    current() = resolve(c);
}

std::string gameNameCapitals() {
    return capitals(gameInfo().name);
}

}  // namespace pv
