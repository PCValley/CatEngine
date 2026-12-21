#include "core/Settings.h"

#include "core/GameInfo.h"

#include <cstdlib>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#endif

#include <filesystem>

namespace pv {

std::string configDirectory() {
    const GameInfo& game = gameInfo();
    if (std::filesystem::path(game.saveFolder).is_absolute()) return game.saveFolder;
#if defined(_WIN32)
    if (game.saveFolderChosen) {
        const char* appData = std::getenv("APPDATA");
        if (appData) return (std::filesystem::path(appData) / game.saveFolder).string();
    }
    char path[MAX_PATH];
    DWORD len = GetModuleFileNameA(nullptr, path, MAX_PATH);
    return std::filesystem::path(std::string(path, len)).parent_path().string();
#elif defined(PV_PS4)
    // /data is the PS4's folder for homebrew data, and can be reached by FTP. If the game may not write there, it
    // uses its own download folder, which is deleted with the game.
    static const std::string chosen = [&game] {
        const std::string candidates[] = {"/data/" + game.saveFolder, "/download0/" + game.saveFolder};
        for (const std::string& dir : candidates) {
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            std::ofstream probe(dir + "/.write-test");
            if (probe.is_open()) {
                probe.close();
                std::filesystem::remove(dir + "/.write-test", ec);
                return dir;
            }
        }
        return candidates[0];
    }();
    return chosen;
#elif defined(__ANDROID__)
    return ".";  // not used: main_android.cpp gives an absolute save folder, the app's own storage
#else
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/." + game.saveFolder;
#endif
}

void Settings::load(const std::string& dir) {
    dir_ = dir;
    values_.clear();
    std::ifstream in(path());
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        values_[line.substr(0, eq)] = line.substr(eq + 1);
    }
}

std::string Settings::get(const std::string& key, const std::string& fallback) const {
    auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}

void Settings::set(const std::string& key, const std::string& value) {
    values_[key] = value;
}

bool Settings::save() const {
    // A folder that can't be made makes the file fail to open, below.
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    std::ofstream out(path(), std::ios::trunc);
    if (!out) return false;
    for (const auto& kv : values_) out << kv.first << "=" << kv.second << "\n";
    return static_cast<bool>(out);
}

std::string Settings::path() const {
    return dir_ + "/settings.txt";
}

}  // namespace pv
