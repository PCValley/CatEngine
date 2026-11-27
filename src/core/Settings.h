#pragma once

#include <map>
#include <string>

namespace pv {

// The folder for settings and the first-launch marker:
//   Linux and macOS: ~/.pcvalley/
//   Windows: the folder the program is in
//   Android: placeholder, set by the port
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
