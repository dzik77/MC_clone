#pragma once
#include <algorithm>
#include <string>

// Names are part of files, messages and the screen, so they stay simple: 1 to 16 letters, digits or _.
inline bool isValidPlayerName(const std::string& name) {
    return !name.empty() && name.size() <= 16 && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}
