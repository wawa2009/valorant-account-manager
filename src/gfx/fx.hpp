#pragma once
#include <filesystem>
#include <random>
#include <string>
#include <vector>

// Lowkey ported this from my other project.

namespace fx {

struct RGB {
  unsigned char r = 0, g = 0, b = 0;
  bool operator==(const RGB&) const = default;
};
RGB hex(const std::string& color);  // "#rrggbb"
RGB mix(RGB a, RGB b, double amount);
inline constexpr RGB WHITE{255, 255, 255};

struct Theme {
  std::string name = "void", label = "Void (neutral black)";
  RGB back = hex("#050709"), accent = hex("#3dff8f"), text = hex("#d3dee3"), dim = hex("#7b909a"),
      track = hex("#1d2c33"), good = hex("#3dff8f"), info = hex("#2de2ff"), bad = hex("#ff4d6a"),
      special = hex("#b794ff"), warn = hex("#ffb84d");
  std::vector<RGB> neon;
  std::u32string weather;
  double fall = 1.0;
  std::string scene = "void";  // which intro in scenes.cpp
};

std::vector<Theme> loadThemes(const std::filesystem::path& folder);
RGB hue(const Theme& theme, double position);  // loops the theme's neon colours
inline double ease(double x) {
  x = x < 0 ? 0 : x > 1 ? 1 : x;
  return 1 - (1 - x) * (1 - x) * (1 - x);
}

struct Cell {
  char32_t glyph = U' ';
  RGB color, bg;
};
struct Canvas {
  int w = 0, h = 0;
  RGB back;
  std::vector<Cell> cells;
  void reset(int width, int height, RGB background);
  void put(double x, double y, char32_t glyph, RGB color);
  void write(double x, int y, std::u32string_view text, RGB color);
  void fill(int x, int y, int width, RGB background);
  Cell& at(int x, int y) { return cells[(size_t)y * w + x]; }
};

std::u32string widen(std::string_view utf8);
std::u32string thinBar(double fraction, int width, int& filled);
int glint(int frame, int filled);  // the lit cell, or -1 during the pause

constexpr int FPS = 24;
constexpr double FLY = 0.7, BOOM = 2.9, WORDS = 3.2, SHORTEST = 6.4, LONGEST = 9.0, TRANSITION = 1.0;

struct Step {
  std::u32string mark, words;
  RGB color;
};

struct Rect {
  int x = 0, y = 0, w = 1 << 20, h = 1 << 20;  // the default covers any frame
};
// Turns `frame` into `next` as `progress` goes from 0 to 1: a band of the theme's particles sweeps across
// `area`. Outside it, `next` shows at once.
void transition(Canvas& frame, const Canvas& next, double progress, const Theme& look, Rect area = {});

struct Scene;
struct Stage;

class Startup {
 public:
  explicit Startup(Theme theme) : look(std::move(theme)) {}
  void draw(Canvas& canvas, int width, int height, double t, const std::vector<Step>& steps);

 private:
  struct Piece {
    double x, y;
    char32_t glyph;
    double start, flight;
  };
  Theme look;
  std::mt19937 rng{std::random_device{}()};
  std::vector<Piece> pieces;
  Canvas* c = nullptr;
  int w = 0, h = 0, left = 0, top = 0, under = 0;
  double cx = 0, cy = 0;

  double random(double from, double to);
  void layOut(int width, int height);
  RGB hue(double position) const;
  void logo(double t, const Scene& scene, Stage& stage);
  void words(double t, const std::vector<Step>& steps);
};
}  // namespace fx
