#include "riot.hpp"
#include "crypto.hpp"
#include "store.hpp"
#include "win.hpp"

#include "brand.hpp"

#include <algorithm>
#include <ctime>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>

namespace riot {
using store::str;
namespace {
const char* PLATFORM =
    "ew0KCSJwbGF0Zm9ybVR5cGUiOiAiUEMiLA0KCSJwbGF0Zm9ybU9TIjogIldpbmRvd3MiLA0KCSJwbGF0Zm9ybU9TVmVyc2lvbiI6ICIx"
    "MC4wLjE5MDQyLjEuMjU2LjY0Yml0IiwNCgkicGxhdGZvcm1DaGlwc2V0IjogIlVua25vd24iDQp9";
const char* SKIN_LEVEL = "e7c63390-eda7-46e0-bb7a-a6abdacd2433";

const json& at(const json& object, const char* key) {
  static const json none;
  if (!object.is_object()) return none;
  auto it = object.find(key);
  return it == object.end() ? none : *it;
}
int num(const json& value, int fallback = 0) { return value.is_number() ? (int)value.get<double>() : fallback; }
bool flag(const json& value) { return value.is_boolean() && value.get<bool>(); }

json parse(const win::Response& response, const std::string& what) {
  if (response.status == 429) throw std::runtime_error("Riot rate limit reached. Wait a minute and try again.");
  if (response.status < 200 || response.status >= 300)
    throw std::runtime_error(what + " request failed (" + std::to_string(response.status) + ").");
  json value = json::parse(response.body, nullptr, false);
  if (value.is_discarded()) throw std::runtime_error(what + " returned invalid data.");
  return value;
}

json content(const std::string& path) {
  static std::mutex lock;
  static std::map<std::string, json> memory;
  std::lock_guard guard(lock);
  if (auto hit = memory.find(path); hit != memory.end()) return hit->second;
  const fs::path file =
      win::env(L"LOCALAPPDATA") / BRAND_ID / "cache" / (crypto::sha256hex(path).substr(0, 32) + ".json");
  json stale;
  if (auto text = win::tryRead(file)) {
    stale = json::parse(*text, nullptr, false);
    std::error_code error;
    auto age = fs::file_time_type::clock::now() - fs::last_write_time(file, error);
    if (!stale.is_discarded() && !error && age < std::chrono::hours(12)) return memory[path] = stale;
  }
  try {
    json data = parse(win::http("GET", "https://valorant-api.com/v1/" + path), "Valorant content").at("data");
    try {
      win::write(file, data.dump());
    } catch (const std::exception&) {
    }
    return memory[path] = data;
  } catch (const std::exception&) {
    if (stale.is_null() || stale.is_discarded()) throw;
    return stale;  // old names beat no names
  }
}
json optionalContent(const std::string& path) {
  try {
    return content(path);
  } catch (const std::exception&) {
    return json::array();
  }
}

std::vector<std::string> headers(const Session& session) {
  static std::mutex lock;
  static std::string version;
  std::lock_guard guard(lock);
  if (version.empty())
    version = str(at(parse(win::http("GET", "https://valorant-api.com/v1/version"), "Client version"), "data"),
                  "riotClientVersion");
  if (version.empty()) throw std::runtime_error("The public version service returned no Riot client version.");
  return {"Authorization: Bearer " + session.accessToken, "X-Riot-Entitlements-JWT: " + session.entitlementsToken,
          std::string("X-Riot-ClientPlatform: ") + PLATFORM, "X-Riot-ClientVersion: " + version,
          "Content-Type: application/json"};
}

std::string host(const Session& session) { return "https://pd." + session.shard + ".a.pvp.net"; }
json get(const Session& session, const std::string& path, const std::string& what) {
  return parse(win::http("GET", host(session) + path, headers(session)), what);
}

int cost(const json& map) {
  int best = -1;
  if (map.is_object())
    for (const auto& value : map) best = std::max(best, num(value, -1));
  return best;
}

struct Tier {
  std::string name, color;
  int rank = -1;
};
std::map<std::string, Tier> tiers() {
  std::map<std::string, Tier> out;
  for (const auto& tier : optionalContent("contenttiers")) {
    std::string color = str(tier, "highlightColor").substr(0, 6);
    out[str(tier, "uuid")] = {str(tier, "devName"), color.size() == 6 ? "#" + color : "", num(at(tier, "rank"))};
  }
  return out;
}

struct SkinInfo {
  std::string id, name, weapon, category, tier;
  int levelIndex = 0, levels = 1;
  bool isDefault = false;
};

std::map<std::string, SkinInfo> skinIndex(const json& weapons) {
  std::map<std::string, SkinInfo> out;
  for (const auto& weapon : weapons) {
    std::string category = str(weapon, "category");
    category = category.substr(category.rfind(':') == std::string::npos ? 0 : category.rfind(':') + 1);
    for (const auto& skin : at(weapon, "skins")) {
      SkinInfo info{str(skin, "uuid"), str(skin, "displayName"), str(weapon, "displayName"), category,
                    str(skin, "contentTierUuid")};
      info.levels = (int)at(skin, "levels").size();
      info.isDefault = info.id == str(weapon, "defaultSkinUuid") || info.name.starts_with("Standard ") ||
                       info.name.starts_with("Random Favorite");
      int index = 0;
      for (const auto& level : at(skin, "levels")) {
        info.levelIndex = index++;
        out[str(level, "uuid")] = info;
      }
      out[info.id] = info;
    }
  }
  return out;
}

void label(Item& item, const std::map<std::string, SkinInfo>& skins, const std::map<std::string, Tier>& tierList,
           const std::map<std::string, std::string>& extras) {
  if (auto skin = skins.find(item.id); skin != skins.end()) {
    item.name = skin->second.name;
    if (auto tier = tierList.find(skin->second.tier); tier != tierList.end())
      item.tier = tier->second.name, item.color = tier->second.color;
  } else if (auto extra = extras.find(item.id); extra != extras.end()) {
    item.name = extra->second;
  }
}
}  // namespace

long long nowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::optional<Lockfile> parseLockfile(const std::string& text) {
  std::vector<std::string> parts(1);
  for (char c : text) {
    if (c == ':')
      parts.emplace_back();
    else if (c != '\r' && c != '\n')
      parts.back() += c;
  }
  if (parts.size() < 5 || parts[0].empty() || parts[3].empty() || (parts[4] != "http" && parts[4] != "https"))
    return std::nullopt;
  int port = atoi(parts[2].c_str());
  if (port <= 0 || port > 65535) return std::nullopt;
  return Lockfile{port, parts[3]};
}

Lockfile readLockfile(const fs::path& riotRoot) {
  auto text = win::tryRead(riotRoot / "Config" / "lockfile");
  if (!text) throw std::runtime_error("Riot Client is not running or its lockfile is unavailable.");
  auto lockfile = parseLockfile(*text);
  if (!lockfile)
    throw std::runtime_error("The Riot Client lockfile has an unexpected format. Restart the Riot Client.");
  return *lockfile;
}

json Session::toJson() const {
  return {{"accessToken", accessToken}, {"entitlementsToken", entitlementsToken},
          {"idToken", idToken},         {"puuid", puuid},
          {"accountName", accountName}, {"shard", shard},
          {"expiresAt", expiresAt}};
}
Session Session::fromJson(const json& v) {
  Session s{str(v, "accessToken"), str(v, "entitlementsToken"), str(v, "idToken"),
            str(v, "puuid"),       str(v, "accountName"),       str(v, "shard")};
  if (at(v, "expiresAt").is_number()) s.expiresAt = at(v, "expiresAt").get<long long>();
  return s;
}

Session sessionTokens(const fs::path& riotRoot) {
  const Lockfile lockfile = readLockfile(riotRoot);
  const std::vector<std::string> auth = {"Authorization: Basic " + crypto::b64encode("riot:" + lockfile.password)};
  const std::string base = "https://127.0.0.1:" + std::to_string(lockfile.port);
  auto local = [&](const char* path) {
    auto response = win::http("GET", base + path, auth, {}, 5000);
    if (response.status < 200 || response.status >= 300)
      throw std::runtime_error("Riot Client token request failed (" + std::to_string(response.status) +
                               "). Please sign in again.");
    return parse(response, "Riot Client");
  };
  const json token = local("/entitlements/v1/token");
  const json identity = local("/rso-auth/v1/authorization/id-token");
  const json info = local("/rso-auth/v1/authorization/userinfo");
  Session s;
  s.accessToken = str(token, "accessToken");
  s.entitlementsToken = str(token, "token");
  s.idToken = str(identity, "token");
  if (s.accessToken.empty() || s.entitlementsToken.empty() || s.idToken.empty())
    throw std::runtime_error("Riot Client did not return the session tokens. Please sign in.");
  const size_t dot = s.accessToken.find('.'), next = s.accessToken.find('.', dot + 1);
  if (dot == std::string::npos || next == std::string::npos)
    throw std::runtime_error("Riot Client returned an invalid access token.");
  const json claims = json::parse(crypto::b64decode(s.accessToken.substr(dot + 1, next - dot - 1)));
  s.puuid = str(claims, "sub");
  if (at(claims, "exp").is_number()) s.expiresAt = at(claims, "exp").get<long long>() * 1000;
  if (s.puuid.empty()) throw std::runtime_error("The access token does not contain an account PUUID.");
  json user = at(info, "userInfo");
  if (user.is_string()) user = json::parse(user.get<std::string>(), nullptr, false);
  const json& acct = at(user, "acct");
  if (!str(acct, "game_name").empty()) s.accountName = str(acct, "game_name") + "#" + str(acct, "tag_line");
  return s;
}

std::string resolveShard(const Session& session) {
  const json data = parse(win::http("PUT", "https://riot-geo.pas.si.riotgames.com/pas/v1/product/valorant",
                                    {"Authorization: Bearer " + session.accessToken, "Content-Type: application/json"},
                                    json{{"id_token", session.idToken}}.dump()),
                          "Shard");
  std::string shard = str(at(data, "affinities"), "live");

  if (shard.empty() || !std::all_of(shard.begin(), shard.end(), [](unsigned char c) { return isalpha(c); }))
    throw std::runtime_error("Riot did not return a usable Valorant shard.");
  return shard;
}

std::string rankName(int tier) {
  static const char* groups[] = {"Iron", "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Ascendant", "Immortal"};
  if (tier == 27) return "Radiant";
  if (tier < 3 || tier > 26) return {};
  return std::string(groups[(tier - 3) / 3]) + " " + std::to_string((tier - 3) % 3 + 1);
}

Shop parseStorefront(const json& storefront, long long now) {
  Shop shop;
  const json& layout = at(storefront, "SkinsPanelLayout");
  const json& ids = at(layout, "SingleItemOffers");
  const json& offers = at(layout, "SingleItemStoreOffers");
  if (!ids.is_array() || !offers.is_array())
    throw std::runtime_error("Riot returned a storefront without daily skin offers.");
  for (const auto& id : ids) {
    Item item;
    item.id = id.is_string() ? id.get<std::string>() : "";
    for (const auto& offer : offers)
      if (str(offer, "OfferID") == item.id) item.price = cost(at(offer, "Cost"));
    shop.daily.push_back(item);
  }

  const json& market = at(storefront, "BonusStore");
  for (const auto& entry : at(market, "BonusStoreOffers")) {
    const json& offer = at(entry, "Offer");
    const json& rewards = at(offer, "Rewards");
    Item item;
    item.id = rewards.is_array() && !rewards.empty() ? str(rewards[0], "ItemID") : str(offer, "OfferID");
    if (item.id.empty()) continue;
    item.original = cost(at(offer, "Cost"));
    const int discounted = cost(at(entry, "DiscountCosts"));
    item.price = discounted >= 0 ? discounted : item.original;
    item.discount = num(at(entry, "DiscountPercent"), -1);
    shop.night.push_back(item);
  }
  const int left = num(at(market, "BonusStoreRemainingDurationInSeconds"), -1);
  if (!shop.night.empty() && left >= 0) shop.nightEndsAt = now + left * 1000LL;

  const json& featured = at(storefront, "FeaturedBundle");
  std::vector<json> raw = {at(featured, "Bundle")};
  for (const auto& bundle : at(featured, "Bundles")) raw.push_back(bundle);
  std::set<std::string> seen;  // Bundles repeats the primary one
  for (const auto& source : raw) {
    Bundle bundle;
    bundle.id = str(source, "DataAssetID");
    if (bundle.id.empty() || seen.count(bundle.id)) continue;
    for (const auto& entry : at(source, "Items")) {
      Item item;
      item.id = str(at(entry, "Item"), "ItemID");
      if (item.id.empty()) continue;
      item.type = str(at(entry, "Item"), "ItemTypeID");
      item.original = num(at(entry, "BasePrice"), -1);
      item.price = num(at(entry, "DiscountedPrice"), -1);
      item.included = flag(at(entry, "IsPromoItem"));
      // This endpoint sends a fraction (0.34), the Night Market a whole percent (34).
      if (const json& p = at(entry, "DiscountPercent"); p.is_number()) {
        const double value = p.get<double>();
        item.discount = (int)std::lround(value <= 1 ? value * 100 : value);
      }
      bundle.base += std::max(item.original, 0);
      bundle.price += item.price >= 0 ? item.price : std::max(item.original, 0);
      bundle.items.push_back(item);
    }
    if (bundle.items.empty()) continue;
    if (bundle.base > 0 && bundle.price < bundle.base)
      bundle.discount = (int)std::lround((1.0 - (double)bundle.price / bundle.base) * 100);
    const int ends =
        num(at(source, "DurationRemainingInSeconds"), num(at(featured, "BundleRemainingDurationInSeconds"), -1));
    if (ends >= 0) bundle.endsAt = now + ends * 1000LL;
    seen.insert(bundle.id);
    shop.bundles.push_back(bundle);
  }
  return shop;
}

void applyRank(Shop& shop, const json& mmr) {
  const json& latest = at(mmr, "LatestCompetitiveUpdate");
  const json& seasons = at(at(at(mmr, "QueueSkills"), "competitive"), "SeasonalInfoBySeasonID");
  const json* season = &latest;
  auto pick = [&](auto match) {
    for (const auto& item : seasons)
      if (match(item)) {
        season = &item;
        return true;
      }
    return false;
  };
  pick([&](const json& s) { return str(s, "SeasonID") == str(latest, "SeasonID"); }) ||
      pick([](const json& s) { return num(at(s, "GamesNeededForRating")) > 0; }) ||
      pick([](const json& s) { return num(at(s, "CompetitiveTier")) > 2; });
  const int tier = num(at(*season, "CompetitiveTier"), num(at(*season, "TierAfterUpdate")));
  shop.placements = num(at(*season, "GamesNeededForRating"));
  shop.rank = shop.placements > 0 ? "Unranked" : rankName(tier);
  if (shop.rank.empty()) shop.rank = "Unranked";
  if (shop.placements == 0 && tier > 2)
    shop.rr = num(at(*season, "RankedRating"), num(at(*season, "RankedRatingAfterUpdate"), -1));
}

long long isoMs(const std::string& utc) {
  std::tm time{};
  if (sscanf_s(utc.c_str(), "%d-%d-%dT%d:%d:%d", &time.tm_year, &time.tm_mon, &time.tm_mday, &time.tm_hour,
               &time.tm_min, &time.tm_sec) != 6)
    return 0;
  time.tm_year -= 1900, time.tm_mon -= 1;
  const long long seconds = _mkgmtime64(&time);
  return seconds < 0 ? 0 : seconds * 1000;
}

// "QueueDelay" or "TEXT_CHAT_MUTED" as words: "Queue delay", "Text chat muted".
static std::string words(const std::string& name) {
  std::string out;
  for (size_t n = 0; n < name.size(); ++n) {
    const unsigned char c = name[n];
    const bool hump = n && isupper(c) && islower((unsigned char)name[n - 1]);
    if ((hump || c == '_') && !out.empty() && out.back() != ' ') out += ' ';
    if (c != '_') out += (char)(out.empty() ? toupper(c) : tolower(c));
  }
  return out;
}

// Riot does not document what a penalty holds, so every field is optional and the kind is
// read from whichever "...Effect" objects the entry carries.
void applyPenalties(Shop& shop, const json& restrictions, long long now) {
  shop.penalties.clear();
  for (const auto& entry : at(restrictions, "Penalties")) {
    Penalty penalty{{}, isoMs(str(entry, "Expiry")), num(at(entry, "GamesRemaining"))};
    if (penalty.ends && penalty.ends <= now && penalty.games <= 0) continue;
    bool warningOnly = false, other = false;
    std::string detail;
    if (entry.is_object())
      for (const auto& [key, effect] : entry.items()) {
        if (!key.ends_with("Effect") || !effect.is_object()) continue;
        const std::string name = key.substr(0, key.size() - 6);
        (name == "Warning" ? warningOnly : other) = true;
        penalty.kind += (penalty.kind.empty() ? "" : ", ") + words(name);
        for (const auto& [field, value] : effect.items())
          if (value.is_string() && (field.ends_with("Type") || field.ends_with("Reason")) &&
              !value.get<std::string>().empty())
            detail += (detail.empty() ? "" : ", ") + words(value.get<std::string>());
      }
    penalty.warning = warningOnly && !other;
    if (penalty.kind.empty()) penalty.kind = "Penalty";
    if (!detail.empty()) penalty.kind += " (" + detail + ")";
    shop.penalties.push_back(penalty);
  }
  std::stable_sort(shop.penalties.begin(), shop.penalties.end(), [](const Penalty& a, const Penalty& b) {
    return a.warning != b.warning ? b.warning : a.ends > b.ends;
  });
}
std::vector<RankUpdate> parseRankUpdates(const json& reply) {
  std::vector<RankUpdate> out;
  for (const auto& match : at(reply, "Matches")) {  // newest first
    RankUpdate update{num(at(match, "TierAfterUpdate")), num(at(match, "RankedRatingAfterUpdate")),
                      num(at(match, "RankedRatingEarned"))};
    if (update.tier > 2) out.push_back(update);
  }
  std::reverse(out.begin(), out.end());
  return out;
}

Shop fetchShop(const Session& session) {
  const std::string base = host(session) + "/store/v3/storefront/" + session.puuid;
  auto response = win::http("POST", base, headers(session), "{}");
  if (response.status == 404 || response.status == 405)
    response = win::http("GET", host(session) + "/store/v2/storefront/" + session.puuid, headers(session));
  Shop shop = parseStorefront(parse(response, "Store"), nowMs());

  // Level and rank are decoration: losing them must not lose the store.
  try {
    const json xp = get(session, "/account-xp/v1/players/" + session.puuid, "Account level");
    shop.level = num(at(at(xp, "Progress"), "Level"), -1);
  } catch (const std::exception&) {
  }
  try {
    applyRank(shop, get(session, "/mmr/v1/players/" + session.puuid, "Competitive rank"));
  } catch (const std::exception&) {
  }

  try {
    applyPenalties(shop, get(session, "/restrictions/v3/penalties", "Penalties"), nowMs());
  } catch (const std::exception&) {
  }

  const auto skins = skinIndex(optionalContent("weapons"));
  const auto tierList = tiers();
  std::map<std::string, std::string> extras;
  if (!shop.bundles.empty())
    for (const char* kind : {"buddies", "sprays", "playercards"})
      for (const auto& entry : optionalContent(kind)) {
        extras[str(entry, "uuid")] = str(entry, "displayName");
        for (const auto& level : at(entry, "levels")) extras[str(level, "uuid")] = str(entry, "displayName");
      }
  for (auto* list : {&shop.daily, &shop.night})
    for (auto& item : *list) label(item, skins, tierList, extras);
  if (!shop.bundles.empty()) {
    const json names = optionalContent("bundles");
    for (auto& bundle : shop.bundles) {
      for (const auto& entry : names)
        if (str(entry, "uuid") == bundle.id) bundle.name = str(entry, "displayName");
      for (auto& item : bundle.items) {
        item.name = "Unknown item";
        label(item, skins, tierList, extras);
      }
    }
  }
  return shop;
}

Locker fetchLocker(const Session& session) {
  Locker locker;
  const json weapons = content("weapons");
  const auto skins = skinIndex(weapons);
  const auto tierList = tiers();
  auto owned = [&](const char* type) {
    std::vector<std::string> ids;
    try {
      const json data = get(session, "/store/v1/entitlements/" + session.puuid + "/" + type, "Owned items");
      for (const auto& entry : at(data, "Entitlements"))
        if (!str(entry, "ItemID").empty()) ids.push_back(str(entry, "ItemID"));
    } catch (const std::exception&) {
    }
    return ids;
  };

  try {
    const json wallet = get(session, "/store/v1/wallet/" + session.puuid, "Wallet");
    const json& balances = at(wallet, "Balances");
    locker.vp = num(at(balances, "85ad13f7-3d1b-5128-9eb2-7cd8ee0b5741"));
    locker.rp = num(at(balances, "e59aa87c-4cbf-517a-5983-6e81511be9b7"));
    locker.kc = num(at(balances, "85ca954a-41f2-ce94-9b45-8ca3dd39a00d"));
    locker.wallet = true;
  } catch (const std::exception&) {
  }

  json loadout;
  try {
    loadout = get(session, "/personalization/v2/players/" + session.puuid + "/playerloadout", "Loadout");
  } catch (const std::exception&) {
  }

  std::map<std::string, const SkinInfo*> best;  // highest level owned per skin
  for (const auto& id : owned(SKIN_LEVEL)) {
    auto hit = skins.find(id);
    if (hit == skins.end() || hit->second.isDefault) continue;
    auto& current = best[hit->second.id];
    if (!current || hit->second.levelIndex > current->levelIndex) current = &hit->second;
  }
  std::set<std::string> equipped;
  for (const auto& gun : at(loadout, "Guns")) {
    equipped.insert(str(gun, "SkinID"));
    Gun row;
    for (const auto& weapon : weapons)
      if (str(weapon, "uuid") == str(gun, "ID")) row.weapon = str(weapon, "displayName");
    auto skin = skins.find(str(gun, "SkinID"));
    if (skin != skins.end() && !skin->second.isDefault) {
      row.skin = skin->second.name;
      if (auto tier = tierList.find(skin->second.tier); tier != tierList.end()) row.color = tier->second.color;
    }
    locker.guns.push_back(row);
  }
  for (const auto& [id, info] : best) {
    Skin skin{info->name, info->weapon, info->category};
    skin.level = info->levelIndex + 1;
    skin.levels = info->levels;
    skin.equipped = equipped.count(id) > 0;
    if (auto tier = tierList.find(info->tier); tier != tierList.end())
      skin.tier = tier->second.name, skin.color = tier->second.color, skin.rank = tier->second.rank;
    locker.skins.push_back(skin);
  }
  std::sort(locker.skins.begin(), locker.skins.end(),
            [](const Skin& a, const Skin& b) { return a.rank != b.rank ? a.rank > b.rank : a.name < b.name; });

  const auto agentIds = owned("01bb38e1-da47-4e6a-9b3d-945fe4655707");
  for (const auto& agent : optionalContent("agents?isPlayableCharacter=true"))
    locker.agents.push_back(
        {str(agent, "displayName"), str(at(agent, "role"), "displayName"),
         flag(at(agent, "isBaseContent")) || std::count(agentIds.begin(), agentIds.end(), str(agent, "uuid")) > 0});
  std::sort(locker.agents.begin(), locker.agents.end(),
            [](const Agent& a, const Agent& b) { return a.owned != b.owned ? a.owned : a.name < b.name; });

  locker.buddies = (int)owned("dd3bf334-87f3-40bd-b043-682a57a8dc3a").size();
  locker.sprays = (int)owned("d5f120f8-ff8c-4aac-92ea-f2b5acbe9475").size();
  locker.cards = (int)owned("3f296c07-64c3-494c-923b-fe692a4fa1bd").size();
  locker.titles = (int)owned("de7caa6b-adf7-4588-bbd1-143831e786c6").size();
  const json& identity = at(loadout, "Identity");
  for (const auto& card : optionalContent("playercards"))
    if (str(card, "uuid") == str(identity, "PlayerCardID")) locker.card = str(card, "displayName");
  for (const auto& title : optionalContent("playertitles"))
    if (str(title, "uuid") == str(identity, "PlayerTitleID")) locker.title = str(title, "titleText");
  return locker;
}

void aggregate(Stats& stats) {
  int kills = 0, deaths = 0, assists = 0, rounds = 0, score = 0, damage = 0, decided = 0;
  stats.wins = stats.head = stats.body = stats.leg = 0;
  for (const auto& m : stats.matches) {
    kills += m.kills, deaths += m.deaths, assists += m.assists, rounds += m.rounds, score += m.score,
        damage += m.damage;
    stats.head += m.head, stats.body += m.body, stats.leg += m.leg;
    stats.wins += m.won;
    decided += !m.draw;
  }
  const int shots = stats.head + stats.body + stats.leg;
  stats.losses = decided - stats.wins;
  stats.winRate = decided ? (int)std::lround(100.0 * stats.wins / decided) : -1;
  stats.kd = deaths ? (double)kills / deaths : kills;
  stats.kda = deaths ? (double)(kills + assists) / deaths : kills + assists;
  stats.acs = rounds ? (int)std::lround((double)score / rounds) : 0;
  stats.adr = rounds ? (int)std::lround((double)damage / rounds) : 0;
  stats.hs = shots ? (int)std::lround(100.0 * stats.head / shots) : 0;

  auto tally = [&](std::string Match::* key) {
    struct Sum {
      int games = 0, wins = 0, kills = 0, deaths = 0, score = 0, rounds = 0;
    };
    std::map<std::string, Sum> groups;
    for (const auto& m : stats.matches) {
      Sum& s = groups[m.*key];
      s.games++, s.wins += m.won, s.kills += m.kills, s.deaths += m.deaths, s.score += m.score, s.rounds += m.rounds;
    }
    std::vector<Row> rows;
    for (const auto& [name, s] : groups)
      rows.push_back({name, s.games, (int)std::lround(100.0 * s.wins / s.games),
                      s.rounds ? (int)std::lround((double)s.score / s.rounds) : 0,
                      s.deaths ? (double)s.kills / s.deaths : s.kills});
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.games > b.games; });
    if (rows.size() > 5) rows.resize(5);
    return rows;
  };
  stats.agents = tally(&Match::agent);
  stats.maps = tally(&Match::map);
}

Stats fetchStats(const Session& session, const std::string& queue) {
  Stats stats;
  stats.queue = queue;
  const std::string filter = queue == "all" ? "" : "&queue=" + queue;
  const json history = get(session, "/match-history/v1/history/" + session.puuid + "?startIndex=0&endIndex=10" + filter,
                           "Match history");
  try {
    const json mmr = get(session, "/mmr/v1/players/" + session.puuid, "Competitive rank");
    int peak = 0;
    for (const auto& season : at(at(at(mmr, "QueueSkills"), "competitive"), "SeasonalInfoBySeasonID"))
      if (at(season, "WinsByTier").is_object())
        for (const auto& tier : at(season, "WinsByTier").items()) peak = std::max(peak, atoi(tier.key().c_str()));
    stats.peak = rankName(peak);
  } catch (const std::exception&) {
  }

  try {
    stats.ratings = parseRankUpdates(get(
        session, "/mmr/v1/players/" + session.puuid + "/competitiveupdates?startIndex=0&endIndex=20&queue=competitive",
        "Rating history"));
  } catch (const std::exception&) {
  }

  std::map<std::string, std::string> agents, maps;
  for (const auto& agent : optionalContent("agents?isPlayableCharacter=true"))
    agents[str(agent, "uuid")] = str(agent, "displayName");
  for (const auto& map : optionalContent("maps")) maps[str(map, "mapUrl")] = str(map, "displayName");

  static std::map<std::string, json> cache;  // match details never change; used by one thread only
  for (const auto& entry : at(history, "History")) {
    const std::string id = str(entry, "MatchID");
    if (!cache.count(id)) {
      try {
        cache[id] = get(session, "/match-details/v1/matches/" + id, "Match");
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
      } catch (const std::exception& error) {
        if (std::string(error.what()).find("rate limit") == std::string::npos) continue;
        if (stats.matches.empty()) throw;
        break;
      }
    }
    const json& details = cache[id];
    const json* me = nullptr;
    for (const auto& player : at(details, "players"))
      if (str(player, "subject") == session.puuid) me = &player;
    if (!me) continue;
    const json& info = at(details, "matchInfo");
    const json& numbers = at(*me, "stats");
    Match m;
    m.queue = str(info, "queueID").empty() ? "custom" : str(info, "queueID");
    m.map = maps.count(str(info, "mapId")) ? maps[str(info, "mapId")] : "Unknown map";
    const std::string agent = win::lower(str(*me, "characterId"));
    m.agent = agents.count(agent) ? agents[agent] : "Unknown";
    m.kills = num(at(numbers, "kills")), m.deaths = num(at(numbers, "deaths")), m.assists = num(at(numbers, "assists"));
    m.score = num(at(numbers, "score"));
    m.rounds = num(at(numbers, "roundsPlayed"), (int)at(details, "roundResults").size());
    for (const auto& round : at(details, "roundResults"))
      for (const auto& player : at(round, "playerStats"))
        if (str(player, "subject") == session.puuid)
          for (const auto& hit : at(player, "damage")) {
            m.head += num(at(hit, "headshots")), m.body += num(at(hit, "bodyshots")), m.leg += num(at(hit, "legshots"));
            m.damage += num(at(hit, "damage"));
          }
    const int shots = m.head + m.body + m.leg;
    m.acs = m.rounds ? (int)std::lround((double)m.score / m.rounds) : 0;
    m.adr = m.rounds ? (int)std::lround((double)m.damage / m.rounds) : 0;
    m.hs = shots ? (int)std::lround(100.0 * m.head / shots) : 0;
    bool enemyWon = false;
    for (const auto& team : at(details, "teams")) {
      if (str(team, "teamId") == str(*me, "teamId"))
        m.won = flag(at(team, "won")), m.teamRounds = num(at(team, "roundsWon"));
      else
        enemyWon = flag(at(team, "won")), m.enemyRounds = num(at(team, "roundsWon"));
    }
    m.draw = !m.won && !enemyWon;
    stats.matches.push_back(m);
  }
  aggregate(stats);
  return stats;
}
}  // namespace riot
