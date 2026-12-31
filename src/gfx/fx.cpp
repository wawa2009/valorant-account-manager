#include "fx.hpp"
#include "scenes.hpp"
#include "win.hpp"

#include <toml++/toml.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "brand.hpp"
#include "logo.hpp"

namespace fx {
namespace {
constexpr double TAU = 2 * std::numbers::pi;
// "RIOT CO" as "R I O T   C O".
std::u32string spaced(const std::string& text) {
  std::u32string out;
  for (char32_t c : widen(text)) out += {c, U' '};
  if (!out.empty()) out.pop_back();
  return out;
}
const std::u32string RAIN = U"0123456789ABCDEF<>[]{}/\\|=+*#%$";

void addTheme(std::vector<Theme>& themes, const std::string& name, std::string text) {
  if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
  toml::table table;
  try {
    table = toml::parse(text);
  } catch (const toml::parse_error&) {
    return;
  }
  Theme theme;
  theme.name = name;
  theme.label = table["label"].value_or(name);
  auto colors = table["colors"];
  auto color = [&](const char* key, RGB& target) {
    if (auto value = colors[key].value<std::string>()) target = hex(*value);
  };
  color("background", theme.back), color("accent", theme.accent), color("text", theme.text);
  color("dim", theme.dim), color("track", theme.track), color("download", theme.good);
  color("upload", theme.info), color("error", theme.bad), color("special", theme.special);
  color("warning", theme.warn);
  auto startup = table["startup"];
  auto list = [&](const char* key, auto add) {
    if (auto array = startup[key].as_array())
      for (auto& node : *array)
        if (auto value = node.template value<std::string>()) add(*value);
  };
  list("logo", [&](const std::string& v) { theme.neon.push_back(hex(v)); });
  theme.scene = startup["scene"].value_or(std::string("void"));
  std::erase_if(themes, [&](const Theme& t) { return t.name == name; });
  themes.push_back(theme);
}
}  // namespace

RGB hex(const std::string& color) {
  if (color.size() != 7 || color[0] != '#' || color.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
    return {};
  const unsigned long v = std::stoul(color.substr(1), nullptr, 16);
  return {(unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v};
}

RGB mix(RGB a, RGB b, double amount) {
  amount = std::clamp(amount, 0.0, 1.0);
  auto part = [&](int x, int y) { return (unsigned char)(x + (y - x) * amount); };
  return {part(a.r, b.r), part(a.g, b.g), part(a.b, b.b)};
}

RGB hue(const Theme& theme, double position) {
  const RGB fallback[] = {theme.accent, theme.info, theme.special, {255, 79, 216}};
  const RGB* wheel = theme.neon.empty() ? fallback : theme.neon.data();
  const size_t count = theme.neon.empty() ? 4 : theme.neon.size();
  position = (position - std::floor(position)) * count;
  const size_t n = std::min((size_t)position, count - 1);
  return mix(wheel[n], wheel[(n + 1) % count], position - n);
}

std::u32string widen(std::string_view text) {
  std::u32string out;
  for (size_t i = 0; i < text.size();) {
    const unsigned char first = text[i];
    const int length = first < 0x80 ? 1 : (first >> 5) == 6 ? 2 : (first >> 4) == 14 ? 3 : 4;
    char32_t code = length == 1 ? first : first & (0x7F >> length);
    for (int k = 1; k < length && i + k < text.size(); ++k) code = (code << 6) | (text[i + k] & 0x3F);
    out += code;
    i += length;
  }
  return out;
}

std::vector<Theme> loadThemes(const std::filesystem::path& folder) {
  std::vector<Theme> themes{Theme{}};
  for (const auto& [name, text] : win::resources(L"TOML")) addTheme(themes, name, text);
  std::error_code ignored;
  for (const auto& item : std::filesystem::directory_iterator(folder, ignored)) {
    const std::string name = win::utf8(item.path().stem());
    if (item.path().extension() != ".toml" || name.empty() || name[0] == '_') continue;
    if (auto text = win::tryRead(item.path())) addTheme(themes, name, *text);
  }
  std::sort(themes.begin(), themes.end(), [](const Theme& a, const Theme& b) { return a.label < b.label; });
  return themes;
}

void Canvas::reset(int width, int height, RGB background) {
  w = std::max(width, 0), h = std::max(height, 0), back = background;
  cells.assign((size_t)w * h, Cell{U' ', background, background});
}
void Canvas::put(double x, double y, char32_t glyph, RGB color) {
  const int ix = (int)x, iy = (int)y;
  if (glyph < 32 || (glyph >= 127 && glyph < 160)) glyph = U' ';  // names come from the network
  if (ix >= 0 && ix < w && iy >= 0 && iy < h) at(ix, iy).glyph = glyph, at(ix, iy).color = color;
}
void Canvas::write(double x, int y, std::u32string_view text, RGB color) {
  for (size_t n = 0; n < text.size(); ++n)
    if (text[n] != U' ') put((int)x + (int)n, y, text[n], color);
}

void Canvas::fill(int x, int y, int width, RGB background) {
  if (y < 0 || y >= h) return;
  for (int n = std::max(x, 0); n < std::min(x + width, w); ++n) at(n, y).bg = background;
}

std::u32string thinBar(double fraction, int width, int& filled) {
  width = std::max(width, 0);
  const int halves = (int)(std::clamp(fraction, 0.0, 1.0) * width * 2);
  const int full = halves / 2, half = halves % 2;
  filled = full;
  return std::u32string(full, U'━') + std::u32string(half, U'╸') + std::u32string(width - full - half, U'─');
}

int glint(int frame, int filled) {
  if (filled <= 0) return -1;
  const int cell = frame % (filled + 6);  // the overshoot is a pause between passes
  return cell < filled ? cell : -1;
}

double Startup::random(double from, double to) { return std::uniform_real_distribution<double>(from, to)(rng); }

void Startup::layOut(int width, int height) {
  w = width, h = height;
  std::vector<std::u32string> art = bigText(brandUpper());
  if (art.empty() || (int)art[0].size() + 2 > w) art = {spaced(brandUpper())};  // too wide, or no big letter
  left = (w - (int)art[0].size()) / 2;
  top = std::max(1, h / 2 - 10);
  under = top + (int)art.size();
  cx = w / 2.0, cy = top + art.size() / 2.0;
  pieces.clear();
  for (size_t y = 0; y < art.size(); ++y)
    for (size_t x = 0; x < art[y].size(); ++x) {
      if (art[y][x] == U' ') continue;
      const double start = FLY + random(0, 1) + 0.35 * x / art[y].size();
      pieces.push_back({double(left + (int)x), double(top + (int)y), art[y][x], start, std::min(0.85, BOOM - start)});
    }
}
RGB Startup::hue(double position) const { return fx::hue(look, position); }

void Startup::draw(Canvas& canvas, int width, int height, double t, const std::vector<Step>& steps) {
  canvas.reset(width, height, look.back);
  if (width <= 0 || height <= 0) return;
  if (width != w || height != h) layOut(width, height);
  c = &canvas;
  const Scene* scene = findScene(look.scene);
  if (!scene) scene = findScene("void");  // a theme naming a scene that does not exist
  Stage stage{canvas, look, w, h, under, cx, cy};
  scene->back(stage, t);
  if (BOOM <= t && t < BOOM + 1.1) scene->burst(stage, t - BOOM);
  logo(t, *scene, stage);
  if (t > WORDS) words(t, steps);
}
void Startup::logo(double t, const Scene& scene, Stage& stage) {
  const double flash = t >= BOOM ? std::max(0.0, 1 - std::abs(t - BOOM) / 0.45) : 0.0;
  const double shine = std::fmod((t - BOOM) * 75 + (w + 90), w + 90) - 20;
  for (size_t n = 0; n < pieces.size(); ++n) {
    const Piece& p = pieces[n];
    if (!scene.arrive(stage, {p.x, p.y, (int)n, p.start, p.flight}, t)) continue;
    const RGB color = hue(p.x / 110 + p.y / 30 - t * 0.28);
    const double settling = std::max(0.0, 1 - (t - p.start - p.flight) / 0.25);
    const double band = std::abs(p.x + (p.y - top) * 2 - shine);
    const double glare = std::max({settling, flash, t > BOOM && band < 6 ? (1 - band / 6) * 0.9 : 0.0});
    c->put(p.x, p.y, p.glyph, mix(color, WHITE, glare));
  }
}
void Startup::words(double t, const std::vector<Step>& steps) {
  const double age = t - WORDS;
  const std::u32string TAGLINE = spaced(BRAND_TAGLINE);
  const int y = under + 1;
  for (int row = y; row < y + 7; ++row)
    for (int n = 0; n < 54; ++n) c->put((int)cx - 27 + n, row, U' ', look.back);
  int from = (w - (int)TAGLINE.size()) / 2;
  for (size_t n = 0; n < TAGLINE.size(); ++n) {  // letters scramble, then lock from the centre out
    const double lock = std::abs(n - TAGLINE.size() / 2.0) / TAGLINE.size() * 1.4;
    if (TAGLINE[n] == U' ' || age < lock - 0.35) continue;
    if (age < lock)
      c->put(from + (int)n, y, RAIN[rng() % RAIN.size()], mix(look.back, look.accent, 0.6));
    else
      c->put(from + (int)n, y, TAGLINE[n], mix(WHITE, look.text, (age - lock) / 0.4));
  }
  constexpr int width = 48;
  from = (w - width) / 2;
  const size_t first = steps.size() > 4 ? steps.size() - 4 : 0;
  for (size_t n = first; n < steps.size(); ++n) {
    const int line = (int)(n - first);
    const int shown = (int)((age - 0.25 - line * 0.28) * 70);
    if (shown <= 0) continue;
    c->write(from, y + 2 + line, steps[n].mark, steps[n].color);
    c->write(from + 2, y + 2 + line, std::u32string_view(steps[n].words).substr(0, shown), look.dim);
  }
  const int filled = (int)(width * std::min(1.0, t / SHORTEST));
  for (int n = 0; n < width; ++n) {
    const double wave = 0.5 + 0.5 * std::sin(n / 3.0 - t * 11);
    c->put(from + n, y + 6, n < filled ? U'█' : U'░',
           n < filled ? mix(hue((double)n / width * 0.7 - t * 0.3), WHITE, wave * 0.45)
                      : mix(look.back, look.accent, 0.25));
  }
  const std::u32string hint = U"press any key to skip";
  for (int n = -1; n <= (int)hint.size(); ++n) c->put((w - (int)hint.size()) / 2 + n, h - 1, U' ', look.back);
  c->write((w - (int)hint.size()) / 2, h - 1, hint, look.dim);
}

void transition(Canvas& frame, const Canvas& next, double progress, const Theme& look, Rect area) {
  const bool sameSize = frame.w == next.w && frame.h == next.h;
  const Canvas old = sameSize ? frame : Canvas{};
  frame = next;
  if (!sameSize) return;
  const int x0 = std::clamp(area.x, 0, next.w), y0 = std::clamp(area.y, 0, next.h);
  const int width = std::min(area.w, next.w - x0), height = std::min(area.h, next.h - y0);
  if (width <= 0 || height <= 0) return;
  const int band = std::clamp(width / 6, 6, 22);
  const double p = std::clamp(progress, 0.0, 1.0), eased = p * p * (3 - 2 * p);
  const int far = width + height * 2;  // the front is a diagonal, rows being about two columns tall
  const double front = eased * (far + 2 * band) - band;
  const std::u32string particles = look.weather.empty() ? U"·•*" : look.weather;
  for (int y = y0; y < y0 + height; ++y)
    for (int x = x0; x < x0 + width; ++x) {
      const unsigned seed = (unsigned)(x * 73856093) ^ (unsigned)(y * 19349663);
      const int along = x - x0 + (y0 + height - y) * 2;
      const double ahead = along - front + (int)(seed % band) - band / 2;
      if (ahead <= -band / 2) continue;
      Cell& cell = frame.at(x, y);
      const Cell& before = old.cells[(size_t)y * old.w + x];
      if (ahead < band / 2) {
        const double glow = 1 - std::abs(ahead) / (band / 2);
        const RGB color = mix(hue(look, (double)along / far + p), WHITE, glow * 0.5);
        const bool petal = seed / band % 3 == 0;
        cell = {petal ? particles[seed / 97 % particles.size()] : U' ', mix(look.back, color, 0.35 + glow * 0.65),
                look.back};
      } else {
        const bool changed = before.glyph != cell.glyph || !(before.color == cell.color);
        cell = before;
        if (changed) cell.color = mix(cell.color, look.back, p * 0.7);
      }
    }
}
}  // namespace fx
