#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

namespace pv {

// Achievements for a game. An achievement is defined with an id, a counter key and the number the counter
// must reach. The game sets or adds to counters as things happen, and check() unlocks every achievement whose
// counter has reached its number. The game gives the names, descriptions and icons; the engine only counts.
//
// Saving: a game keeps unlockedText() and countersText() in its save, and loads them back with the two load
// functions. Each save file has its own, so reset() comes before a save is loaded or a new game starts.
class Achievements {
public:
    // Defines an achievement. It unlocks when counter `key` is at least `need`. Defining the same id again
    // replaces the old definition.
    void define(const std::string& id, const std::string& key, double need);

    // Counters. A counter that was never set reads as 0.
    void set(const std::string& key, double value);
    void add(const std::string& key, double amount);
    double get(const std::string& key) const;

    // True once the achievement has unlocked.
    bool has(const std::string& id) const;
    // How many achievements are unlocked, and how many are defined.
    int unlockedCount() const;
    int definedCount() const;

    // Unlocks every achievement whose counter has reached its number. Returns the ids unlocked by this call,
    // in the order they were defined.
    std::vector<std::string> check();

    // The ids of every defined achievement, in the order they were defined.
    std::vector<std::string> defined() const;

    // Clears the counters and the unlocks. The definitions stay.
    void reset();

    // Save text. The unlocked ids are comma-separated; the counters are "key:value" pairs separated by ";".
    std::string unlockedText() const;
    std::string countersText() const;
    // Load save text. Entries that don't parse are ignored.
    void loadUnlocked(const std::string& text);
    void loadCounters(const std::string& text);

private:
    struct Definition {
        std::string id;
        std::string key;
        double need;
    };
    std::vector<Definition> defs_;
    std::map<std::string, double> counters_;
    std::set<std::string> unlocked_;
};

}  // namespace pv
