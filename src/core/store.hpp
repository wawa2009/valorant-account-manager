#pragma once
#include <nlohmann/json.hpp>

#include <filesystem>
#include <functional>
#include <string>

namespace store {
namespace fs = std::filesystem;
using json = nlohmann::json;

std::string accountId(const std::string& label);
std::string loginPuuid(const json& credentials);  // empty when the bundle holds no saved login
std::string nowIso();
std::string str(const json& object, const char* key);  // "" for missing or null

class Store {
 public:
  Store(fs::path dataDir, fs::path riotRoot) : data(std::move(dataDir)), riot(std::move(riotRoot)) {}
  const fs::path data, riot;
  std::function<void()> beforeWrite;  // throws to refuse a change

  json list();                          // index entries, newest check first
  json load(const std::string& label);  // index entry + credentials + apiSession
  json save(const std::string& label, const json& credentials, const json& meta);
  void remove(const std::string& label);
  void rename(const std::string& from, const std::string& to);
  void setLogin(const std::string& id, const std::string& state);
  void updateApiSession(const std::string& label, const json& apiSession);
  std::string syncLiveLogin();  // label of the account updated, or ""

  json captureLive();
  void backupLive(const std::string& prefix);
  void writeBundle(const json& credentials);
  void clearLiveSession();
  std::string activeId();
  void setActiveId(const std::string& id);

 private:
  std::string key;
  bool copied = false;
  fs::path indexFile() const { return data / "accounts" / "index.vam"; }
  fs::path accountFile(const std::string& id) const { return data / "accounts" / (id + ".vam"); }
  json readSealed(const fs::path& file, json fallback);
  void writeSealed(const fs::path& file, const json& value);
  void guard();
  const std::string& masterKey(bool create);
};
}  // namespace store
