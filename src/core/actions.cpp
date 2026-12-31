#include "actions.hpp"
#include "brand.hpp"
#include "crypto.hpp"
#include "win.hpp"

#include <algorithm>
#include <chrono>
#include <regex>
#include <stdexcept>
#include <thread>

namespace actions {
using store::str;
namespace fs = std::filesystem;
namespace {
void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

const char* PROCESSES[] = {"VALORANT-Win64-Shipping.exe",
                           "VALORANT.exe",
                           "League of Legends.exe",
                           "LeagueClientUxRender.exe",
                           "LeagueClientUx.exe",
                           "LeagueClient.exe",
                           "LeagueCrashHandler64.exe",
                           "LoR.exe",
                           "LoR_Launcher.exe",
                           "Riot Client.exe",
                           "RiotClientUxRender.exe",
                           "RiotClientUx.exe",
                           "RiotClientServices.exe",
                           "RiotClientCrashHandler.exe"};

struct Game {
  const char* name;
  const char* product;
  const char* dir;
  std::vector<std::string> processes;
};
Game gameOf(const std::string& id) {
  if (id == "lol")
    return {"League of Legends",
            "league_of_legends",
            "league of legends",
            {"League of Legends.exe", "LeagueClient.exe", "LeagueClientUx.exe"}};
  return {"Valorant", "valorant", "valorant", {"VALORANT.exe", "VALORANT-Win64-Shipping.exe"}};
}
bool running(const Game& game) {
  const auto images = win::runningImages();
  for (const auto& name : game.processes)
    if (images.count(win::lower(name))) return true;
  return false;
}

json installs() {
  auto root = win::env(L"ProgramData");
  if (root.empty()) root = "C:\\ProgramData";
  auto text = win::tryRead(root / "Riot Games" / "RiotClientInstalls.json");
  json value = text ? json::parse(*text, nullptr, false) : json();
  return value.is_discarded() ? json() : value;
}

fs::path clientExecutable() {
  std::vector<std::string> candidates;
  const json map = installs();
  if (map.is_object()) {
    candidates = {str(map, "rc_default"), str(map, "rc_live")};
    for (const char* key : {"associated_client", "patchlines"})
      if (map.contains(key) && map[key].is_object())
        for (const auto& value : map[key])
          if (value.is_string()) candidates.push_back(value.get<std::string>());
  }
  if (auto command = win::classesDefault(L"riotclient\\shell\\open\\command")) {
    std::smatch match;
    if (std::regex_search(*command, match, std::regex("^\"([^\"]+)\"")))
      candidates.push_back(match[1]);
    else if (std::regex_search(*command, match, std::regex("^(.+?RiotClientServices\\.exe)", std::regex::icase)))
      candidates.push_back(match[1]);
  }
  auto drive = win::env(L"SystemDrive").wstring();
  candidates.push_back(
      win::narrow((drive.empty() ? L"C:" : drive) + L"\\Riot Games\\Riot Client\\RiotClientServices.exe"));

  for (const auto& candidate : candidates) {
    if (!win::lower(candidate).ends_with("riotclientservices.exe")) continue;
    std::error_code ignored;
    if (fs::exists(win::u8(candidate), ignored)) return win::u8(candidate);
  }
  throw std::runtime_error(
      "Riot Client was not found on this PC. Install it, or start it once so Windows records where it lives.");
}
}  // namespace

namespace {
// The puuid becomes a file name, so anything else is refused.
fs::path shopFile(const fs::path& folder, const std::string& puuid) {
  if (folder.empty() || puuid.empty() ||
      !std::all_of(puuid.begin(), puuid.end(), [](unsigned char c) { return isalnum(c) || c == '-'; }))
    return {};
  return folder / (puuid + ".json");
}
}  // namespace

void saveShop(const fs::path& folder, const std::string& puuid, const riot::Shop& shop, long long at) {
  const fs::path file = shopFile(folder, puuid);
  if (file.empty()) return;
  json value = shop;
  value["fetchedAt"] = at;
  win::writeAtomic(file, value.dump());
}

bool loadShop(const fs::path& folder, const std::string& puuid, long long now, riot::Shop& shop, long long& at) {
  const fs::path file = shopFile(folder, puuid);
  auto text = file.empty() ? std::nullopt : win::tryRead(file);
  if (!text) return false;
  try {
    const json value = json::parse(*text);
    shop = value.get<riot::Shop>();
    at = value.at("fetchedAt").get<long long>();
  } catch (const std::exception&) {
    return false;  // a damaged copy is as good as none
  }
  if (shop.nightEndsAt && shop.nightEndsAt <= now) shop.night.clear();
  std::erase_if(shop.bundles, [&](const riot::Bundle& b) { return b.endsAt && b.endsAt <= now; });
  return at > 0;
}

void Actions::remove(const std::string& label) {
  std::string puuid;
  for (const auto& entry : store.list())
    if (str(entry, "label") == label) puuid = str(entry, "puuid");
  store.remove(label);
  std::error_code ignored;
  if (const fs::path file = shopFile(cache, puuid); !file.empty()) fs::remove(file, ignored);
}

void refuseBesideOriginal() {
  if (win::runningImages().count("vantage.exe"))
    throw std::runtime_error("Close the original Vantage first (tray icon, Quit): both use the same files.");
}

Plan planPlay(bool active, bool gameRunning) {
  if (active) return gameRunning ? Plan::AlreadyRunning : Plan::Launch;
  return gameRunning ? Plan::CloseGameFirst : Plan::SwitchThenLaunch;
}

std::string patchline(const json& map, const std::string& installDir) {
  if (map.is_object() && map.contains("associated_client") && map["associated_client"].is_object())
    for (const auto& item : map["associated_client"].items()) {
      std::vector<std::string> segments(1);
      for (char c : item.key()) {
        if (c == '/' || c == '\\')
          segments.emplace_back();
        else
          segments.back() += c;
      }
      for (size_t n = 0; n < segments.size(); ++n) {
        if (win::lower(segments[n]) != installDir) continue;
        std::string clean;
        if (n + 1 < segments.size())
          for (unsigned char c : segments[n + 1])
            if (isalnum(c)) clean += (char)c;
        return clean.empty() ? "live" : clean;
      }
    }
  return "live";
}

bool RejectedLogin::feed(const std::string& settings) {
  seen = std::regex_search(settings, std::regex("riot-client:\\s*null")) ? seen + 1 : 0;
  return seen >= 2;
}

std::string Actions::livePuuid() {
  try {
    return riot::sessionTokens(store.riot).puuid;
  } catch (const std::exception&) {
    return {};
  }
}

Account Actions::row(const json& entry, const std::string& live, const std::string& activeId) {
  Account account;
  account.label = str(entry, "label");
  account.accountName = str(entry, "accountName");
  std::string puuid = str(entry, "puuid");
  json saved;
  try {
    saved = store.load(account.label);
  } catch (const std::exception& error) {
    account.login = "missing";
    account.error = error.what();
    return account;
  }
  const json session = saved.contains("apiSession") ? saved["apiSession"] : json();
  if (puuid.empty()) puuid = str(session, "puuid");
  account.expiresAt = riot::Session::fromJson(session).expiresAt;
  account.active = live.empty() ? str(entry, "id") == activeId : puuid == live;
  const std::string state = entry.contains("login") ? str(entry["login"], "state") : "";
  if (account.active && !live.empty())
    account.login = "active";
  else if (store::loginPuuid(saved.contains("credentials") ? saved["credentials"] : json()).empty())
    account.login = "missing";
  else
    account.login = state == "rejected" ? "expired" : state.empty() ? "unknown" : "ok";
  return account;
}

riot::Session Actions::sessionFor(const std::string& label) {
  const json saved = store.load(label);
  const std::string live = livePuuid();
  std::string puuid = str(saved, "puuid");
  if (puuid.empty() && saved.contains("apiSession")) puuid = str(saved["apiSession"], "puuid");
  if (live.empty() ? str(saved, "id") == store.activeId() : puuid == live) {
    riot::Session session = riot::sessionTokens(store.riot);
    session.shard = riot::resolveShard(session);
    return session;
  }
  riot::Session session = riot::Session::fromJson(saved.contains("apiSession") ? saved["apiSession"] : json());
  if (session.accessToken.empty() || session.expiresAt <= riot::nowMs())
    throw std::runtime_error("Saved API session expired. Switch to this account to renew it.");
  return session;
}

Account Actions::refresh(const std::string& label) {
  json entry;
  for (const auto& item : store.list())
    if (str(item, "label") == label) entry = item;
  Account account = row(entry, livePuuid(), store.activeId());
  if (!account.error.empty()) return account;
  account.puuid = str(entry, "puuid");
  try {
    const riot::Session session = sessionFor(label);
    account.shop = riot::fetchShop(session);
    account.ready = true;
    account.puuid = session.puuid;
    account.expiresAt = session.expiresAt;
    if (!session.accountName.empty()) account.accountName = session.accountName;
    try {
      saveShop(cache, session.puuid, account.shop, riot::nowMs());
    } catch (const std::exception&) {
    }
    store.updateApiSession(label, session.toJson());
  } catch (const std::exception& error) {
    // A store that was read but could not be recorded still shows, as does the last saved one.
    if (!account.ready) {
      account.error = error.what();
      account.ready = loadShop(cache, account.puuid, riot::nowMs(), account.shop, account.fetchedAt);
    }
  }
  return account;
}

bool Actions::wakeClient(const std::string& label) {
  const json saved = store.load(label);
  if (str(saved, "id") != store.activeId()) return false;  // any other account would mean switching logins
  const auto token = riot::Session::fromJson(saved.contains("apiSession") ? saved["apiSession"] : json());
  if (!token.accessToken.empty() && token.expiresAt > riot::nowMs()) return false;
  if (win::runningImages().count("riotclientservices.exe")) return false;

  startInTray(label);
  return true;
}

void Actions::startInTray(const std::string& label) {
  if (progress) progress("Starting Riot Client in the tray");
  win::launch(clientExecutable(), L"--launch-background-mode");  // the option Windows startup uses
  RejectedLogin rejected;
  for (const long long deadline = riot::nowMs() + 60000; riot::nowMs() < deadline; sleepMs(1000)) {
    try {
      riot::sessionTokens(store.riot);
      return;
    } catch (const std::exception&) {
    }
    if (rejected.feed(win::tryRead(store.riot / "Data" / "RiotGamesPrivateSettings.yaml").value_or("")))
      throw std::runtime_error("Riot wants a new sign-in for " + label + ". Press S to sign in.");
  }
  throw std::runtime_error("Riot Client started but did not sign in within 60 seconds.");
}

Dashboard Actions::dashboard() {
  try {
    store.syncLiveLogin();
  } catch (const std::exception&) {
  }
  Dashboard out;
  const json entries = store.list();
  out.live = !livePuuid().empty();
  int done = 0;
  for (const auto& entry : entries) {
    if (progress)
      progress("Fetching " + std::to_string(++done) + "/" + std::to_string(entries.size()) + "  " +
               str(entry, "label"));
    if (done > 1) sleepMs(350);
    out.accounts.push_back(refresh(str(entry, "label")));
    if (loaded) loaded(out.accounts.back());
  }
  return out;
}

void Actions::persist(const std::string& label, riot::Session session) {
  for (const auto& entry : store.list()) {
    const std::string other = str(entry, "label"), puuid = str(entry, "puuid");
    if (other != label && puuid == session.puuid)
      throw std::runtime_error("This Riot account is already saved as \"" + other + "\". It was not copied into \"" +
                               label + "\".");
    if (other == label && !puuid.empty() && puuid != session.puuid)
      throw std::runtime_error("\"" + label +
                               "\" is linked to a different Riot account. Its saved session was left unchanged.");
  }
  if (session.shard.empty()) session.shard = riot::resolveShard(session);
  store.save(label, store.captureLive(),
             {{"accountName", session.accountName}, {"puuid", session.puuid}, {"apiSession", session.toJson()}});
}

void Actions::capture(const std::string& label) { persist(label, riot::sessionTokens(store.riot)); }

void Actions::closeRiot() {
  auto open = [] {
    const auto images = win::runningImages();
    std::vector<std::string> names;
    for (const char* name : PROCESSES)
      if (images.count(win::lower(name))) names.push_back(name);
    return names;
  };
  const auto names = open();
  for (const auto& name : names) {
    const int code = win::run(L"taskkill.exe /F /T /IM \"" + win::wide(name) + L"\"");
    if (code != 0 && code != 128) throw std::runtime_error("Could not close " + name + ".");  // 128: already gone
  }
  for (int waited = 0; !open().empty(); waited += 250) {
    if (waited >= 10000)
      throw std::runtime_error("Riot processes did not close. Close them in Task Manager and try again.");
    sleepMs(250);
  }
}

void Actions::startClient() { win::launch(clientExecutable()); }

void Actions::beginManualAdd(const std::string& label) {
  if (label.find_first_not_of(' ') == std::string::npos) throw std::runtime_error("Enter a label first.");
  if (store.beforeWrite) store.beforeWrite();
  try {
    store.backupLive("before-manual-sign-in");
  } catch (const std::exception& error) {
    if (std::string(error.what()).find("session data is missing") == std::string::npos) throw;
  }
  closeRiot();
  try {
    store.syncLiveLogin();
  } catch (const std::exception&) {
  }
  store.clearLiveSession();
  startClient();
  pending = {label, "", riot::nowMs() + 5 * 60000};
}

bool Actions::switchSession(const std::string& label, const std::string& game) {
  if (store.beforeWrite) store.beforeWrite();
  store.load(label);  // fail before touching anything
  pending = {};
  if (progress) progress("Backing up and closing Riot Client");
  store.backupLive("before-switch");
  closeRiot();

  try {
    store.syncLiveLogin();
  } catch (const std::exception&) {
  }
  const json account = store.load(label);
  const std::string id = str(account, "id"), name = str(account, "label");
  store.writeBundle(account.at("credentials"));
  store.setActiveId(id);
  startClient();

  if (progress) progress("Waiting for " + name + " to sign in");
  RejectedLogin rejected;
  const long long deadline = riot::nowMs() + 60000;
  while (riot::nowMs() < deadline) {
    try {
      riot::Session session = riot::sessionTokens(store.riot);
      persist(name, session);
      return true;
    } catch (const std::exception& error) {
      const std::string text = error.what();
      if (text.find("already saved as") != std::string::npos ||
          text.find("different Riot account") != std::string::npos)
        throw;
    }
    if (rejected.feed(win::tryRead(store.riot / "Data" / "RiotGamesPrivateSettings.yaml").value_or(""))) {
      store.setLogin(id, "rejected");
      pending = {name, game, riot::nowMs() + 10 * 60000};
      return false;
    }
    sleepMs(1000);
  }
  throw std::runtime_error("The account moved, but Riot did not finish signing in within 60 seconds.");
}

std::string Actions::switchTo(const std::string& label) {
  return switchSession(label, "")
             ? "Switched to " + label
             : "Riot wants a new login. Sign in to " + label + " in the Riot Client; it is saved automatically.";
}

void Actions::launchGame(const std::string& id) {
  const Game game = gameOf(id);
  const std::string path =
      std::string("/product-launcher/v1/products/") + game.product + "/patchlines/" + patchline(installs(), game.dir);
  std::string refusal;

  for (int delay : {0, 2000, 5000, 9000}) {
    sleepMs(delay);
    if (progress) progress(std::string("Launching ") + game.name);
    try {
      const riot::Lockfile lockfile = riot::readLockfile(store.riot);
      const auto response = win::http(
          "POST", "https://127.0.0.1:" + std::to_string(lockfile.port) + path,
          {"Authorization: Basic " + crypto::b64encode("riot:" + lockfile.password), "Content-Type: application/json"},
          "{}", 20000);
      if (response.status == 424) {
        startClient();
        refusal = std::string(game.name) + " needs an update. Press Update in the Riot Client, then PLAY again.";
        break;
      }
      if (response.status < 200 || response.status >= 300) {
        refusal = "Riot Client refused the launch (" + std::to_string(response.status) + ").";
        continue;
      }
    } catch (const std::exception& error) {
      refusal = error.what();
      continue;
    }
    for (int waited = 0; waited <= (id == "lol" ? 12000 : 6000); waited += 750) {
      if (running(game)) return;
      sleepMs(750);
    }
  }
  throw std::runtime_error(refusal.empty() ? std::string(game.name) + " never started. Press Play in the Riot Client."
                                           : refusal);
}

std::string Actions::play(const std::string& label, const std::string& id) {
  const json account = store.load(label);
  const std::string live = livePuuid();
  const bool active = live.empty() ? str(account, "id") == store.activeId() : str(account, "puuid") == live;
  const Game game = gameOf(id);

  const bool busy = active ? running(game) : running(gameOf("valorant")) || running(gameOf("lol"));
  switch (planPlay(active, busy)) {
    case Plan::AlreadyRunning:
      return std::string(game.name) + " is already running";
    case Plan::CloseGameFirst:
      return "Close the open game first; switching would end it";
    case Plan::SwitchThenLaunch:
      if (!switchSession(label, id))
        return "Sign in to " + label + " in the Riot Client; " + game.name + " starts after that";
      break;
    case Plan::Launch:
      // A shortcut is often the first thing opened, with no client running yet.
      if (!win::runningImages().count("riotclientservices.exe")) startInTray(label);
      break;
  }
  launchGame(id);
  return std::string(game.name) + " started for " + label;
}

Actions::Tick Actions::tick() {
  Tick out;
  std::string live;
  try {
    const riot::Session session = riot::sessionTokens(store.riot);
    live = session.puuid;
    if (!pending.label.empty()) {
      const Pending want = pending;
      pending = {};
      out.changed = true;
      persist(want.label, session);
      out.notice = "Signed in. Login saved for " + want.label;
      if (!want.game.empty()) launchGame(want.game);
    }
  } catch (const std::exception& error) {
    if (!live.empty()) out.notice = error.what();  // saving or launching failed
  }
  if (!pending.label.empty() && riot::nowMs() > pending.deadline) {
    out = {"No sign-in saved for " + pending.label, true};
    pending = {};
  }

  fs::path newest;
  fs::file_time_type when{};
  std::error_code ignored;
  for (const auto& item : fs::directory_iterator(store.riot / "Logs" / "Riot Client Logs", ignored)) {
    if (item.path().extension() != ".log") continue;
    const auto time = item.last_write_time(ignored);
    if (newest.empty() || time > when) newest = item.path(), when = time;
  }
  if (!newest.empty()) {
    if (auto text = win::tryRead(newest)) {
      const std::string name = win::utf8(newest);
      if (logFile.empty())
        logOffset = text->size();
      else if (name != logFile)
        logOffset = 0;
      logFile = name;
      if (text->size() < logOffset) logOffset = 0;
      const bool signedOut = text->find("reason code: RSO_AUTH_DELETE", logOffset) != std::string::npos;
      logOffset = text->size();
      if (signedOut && !lastLive.empty()) {
        for (const auto& entry : store.list())
          if (str(entry, "puuid") == lastLive) {
            store.setLogin(str(entry, "id"), "rejected");
            out = {"Signed out of " + str(entry, "label") +
                       " in the Riot Client, so its saved login is gone. Switch with " BRAND_NAME " instead.",
                   true};
          }
        lastLive.clear();
      }
    }
  }

  if (!live.empty()) {
    lastLive = live;
    const std::string text = win::tryRead(store.riot / "Data" / "RiotGamesPrivateSettings.yaml").value_or("");
    const std::string hash = crypto::sha256hex(text);
    if (!text.empty() && hash != settingsHash && !store.syncLiveLogin().empty()) settingsHash = hash;
  }
  return out;
}
}  // namespace actions
