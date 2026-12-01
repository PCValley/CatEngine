#include "core/Achievements.h"

#include <iomanip>
#include <sstream>

namespace pv {

namespace {

// Splits `text` on `sep`. An empty text gives no parts.
std::vector<std::string> splitOn(const std::string& text, char sep) {
    std::vector<std::string> out;
    if (text.empty()) return out;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, sep)) {
        if (!part.empty()) out.push_back(part);
    }
    return out;
}

// Reads a number, or returns false if the text is not one.
bool parseNumber(const std::string& text, double& out) {
    try {
        size_t used = 0;
        out = std::stod(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

}  // namespace

void Achievements::define(const std::string& id, const std::string& key, double need) {
    for (Definition& def : defs_) {
        if (def.id == id) {
            def.key = key;
            def.need = need;
            return;
        }
    }
    defs_.push_back({id, key, need});
}

void Achievements::set(const std::string& key, double value) {
    counters_[key] = value;
}

void Achievements::add(const std::string& key, double amount) {
    counters_[key] += amount;
}

double Achievements::get(const std::string& key) const {
    auto it = counters_.find(key);
    return it == counters_.end() ? 0.0 : it->second;
}

bool Achievements::has(const std::string& id) const {
    return unlocked_.count(id) > 0;
}

int Achievements::unlockedCount() const {
    return static_cast<int>(unlocked_.size());
}

int Achievements::definedCount() const {
    return static_cast<int>(defs_.size());
}

std::vector<std::string> Achievements::check() {
    std::vector<std::string> fresh;
    for (const Definition& def : defs_) {
        if (unlocked_.count(def.id) == 0 && get(def.key) >= def.need) {
            unlocked_.insert(def.id);
            fresh.push_back(def.id);
        }
    }
    return fresh;
}

std::vector<std::string> Achievements::defined() const {
    std::vector<std::string> out;
    for (const Definition& def : defs_) out.push_back(def.id);
    return out;
}

void Achievements::reset() {
    counters_.clear();
    unlocked_.clear();
}

std::string Achievements::unlockedText() const {
    std::string out;
    for (const Definition& def : defs_) {
        if (unlocked_.count(def.id) == 0) continue;
        if (!out.empty()) out += ",";
        out += def.id;
    }
    return out;
}

std::string Achievements::countersText() const {
    std::string out;
    for (const auto& entry : counters_) {
        if (!out.empty()) out += ";";
        std::ostringstream value;
        value << std::setprecision(15) << entry.second;
        out += entry.first + ":" + value.str();
    }
    return out;
}

void Achievements::loadUnlocked(const std::string& text) {
    unlocked_.clear();
    for (const std::string& id : splitOn(text, ',')) unlocked_.insert(id);
}

void Achievements::loadCounters(const std::string& text) {
    counters_.clear();
    for (const std::string& entry : splitOn(text, ';')) {
        size_t colon = entry.rfind(':');
        if (colon == std::string::npos || colon == 0) continue;
        double value = 0;
        if (parseNumber(entry.substr(colon + 1), value)) counters_[entry.substr(0, colon)] = value;
    }
}

}  // namespace pv
