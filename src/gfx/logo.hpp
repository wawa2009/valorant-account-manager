#pragma once
#include <string>
#include <vector>

namespace fx {
// Block capitals for the intro logo, six rows. Empty if a character has no big letter (A-Z, 0-9, space).
std::vector<std::u32string> bigText(const std::string& text);
}  // namespace fx
