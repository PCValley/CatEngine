#pragma once

#include <linux/input-event-codes.h>

#include <string>

namespace pv {

// The letter or digit printed on a US keyboard at a key's place, or "". `code` is the kernel's key code, which is the
// X11 and xkb key code minus 8. Cyrillic and Greek layouts have no Latin letters, so there the place decides.
inline std::string keyAtPlace(unsigned code) {
    // The kernel numbers the keys along each row of the keyboard.
    struct Row {
        unsigned first;
        const char* keys;
    };
    static const Row kRows[] = {{KEY_1, "1234567890"}, {KEY_Q, "qwertyuiop"}, {KEY_A, "asdfghjkl"}, {KEY_Z, "zxcvbnm"}};
    for (const Row& row : kRows) {
        const std::string keys = row.keys;
        if (code >= row.first && code < row.first + keys.size()) return std::string(1, keys[code - row.first]);
    }
    return "";
}

}  // namespace pv
