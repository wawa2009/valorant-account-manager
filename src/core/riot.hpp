#pragma once
#include <nlohmann/json.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace riot {
namespace fs = std::filesystem;
using json = nlohmann::json;

struct Lockfile {
  int port = 0;
  std::string password;
};
std::optional<Lockfile> parseLockfile(const std::string& text);
Lockfile readLockfile(const fs::path& riotRoot);  // throws when the client is not running

struct Session {
  std::string accessToken, entitlementsToken, idToken, puuid, accountName, shard;
  long long expiresAt = 0;  // ms since 1970
  json toJson() const;
  static Session fromJson(const json& value);
};
Session sessionTokens(const fs::path& riotRoot);
std::string resolveShard(const Session& session);
long long nowMs();

struct Item {
  std::string id, type, name = "Unknown skin", tier, color;  // color is "#rrggbb" or ""
  int price = -1, original = -1, discount = -1;
  bool included = false;
};
struct Bundle {
  std::string id, name = "Unknown bundle";
  std::vector<Item> items;
  int price = 0, base = 0, discount = -1;
  long long endsAt = 0;
};
struct Penalty {
  std::string kind;    // e.g. "Queue delay"
  long long ends = 0;  // 0: Riot gave no end time
  int games = 0;
  bool warning = false;  // shown, but does not mark the account
};
struct Shop {
  std::vector<Item> daily, night;
  std::vector<Bundle> bundles;
  long long nightEndsAt = 0;
  int level = -1, rr = -1, placements = 0;
  std::string rank;
  std::vector<Penalty> penalties;  // worst first
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Item, id, type, name, tier, color, price, original, discount, included)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Penalty, kind, ends, games, warning)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Bundle, id, name, items, price, base, discount, endsAt)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Shop, daily, night, bundles, nightEndsAt, level, rr, placements, rank,
                                                penalties)
Shop parseStorefront(const json& storefront, long long now);  // ids and prices only
void applyRank(Shop& shop, const json& mmr);
// Every restriction and warning still in force at `now`.
void applyPenalties(Shop& shop, const json& restrictions, long long now);
long long isoMs(const std::string& utc);  // "2026-01-31T18:00:00Z" as ms since 1970, 0 if unreadable
Shop fetchShop(const Session& session);   // with names and profile

struct Gun {
  std::string weapon, skin, color;
};
struct Skin {
  std::string name, weapon, category, tier, color;
  int level = 1, levels = 1, rank = -1;
  bool equipped = false;
};
struct Agent {
  std::string name, role;
  bool owned = false;
};
struct Locker {
  int vp = 0, rp = 0, kc = 0, buddies = 0, sprays = 0, cards = 0, titles = 0;
  bool wallet = false;
  std::string card, title;
  std::vector<Gun> guns;
  std::vector<Skin> skins;
  std::vector<Agent> agents;
};
Locker fetchLocker(const Session& session);

struct Match {
  std::string map, agent, queue;
  int kills = 0, deaths = 0, assists = 0, acs = 0, adr = 0, hs = 0, teamRounds = 0, enemyRounds = 0;
  int score = 0, rounds = 0, damage = 0, head = 0, body = 0, leg = 0;
  bool won = false, draw = false;
};
struct Row {
  std::string name;
  int games = 0, winRate = 0, acs = 0;
  double kd = 0;
};
struct RankUpdate {
  int tier = 0, rr = 0, earned = 0;
};
// Ranked games from a competitive-updates reply, oldest first. Unranked and placement games are left out.
std::vector<RankUpdate> parseRankUpdates(const json& reply);

struct Stats {
  std::vector<RankUpdate> ratings;
  std::string peak, queue;
  int wins = 0, losses = 0, winRate = -1, acs = 0, adr = 0, hs = 0, head = 0, body = 0, leg = 0;
  double kd = 0, kda = 0;
  std::vector<Match> matches;
  std::vector<Row> agents, maps;
};
void aggregate(Stats& stats);  // fills the totals from stats.matches
Stats fetchStats(const Session& session, const std::string& queue);

std::string rankName(int tier);  // "" when unrated or unknown
}  // namespace riot
