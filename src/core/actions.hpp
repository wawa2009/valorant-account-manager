#pragma once
#include "riot.hpp"
#include "store.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace actions {
using json = nlohmann::json;

enum class Plan { Launch, AlreadyRunning, CloseGameFirst, SwitchThenLaunch };
Plan planPlay(bool active, bool gameRunning);
std::string patchline(const json& installs, const std::string& installDir);

struct RejectedLogin {
  int seen = 0;
  bool feed(const std::string& settings);
};

struct Account {
  std::string label, accountName, login, error;  // login: active, ok, unknown, expired, missing
  bool active = false, ready = false;
  long long fetchedAt = 0;  // set when the store shown is a saved copy from then
  std::string puuid;
  long long expiresAt = 0;  // when this account's API token runs out
  riot::Shop shop;
};
struct Dashboard {
  std::vector<Account> accounts;
  bool live = false;
};

// The last store seen per account, so it still shows after the hour-long API session ends.
// Holds shop data only, no tokens or logins.
void saveShop(const std::filesystem::path& folder, const std::string& puuid, const riot::Shop& shop, long long at);
// Returns false when nothing usable is saved. Offers that have ended by `now` are left out.
bool loadShop(const std::filesystem::path& folder, const std::string& puuid, long long now, riot::Shop& shop,
              long long& at);

// Throws while the original Vantage is running, since both write the same files.
void refuseBesideOriginal();

class Actions {
 public:
  explicit Actions(store::Store& s) : store(s) {}
  store::Store& store;
  std::filesystem::path cache;  // where last stores are kept; empty keeps none
  void remove(const std::string& label);
  std::function<void(const std::string&)> progress;  // short status text
  std::function<void(const Account&)> loaded;        // each account as dashboard() reads it

  Dashboard dashboard();
  Account refresh(const std::string& label);
  // For the signed-in account with an expired token and no Riot Client open: starts the client in the
  // tray and waits for it to hand out a new one. Returns false, changing nothing, in every other case.
  bool wakeClient(const std::string& label);
  void capture(const std::string& label);
  void beginManualAdd(const std::string& label);  // finished by tick()
  std::string switchTo(const std::string& label);
  std::string play(const std::string& label, const std::string& game);
  riot::Session sessionFor(const std::string& label);

  struct Tick {
    std::string notice;
    bool changed = false;
  };
  Tick tick();
  bool waiting() const { return !pending.label.empty(); }
  void cancelWait() { pending = {}; }

 private:
  struct Pending {
    std::string label, game;
    long long deadline = 0;
  } pending;
  std::string lastLive, settingsHash, logFile;
  size_t logOffset = 0;

  std::string livePuuid();
  Account row(const json& entry, const std::string& live, const std::string& activeId);
  void persist(const std::string& label, riot::Session session);
  bool switchSession(const std::string& label, const std::string& game);  // false: Riot wants a new sign-in
  void closeRiot();
  void startClient();
  void startInTray(const std::string& label);  // and waits until it has signed in
  void launchGame(const std::string& game);
};
}  // namespace actions
