#pragma once

#include <map>
#include <string>

namespace pv {

// The folder for settings and the first-launch marker:
//   Linux and macOS: ~/.<save folder>/, which is ~/.pcvalley/ for PCValley
//   Windows: the folder the program is in, or %APPDATA%\<save folder>\ if the game chose a save folder
//   Android: placeholder, set by the port
// A save folder that is an absolute path is used as it is, on every system. See core/GameInfo.h.
std::string configDirectory();

// Settings kept in <config folder>/settings.txt as key=value lines.
class Settings {
public:
    void load(const std::string& dir);
    std::string get(const std::string& key, const std::string& fallback) const;
    void set(const std::string& key, const std::string& value);
    bool save() const;

private:
    std::string path() const;

    std::string dir_;
    std::map<std::string, std::string> values_;
};

}  // namespace pv
