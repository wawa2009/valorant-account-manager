#include "scenes.hpp"
#include "logo.hpp"
#include "brand.hpp"
#include "actions.hpp"
#include "crypto.hpp"
#include "view.hpp"
#include "win.hpp"

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <set>

static int failures = 0;
#define CHECK(x)                                  \
  do {                                            \
    if (!(x)) {                                   \
      ++failures;                                 \
      printf("FAIL line %d: %s\n", __LINE__, #x); \
    }                                             \
  } while (0)
#define THROWS(x)                     \
  do {                                \
    bool threw = false;               \
    try {                             \
      x;                              \
    } catch (const std::exception&) { \
      threw = true;                   \
    }                                 \
    CHECK(threw);                     \
  } while (0)

using nlohmann::json;
namespace fs = std::filesystem;

static json file(const char* path, const std::string& text) {
  return {{"path", path}, {"content", crypto::b64encode(text)}};
}

static void cryptoTests() {
  CHECK(crypto::b64encode("hello") == "aGVsbG8=");
  CHECK(crypto::b64decode("aGVsbG8") == "hello");
  CHECK(crypto::sha256hex("abc").starts_with("ba7816bf8f01cfea"));
  const std::string key = crypto::random(32);
  std::string sealed = crypto::seal(key, "secret value");
  CHECK(sealed.starts_with("v10"));
  CHECK(crypto::open(key, sealed) == "secret value");
  sealed.back() ^= 1;
  THROWS(crypto::open(key, sealed));
  THROWS(crypto::open(key, "nonsense"));
}

static void storeTests(const fs::path& root) {
  store::Store s(root / "data", root / "riot");
  CHECK(store::accountId("MAIN") == store::accountId("main"));
  CHECK(store::accountId("main").size() == 24);

  std::string claims = crypto::b64encode(R"({"sub":"puuid-1"})");
  while (claims.back() == '=') claims.pop_back();  // tokens are unpadded
  const std::string yaml = "psl:\n  refresh_token: \"abcdefghijklmnopqrst\"\n  id_token: \"aa." + claims + ".bb\"\n";
  const json good = {{"files", {file("Data/RiotGamesPrivateSettings.yaml", yaml)}}};
  CHECK(store::loginPuuid(good) == "puuid-1");
  CHECK(store::loginPuuid({{"files", {file("Data/RiotGamesPrivateSettings.yaml", "riot-client: null")}}}).empty());

  win::write(root / "riot" / "Data" / "RiotGamesPrivateSettings.yaml", yaml);
  win::write(root / "riot" / "Config" / "ClientConfiguration.json", "{}");
  win::write(root / "riot" / "Config" / "lockfile", "x");
  const json captured = s.captureLive();
  CHECK(captured["files"].size() == 1);

  s.save("Main", good, {{"puuid", "puuid-1"}, {"accountName", "A#1"}});
  CHECK(s.list().size() == 1);
  CHECK(store::str(s.load("main"), "puuid") == "puuid-1");
  CHECK(s.syncLiveLogin() == "Main");
  s.rename("Main", "Other");
  CHECK(store::str(s.load("Other"), "label") == "Other");
  THROWS(s.load("Main"));

  // A bad path is refused before anything is removed.
  THROWS(s.writeBundle({{"files", {file("../evil.txt", "x")}}}));
  THROWS(s.writeBundle({{"files", {file("C:/evil.txt", "x")}}}));
  CHECK(fs::exists(root / "riot" / "Data" / "RiotGamesPrivateSettings.yaml"));
  s.writeBundle({{"files", {file("Data/new.yaml", "y")}}});
  CHECK(!fs::exists(root / "riot" / "Data" / "RiotGamesPrivateSettings.yaml"));
  CHECK(fs::exists(root / "riot" / "Data" / "new.yaml"));
  CHECK(fs::exists(root / "riot" / "Config" / "ClientConfiguration.json"));

  // A damaged index is an error, never silently replaced.
  win::write(root / "data" / "accounts" / "index.vam", "garbage");
  THROWS(s.list());
  THROWS(s.save("New", good, json::object()));
  CHECK(win::tryRead(root / "data" / "accounts" / "index.vam") == "garbage");
}

static void savedStoreTests(const fs::path& root) {
  riot::Shop shop;
  shop.daily = {{"id", "", "Prime Vandal"}};
  shop.night = {{"n", "", "Night item"}};
  shop.bundles = {{"old", "Ended", {}, 0, 0, -1, 500}, {"new", "Running", {}, 0, 0, -1, 5000}};
  shop.nightEndsAt = 500;
  actions::saveShop(root / "stores", "puuid-9", shop, 100);
  riot::Shop loaded;
  long long at = 0;
  CHECK(actions::loadShop(root / "stores", "puuid-9", 1000, loaded, at));
  CHECK(at == 100 && loaded.daily.size() == 1 && loaded.daily[0].name == "Prime Vandal");
  CHECK(loaded.night.empty() && loaded.bundles.size() == 1 && loaded.bundles[0].name == "Running");
  CHECK(!actions::loadShop(root / "stores", "someone-else", 1000, loaded, at));
  actions::saveShop(root / "stores", "sub/evil", shop, 100);  // not a plain name, so nothing is written
  CHECK(!fs::exists(root / "stores" / "sub"));

  // An expired session falls back to the saved copy, without touching the saved login.
  store::Store s(root / "data2", root / "riot2");
  const json login = {{"files", {file("Data/x.yaml", "x")}}};
  s.save("Alt", login, {{"puuid", "puuid-9"}, {"apiSession", {{"accessToken", "t"}, {"expiresAt", 1}}}});
  actions::Actions core(s);
  core.cache = root / "stores";
  const auto account = core.refresh("Alt");
  CHECK(account.ready && account.fetchedAt == 100 && account.expiresAt == 1);
  CHECK(account.error.find("expired") != std::string::npos);
  CHECK(s.load("Alt")["credentials"] == login);
  CHECK(!core.wakeClient("Alt"));  // not the signed-in account, so no client is started
  core.remove("Alt");
  CHECK(!fs::exists(root / "stores" / "puuid-9.json"));
  CHECK(view::ago(0, 30000) == "just now" && view::ago(0, 3 * 3600000) == "3h ago");
}

static void wishTests() {
  std::vector<std::string> wishes;
  CHECK(!view::wished(wishes, "Reaver Vandal"));
  CHECK(view::toggleWish(wishes, "reaver"));
  CHECK(view::wished(wishes, "Reaver Vandal") && !view::wished(wishes, "Prime Vandal"));
  CHECK(!view::toggleWish(wishes, "REAVER") && wishes.empty());

  // The all-stores page draws every account and marks the wished skin.
  auto state = view::demo();
  state.page = view::Page::Stores;
  fx::Canvas canvas;
  view::draw(canvas, 120, 32, state, fx::Theme{});
  std::u32string screen;
  for (const auto& cell : canvas.cells) screen += cell.glyph;
  for (const auto* expected : {U"ALL STORES", U"TenZ", U"SMURF", U"ALT", U"♥ Reaver Sheriff"})
    CHECK(screen.find(expected) != std::u32string::npos);
}

static void lockerWishTests() {
  auto state = view::demo();
  riot::Locker locker;
  locker.skins.emplace_back();
  locker.skins.back().name = "Reaver Vandal";
  state.lockers["TenZ"] = locker;
  state.tab = 1;
  fx::Canvas canvas;
  view::draw(canvas, 120, 40, state, fx::Theme{});
  std::u32string screen;
  for (const auto& cell : canvas.cells) screen += cell.glyph;
  CHECK(screen.find(U"♥ Reaver Vandal") != std::u32string::npos);
}

static void clickTests() {
  auto state = view::demo();
  fx::Canvas canvas;
  std::vector<view::Zone> zones;
  auto draw = [&] { view::draw(canvas, 120, 40, state, fx::Theme{}, &zones); };
  auto has = [&](const std::string& key, const std::string& account) {
    for (const auto& z : zones)
      if (z.key == key && z.account == account) {
        const auto* found = view::hit(zones, z.x, z.y);
        return found && found->key == key && found->account == account;
      }
    return false;
  };
  draw();
  for (const auto* key : {"1", "2", "3", "s", "p", "l", "w", "v", "t", "q"}) CHECK(has(key, ""));
  for (const auto* account : {"TenZ", "SMURF", "ALT"}) CHECK(has("", account));
  state.page = view::Page::Stores;
  draw();
  CHECK(has("", "SMURF") && has("esc", ""));
  state.modal = view::Modal::Confirm;
  draw();
  CHECK(has("enter", "") && has("esc", "") && !has("", "SMURF") && !has("q", ""));
  state.modal = view::Modal::Theme;
  draw();
  CHECK(has("#0", "") && has("#1", "") && has("enter", "") && has("esc", ""));
  state.modal = view::Modal::Settings;
  draw();
  for (int row = 0; row < 7; ++row) CHECK(has("#" + std::to_string(row), ""));
}

static void sweepTests() {
  fx::Canvas before, after;
  before.reset(60, 20, {}), after.reset(60, 20, {});
  before.put(2, 2, U'a', fx::WHITE), after.put(2, 2, U'b', fx::WHITE), after.put(50, 2, U'c', fx::WHITE);
  fx::Canvas mixed = before;
  fx::transition(mixed, after, 0, fx::Theme{}, {0, 0, 30, 20});
  // Inside the area the old frame still shows; outside it the new one is already there.
  CHECK(mixed.at(2, 2).glyph == U'a' && mixed.at(50, 2).glyph == U'c');
}

static void sceneTests() {
  std::set<std::string> scenes;
  std::set<std::u32string> frames;
  const auto themes = fx::loadThemes("no-such-folder");
  for (const auto& theme : themes) {
    CHECK(fx::findScene(theme.scene) != nullptr);
    scenes.insert(theme.scene);
    fx::Startup startup(theme);
    fx::Canvas canvas;
    startup.draw(canvas, 110, 32, 2.0, {});
    std::u32string screen;
    for (const auto& cell : canvas.cells) screen += cell.glyph;
    frames.insert(screen);
  }
  // Every theme has an intro of its own.
  CHECK(scenes.size() == themes.size() && frames.size() == themes.size());
}

static void featureTests() {
  riot::Shop shop;
  const long long now = riot::isoMs("2026-12-30T12:00:00Z");
  CHECK(now > 0 && riot::isoMs("soon") == 0);
  riot::applyPenalties(shop, nlohmann::json::parse(R"({"Penalties":[
      {"Expiry":"2026-12-30T11:00:00Z","QueueDelayEffect":{}},
      {"Expiry":"2026-12-31T12:00:00Z","WarningEffect":{}},
      {"Expiry":"2026-12-30T13:20:00Z","QueueDelayEffect":{}}]})"),
                       now);
  CHECK(shop.penalties.size() == 2 && shop.penalties.back().warning && shop.penalties.back().kind == "Warning");
  CHECK(view::penaltyText(shop, now) == "Queue delay  ·  1h 20m left");
  CHECK(view::penaltyText(shop, now + 2 * 3600000).empty());
  riot::applyPenalties(shop, nlohmann::json::parse(R"({"Penalties":[{"GamesRemaining":3,
      "RiotRestrictionEffect":{"RestrictionType":"TEXT_CHAT_MUTED"}}]})"),
                       now);
  CHECK(view::penaltyText(shop, now) == "Riot restriction (Text chat muted)  ·  3 game(s) to go");
  riot::applyPenalties(shop, nlohmann::json::object(), now);
  CHECK(view::penaltyText(shop, now).empty());
  const auto ratings = riot::parseRankUpdates(nlohmann::json::parse(R"({"Matches":[
      {"TierAfterUpdate":13,"RankedRatingAfterUpdate":10,"RankedRatingEarned":20},
      {"TierAfterUpdate":12,"RankedRatingAfterUpdate":90,"RankedRatingEarned":-5},
      {"TierAfterUpdate":0}]})"));
  CHECK(ratings.size() == 2 && ratings.front().rr == 90 && ratings.back().tier == 13);
  const auto chart = view::ratingChart(ratings);
  CHECK(chart.size() == 5 && chart.front() == "   ██ " && chart.back() == "▄▄ ██ ");

  for (const std::wstring label : {L"Main", L"a \"b\" c", L"ends\\", L"x\\\"y"}) {
    int count = 0;
    wchar_t** parsed = CommandLineToArgvW((L"v.exe --play " + win::quoteArg(label)).c_str(), &count);
    CHECK(count == 3 && parsed[2] == label);
    LocalFree(parsed);
  }
}

static void brandTests() {
  const auto art = fx::bigText("VANTAGE");
  CHECK(art.size() == 6);
  CHECK(art.front() == U"██╗   ██╗ █████╗ ███╗   ██╗████████╗ █████╗  ██████╗ ███████╗");
  CHECK(art.back() == U"  ╚═══╝  ╚═╝  ╚═╝╚═╝  ╚═══╝   ╚═╝   ╚═╝  ╚═╝ ╚═════╝ ╚══════╝");
  for (char c : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ")) {
    const auto letter = fx::bigText(std::string(1, c));
    CHECK(letter.size() == 6);
    for (const auto& row : letter) CHECK(row.size() == letter.front().size());
  }
  CHECK(fx::bigText("A-B").empty() && fx::bigText("").empty());
}

static void centredLogoTests() {
  const auto art = fx::bigText(brandUpper());
  for (const int width : {100, 110, 141}) {
    fx::Canvas canvas;
    fx::Startup startup{fx::Theme{}};
    startup.draw(canvas, width, 32, 5.0, {});
    const std::u32string name = art.empty() || (int)art[0].size() + 2 > width ? U"" : art[0];
    bool found = false;
    for (int y = 0; y < canvas.h && !name.empty(); ++y) {
      bool same = true;
      for (size_t x = 0; x < name.size(); ++x)
        if (name[x] != U' ') same &= canvas.at((width - (int)name.size()) / 2 + (int)x, y).glyph == name[x];
      found |= same;
    }
    CHECK(name.empty() || found);
  }
}

static void streamerTests() {
  view::State state = view::demo();
  state.accounts[0].accountName = "Max#NA1";
  CHECK(view::mask(state, "Max  Max#NA1") == "Max  Max#NA1");  // off: untouched
  state.streamer = true;
  CHECK(view::mask(state, "Max  Max#NA1") == "STREAMER MODE  STREAMER MODE");
  CHECK(view::mask(state, "max, F maximise") == "STREAMER MODE, F maximise");

  // Nothing that reaches the screen or the title may carry a Riot ID.
  for (const auto page : {view::Page::Main, view::Page::Stores}) {
    fx::Canvas canvas;
    state.page = page;
    view::draw(canvas, 125, 30, state, fx::Theme{});
    std::u32string screen;
    for (int y = 0; y < canvas.h; ++y)
      for (int x = 0; x < canvas.w; ++x) screen += canvas.at(x, y).glyph;
    CHECK(screen.find(U"#NA1") == std::u32string::npos && screen.find(U"#DEMO") == std::u32string::npos);
  }
  CHECK(view::windowTitle(state, 0.0, false).find("Max") == std::string::npos);
}

static void titleTests() {
  CHECK(win::titlePadding(1000, 200, 400, 30, 140) == 79);   // 315px either side
  CHECK(win::titlePadding(1038, 261, 267, 46, 146) == 109);  // a space of 2.67px is not rounded to 3
  CHECK(win::titlePadding(200, 300, 400, 30, 140) == 0);
  CHECK(win::titlePadding(1000, 200, 0, 30, 140) == 0);
}

static void statsLinkTests() {
  std::string queue = "competitive", seen;
  for (int n = 0; n < 4; ++n) seen += (queue = view::nextQueue(queue)) + " ";
  CHECK(seen == "unrated swiftplay all competitive ");
  CHECK(view::trackerUrl("Ab c#1/?") == "https://tracker.gg/valorant/profile/riot/Ab%20c%231%2F%3F/overview");
  CHECK(view::trackerUrl("no-tag").empty() && view::trackerUrl("").empty() && view::trackerUrl("x#").empty());
}

static void riotTests() {
  CHECK(riot::parseLockfile("Riot Client:123:5000:pw:https")->port == 5000);
  CHECK(!riot::parseLockfile("nonsense"));
  CHECK(riot::rankName(21) == "Ascendant 1" && riot::rankName(27) == "Radiant" && riot::rankName(0).empty());
  const json front = json::parse(R"({
    "SkinsPanelLayout":{"SingleItemOffers":["a"],"SingleItemStoreOffers":[{"OfferID":"a","Cost":{"vp":1775}}]},
    "BonusStore":{"BonusStoreOffers":[{"Offer":{"Cost":{"vp":1775},"Rewards":[{"ItemID":"n"}]},
      "DiscountCosts":{"vp":900},"DiscountPercent":49}],"BonusStoreRemainingDurationInSeconds":10},
    "FeaturedBundle":{"Bundle":{"DataAssetID":"b","Items":[{"Item":{"ItemID":"i"},"BasePrice":100,"DiscountedPrice":66,"DiscountPercent":0.34}]},
      "Bundles":[{"DataAssetID":"b","Items":[{"Item":{"ItemID":"i"},"BasePrice":100}]}]}})");
  const riot::Shop shop = riot::parseStorefront(front, 1000);
  CHECK(shop.daily.size() == 1 && shop.daily[0].price == 1775);
  CHECK(shop.night.size() == 1 && shop.night[0].price == 900 && shop.nightEndsAt == 11000);
  CHECK(shop.bundles.size() == 1 && shop.bundles[0].items[0].discount == 34 && shop.bundles[0].discount == 34);
  THROWS(riot::parseStorefront(json::object(), 0));
}

static void actionTests() {
  // Our own exe is named like the original Vantage.exe, so a process must never find itself.
  CHECK(!win::runningImages().count("tests.exe"));
  using actions::Plan;
  CHECK(actions::planPlay(true, false) == Plan::Launch);
  CHECK(actions::planPlay(true, true) == Plan::AlreadyRunning);
  CHECK(actions::planPlay(false, true) == Plan::CloseGameFirst);
  CHECK(actions::planPlay(false, false) == Plan::SwitchThenLaunch);
  actions::RejectedLogin rejected;
  CHECK(!rejected.feed("riot-client: null"));
  CHECK(!rejected.feed("riot-client:\n  token"));
  CHECK(!rejected.feed("riot-client: null"));
  CHECK(rejected.feed("riot-client: null"));
  CHECK(actions::patchline({{"associated_client", {{"E:/Riot Games/VALORANT/live/", "x"}}}}, "valorant") == "live");
  CHECK(actions::patchline({{"associated_client", {{"E:/VALORANT/pbe --x/", "x"}}}}, "valorant") == "pbex");
  CHECK(actions::patchline(json(), "valorant") == "live");
}

static void drawingTests() {
  view::State titled = view::demo();
  CHECK(view::windowTitle(titled, 0.0, true).size() == brandUpper().size());
  CHECK(view::windowTitle(titled, 60.0, true) == brandUpper());
  CHECK(view::windowTitle(titled, 0.0, false).find(brandUpper() + "  |  TenZ  |  store ") != std::string::npos);
  titled.status = "Fetching";
  CHECK(view::windowTitle(titled, 0.0, false).ends_with("|  Fetching"));
  // Sent by the terminal at startup; it used to skip the intro.
  CHECK(!view::isKeypress("\x1bP0$r\x1b\\"));
  CHECK(!view::isKeypress("\x1b[12;40R"));
  CHECK(view::isKeypress("q") && view::isKeypress("\r") && view::isKeypress("\x1b") && view::isKeypress("\x1b[A"));
  int filled = 0;
  CHECK(fx::thinBar(0.5, 10, filled).size() == 10 && filled == 5);
  CHECK(fx::thinBar(2.0, 4, filled) == U"━━━━");
  CHECK(fx::glint(3, 5) == 3 && fx::glint(7, 5) == -1 && fx::glint(3, 0) == -1);

  const auto themes = fx::loadThemes("no-such-folder");
  CHECK(themes.size() == 13);
  fx::Canvas canvas;
  for (const auto& theme : themes) {
    fx::Startup startup(theme);
    for (auto [w, h] : {std::pair{1, 1}, {20, 5}, {60, 20}, {200, 60}})
      for (double t = 0; t < fx::LONGEST; t += 0.37) {
        startup.draw(canvas, w, h, t, {{U"! ", U"step", fx::WHITE}});
        fx::Canvas next;
        next.reset(w, h, theme.back);
        next.put(0, 0, U'x', theme.text);
        fx::Canvas half = canvas, done = canvas, start = canvas;
        fx::transition(start, next, 0, theme);
        fx::transition(half, next, 0.5, theme);
        fx::transition(done, next, 1, theme);
        for (size_t n = 0; n < canvas.cells.size(); ++n)
          CHECK(start.cells[n].glyph == canvas.cells[n].glyph && done.cells[n].glyph == next.cells[n].glyph);
      }
  }
  view::State state = view::demo();
  for (auto modal : {view::Modal::None, view::Modal::Add, view::Modal::Help, view::Modal::Confirm, view::Modal::Wish,
                     view::Modal::Theme, view::Modal::Settings})
    for (auto page : {view::Page::Main, view::Page::Night, view::Page::Bundle, view::Page::Stores})
      for (auto [w, h] : {std::pair{0, 0}, {1, 1}, {40, 12}, {200, 60}}) {
        state.modal = modal, state.page = page;
        for (double age : {0.0, 0.1, 10.0}) {
          state.age = state.modalAge = state.toastAge = age;
          state.clock = age * 7;
          view::draw(canvas, w, h, state, themes[0]);
        }
      }
}

// The old Windows console draws a box for anything its font lacks, so only Consolas characters are allowed.
static void glyphTests() {
  std::set<char32_t> used;
  fx::Canvas canvas;
  auto collect = [&] {
    for (const auto& cell : canvas.cells) used.insert(cell.glyph);
  };
  for (const auto& theme : fx::loadThemes("no-such-folder")) {
    fx::Startup startup(theme);
    for (double t = 0; t < fx::LONGEST; t += 0.1) {
      startup.draw(canvas, 120, 40, t, {{U"! ", U"step", fx::WHITE}});
      collect();
    }
    view::State state = view::demo();
    for (int frame = 0; frame < 40; ++frame) {
      state.clock = frame / 12.0, state.status = frame % 2 ? "Working" : "";
      state.tab = frame % 3, state.page = static_cast<view::Page>(frame / 3 % 4);
      state.modal = static_cast<view::Modal>(frame % 11);
      view::draw(canvas, 120, 40, state, theme);
      collect();
    }
  }
  HDC dc = CreateCompatibleDC(nullptr);
  HFONT font = CreateFontW(16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Consolas");
  SelectObject(dc, font);
  for (char32_t c : used) {
    const wchar_t wide = static_cast<wchar_t>(c);
    WORD index = 0;
    GetGlyphIndicesW(dc, &wide, 1, &index, GGI_MARK_NONEXISTING_GLYPHS);
    if (c > 0xFFFF || index == 0xFFFF) ++failures, printf("FAIL: Consolas has no U+%04X\n", static_cast<unsigned>(c));
  }
  DeleteObject(font);
  DeleteDC(dc);
}

int main() {
  const fs::path root = fs::temp_directory_path() / "altr-tests";
  fs::remove_all(root);
  try {
    cryptoTests();
    storeTests(root);
    riotTests();
    wishTests();
    statsLinkTests();
    titleTests();
    streamerTests();
    centredLogoTests();
    brandTests();
    featureTests();
    sceneTests();
    sweepTests();
    clickTests();
    lockerWishTests();
    savedStoreTests(root);
    actionTests();
    drawingTests();
    glyphTests();
  } catch (const std::exception& error) {
    ++failures;
    printf("FAIL: %s\n", error.what());
  }
  fs::remove_all(root);
  printf("%d failure(s)\n", failures);
  return failures ? 1 : 0;
}
