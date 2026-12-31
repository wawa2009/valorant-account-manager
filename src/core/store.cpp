#include "store.hpp"
#include "crypto.hpp"
#include "win.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <regex>
#include <stdexcept>

namespace store {
namespace {

const char* KEEP = "Config/ClientConfiguration.json";
constexpr size_t BACKUPS_KEPT = 5;

std::string trimLabel(const std::string& label) {
  size_t from = label.find_first_not_of(" \t\r\n"), to = label.find_last_not_of(" \t\r\n");
  std::string value = from == std::string::npos ? "" : label.substr(from, to - from + 1);
  if (value.empty() || win::wide(value).size() > 64)
    throw std::runtime_error("Account labels must be between 1 and 64 characters.");
  return value;
}

json* find(json& index, const std::string& id) {
  for (auto& entry : index)
    if (str(entry, "id") == id) return &entry;
  return nullptr;
}

std::string settingsText(const json& credentials) {
  if (!credentials.is_object() || !credentials.contains("files")) return {};
  static const std::regex name("(^|/)Data/RiotGamesPrivateSettings\\.yaml$", std::regex::icase);
  for (const auto& file : credentials["files"])
    if (std::regex_search(str(file, "path"), name)) return crypto::b64decode(str(file, "content"));
  return {};
}
}  // namespace

std::string str(const json& object, const char* key) {
  if (!object.is_object()) return {};
  auto it = object.find(key);
  return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::string accountId(const std::string& label) { return crypto::sha256hex(win::lower(label)).substr(0, 24); }

std::string nowIso() {
  auto now = std::chrono::system_clock::now();
  std::time_t seconds = std::chrono::system_clock::to_time_t(now);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
  std::tm utc{};
  gmtime_s(&utc, &seconds);
  char text[32], out[40];
  std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S", &utc);
  snprintf(out, sizeof(out), "%s.%03dZ", text, (int)ms);
  return out;
}

std::string loginPuuid(const json& credentials) {
  const std::string text = settingsText(credentials);
  if (!std::regex_search(text, std::regex("refresh_token:\\s*\"?[^\"\\s]{16,}"))) return {};
  std::smatch token;
  if (!std::regex_search(text, token, std::regex("id_token:\\s*\"?[\\w-]+\\.([\\w-]+)\\.[\\w-]*"))) return {};
  try {
    return str(json::parse(crypto::b64decode(token[1].str())), "sub");
  } catch (const std::exception&) {
    return {};
  }
}

const std::string& Store::masterKey(bool create) {
  if (key.empty()) key = crypto::masterKey(data, create);
  return key;
}

json Store::readSealed(const fs::path& file, json fallback) {
  auto sealed = win::tryRead(file);
  if (!sealed) {
    if (fs::exists(file)) throw std::runtime_error("Unable to read saved account data.");
    return fallback;
  }
  return json::parse(crypto::open(masterKey(false), *sealed));
}

void Store::writeSealed(const fs::path& file, const json& value) {
  win::writeAtomic(file, crypto::seal(masterKey(true), value.dump()));
}

void Store::guard() {
  if (beforeWrite) beforeWrite();
  if (copied) return;
  const fs::path accounts = data / "accounts", copy = data / "accounts.pre-cpp";
  if (fs::exists(accounts) && !fs::exists(copy)) fs::copy(accounts, copy, fs::copy_options::recursive);
  copied = true;
}

json Store::list() {
  json index = readSealed(indexFile(), json::array());
  std::stable_sort(index.begin(), index.end(),
                   [](const json& a, const json& b) { return str(a, "lastCheckedAt") > str(b, "lastCheckedAt"); });
  return index;
}

json Store::load(const std::string& label) {
  const std::string name = trimLabel(label), id = accountId(name);
  json index = list();
  json* entry = find(index, id);
  if (!entry) throw std::runtime_error("Saved account \"" + name + "\" was not found.");
  json account = *entry;
  json file = readSealed(accountFile(id), json());
  if (!file.is_object()) throw std::runtime_error("The saved files for \"" + name + "\" are missing.");
  account.update(file);
  return account;
}

json Store::save(const std::string& label, const json& credentials, const json& meta) {
  const std::string name = trimLabel(label), id = accountId(name);
  if (!credentials.contains("files") || credentials["files"].empty())
    throw std::runtime_error("No Riot Client session files were captured.");
  guard();
  json index = readSealed(indexFile(), json::array());
  const std::string now = nowIso();
  json entry = {{"label", name},
                {"id", id},
                {"savedAt", now},
                {"lastCheckedAt", now},
                {"accountName", nullptr},
                {"puuid", nullptr},
                {"login", {{"state", "ok"}, {"at", now}}}};
  for (const char* field : {"accountName", "puuid"})
    if (!str(meta, field).empty()) entry[field] = str(meta, field);
  if (json* existing = find(index, id)) {
    for (const char* field : {"accountName", "puuid"})
      if (entry[field].is_null() && existing->contains(field)) entry[field] = (*existing)[field];
    existing->update(entry);
  } else {
    index.push_back(entry);
  }
  writeSealed(accountFile(id), {{"credentials", credentials},
                                {"apiSession", meta.contains("apiSession") ? meta["apiSession"] : json()}});
  writeSealed(indexFile(), index);
  return entry;
}

void Store::remove(const std::string& label) {
  const std::string name = trimLabel(label), id = accountId(name);
  guard();
  json index = readSealed(indexFile(), json::array()), kept = json::array();
  if (!find(index, id)) throw std::runtime_error("Saved account \"" + name + "\" was not found.");
  for (const auto& entry : index)
    if (str(entry, "id") != id) kept.push_back(entry);
  fs::remove(accountFile(id));
  writeSealed(indexFile(), kept);
}

void Store::rename(const std::string& from, const std::string& to) {
  const std::string old = trimLabel(from), next = trimLabel(to), id = accountId(old), nextId = accountId(next);
  json index = readSealed(indexFile(), json::array());
  json* entry = find(index, id);
  if (!entry) throw std::runtime_error("Saved account \"" + old + "\" was not found.");
  if (next == old) return;
  if (nextId != id && find(index, nextId))
    throw std::runtime_error("An account named \"" + next + "\" already exists.");
  guard();
  const bool active = activeId() == id;
  if (nextId != id) fs::rename(accountFile(id), accountFile(nextId));
  (*entry)["label"] = next;
  (*entry)["id"] = nextId;
  writeSealed(indexFile(), index);
  if (active) setActiveId(nextId);
}

void Store::setLogin(const std::string& id, const std::string& state) {
  guard();
  json index = readSealed(indexFile(), json::array());
  if (json* entry = find(index, id)) {
    (*entry)["login"] = {{"state", state}, {"at", nowIso()}};
    writeSealed(indexFile(), index);
  }
}

void Store::updateApiSession(const std::string& label, const json& apiSession) {
  json account = load(label);
  guard();
  const std::string id = str(account, "id");
  writeSealed(accountFile(id), {{"credentials", account["credentials"]}, {"apiSession", apiSession}});
  json index = readSealed(indexFile(), json::array());
  if (json* entry = find(index, id)) (*entry)["lastCheckedAt"] = nowIso();
  writeSealed(indexFile(), index);
}

std::string Store::syncLiveLogin() {
  json credentials;
  try {
    credentials = captureLive();
  } catch (const std::exception&) {
    return {};
  }
  const std::string puuid = loginPuuid(credentials);
  if (puuid.empty()) return {};
  json index = readSealed(indexFile(), json::array());
  for (const auto& entry : index) {
    if (str(entry, "puuid") != puuid) continue;
    const std::string id = str(entry, "id"), label = str(entry, "label");
    json current = readSealed(accountFile(id), json::object());
    guard();
    writeSealed(accountFile(id), {{"credentials", credentials},
                                  {"apiSession", current.contains("apiSession") ? current["apiSession"] : json()}});
    setLogin(id, "ok");
    return label;
  }
  return {};
}

json Store::captureLive() {
  json files = json::array();
  for (const char* folder : {"Data", "Config"}) {
    const fs::path source = riot / folder;
    if (!fs::exists(source))
      throw std::runtime_error(std::string("Riot Client session data is missing: ") + folder +
                               ". Start and sign in to Riot Client first.");
    for (const auto& item : fs::recursive_directory_iterator(source)) {
      if (!item.is_regular_file() || item.path().filename() == "lockfile") continue;
      std::string logical = win::narrow(item.path().lexically_relative(riot).generic_wstring());
      if (logical == KEEP) continue;
      auto content = win::tryRead(item.path());
      if (!content) throw std::runtime_error("Unable to read " + logical + " (EBUSY).");
      files.push_back({{"path", logical}, {"content", crypto::b64encode(*content)}});
    }
  }
  return {{"version", 1}, {"files", files}};
}

void Store::backupLive(const std::string& prefix) {
  const fs::path folder = data / "switch-backups";
  const auto stamp =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
          .count();
  writeSealed(folder / (prefix + "-" + std::to_string(stamp) + ".vam"), captureLive());
  // Housekeeping is never fatal: the new backup already exists.
  std::error_code ignored;
  std::vector<std::pair<fs::file_time_type, fs::path>> old;
  for (const auto& item : fs::directory_iterator(folder, ignored))
    old.push_back({item.last_write_time(ignored), item.path()});
  std::sort(old.rbegin(), old.rend());
  for (size_t n = BACKUPS_KEPT; n < old.size(); ++n) fs::remove(old[n].second, ignored);
}

void Store::writeBundle(const json& credentials) {
  // Every path is checked before anything is removed or written.
  std::vector<std::pair<fs::path, std::string>> files;
  for (const auto& file : credentials.at("files")) {
    const fs::path relative = win::u8(str(file, "path"));
    const fs::path normal = relative.lexically_normal();
    if (relative.empty() || relative.has_root_path() || *normal.begin() == "..")
      throw std::runtime_error("Unsafe Riot Client path refused.");
    files.push_back({riot / normal, crypto::b64decode(str(file, "content"))});
  }
  for (const char* folder : {"Data", "Config"}) {
    if (!fs::exists(riot / folder)) continue;
    std::vector<fs::path> entries;
    for (const auto& item : fs::directory_iterator(riot / folder)) entries.push_back(item.path());
    for (const auto& entry : entries)
      if (win::narrow(entry.lexically_relative(riot).generic_wstring()) != KEEP) fs::remove_all(entry);
  }
  for (const auto& [target, content] : files) win::write(target, content);
}

void Store::clearLiveSession() {
  writeBundle({{"files", json::array()}});
  fs::remove(riot / "VamAccountId.instance");
}

std::string Store::activeId() {
  std::string id = win::tryRead(riot / "VamAccountId.instance").value_or("");
  while (!id.empty() && isspace((unsigned char)id.back())) id.pop_back();
  return id;
}

void Store::setActiveId(const std::string& id) { win::write(riot / "VamAccountId.instance", id); }
}  // namespace store
