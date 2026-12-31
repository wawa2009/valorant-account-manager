#pragma once
#include <filesystem>
#include <string>

namespace crypto {
std::string b64encode(std::string_view data);
std::string b64decode(std::string_view text);
std::string sha256hex(std::string_view data);
std::string random(size_t n);
std::string seal(const std::string& key, std::string_view plain);
std::string open(const std::string& key, std::string_view sealed);
std::string masterKey(const std::filesystem::path& dataDir, bool create);
}  // namespace crypto
