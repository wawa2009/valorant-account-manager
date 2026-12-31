#pragma once
#include "actions.hpp"
#include "fx.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace view {
enum class Page { Main, Night, Bundle, Stores };
enum class Modal { None, Add, Rename, Filter, Confirm, Waiting, Help, Quit, Wish, Theme, Settings };
inline const char* SORTS[] = {"recent", "name", "level", "rank"};

inline int sideWidth(int width) { return std::clamp(width / 3, 24, 34); }  // the account list

struct State {
  bool streamer = false;  // streamer mode: Riot IDs are covered on screen and in the window title
  std::vector<actions::Account> accounts;
  std::map<std::string, riot::Locker> lockers;
  std::map<std::string, riot::Stats> stats;
  std::string selected, filter, status, toast, input, question, detailError, queue = "competitive", game = "valorant";
  bool live = false, warn = false;
  Page page = Page::Main;
  Modal modal = Modal::None;
  int tab = 0, bundle = 0, scroll = 0, sort = 0, motion = 2, frame = 0;
  double age = 10, toastAge = 10, modalAge = 10;
  double clock = 0;      // seconds, drives the idle animations
  std::string previous;  // the account selected before this one, for the sliding highlight
  int previousTab = 0;
  long long now = 0;
  std::vector<std::string> themes;    // labels, for the theme menu
  int theme = 0;                      // the one in use
  int cursor = 0;                     // highlighted row of the theme or settings menu
  std::vector<std::string> wishlist;  // parts of skin names to highlight

  std::vector<const actions::Account*> visible() const;  // filtered and sorted, signed-in first
  const actions::Account* current() const;
};

// True when the name contains any wishlist entry, ignoring case.
bool wished(const std::vector<std::string>& wishlist, const std::string& name);
// Adds the entry, or removes it when it is already listed. Returns true when added.
bool toggleWish(std::vector<std::string>& wishlist, const std::string& entry);
// A clickable rectangle: it either presses `key` ("enter", "esc", "tab", "list" or one character)
// or selects `account`.
struct Zone {
  int x, y, w, h;
  std::string key, account;
};
// The zone under the pointer, the one drawn last winning; nullptr over nothing.
const Zone* hit(const std::vector<Zone>& zones, int x, int y);

// "1h 20m left", "2 game(s) to go" or "no end time"; "" once it is over.
std::string penaltyLeft(const riot::Penalty& penalty, long long now);
// One line naming the worst penalty that marks the account, or "" when none does.
std::string penaltyText(const riot::Shop& shop, long long now);
// Rank rating after each game as a bar chart, top row first; rank steps are 100 RR apart.
std::vector<std::string> ratingChart(const std::vector<riot::RankUpdate>& games);
std::string nextQueue(const std::string& queue);  // competitive, unrated, swiftplay, all
// The account's public tracker.gg page for a "Name#Tag" Riot ID; empty when it is not one.
std::string trackerUrl(const std::string& riotId);
// `text` as it may be shown: in streamer mode every account's Riot ID, and its name alone, is covered.
std::string mask(const State& state, std::string text);
std::string ago(long long then, long long now);  // "5m ago"
std::string storeCountdown(long long now);       // to 00:00 UTC
void draw(fx::Canvas& canvas, int width, int height, const State& state, const fx::Theme& theme,
          std::vector<Zone>* zones = nullptr);
State demo();
// The window title at `t` seconds: the name decodes during the intro, then a pulse and live facts.
std::string windowTitle(const State& state, double t, bool booting);
bool isKeypress(const std::string& input);
}  // namespace view
