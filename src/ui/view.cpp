#include "view.hpp"
#include "brand.hpp"
#include "win.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace view {
using actions::Account;
using fx::RGB;

std::vector<const Account*> State::visible() const {
  std::vector<const Account*> out;
  const std::string needle = win::lower(filter);
  for (const auto& a : accounts)
    if (win::lower(a.label + " " + a.accountName).find(needle) != std::string::npos) out.push_back(&a);
  auto tier = [](const Account* a) {
    for (int n = 27; n >= 3; --n)
      if (riot::rankName(n) == a->shop.rank) return n;
    return -1;
  };
  std::stable_sort(out.begin(), out.end(), [&](const Account* a, const Account* b) {
    if (a->active != b->active) return a->active;
    if (sort == 1) return win::lower(a->label) < win::lower(b->label);
    if (sort == 2) return a->shop.level > b->shop.level;
    if (sort == 3) return tier(a) > tier(b);
    return false;
  });
  return out;
}

const Account* State::current() const {
  const auto list = visible();
  for (const Account* a : list)
    if (a->label == selected) return a;
  return list.empty() ? nullptr : list.front();
}

namespace {
std::string lower(std::string text) {
  for (char& c : text) c = (char)std::tolower((unsigned char)c);
  return text;
}
}  // namespace

bool wished(const std::vector<std::string>& wishlist, const std::string& name) {
  const std::string in = lower(name);
  return std::any_of(wishlist.begin(), wishlist.end(),
                     [&](const std::string& entry) { return in.find(lower(entry)) != std::string::npos; });
}

bool toggleWish(std::vector<std::string>& wishlist, const std::string& entry) {
  if (std::erase_if(wishlist, [&](const std::string& other) { return lower(other) == lower(entry); })) return false;
  wishlist.push_back(entry);
  return true;
}

std::string penaltyLeft(const riot::Penalty& penalty, long long now) {
  const long long left = penalty.ends - now;
  if (penalty.ends && left <= 0 && penalty.games <= 0) return "";
  std::string out;
  if (penalty.ends && left > 0) {
    const long long minutes = (left + 59999) / 60000, days = minutes / 1440, hours = minutes / 60 % 24;
    out = (days    ? std::to_string(days) + "d " + std::to_string(hours) + "h"
           : hours ? std::to_string(hours) + "h " + std::to_string(minutes % 60) + "m"
                   : std::to_string(minutes) + "m") +
          " left";
  }
  if (penalty.games > 0) out += (out.empty() ? "" : "  ·  ") + std::to_string(penalty.games) + " game(s) to go";
  return out.empty() ? "no end time" : out;
}

std::string penaltyText(const riot::Shop& shop, long long now) {
  std::string first;
  int active = 0;
  for (const auto& penalty : shop.penalties) {
    const std::string left = penaltyLeft(penalty, now);
    if (penalty.warning || left.empty()) continue;
    if (!active++) first = penalty.kind + "  ·  " + left;
  }
  return active > 1 ? first + "  (+" + std::to_string(active - 1) + " more below)" : first;
}
std::vector<std::string> ratingChart(const std::vector<riot::RankUpdate>& games) {
  if (games.empty()) return {};
  // shortcut: Immortal and above count RR past 100, so a promotion there looks like a jump; map tiers if it matters.
  auto value = [](const riot::RankUpdate& g) { return g.tier * 100 + g.rr; };
  int low = value(games.front()), high = low;
  for (const auto& g : games) low = std::min(low, value(g)), high = std::max(high, value(g));
  std::vector<std::string> rows(5);
  for (const auto& g : games) {
    const int height = 1 + (value(g) - low) * 9 / std::max(high - low, 1);  // 1..10 half rows
    for (int r = 0; r < 5; ++r) {
      const int floor = (4 - r) * 2;
      rows[r] += height >= floor + 2 ? "██ " : height == floor + 1 ? "▄▄ " : "   ";
    }
  }
  return rows;
}

std::string nextQueue(const std::string& queue) {
  return queue == "competitive" ? "unrated"
         : queue == "unrated"   ? "swiftplay"
         : queue == "swiftplay" ? "all"
                                : "competitive";
}

std::string trackerUrl(const std::string& riotId) {
  const size_t hash = riotId.rfind('#');
  if (hash == std::string::npos || hash == 0 || hash + 1 == riotId.size()) return "";
  // The name comes from the network, so everything but letters and digits is percent-encoded.
  auto encode = [](const std::string& part) {
    std::string out;
    for (unsigned char c : part) {
      if (c < 128 && std::isalnum(c)) {
        out += (char)c;
      } else {
        char hex[4];
        snprintf(hex, sizeof(hex), "%%%02X", c);
        out += hex;
      }
    }
    return out;
  };
  return "https://tracker.gg/valorant/profile/riot/" + encode(riotId.substr(0, hash)) + "%23" +
         encode(riotId.substr(hash + 1)) + "/overview";
}

std::string ago(long long then, long long now) {
  const long long minutes = std::max(0LL, now - then) / 60000;
  if (minutes < 1) return "just now";
  if (minutes < 60) return std::to_string(minutes) + "m ago";
  if (minutes < 48 * 60) return std::to_string(minutes / 60) + "h ago";
  return std::to_string(minutes / 1440) + "d ago";
}

std::string storeCountdown(long long now) {
  const long long left = 86400 - (now / 1000) % 86400;
  char text[16];
  snprintf(text, sizeof(text), "%02lld:%02lld:%02lld", left / 3600, left / 60 % 60, left % 60);
  return text;
}

namespace {
struct Painter {
  fx::Canvas& c;
  const State& s;
  const fx::Theme& t;
  std::vector<Zone>* zones = nullptr;

  void zone(int x, int y, int w, int h, const std::string& key, const std::string& account = {}) {
    if (zones) zones->push_back({x, y, w, h, key, account});
  }

  int text(int x, int y, const std::string& value, RGB color, int width = 1000) {
    std::u32string wide = fx::widen(mask(s, value));
    if (width <= 0) return 0;
    if ((int)wide.size() > width) wide = wide.substr(0, width - 1) + U"…";
    for (size_t n = 0; n < wide.size(); ++n) c.put(x + (int)n, y, wide[n], color);
    return (int)wide.size();
  }
  void right(int end, int y, const std::string& value, RGB color) {
    text(end - (int)fx::widen(mask(s, value)).size(), y, value, color);
  }

  void bar(int x, int y, int width, double fraction, RGB color, bool moving) {
    int filled = 0;
    const std::u32string cells = fx::thinBar(fraction, width, filled);
    const int lit = moving && s.motion ? fx::glint(s.frame, filled) : -1;
    for (int n = 0; n < (int)cells.size(); ++n)
      c.put(x + n, y, cells[n], n == lit ? fx::mix(color, fx::WHITE, 0.75) : cells[n] == U'─' ? t.track : color);
  }

  double grow(double seconds = 0.6) const { return fx::ease(s.age / seconds); }  // for counting up
  int counted(int value) const { return (int)std::lround(value * grow()); }

  void box(int x, int y, int w, int h, RGB color, const std::string& title = {}, const std::string& note = {}) {
    if (w < 2 || h < 2) return;
    for (int n = 1; n < w - 1; ++n) c.put(x + n, y, U'─', color), c.put(x + n, y + h - 1, U'─', color);
    for (int n = 1; n < h - 1; ++n) c.put(x, y + n, U'│', color), c.put(x + w - 1, y + n, U'│', color);
    c.put(x, y, U'╭', color), c.put(x + w - 1, y, U'╮', color);
    c.put(x, y + h - 1, U'╰', color), c.put(x + w - 1, y + h - 1, U'╯', color);
    if (!title.empty()) text(x + 2, y, " " + title + " ", t.accent, w - 4);
    if (!note.empty() && (int)(title.size() + note.size()) + 8 < w) right(x + w - 2, y, " " + note + " ", t.dim);
  }

  // A panel frame whose top edge carries a slow run of the theme's colours.
  void panel(int x, int y, int w, int h, const std::string& title, const std::string& note = {}) {
    box(x, y, w, h, fx::mix(t.track, t.accent, 0.18), title, note);
    if (!s.motion) return;
    for (int n = 1; n < w - 1; ++n)
      if (x + n < c.w && y < c.h && c.at(x + n, y).glyph == U'─')
        c.at(x + n, y).color = fx::mix(t.track, fx::hue(t, n / 90.0 - s.clock * 0.08), 0.55);
  }

  // Faint theme weather in the empty space of a region.
  void weather(int x0, int y0, int x1, int y1) {
    const int w = x1 - x0, h = y1 - y0;
    if (s.motion < 2 || w <= 0 || h <= 0) return;
    for (int n = 0; n < w * h / 45; ++n) {
      const double speed = 0.35 + (n * 13 % 10) / 12.0;
      const double fall = std::fmod(n * 7.31 + s.clock * speed * t.fall, h);
      const int x = x0 + (int)((n * 37 + (n * n) % 11) % w), y = y0 + (int)(fall < 0 ? fall + h : fall);
      if (x < 0 || y < 0 || x >= c.w || y >= c.h || c.at(x, y).glyph != U' ') continue;
      const char32_t glyph = t.weather.empty() ? U'·' : t.weather[n % t.weather.size()];
      c.put(x, y, glyph, fx::mix(t.back, fx::hue(t, n / 17.0), 0.22 + 0.12 * std::sin(s.clock + n)));
    }
  }

  RGB dot(const Account& a) const {
    if (a.active) return t.good;
    const bool trouble = a.login == "expired" || a.login == "missing";
    if (trouble && s.motion && s.frame % 4 >= 2) return fx::mix(t.bad, t.back, 0.55);
    return trouble ? t.bad : t.dim;
  }

  RGB tierColor(const std::string& color) const { return color.empty() ? t.text : fx::hex(color); }

  static std::string price(int value) { return value < 0 ? "-" : std::to_string(value) + " VP"; }

  // How long the selected account's API token has left, out of the hour Riot gives it.
  void token(int from, int to) {
    const Account* a = s.current();
    const int width = std::min(to - from - 14, 28);
    if (!a || !a->expiresAt || width < 8) return;
    const long long left = std::max(0LL, a->expiresAt - s.now) / 1000;
    const RGB color = left == 0 ? t.bad : left < 600 ? t.warn : t.good;
    text(from, 0, "token", t.dim);
    bar(from + 6, 0, width, left / 3600.0, color, true);
    char time[24] = "expired";
    if (left) snprintf(time, sizeof(time), "%02lld:%02lld", left / 60, left % 60);
    text(from + 7 + width, 0, time, color);
  }

  void header() {
    const std::u32string mark = U"▼▲ " + fx::widen(brandUpper());
    const int after = 1 + (int)mark.size();  // everything to the right moves with the name's length
    for (size_t n = 0; n < mark.size(); ++n)
      c.put(1 + (int)n, 0, mark[n], s.motion ? fx::hue(t, n / 24.0 - s.clock * 0.12) : t.accent);
    const RGB led = s.live ? fx::mix(t.good, t.back, s.motion ? 0.25 + 0.25 * std::sin(s.clock * 3) : 0) : t.dim;
    c.put(after + 3, 0, s.live ? U'●' : U'○', led);
    text(after + 5, 0, s.live ? "Riot session active" : "Riot session standby", s.live ? t.good : t.dim);
    const std::string countdown = storeCountdown(s.now);
    right(c.w - 1, 0, countdown, t.accent);
    right(c.w - 2 - (int)countdown.size(), 0, "store resets", t.dim);
    token(std::max(40, after + 29), c.w - 24 - (int)countdown.size());
    for (int x = 0; x < c.w; ++x) c.put(x, 1, U'━', t.track);
    if (!s.status.empty() && s.motion) {  // a fading pulse while work is in progress
      const int at = (int)(s.clock * 30) % (c.w + 24);
      for (int n = 0; n < 16; ++n) c.put(at - n, 1, U'━', fx::mix(fx::hue(t, s.clock * 0.3), t.track, n / 16.0));
    }
  }

  // One row of key hints: the key on a solid chip, what it does beside it.
  void hints(int y, const char* group, std::initializer_list<std::pair<const char*, const char*>> keys) {
    int x = 1 + text(1, y, group, t.dim);
    for (const auto& [key, action] : keys) {
      const std::string chip = std::string(" ") + key + " ";
      const int need = (int)(chip.size() + std::string(action).size()) + 1;
      if (x + need >= c.w) break;
      zone(x, y, need + 1, 1, std::string(1, (char)std::tolower((unsigned char)key[0])));
      for (int n = 0; n < (int)chip.size(); ++n) c.at(x + n, y).bg = t.accent;
      x += text(x, y, chip, t.back);
      x += text(x + 1, y, action, t.text) + 4;
    }
  }

  void footer() {
    hints(c.h - 2, "ACCOUNT  ",
          {{"S", "switch"}, {"P", "play"}, {"R", "refresh"}, {"A", "add"}, {"E", "rename"}, {"X", "delete"}});
    hints(
        c.h - 1, "VIEW     ",
        {{"L", "all stores"}, {"W", "wishlist"}, {"V", "theme"}, {"T", "settings"}, {"?", "all keys"}, {"Q", "quit"}});
    const int slide = (int)std::lround(-18 * (1 - fx::ease(s.toastAge / 0.3)));
    if (!s.status.empty()) {
      c.put(1, c.h - 3, s.motion ? U"|/-\\"[(int)(s.clock * 8) % 4] : U'*', t.warn);
      text(3, c.h - 3, s.status, t.warn, c.w - 4);
    } else if (!s.toast.empty()) {
      c.put(1 + slide, c.h - 3, U'▌', s.warn ? t.warn : t.good);
      text(3 + slide, c.h - 3, s.toast, s.warn ? t.warn : t.text, c.w - 4);
    }
  }

  // A saved copy from before the daily reset no longer says what is on sale today.
  bool dailyCurrent(const Account& a) const { return !a.fetchedAt || a.fetchedAt / 86400000 == s.now / 86400000; }

  bool hasWish(const Account& a) const {
    auto any = [&](const std::vector<riot::Item>& items) {
      return std::any_of(items.begin(), items.end(), [&](const riot::Item& i) { return wished(s.wishlist, i.name); });
    };
    if ((dailyCurrent(a) && any(a.shop.daily)) || any(a.shop.night)) return true;
    return std::any_of(a.shop.bundles.begin(), a.shop.bundles.end(), [&](const auto& b) { return any(b.items); });
  }

  // Every account's store in a grid; the grid scrolls to keep the selected account in view.
  void stores(int bottom) {
    panel(0, 2, c.w, bottom - 2, "ALL STORES", "Up/Down account · Esc back");
    zone(0, 2, c.w, 1, "esc");
    const auto list = s.visible();
    const Account* now = s.current();
    const int columns = std::max(1, (c.w - 2) / 38), width = (c.w - 2) / columns, tall = 8;
    const int rows = std::max(1, (bottom - 4) / tall);
    int index = 0;
    for (size_t n = 0; n < list.size(); ++n)
      if (list[n] == now) index = (int)n;
    const int first = std::max(0, index / columns - rows + 1);
    for (size_t n = (size_t)first * columns; n < list.size(); ++n) {
      const Account& a = *list[n];
      const int x = 1 + (int)n % columns * width, y = 3 + ((int)n / columns - first) * tall;
      if (y + 1 >= bottom - 1) break;
      zone(x, y, width, tall, "", a.label);
      box(x, y, width, std::min(tall, bottom - 1 - y), &a == now ? t.accent : hasWish(a) ? t.special : t.track);
      text(x + 2, y, " " + a.label + (hasWish(a) ? " ♥ " : " "), &a == now ? t.accent : t.text, width - 4);
      std::vector<Line> lines;
      if (!a.ready)
        lines = {{a.error.empty() ? "Loading..." : "No saved store yet.", "", t.dim},
                 {a.error.empty() ? "" : "Switch to it once to fetch one.", "", t.dim}};
      else {
        for (const auto& item : a.shop.daily) {
          const bool want = dailyCurrent(a) && wished(s.wishlist, item.name);
          lines.push_back({(want ? "♥ " : "") + item.name, price(item.price),
                           want              ? t.special
                           : dailyCurrent(a) ? tierColor(item.color)
                                             : t.dim});
        }
        for (const auto& item : a.shop.night)
          if (wished(s.wishlist, item.name)) lines.push_back({"♥ NIGHT " + item.name, price(item.price), t.special});
        const std::string age = a.fetchedAt ? "fetched " + ago(a.fetchedAt, s.now) : "live";
        lines.push_back({dailyCurrent(a) ? age : "OLD, " + age, "", dailyCurrent(a) ? t.dim : t.warn});
      }
      for (int k = 0; k < (int)lines.size() && k < tall - 2 && y + 1 + k < bottom - 2; ++k) {
        const Line& line = lines[k];
        const int price_ = (int)fx::widen(line.right).size();
        text(x + 2, y + 1 + k, line.left, line.color, width - 5 - price_);
        if (price_) right(x + width - 2, y + 1 + k, line.right, t.text);
      }
    }
  }

  void accounts(int width, int bottom) {
    panel(0, 2, width, bottom - 2, "ACCOUNTS", std::string("by ") + SORTS[s.sort]);
    int y = 3;
    zone(0, 2, width, bottom - 2, "list");
    zone(0, 2, width, 1, "o");
    if (!s.filter.empty()) text(2, y++, "/" + s.filter, t.accent, width - 3);
    const auto list = s.visible();
    const Account* now = s.current();
    size_t index = 0, before = 0;
    for (size_t n = 0; n < list.size(); ++n) {
      if (list[n] == now) index = n;
      if (list[n]->label == s.previous) before = n;
    }
    const size_t rows = std::max(1, (bottom - 1 - y) / 2);
    const size_t first = index >= rows ? index - rows + 1 : 0;
    // The highlight glides from the previous row to the new one.
    if (!list.empty()) {
      const double from = before >= first && before < first + rows ? (double)before : (double)index;
      const int at = y + (int)std::lround((from + (index - from) * fx::ease(s.age / 0.18) - first) * 2);
      for (int row = at; row < std::min(at + 2, bottom - 1); ++row) {
        c.fill(1, row, width - 2, t.track);
        c.put(1, row, U'▌', t.accent);
      }
    }
    for (size_t n = first; n < list.size() && y + 1 < bottom - 1; ++n, y += 2) {
      const Account& a = *list[n];
      const bool selected = list[n] == now;
      zone(1, y, width - 2, 2, "", a.label);
      text(3, y, (hasWish(a) ? "♥ " : "") + a.label, selected ? t.accent : hasWish(a) ? t.special : t.text, width - 14);
      if (a.login == "expired")
        right(width - 4, y, "EXPIRED", t.bad);
      else if (a.login == "missing")
        right(width - 4, y, "NO LOGIN", t.bad);
      else if (!penaltyText(a.shop, s.now).empty())
        right(width - 4, y, "PENALTY", t.bad);
      else if (a.login == "unknown")
        right(width - 4, y, "CHECK", t.warn);
      c.put(width - 3, y, a.active ? U'●' : U'○', dot(a));
      std::string line = a.shop.rank.empty() ? "Unranked" : a.shop.rank;
      if (a.shop.level >= 0) line += "  LV " + std::to_string(a.shop.level);
      text(3, y + 1, line, t.dim, width - 5);
    }
  }

  void overview(const Account& a, int x, int width) {
    std::string line = a.label;
    if (!a.accountName.empty()) line += "  " + a.accountName;
    text(x, 3, line, t.accent, width);
    std::string facts = a.shop.rank.empty() ? "Unranked" : a.shop.rank;
    if (a.shop.rr >= 0) facts += " " + std::to_string(counted(a.shop.rr)) + " RR";
    if (a.shop.level >= 0) facts += "  ·  Level " + std::to_string(counted(a.shop.level));
    if (auto it = s.lockers.find(a.label); it != s.lockers.end() && it->second.wallet)
      facts += "  ·  " + std::to_string(counted(it->second.vp)) + " VP  " + std::to_string(counted(it->second.rp)) +
               " RP  " + std::to_string(counted(it->second.kc)) + " KC";
    text(x, 4, facts, t.text, width);
    if (a.shop.rr >= 0) bar(x, 5, std::min(width, 40), a.shop.rr / 100.0 * grow(0.9), t.accent, true);
    if (const std::string penalty = penaltyText(a.shop, s.now); !penalty.empty())
      text(x, 6, "! " + penalty, t.bad, width);
  }

  struct Line {
    std::string left, right;
    RGB color;
    std::string key = {};
  };

  void list(const std::vector<Line>& lines, int x, int y, int width, int bottom) {
    const int rows = bottom - y;
    if (rows <= 0) return;
    const int first = std::clamp(s.scroll, 0, std::max(0, (int)lines.size() - rows));
    for (int n = first; n < (int)lines.size() && y < bottom; ++n, ++y) {
      const Line& line = lines[n];
      const int room = width - (int)fx::widen(line.right).size() - 2;
      if (!line.key.empty()) zone(x, y, width, 1, line.key);
      const int used = text(x, y, line.left, line.color, room);
      if (line.right.empty()) continue;
      for (int d = x + used + 1; d < x + room + 1; ++d) c.put(d, y, U'·', t.track);
      right(x + width, y, line.right, t.text);
    }
    if ((int)lines.size() > rows) right(x + width, bottom, "PgUp/PgDn", t.dim);
  }

  std::vector<Line> store(const Account& a) const {
    std::vector<Line> out{{"DAILY STORE", storeCountdown(s.now), t.dim}};
    if (a.fetchedAt) {  // a saved copy: say how old, and whether the daily reset has passed since
      const bool outdated = a.fetchedAt / 86400000 != s.now / 86400000;
      out[0] = {outdated ? "OLD STORE (before the daily reset)" : "SAVED STORE", "fetched " + ago(a.fetchedAt, s.now),
                outdated ? t.warn : t.dim};
    }
    for (const auto& item : a.shop.daily)
      out.push_back({(wished(s.wishlist, item.name) ? "♥ "
                      : item.tier.empty()           ? ""
                                                    : "♦ ") +
                         item.name,
                     price(item.price), wished(s.wishlist, item.name) ? t.special : tierColor(item.color)});
    if (!a.shop.night.empty())
      out.push_back({"", "", t.text}), out.push_back({"NIGHT MARKET OPEN  [M]", "", t.special, "m"});
    if (!a.shop.bundles.empty()) {
      if (a.shop.night.empty()) out.push_back({"", "", t.text});
      for (const auto& bundle : a.shop.bundles)
        out.push_back({"BUNDLE  " + bundle.name + "  [B]", price(bundle.price), t.warn, "b"});
    }
    bool heading = false;
    for (const auto& penalty : a.shop.penalties) {
      const std::string left = penaltyLeft(penalty, s.now);
      if (left.empty()) continue;
      if (!heading) out.push_back({"", "", t.text}), out.push_back({"PENALTIES", "", t.dim}), heading = true;
      out.push_back({penalty.kind, left, penalty.warning ? t.warn : t.bad});
    }
    if (a.fetchedAt)
      out.push_back({"", "", t.text}),
          out.push_back({"Press S to switch to this account and refresh it.", "", t.dim, "s"});
    return out;
  }

  void cards(const Account& a, int x, int y, int width, int bottom) {
    std::vector<Line> rest = store(a);
    const int count = (int)a.shop.daily.size(), card = (width - 1) / 2, tall = (count + 1) / 2 * 4;
    const int extras = (int)rest.size() - count - 1;
    if (card < 22 || y + 1 + tall + extras > bottom) return list(rest, x, y, width, bottom);
    list({rest.front()}, x, y, width, bottom);
    for (int n = 0; n < count; ++n) {
      const riot::Item& item = a.shop.daily[n];
      const int left = x + n % 2 * (card + 1), top = y + 1 + n / 2 * 4;
      const RGB color = tierColor(item.color);
      const bool want = wished(s.wishlist, item.name);
      box(left, top, card, 4, want ? t.special : fx::mix(t.back, color, 0.65));
      if (want) text(left + 2, top, " ♥ WISHLIST ", t.special, card - 4);
      text(left + 2, top + 1, item.name, color, card - 4);
      text(left + 2, top + 2, price(item.price), t.text, card - 4);
      if (!item.tier.empty()) right(left + card - 2, top + 2, "♦ " + item.tier, fx::mix(t.back, color, 0.8));
      if (s.motion == 2) {  // a glint runs along each card's top edge in turn
        const int lit = (int)(s.clock * 22 + n * card / 2) % (card * 3);
        for (int k = 0; k < 4; ++k)
          if (lit - k > 0 && lit - k < card - 1 && left + lit - k < c.w && top < c.h)
            c.at(left + lit - k, top).color = fx::mix(color, fx::WHITE, 0.6 - k * 0.15);
      }
    }
    rest.erase(rest.begin(), rest.begin() + count + 1);
    list(rest, x, y + 1 + tall, width, bottom);
  }

  std::vector<Line> locker(const riot::Locker& l) const {
    std::vector<Line> out{{l.card + (l.title.empty() ? "" : "  ·  " + l.title), "", t.text},
                          {std::to_string(l.skins.size()) + " skins  " + std::to_string(l.buddies) + " buddies  " +
                               std::to_string(l.sprays) + " sprays  " + std::to_string(l.cards) + " cards  " +
                               std::to_string(l.titles) + " titles",
                           "", t.dim},
                          {"LOADOUT", "", t.dim}};
    for (const auto& gun : l.guns) {
      const bool want = wished(s.wishlist, gun.skin);
      out.push_back({gun.weapon, (want ? "♥ " : "") + (gun.skin.empty() ? std::string("Standard") : gun.skin),
                     want ? t.special : tierColor(gun.color)});
    }
    out.push_back({"SKINS", "", t.dim});
    for (const auto& skin : l.skins) {
      const bool want = wished(s.wishlist, skin.name);
      out.push_back({(skin.equipped ? "● " : "  ") + std::string(want ? "♥ " : "") + skin.name,
                     skin.levels > 1 ? "Lv " + std::to_string(skin.level) + "/" + std::to_string(skin.levels) : "",
                     want ? t.special : tierColor(skin.color)});
    }
    out.push_back({"AGENTS", "", t.dim});
    for (const auto& agent : l.agents)
      out.push_back({agent.name, agent.owned ? agent.role : "Locked", agent.owned ? t.text : t.dim});
    return out;
  }

  std::vector<Line> stats(const riot::Stats& st) const {
    char line[160];
    std::vector<Line> out{
        {"LAST " + std::to_string(st.matches.size()) + " · " + st.queue + "  [U] queue", "", t.dim, "u"},
        {"Full profile on tracker.gg  [F]", "", t.accent, "f"}};
    snprintf(line, sizeof(line), "%d W  %d L   win %s   K/D %.2f   KDA %.2f", st.wins, st.losses,
             st.winRate < 0 ? "-" : (std::to_string(st.winRate) + "%").c_str(), st.kd, st.kda);
    out.push_back({line, "", t.text});
    snprintf(line, sizeof(line), "ACS %d   ADR %d   headshots %d%%   peak %s", st.acs, st.adr, st.hs,
             st.peak.empty() ? "-" : st.peak.c_str());
    out.push_back({line, "", t.text});
    if (!st.ratings.empty()) {
      int total = 0;
      std::string recent;
      for (const auto& g : st.ratings) total += g.earned;
      for (size_t n = 0; n < st.ratings.size() && n < 8; ++n) {
        const int earned = st.ratings[st.ratings.size() - 1 - n].earned;
        recent += (earned > 0 ? "+" : "") + std::to_string(earned) + "  ";
      }
      out.push_back({"RANK RATING · last " + std::to_string(st.ratings.size()) + " ranked",
                     (total > 0 ? "+" : "") + std::to_string(total) + " RR", t.dim});
      for (const auto& row : ratingChart(st.ratings)) out.push_back({row, "", t.accent});
      out.push_back({"newest  " + recent, "", t.text});
    }
    for (const auto* group : {&st.agents, &st.maps}) {
      out.push_back({group == &st.agents ? "AGENTS" : "MAPS", "", t.dim});
      for (const auto& row : *group) {
        snprintf(line, sizeof(line), "%2d games  %3d%%  K/D %.2f  ACS %d", row.games, row.winRate, row.kd, row.acs);
        out.push_back({row.name, line, t.text});
      }
    }
    out.push_back({"MATCHES", "", t.dim});
    for (const auto& m : st.matches) {
      snprintf(line, sizeof(line), "%d/%d/%d  ACS %d  %d-%d", m.kills, m.deaths, m.assists, m.acs, m.teamRounds,
               m.enemyRounds);
      out.push_back({std::string(m.draw  ? "="
                                 : m.won ? "W"
                                         : "L") +
                         "  " + m.map + " · " + m.agent,
                     line,
                     m.draw  ? t.dim
                     : m.won ? t.good
                             : t.bad});
    }
    return out;
  }

  void details(int x, int width, int bottom) {
    const Account* a = s.current();
    if (!a) {
      text(x, 3, s.accounts.empty() ? "No accounts saved. Press A to add one." : "No account matches the filter.",
           t.dim, width);
      return;
    }
    overview(*a, x, width);
    const char* tabs[] = {" 1 STORE ", " 2 LOCKER ", " 3 STATS "};
    int starts[3], at = x;
    for (int n = 0; n < 3; ++n) {
      starts[n] = at;
      zone(at, 7, (int)std::string(tabs[n]).size(), 2, std::to_string(n + 1));
      if (n == s.tab)
        for (int k = 0; k < (int)std::string(tabs[n]).size() && at + k < c.w && 7 < bottom - 1; ++k)
          c.at(at + k, 7).bg = t.accent;
      at += text(at, 7, tabs[n], n == s.tab ? t.back : t.dim) + 1;
    }
    for (int k = 0; k < width; ++k) c.put(x + k, 8, U'─', t.track);
    const double slid = fx::ease(s.age / 0.2);
    const int under = (int)std::lround(starts[s.previousTab] + (starts[s.tab] - starts[s.previousTab]) * slid);
    for (int k = 0; k < (int)std::string(tabs[s.tab]).size(); ++k) c.put(under + k, 8, U'━', t.accent);

    const auto l = s.lockers.find(a->label);
    const auto st = s.stats.find(a->label);
    std::string note;
    bool waiting = false;
    if (!a->ready)
      note = a->error, waiting = a->error.empty();
    else if (s.tab == 0)
      cards(*a, x, 9, width, bottom - 1);
    else if (s.tab == 1 && l != s.lockers.end())
      list(locker(l->second), x, 9, width, bottom - 2);
    else if (s.tab == 2 && st != s.stats.end())
      list(stats(st->second), x, 9, width, bottom - 2);
    else if (!s.detailError.empty())
      note = s.detailError + "  (R to retry)";
    else
      waiting = true;
    for (int y = 9; !note.empty() && y < bottom - 1; ++y) {  // wrap long messages
      text(x, y, note.substr(0, std::max(width, 1)), t.warn, width);
      note.erase(0, std::max(width, 1));
    }
    // Placeholder rows shimmer until the data arrives.
    for (int row = 0; waiting && row < 4 && 9 + row * 2 < bottom - 1; ++row) {
      const int length = width * (8 - row) / 9;
      for (int k = 0; k < length; ++k) {
        const double wave = s.motion ? 0.5 + 0.5 * std::sin(k / 5.0 - s.clock * 7 + row) : 0;
        c.put(x + k, 9 + row * 2, U'▬', fx::mix(t.track, t.accent, wave * 0.35));
      }
    }
    weather(x, 9, x + width, bottom - 1);
  }

  void market(int bottom) {
    const Account* a = s.current();
    if (!a) return;
    std::vector<Line> lines;
    if (s.page == Page::Night) {
      panel(0, 2, c.w, bottom - 2, "NIGHT MARKET  " + a->label, "Esc back");
      for (const auto& item : a->shop.night)
        lines.push_back({item.name + (item.discount >= 0 ? "  -" + std::to_string(item.discount) + "%" : ""),
                         std::to_string(item.original) + " → " + price(item.price), tierColor(item.color)});
    } else if (!a->shop.bundles.empty()) {
      const int count = (int)a->shop.bundles.size();
      const auto& b = a->shop.bundles[((s.bundle % count) + count) % count];
      panel(0, 2, c.w, bottom - 2, "BUNDLE  " + b.name,
            count > 1 ? "[ ] next of " + std::to_string(count) : "Esc back");
      for (const auto& item : b.items)
        lines.push_back(
            {(wished(s.wishlist, item.name) ? "♥ " : "") + item.name + (item.included ? "  (included)" : ""),
             price(item.price), wished(s.wishlist, item.name) ? t.special : tierColor(item.color)});
      lines.push_back({"", "", t.text});
      lines.push_back({"Total" + (b.discount >= 0 ? "  -" + std::to_string(b.discount) + "%" : std::string()),
                       price(b.price), t.accent});
    }
    zone(0, 2, c.w, 1, s.page == Page::Bundle && a->shop.bundles.size() > 1 ? "]" : "esc");
    if (lines.empty()) lines.push_back({"Nothing on sale here.", "", t.dim});
    list(lines, 2, 4, c.w - 4, bottom - 2);
    weather(2, 4, c.w - 2, bottom - 1);
  }

  void modal() {
    if (s.modal == Modal::None) return;
    if (zones) zones->clear();
    std::vector<std::string> lines;
    std::string title;
    int rows = 0, shift = 0;  // selectable lines at the top, and how far a long list has scrolled
    switch (s.modal) {
      case Modal::Theme: {
        title = "THEME";
        const int count = (int)s.themes.size();
        rows = std::max(1, std::min(count, c.h - 8));
        shift = std::clamp(s.cursor - rows / 2, 0, std::max(0, count - rows));
        for (int n = shift; n < std::min(count, shift + rows); ++n)
          lines.push_back((n == s.cursor ? "› " : "  ") + s.themes[n]);
        lines.insert(lines.end(), {"", "Up/Down preview", "Enter keep · Esc cancel"});
        break;
      }
      case Modal::Settings: {
        title = "SETTINGS";
        const std::pair<const char*, std::string> entries[] = {
            {"Theme", s.themes.empty() ? "" : s.themes[s.theme]},
            {"Animation", s.motion == 2   ? "full"
                          : s.motion == 1 ? "subtle"
                                          : "off"},
            {"PLAY starts", s.game == "lol" ? "League of Legends" : "Valorant"},
            {"Sort accounts by", SORTS[s.sort]},
            {"Stats queue", s.queue},
            {"Wishlist", std::to_string(s.wishlist.size()) + " entries"},
            {"Replay intro", ""},
            {"Streamer mode", s.streamer ? "on" : "off"}};
        for (const auto& [name, value] : entries) {
          char line[96];
          snprintf(line, sizeof(line), "%s%-18s%-28s", (int)lines.size() == s.cursor ? "› " : "  ", name,
                   value.c_str());
          lines.push_back(line);
        }
        rows = (int)lines.size();
        lines.insert(lines.end(), {"", "Up/Down choose · Left/Right change", "Enter select · Esc close"});
        break;
      }
      case Modal::Add:
        title = "ADD ACCOUNT";
        lines = {"Label: " + s.input + "_",
                 "",
                 "Enter  sign in a new account (restarts Riot Client)",
                 "Tab    save the account signed in now",
                 "Esc    cancel",
                 "",
                 "Never press Sign out in the Riot Client: that",
                 "deletes the saved login on Riot's side."};
        break;
      case Modal::Rename:
        title = "RENAME", lines = {"Label: " + s.input + "_", "", "Enter save · Esc cancel"};
        break;
      case Modal::Filter:
        title = "FILTER", lines = {s.input + "_", "", "Enter keep · Esc clear"};
        break;
      case Modal::Confirm:
        title = "CONFIRM", lines = {s.question, "", "Enter yes · Esc no"};
        break;
      case Modal::Waiting:
        title = "WAITING FOR SIGN-IN";
        lines = {"Sign in to the Riot Client with", "\"Stay signed in\" ticked.", "It is saved automatically.", "",
                 "Esc stop waiting"};
        break;
      case Modal::Help:
        title = "KEYS";
        lines = {"Up/Down  account        1 2 3  store, locker, stats",
                 "PgUp/Dn  scroll         O      sort",
                 "S switch    P play      G      game for PLAY",
                 "R refresh   Ctrl+R all  U      stats queue",
                 "F tracker.gg page",
                 "D desktop shortcut that plays this account",
                 "H streamer mode (hide Riot IDs)",
                 "A add  E rename  X del  /      filter",
                 "M night market          B [ ]  bundles",
                 "L all stores            W      wishlist",
                 "V theme     Z motion    I      replay intro",
                 "T settings",
                 "",
                 "Esc close"};
        break;
      case Modal::Wish:
        title = "WISHLIST";
        lines = {"Skin or weapon: " + s.input + "_", "", "Enter add (or remove if listed) · Esc close", ""};
        for (const auto& entry : s.wishlist) lines.push_back("♥ " + entry);
        if (s.wishlist.empty()) lines.push_back("Nothing yet. Try \"Reaver\" or \"Vandal\".");
        break;
      case Modal::Quit:
        title = "QUIT " + brandUpper(), lines = {"Enter quit · Esc stay"};
        break;
      default:
        break;
    }
    int width = (int)title.size() + 4;
    for (const auto& line : lines) width = std::max(width, (int)fx::widen(line).size() + 4);
    width = std::min(width, c.w);
    const int full = (int)lines.size() + 4;
    const double open = fx::ease(s.modalAge / 0.18);
    const int height = full, x = (c.w - width) / 2, top = std::max(0, (c.h - height) / 2);
    for (auto& cell : c.cells) cell.color = fx::mix(cell.color, t.back, (s.modal == Modal::Theme ? 0.15 : 0.6) * open);
    const fx::Canvas behind = c;
    zone(x, top, width, full, "box");
    for (int y = 0; y < height; ++y) {
      for (int n = 0; n < width; ++n) {
        const bool edgeX = n == 0 || n == width - 1, edgeY = y == 0 || y == height - 1;
        const char32_t glyph = edgeX && edgeY ? (y == 0 ? (n == 0 ? U'╭' : U'╮') : (n == 0 ? U'╰' : U'╯'))
                               : edgeY        ? U'─'
                               : edgeX        ? U'│'
                                              : U' ';
        c.put(x + n, top + y, glyph, t.accent);
      }
      c.fill(x, top + y, width, t.back);
    }
    text(x + 2, top + 1, title, t.accent, width - 4);
    for (size_t n = 0; n < lines.size(); ++n) {
      const bool picked = (int)n < rows && shift + (int)n == s.cursor;
      if ((int)n < rows) zone(x + 1, top + 3 + (int)n, width - 2, 1, "#" + std::to_string(shift + n));
      if (picked)
        for (int k = 1; k < width - 1; ++k)
          if (x + k < c.w && top + 3 + (int)n < c.h) c.at(x + k, top + 3 + (int)n).bg = t.track;
      text(x + 2, top + 3 + (int)n, lines[n], picked ? t.accent : t.text, width - 4);
      const std::u32string wide = fx::widen(lines[n]);
      for (size_t from = 0; from < wide.size();) {
        size_t to = wide.find(U" · ", from);
        if (to == std::u32string::npos) to = wide.size();
        const std::u32string part = wide.substr(from, to - from);
        for (const auto& [word, key] : {std::pair{U"Enter", "enter"}, {U"Tab", "tab"}, {U"Esc", "esc"}})
          if (part.starts_with(word)) zone(x + 2 + (int)from, top + 3 + (int)n, (int)part.size(), 1, key);
        from = to + 3;
      }
    }
    if (s.modalAge < 0.35) {
      fx::Canvas mixed = behind;
      fx::transition(mixed, c, s.modalAge / 0.35, t, {x, top, width, full});
      c = mixed;
    }
  }
};
}  // namespace

void draw(fx::Canvas& canvas, int width, int height, const State& state, const fx::Theme& theme,
          std::vector<Zone>* zones) {
  if (zones) zones->clear();
  canvas.reset(width, height, theme.back);
  if (width < 40 || height < 12) {
    canvas.write(0, 0, U"Make the window larger", theme.warn);
    return;
  }
  Painter p{canvas, state, theme, zones};
  const int bottom = height - 4;
  p.header();
  if (state.page == Page::Main) {
    const int side = sideWidth(width);
    p.accounts(side, bottom);
    p.panel(side, 2, width - side, bottom - 2, "PROFILE");
    p.details(side + 2, width - side - 4, bottom);
  } else {
    if (state.page == Page::Stores)
      p.stores(bottom);
    else
      p.market(bottom);
  }
  p.footer();
  p.modal();
}

const Zone* hit(const std::vector<Zone>& zones, int x, int y) {
  for (auto it = zones.rbegin(); it != zones.rend(); ++it)
    if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) return &*it;
  return nullptr;
}

bool isKeypress(const std::string& input) {
  // A key is one byte, one UTF-8 character or a short arrow sequence; terminal reports are longer escapes.
  return !input.empty() && (input[0] != '\x1b' || input.size() == 1 || (input.size() == 3 && input[1] == '['));
}

std::string mask(const State& s, std::string text) {
  if (!s.streamer) return text;
  static const std::string cover = "STREAMER MODE";
  auto wordChar = [](unsigned char c) { return c < 128 && std::isalnum(c); };
  auto hide = [&](const std::string& secret, bool wholeWord) {
    if (secret.empty()) return;
    const std::string needle = win::lower(secret);
    for (size_t at = win::lower(text).find(needle); at != std::string::npos;) {
      const size_t end = at + needle.size();
      const bool inside =
          wholeWord && ((at > 0 && wordChar(text[at - 1])) || (end < text.size() && wordChar(text[end])));
      if (!inside) text.replace(at, needle.size(), cover);
      at = win::lower(text).find(needle, at + (inside ? 1 : cover.size()));
    }
  };
  for (const auto& account : s.accounts) hide(account.accountName, false);
  // The name without its tag too, since a label is often just that.
  for (const auto& account : s.accounts) hide(account.accountName.substr(0, account.accountName.rfind('#')), true);
  return text;
}

std::string windowTitle(const State& s, double t, bool booting) {
  if (booting && s.motion) {
    static const std::string word = brandUpper(), noise = "0123456789ABCDEF<>[]{}/\\=+*#%$";
    const int locked = static_cast<int>(t * 3.5);  // one letter settles at a time
    std::string out;
    for (int n = 0; n < static_cast<int>(word.size()); ++n)
      out += n < locked ? word[n] : noise[(n * 7 + static_cast<int>(t * 14)) % noise.size()];
    return out;
  }
  static const char* pulse[] = {"●∙∙", "∙●∙", "∙∙●", "∙●∙"};
  std::string out = std::string(s.motion == 2 ? pulse[static_cast<int>(t * 3) % 4] : "●") + "  " + brandUpper();
  if (!s.status.empty()) return mask(s, out + "  |  " + s.status);
  if (const auto* account = s.current()) out += "  |  " + account->label;
  return mask(s, out + "  |  store " + storeCountdown(s.now));
}

State demo() {
  State s;
  auto account = [](const char* label, const char* login, const char* rank, int level, bool active) {
    Account a;
    a.label = label, a.accountName = std::string(label) + "#DEMO", a.login = login, a.active = active, a.ready = true;
    a.shop.rank = rank, a.shop.level = level, a.shop.rr = 62;
    if (std::string(label) == "SMURF") a.shop.penalties = {{"Queue delay", 0, 2}, {"Warning", 0, 0, true}};
    auto item = [](const char* name, int price, const char* color) {
      riot::Item i;
      i.name = name, i.price = price, i.original = price * 2, i.discount = 50, i.color = color, i.tier = "Premium";
      return i;
    };
    a.shop.daily = {item("Prime Vandal", 1775, "#d1548d"), item("Reaver Sheriff", 1775, "#d1548d"),
                    item("Araxys Operator", 2175, "#fad663"), item("Smite Phantom", 875, "#5a9fe2")};
    a.shop.night = {item("Ion Phantom", 888, "#d1548d")};
    a.shop.bundles = {{"demo", "Champions Demo", a.shop.daily, 5350, 6600, 19, 0}};
    return a;
  };
  s.accounts = {account("TenZ", "active", "Radiant", 512, true), account("SMURF", "ok", "Gold 1", 58, false),
                account("ALT", "expired", "Silver 3", 31, false)};
  s.accounts[0].expiresAt = riot::nowMs() + 42 * 60000, s.accounts[1].expiresAt = riot::nowMs() + 8 * 60000,
  s.accounts[2].expiresAt = 1;
  s.accounts[2].fetchedAt = riot::nowMs() - 3 * 3600000, s.selected = "TenZ", s.live = true, s.now = riot::nowMs(),
  s.wishlist = {"Reaver"};
  s.themes = {"Sakura", "Void (neutral black)"};
  s.toast = "Demo data. Nothing is read or changed.";
  return s;
}
}  // namespace view
