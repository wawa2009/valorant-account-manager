#include "scenes.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fx {
namespace {
constexpr double PI = std::numbers::pi;

// A steady pseudo-random number in [0, 1), so that a scene looks the same from frame to frame.
double noise(int a, int b = 0) {
  unsigned n = (unsigned)a * 73856093u ^ (unsigned)b * 19349663u;
  n ^= n >> 13;
  n *= 1274126177u;
  return (n >> 16) / 65536.0;
}
double wrap(double value, double limit) {
  const double rest = std::fmod(value, limit);
  return rest < 0 ? rest + limit : rest;
}
double done(const Flight& f, double t) { return std::clamp((t - f.start) / f.length, 0.0, 1.0); }
RGB faded(const Stage& s, RGB color, double amount) { return mix(s.look.back, color, amount); }
RGB neon(const Stage& s, double position) { return hue(s.look, position); }

// Particles drifting down the screen, or up it when `fall` is negative.
void drift(Stage& s, double t, std::u32string_view glyphs, int cellsEach, double fall, double sway, RGB from, RGB to) {
  for (int n = 0; n < s.w * s.h / cellsEach; ++n) {
    const double speed = 0.3 + noise(n, 3);
    const double x = wrap(noise(n, 1) * s.w + std::sin(t * 1.3 + n) * sway * speed, s.w);
    const double y = wrap(noise(n, 2) * s.h + t * speed * fall, s.h);
    s.c.put(x, y, glyphs[n % glyphs.size()], faded(s, mix(from, to, noise(n, 4)), 0.3 + 0.55 * speed / 1.3));
  }
}
// A filled circle; rows count double because cells are about twice as tall as wide.
void disc(Stage& s, double cx, double cy, double radius, RGB color) {
  for (int dy = -(int)(radius / 2); dy <= (int)(radius / 2); ++dy) {
    const int half = (int)std::sqrt(std::max(0.0, radius * radius - 4.0 * dy * dy));
    for (int dx = -half; dx <= half; ++dx) s.c.put(cx + dx, cy + dy, U'█', color);
  }
}
void ring(Stage& s, double radius, std::u32string_view glyphs, RGB color) {
  const int points = 40 + (int)(radius * 4);
  for (int n = 0; n < points && radius > 0; ++n) {
    const double angle = 2 * PI * n / points;
    s.c.put(s.cx + std::cos(angle) * radius, s.cy + std::sin(angle) * radius * 0.5, glyphs[n % glyphs.size()], color);
  }
}
void line(Stage& s, double x0, double y0, double x1, double y1, char32_t glyph, RGB color) {
  const int steps = (int)std::max(std::abs(x1 - x0), std::abs(y1 - y0)) + 1;
  for (int n = 0; n <= steps; ++n) s.c.put(x0 + (x1 - x0) * n / steps, y0 + (y1 - y0) * n / steps, glyph, color);
}

// ---- Void: a singularity. Stars stretch outward and the logo collapses into being. ----
void voidBack(Stage& s, double t) {
  for (int n = 0; n < 130; ++n) {
    const double angle = noise(n, 1) * 2 * PI, depth = wrap(noise(n, 2) + t * (0.08 + noise(n, 3) * 0.2), 1);
    for (double lag : {0.06, 0.03, 0.0}) {
      const double reach = std::pow(std::max(0.0, depth - lag), 2) * s.w * 0.7;
      s.c.put(s.cx + std::cos(angle) * reach, s.cy + std::sin(angle) * reach * 0.5, depth > 0.7 ? U'•' : U'·',
              faded(s, s.look.text, depth * (1 - lag * 11)));
    }
  }
}
bool voidArrive(Stage& s, const Flight& f, double t) {
  const double p = done(f, t), out = 1 + 5 * std::pow(1 - p, 3);
  if (p >= 1) return true;
  if (p > 0) s.c.put(s.cx + (f.x - s.cx) * out, s.cy + (f.y - s.cy) * out, p > 0.7 ? U'•' : U'·', faded(s, WHITE, p));
  return false;
}
void voidBurst(Stage& s, double age) {
  ring(s, age * 90, U"·", faded(s, WHITE, 1 - age / 1.1));
  ring(s, age * 90 - 3, U"·", faded(s, s.look.accent, 0.7 - age / 1.6));
}

// ---- Abyss: jellyfish rise between the walls of a trench. ----
void abyssBack(Stage& s, double t) {
  for (int y = 0; y < s.h; ++y)
    for (int side : {0, 1}) {
      const int depth = 2 + (int)(noise(y / 2, side) * 5 + 3.0 * y / s.h);
      for (int n = 0; n < depth; ++n)
        s.c.put(side ? s.w - 1 - n : n, y, n == depth - 1 ? U'░' : U'▓', faded(s, {20, 48, 74}, 0.9));
    }
  drift(s, t, U"·.", 90, -0.6, 1, {45, 226, 255}, {183, 148, 255});
  for (int n = 0; n < 6; ++n) {
    const double x = n % 2 ? s.w - 20 + noise(n) * 8 : 9 + noise(n) * 8;
    const double y = wrap(noise(n, 2) * s.h - t * (1.5 + noise(n, 3) * 2), s.h + 8) - 4;
    const RGB glow = n % 3 ? RGB{45, 226, 255} : RGB{255, 79, 216};
    const bool squeeze = std::sin(t * 4 + n) > 0;
    s.c.write(x + (squeeze ? 1 : 0), (int)y, squeeze ? U".--." : U".----.", faded(s, glow, 0.9));
    s.c.write(x + (squeeze ? 0 : -1), (int)y + 1, squeeze ? U"(    )" : U"(      )", faded(s, glow, 0.7));
    for (int k = 0; k < 4; ++k)
      for (int down = 2; down < 6; ++down)
        s.c.put(x + k * 2 - 0.5 + std::sin(t * 3 + down + k) * 0.8, y + down, down % 2 ? U'(' : U')',
                faded(s, glow, 0.55 - down * 0.07));
  }
}
bool abyssArrive(Stage& s, const Flight& f, double t) {
  const double p = done(f, t), left = std::pow(1 - p, 2);
  if (p >= 1) return true;
  if (p > 0)
    s.c.put(f.x + std::sin(p * 9 + f.n) * 2 * left, f.y + (s.h - f.y) * left, p > 0.6 ? U'○' : U'°',
            faded(s, {45, 226, 255}, p));
  return false;
}
void abyssBurst(Stage& s, double age) {  // sonar
  for (int n = 0; n < 3; ++n)
    if (age > n * 0.18)
      ring(s, (age - n * 0.18) * 70, U"○··", faded(s, {45, 226, 255}, (1 - age / 1.1) * (1 - n * 0.25)));
}

// ---- Deep Sea: waves overhead, kelp, schools of fish and bubbles. ----
void deepBack(Stage& s, double t) {
  for (int x = 0; x < s.w; ++x) {
    const double wave = std::sin(x / 5.0 + t * 2.4) + std::sin(x / 11.0 - t * 1.6);
    s.c.put(x, wave > 0.4 ? 0 : 1, U'≈', faded(s, {77, 181, 255}, 0.5 + wave * 0.2));
    s.c.put(x, s.h - 1, U'▒', faded(s, {170, 140, 90}, 0.6));
  }
  for (int stem = 0; stem < s.w / 6; ++stem) {
    const int x = stem * 6 + (int)(noise(stem) * 4), tall = 3 + (int)(noise(stem, 2) * s.h * 0.28);
    for (int up = 0; up < tall; ++up) {
      const double sway = std::sin(t * 1.8 + up * 0.5 + stem) * up * 0.18;
      s.c.put(x + sway, s.h - 2 - up, up % 2 ? U'(' : U')', faded(s, {46, 230, 160}, 0.75 - up * 0.02));
    }
  }
  for (int n = 0; n < 9; ++n) {
    const bool left = n % 2;
    const double swum = t * (7 + noise(n) * 8) + noise(n, 2) * s.w;
    const double x = wrap(left ? -swum : swum, s.w + 12) - 6;
    const double y = 3 + noise(n, 3) * (s.h * 0.7) + std::sin(t * 2 + n) * 0.8;
    for (int k = 0; k < 3; ++k)
      s.c.write(x + k * 4 * (left ? 1 : -1), (int)y + k % 2, left ? U"<><" : U"><>",
                faded(s, neon(s, n / 9.0), 0.8 - k * 0.12));
  }
  drift(s, t, U"°o·", 75, -3.5, 1.5, {190, 240, 255}, {77, 181, 255});
}
bool deepArrive(Stage& s, const Flight& f, double t) {
  const double p = done(f, t), left = std::pow(1 - p, 2);
  if (p >= 1) return true;
  if (p > 0) {
    const double x = f.x + left * s.w * 0.8;
    s.c.put(x, f.y + std::sin(x * 0.22 + t * 7) * 4 * left, U'≈', faded(s, neon(s, f.n / 80.0), 0.4 + p * 0.6));
  }
  return false;
}
void deepBurst(Stage& s, double age) {  // an eruption of bubbles
  for (int n = 0; n < 150; ++n) {
    const double angle = noise(n) * 2 * PI, reach = age * (20 + noise(n, 2) * 50);
    s.c.put(s.cx + std::cos(angle) * reach, s.cy + std::sin(angle) * reach * 0.5 - age * age * 10, U"O°o·"[n % 4],
            faded(s, {200, 245, 255}, 1 - age / 1.1));
  }
}

// ---- Amber Terminal: a phosphor screen with a hex dump and an oscilloscope. ----
void amberBack(Stage& s, double t) {
  const RGB amber{255, 176, 0};
  for (int y = 1; y < s.h; y += 3)
    for (int x = 2; x < s.w; x += 8) s.c.put(x, y, U'·', faded(s, amber, 0.22));
  for (int y = 0; y < s.h; ++y) {  // two columns of memory scrolling past
    const int row = y + (int)(t * 6);
    for (int side : {0, 1}) {
      std::u32string text;
      for (int k = 0; k < 10; ++k)
        text += k % 3 == 2 ? U' ' : (char32_t)U"0123456789ABCDEF"[(int)(noise(row * 16 + k, side) * 16)];
      s.c.write(side ? s.w - 11 : 1, y, text, faded(s, amber, row % 7 ? 0.28 : 0.6));
    }
  }
  const double middle = s.h - 5.0;
  for (int x = 13; x < s.w - 13; ++x) {
    const double wave = std::sin(x / 4.0 - t * 9) * std::sin(x / 23.0 + t);
    s.c.put(x, middle + wave * 3.5, U'•', faded(s, amber, 0.85));
    s.c.put(x, middle + (std::sin(x / 7.0 - t * 5) > 0 ? -1.5 : 1.5), U'─', faded(s, {255, 217, 138}, 0.3));
  }
  for (int x = 0; x < s.w; ++x)  // the refresh line
    s.c.put(x, wrap(t * 11, s.h), U'░', faded(s, amber, 0.18));
}
bool amberArrive(Stage& s, const Flight& f, double t) {  // typed out left to right behind a block cursor
  const double at = FLY + (f.x - s.cx + 32) / 64.0 * 1.8 + noise(f.n) * 0.04;
  if (t >= at) return true;
  if (t > at - 0.09) s.c.put(f.x, f.y, U'█', {255, 217, 138});
  return false;
}
void amberBurst(Stage& s, double age) {  // a bright bar rolls down the tube
  const double y = age / 1.1 * (s.h + 6) - 3;
  for (int k = 0; k < 4; ++k)
    for (int x = 0; x < s.w; ++x)
      s.c.put(x, y - k, U"█▓▒░"[k], faded(s, {255, 190, 40}, (1 - age / 1.1) * (1 - k * 0.2)));
}

// ---- Christmas: lit pines, falling snow and a sleigh. ----
void christmasBack(Stage& s, double t) {
  drift(s, t, U"*·•.", 45, 2.5, 2, WHITE, {200, 220, 255});
  for (int x = 0; x < s.w; ++x) {
    const int top = s.h - 2 - (int)(std::sin(x / 13.0) + 1);
    for (int y = top; y < s.h; ++y) s.c.put(x, y, y == top ? U'▒' : U'█', faded(s, {232, 243, 238}, 0.55));
  }
  const RGB bulbs[] = {{255, 90, 90}, {255, 211, 92}, {90, 180, 255}, {255, 130, 220}};
  for (int tree = 0; tree < 2; ++tree) {
    const int cx = tree ? s.w - 13 : 12, rows = std::min(13, s.h / 2), base = s.h - 4;
    for (int row = 0; row < rows; ++row) {
      const int half = 1 + (row % 4) + row * 2 / 3;
      for (int dx = -half; dx <= half; ++dx) {
        const int y = base - rows + row;
        const bool bulb = noise(dx + 50, row * 7 + tree) < 0.16;
        const int colour = (int)(noise(dx, row) * 4 + t * 2.5) % 4;
        s.c.put(cx + dx, y, bulb ? U'●' : dx < 0 ? U'/' : U'\\', bulb ? bulbs[colour] : faded(s, {70, 190, 100}, 0.85));
      }
    }
    s.c.put(cx, base - rows - 1, U'♦', mix({255, 211, 92}, WHITE, 0.5 + 0.5 * std::sin(t * 6)));
    for (int y = base; y < base + 2; ++y) s.c.write(cx - 1, y, U"███", faded(s, {140, 90, 60}, 0.9));
  }
  const double sleigh = wrap(t * 24, s.w + 40) - 30;
  s.c.write(sleigh, 1 + (int)(std::sin(t * 3) + 1), U"╚═▓═╝ ~ ~ ►► ►► ►►", {255, 120, 110});
}
bool christmasArrive(Stage& s, const Flight& f, double t) {  // baubles dropped from above, bouncing once
  const double p = done(f, t);
  if (p >= 1) return true;
  if (p > 0) {
    const double y = p < 0.7 ? -2 + (f.y + 2) * std::pow(p / 0.7, 2) : f.y - std::sin((p - 0.7) / 0.3 * PI) * 3;
    s.c.put(f.x, y, U'●', f.n % 2 ? RGB{255, 90, 90} : RGB{92, 242, 126});
  }
  return false;
}
void christmasBurst(Stage& s, double age) {  // fireworks
  const RGB colors[] = {{255, 90, 90}, {255, 211, 92}, {92, 242, 126}, {255, 246, 229}};
  for (int rocket = 0; rocket < 5; ++rocket) {
    const double since = age - rocket * 0.12;
    if (since < 0) continue;
    const double x = s.w * (0.14 + 0.18 * rocket), y = 4 + noise(rocket) * 5;
    for (int n = 0; n < 24; ++n) {
      const double angle = n * PI / 12, reach = since * (n % 2 ? 16 : 9);
      s.c.put(x + std::cos(angle) * reach, y + std::sin(angle) * reach * 0.5 + since * since * 6, n % 2 ? U'*' : U'·',
              faded(s, colors[rocket % 4], 1.2 - since));
    }
  }
}

// ---- Winter: an aurora over mountains. The logo freezes into place. ----
void winterBack(Stage& s, double t) {
  const RGB curtain[] = {{80, 255, 170}, {108, 184, 255}, {170, 130, 255}};
  for (int band = 0; band < 3; ++band)
    for (int x = 0; x < s.w; ++x) {
      const double top = 1 + band * 1.5 + std::sin(x / 14.0 + t * 0.9 + band * 2) * 2 + std::sin(x / 5.0 - t) * 0.7;
      const double strength = 0.3 + 0.2 * std::sin(x / 3.0 + t * 2 + band);
      for (int k = 0; k < 3; ++k)
        s.c.put(x, top + k, k < 1 ? U'▒' : U'░', faded(s, curtain[band], strength * (1 - k / 3.0)));
    }
  for (int x = 0; x < s.w; ++x) {
    const double a = std::abs(wrap(x / 17.0, 2) - 1), b = std::abs(wrap(x / 7.3 + 0.4, 2) - 1);
    const int top = s.h - 2 - (int)((a * 0.75 + b * 0.25) * s.h * 0.3);
    for (int y = top; y < s.h; ++y)
      s.c.put(x, y, y == top ? U'▲' : U'▓', faded(s, y < top + 3 ? RGB{235, 248, 255} : RGB{80, 130, 175}, 0.7));
  }
  drift(s, t, U"*·•·", 55, 1.6, 4, WHITE, {168, 225, 255});
}
bool winterArrive(Stage& s, const Flight& f, double t) {  // frost: a speck, then a cross, then the letter
  const double at = FLY + noise(f.n, 7) * 1.9;
  if (t >= at) return true;
  if (t > at - 0.5) s.c.put(f.x, f.y, t > at - 0.18 ? U'*' : t > at - 0.34 ? U'+' : U'·', {205, 240, 255});
  return false;
}
void winterBurst(Stage& s, double age) {  // a snowflake's six arms
  const double reach = age * 75;
  const RGB ice = faded(s, {220, 245, 255}, 1 - age / 1.1);
  for (int arm = 0; arm < 6; ++arm) {
    const double angle = arm * PI / 3, dx = std::cos(angle), dy = std::sin(angle) * 0.5;
    line(s, s.cx + dx * reach * 0.55, s.cy + dy * reach * 0.55, s.cx + dx * reach, s.cy + dy * reach, U'═', ice);
    s.c.put(s.cx + dx * reach, s.cy + dy * reach, U'*', ice);
    for (int twig : {-1, 1})
      line(s, s.cx + dx * reach * 0.75, s.cy + dy * reach * 0.75, s.cx + std::cos(angle + twig * 0.3) * reach * 0.9,
           s.cy + std::sin(angle + twig * 0.3) * reach * 0.45, U'·', ice);
  }
}

// ---- Halloween: a full moon over a graveyard with pumpkins and fog. ----
void halloweenBack(Stage& s, double t) {
  disc(s, s.w - 14, 5, 9, faded(s, {255, 210, 122}, 0.75));
  for (auto [dx, dy] : {std::pair{-4, -1}, {2, 1}, {3, -2}})
    s.c.write(s.w - 14 + dx, 5 + dy, U"▒▒", faded(s, {190, 140, 70}, 0.8));
  for (int x = 0; x < s.w; ++x) s.c.put(x, s.h - 1, U'▓', faded(s, {60, 34, 90}, 1));
  for (int n = 0; n < s.w / 14; ++n) {
    const int x = 3 + n * 14 + (int)(noise(n) * 4), y = s.h - 5 + (int)(noise(n, 2) * 2);
    if (n % 3 == 1) {  // a pumpkin, its face flickering
      const RGB glow = mix({255, 138, 31}, {255, 210, 63}, noise(n, (int)(t * 9)));
      s.c.write(x, y + 1, U" _|_", faded(s, {141, 255, 58}, 0.7));
      s.c.write(x, y + 2, U"(^.^)", glow);
      s.c.write(x, y + 3, U"(vvv)", glow);
    } else {
      const RGB stone = faded(s, {150, 145, 175}, 0.75);
      s.c.write(x, y, U" ___", stone);
      s.c.write(x, y + 1, U"/   \\", stone);
      s.c.write(x, y + 2, U"│RIP│", stone);
      s.c.write(x, y + 3, U"│___│", stone);
    }
  }
  for (int y = s.h - 4; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x)
      if (std::sin(x / 7.0 + t * 1.4 + y) + std::sin(x / 3.0 - t + y * 2) > 1.1)
        s.c.put(x, y, U'░', faded(s, {150, 120, 190}, 0.4));
  for (int n = 0; n < 6; ++n) {
    const double x = wrap(n * 29 + t * (9 + n * 2), s.w + 12) - 6;
    const double y = 1 + wrap(n * 3.7, s.h * 0.4) + std::sin(t * 2.6 + n) * 1.4;
    s.c.write(x, (int)y, (int)(t * 7 + n) % 2 ? U"\\^v^/" : U"/^v^\\", faded(s, {162, 77, 255}, 0.95));
  }
}
bool halloweenArrive(Stage& s, const Flight& f, double t) {  // clawing up out of the ground
  const double p = done(f, t), left = std::pow(1 - p, 1.6);
  if (p >= 1) return true;
  if (p > 0) {
    const double x = f.x + (noise(f.n, (int)(t * 16)) - 0.5) * 4 * left, y = f.y + (s.h - f.y) * left;
    s.c.put(x, y, U'▲', {141, 255, 58});
    s.c.put(x, y + 1, U'░', faded(s, {141, 255, 58}, 0.5));
  }
  return false;
}
void halloweenBurst(Stage& s, double age) {  // the bats scatter
  for (int n = 0; n < 34; ++n) {
    const double angle = noise(n) * 2 * PI, reach = age * (30 + noise(n, 2) * 55);
    s.c.write(s.cx + std::cos(angle) * reach, (int)(s.cy + std::sin(angle) * reach * 0.45),
              (int)(age * 18 + n) % 2 ? U"^v^" : U"~v~",
              faded(s, n % 2 ? RGB{255, 138, 31} : RGB{162, 77, 255}, 1.2 - age));
  }
}

// ---- Dracula: a castle under a crescent moon, with lightning. ----
void bolt(Stage& s, int seed, double x, double bottom, RGB color) {
  for (int y = 0; y < bottom; ++y) {
    const double step = noise(seed, y) - 0.5;
    x += step * 4;
    s.c.put(x, y, step > 0.17 ? U'\\' : step < -0.17 ? U'/' : U'│', color);
  }
}
void draculaBack(Stage& s, double t) {
  disc(s, 13, 5, 8, faded(s, {248, 248, 242}, 0.75));
  disc(s, 17, 4, 7, s.look.back);  // bites the disc into a crescent
  for (int n = 0; n < 60; ++n)
    s.c.put(noise(n) * s.w, noise(n, 2) * s.h * 0.6, U'·',
            faded(s, {189, 147, 249}, 0.3 + 0.4 * noise(n, (int)(t * 3))));
  const int blocks = s.w / 9 + 1;
  for (int n = 0; n < blocks; ++n) {
    const bool tower = n % 3 == 0;
    const int left = n * 9, tall = (int)(s.h * (tower ? 0.34 : 0.17) + noise(n) * 3), top = s.h - tall;
    const RGB stone = faded(s, {75, 62, 100}, 0.9);
    for (int y = top; y < s.h; ++y)
      for (int x = left + (tower ? 2 : 0); x < left + (tower ? 7 : 9); ++x) s.c.put(x, y, U'█', stone);
    if (tower) {  // a pointed roof with a pennant
      for (int k = 0; k < 4; ++k) s.c.write(left + 4 - k, top - 4 + k, std::u32string(k * 2 + 1, U'▲'), stone);
      s.c.write(left + 4, top - 5, (int)(t * 5) % 2 ? U"►" : U"■", {255, 85, 85});
    } else
      for (int x = left; x < left + 9; x += 2) s.c.put(x, top - 1, U'▄', stone);
    for (int y = top + 2; y < s.h - 1; y += 3)
      for (int x = left + 3; x < left + 7; x += 3)
        if (noise(x, y) < 0.4) s.c.put(x, y, U'■', mix({255, 184, 108}, {255, 85, 85}, noise(x, (int)(t * 2 + y))));
  }
  const int strike = (int)(t / 0.9);
  if (wrap(t, 0.9) < 0.12) bolt(s, strike, noise(strike) * s.w, s.h * 0.6, faded(s, {220, 200, 255}, 0.8));
}
bool draculaArrive(Stage& s, const Flight& f, double t) {  // dripping down like blood
  const double p = done(f, t);
  if (p >= 1) return true;
  if (p > 0) {
    const double y = f.y * p * p;
    for (int k = 1; k < 3; ++k) s.c.put(f.x, y - k, k < 3 ? U'│' : U'·', faded(s, {255, 85, 85}, 0.8 - k * 0.13));
    s.c.put(f.x, y, U'▼', {255, 85, 85});
  }
  return false;
}
void draculaBurst(Stage& s, double age) {
  if (age < 0.6)
    for (int n = 0; n < 5; ++n)
      bolt(s, n * 31 + (int)(age * 14), s.w * (0.1 + 0.2 * n), s.cy - 3 + noise(n) * 8, faded(s, WHITE, 1 - age));
  if (age < 0.12)
    for (auto& cell : s.c.cells) cell.bg = mix(cell.bg, {189, 147, 249}, 0.35 * (1 - age / 0.12));
}

// ---- Cyberpunk: neon towers, slanted rain and air traffic. ----
void cyberBack(Stage& s, double t) {
  for (int n = 0; n < s.w * s.h / 45; ++n) {
    const double y = wrap(noise(n, 2) * s.h + t * (22 + noise(n) * 14), s.h);
    const double x = wrap(noise(n, 1) * s.w - y * 0.6, s.w);
    s.c.put(x, y, U'/', faded(s, {0, 240, 255}, 0.22 + 0.2 * noise(n, 3)));
  }
  for (int n = 0, x = 0; x < s.w; ++n) {
    const int wide = 5 + (int)(noise(n) * 6), tall = 3 + (int)(noise(n, 2) * s.h * 0.34), top = s.h - tall;
    const RGB light = n % 3 == 0 ? RGB{0, 240, 255} : n % 3 == 1 ? RGB{252, 238, 10} : RGB{255, 0, 130};
    for (int y = top; y < s.h; ++y)
      for (int dx = 0; dx < wide; ++dx) {
        const bool window = dx % 2 == 1 && y % 2 == 0 && noise(x + dx, y + (int)(t * 0.7 + n)) < 0.45;
        s.c.put(x + dx, y,
                window     ? U'▪'
                : y == top ? U'▀'
                           : U'▒',
                window ? faded(s, light, 0.95) : faded(s, y == top ? light : RGB{40, 44, 62}, 0.8));
      }
    x += wide + 1;
  }
  for (int n = 0; n < 4; ++n) {
    const double x = wrap((n % 2 ? -1 : 1) * t * (20 + n * 7) + n * 31, s.w + 16) - 8;
    s.c.write(x, 1 + n * 2, n % 2 ? U"◄■=- - -" : U"- - -=■►",
              faded(s, n % 2 ? RGB{255, 0, 130} : RGB{252, 238, 10}, 0.85));
  }
}
bool cyberArrive(Stage& s, const Flight& f, double t) {  // rows snap together from both sides in jerks
  const double p = done(f, t), step = std::floor(p * 7) / 7;
  if (p >= 1) return true;
  if (p > 0) {
    const double shift = (((int)f.y) % 2 ? 1 : -1) * std::pow(1 - step, 2) * s.w * 0.7;
    s.c.put(f.x + shift, f.y, U"▀▄▌▐▒"[(int)(noise(f.n, (int)(t * 20)) * 5)],
            noise((int)f.y, (int)(t * 12)) < 0.5 ? RGB{252, 238, 10} : RGB{0, 240, 255});
  }
  return false;
}
void cyberBurst(Stage& s, double age) {  // the picture tears into slices
  const int shifts[] = {-11, -6, 5, 9};
  for (int n = 0; n < (int)((1.1 - age) * 9); ++n) {
    const int y = (int)(noise(n, (int)(age * 16)) * s.h), shift = shifts[(int)(noise(n, (int)(age * 16) + 5) * 4)];
    auto begin = s.c.cells.begin() + (size_t)y * s.w;
    std::rotate(begin, begin + (((-shift) % s.w) + s.w) % s.w, begin + s.w);
    for (int x = 0; x < s.w; x += 3)
      if (noise(x, y) < 0.25) s.c.put(x, y, U'▬', n % 2 ? RGB{252, 238, 10} : RGB{0, 240, 255});
  }
}

// ---- Hyperwave: a striped sunset over a neon grid. ----
void hyperBack(Stage& s, double t) {
  const int horizon = std::max(s.under + 8, s.h - 8), radius = std::max(1, s.under - 1);
  for (int y = 0; y < s.under; ++y) {
    const double height = (s.under - y - 0.5) / radius;
    if (height > 1 || (height < 0.6 && (int)(y + t * 1.5) % 3 == 0)) continue;
    const int half = (int)(std::sqrt(1 - height * height) * radius * 3);
    for (int x = (int)s.cx - half; x <= (int)s.cx + half; ++x)
      s.c.put(x, y, U'█', faded(s, mix({255, 46, 136}, {255, 210, 63}, height), 0.55));
  }
  const int rows = s.h - horizon;
  for (int row = 0; row < rows; ++row) {
    const double nearness = (row + 1.0) / rows, ahead = 5.5 / (row + 0.6), behind = 5.5 / (row + 1.6);
    const bool across = row == 0 || (int)(ahead + t * 3.2) != (int)(behind + t * 3.2);
    const double spread = 2.2 + row * 3.4;
    for (int x = 0; x < s.w; ++x) {
      const double lane = (x - s.cx) / spread;
      const bool along = std::abs(lane - std::round(lane)) * spread < 0.5;
      if (!across && !along) continue;
      const char32_t slant = std::abs(lane) < 0.5 ? U'│' : lane > 0 ? U'\\' : U'/';
      s.c.put(x, horizon + row,
              row == 0 ? U'═'
              : along  ? slant
                       : U'─',
              faded(s, neon(s, (double)x / s.w * 0.5 + t * 0.12), row == 0 ? 1.0 : 0.25 + 0.6 * nearness));
    }
  }
}
bool hyperArrive(Stage& s, const Flight& f, double t) {  // rushing forward from the horizon
  const double p = done(f, t), e = p * p * p, fromY = std::min(s.h - 1, s.under + 8);
  if (p >= 1) return true;
  if (p > 0)
    s.c.put(s.cx + (f.x - s.cx) * e, fromY + (f.y - fromY) * e,
            p > 0.75   ? U'■'
            : p > 0.45 ? U'▪'
                       : U'·',
            neon(s, f.n / 90.0 + t * 0.5));
  return false;
}
void hyperBurst(Stage& s, double age) {  // speed lines shoot sideways
  for (int n = 0; n < 46; ++n) {
    const double y = noise(n) * s.h, from = age * (40 + noise(n, 2) * 70);
    const int side = n % 2 ? 1 : -1;
    for (int k = 0; k < 10; ++k)
      s.c.put(s.cx + side * (from + k), y, U'━', faded(s, neon(s, noise(n, 3)), (1 - age / 1.1) * k / 10.0));
  }
}

// ---- Inferno: a wall of flame and rising embers. ----
void infernoBack(Stage& s, double t) {
  const int rows = std::max(4, s.h / 3);
  for (int x = 0; x < s.w; ++x) {
    const double level =
        0.55 + 0.22 * std::sin(x / 4.0 + t * 5) + 0.2 * std::sin(x / 1.9 - t * 8) + 0.12 * std::sin(x / 9.0 - t * 2);
    const int peak = s.h - std::max(1, (int)(rows * level));
    for (int y = std::max(peak, 0); y < s.h; ++y) {
      const double depth = (double)(y - peak) / rows;
      s.c.put(x, y, U"░▒▓█"[std::min(3, y - peak)],
              depth < 0.4 ? mix({190, 30, 10}, {255, 106, 31}, depth * 2.5)
                          : mix({255, 106, 31}, {255, 225, 90}, (depth - 0.4) * 1.8));
    }
  }
  drift(s, t, U"·•*.'", 40, -5, 2, {255, 59, 31}, {255, 210, 63});
}
bool infernoArrive(Stage& s, const Flight& f, double t) {  // embers swirl up and forge each letter
  const double p = done(f, t), left = std::pow(1 - p, 2);
  if (p >= 1) return true;
  if (p > 0)
    for (int k = 2; k >= 0; --k) {
      const double lag = std::pow(1 - std::max(0.0, p - k * 0.06), 2);
      s.c.put(f.x + std::sin(lag * 8 + f.n) * 7 * lag, f.y + (s.h - f.y) * lag, k ? U'·' : U'•',
              mix({255, 250, 220}, {255, 59, 31}, left + k * 0.3));
    }
  return false;
}
void infernoBurst(Stage& s, double age) {  // a ring of fire
  const double radius = 4 + age * 80, power = 1 - age / 1.1;
  for (int y = 0; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x) {
      const double gap = radius - std::hypot(x - s.cx, (y - s.cy) * 2) + noise(x, y + (int)(age * 20)) * 5;
      if (gap >= 0 && gap < 8)
        s.c.put(x, y, U"░▒▓█▓▒░░"[(int)gap], faded(s, mix({255, 59, 31}, {255, 225, 90}, gap / 8), power));
    }
}

// ---- Matrix: code rain, and the logo is what the rain leaves behind. ----
const std::u32string_view CODE = U"0123456789ABCDEF<>[]{}/\\|=+*#%$";
char32_t code(int a, int b) { return CODE[(size_t)(noise(a, b) * CODE.size())]; }
void matrixBack(Stage& s, double t) {
  const double fade = t < BOOM ? 1.0 : std::max(0.45, 1 - (t - BOOM) * 0.6);
  for (int x = 0; x < s.w; ++x) {
    const int length = 5 + (int)(noise(x, 1) * 10);
    const int head = (int)(t * (14 + noise(x, 2) * 20) + noise(x, 3) * s.h * 2) % (s.h + length);
    for (int n = 0; n < length; ++n) {
      const int y = head - n;
      s.c.put(x, y, code(x * 7 + y * 13, n == 0 ? (int)(t * 12) : 0),
              faded(s, n == 0 ? RGB{210, 255, 225} : RGB{61, 255, 143}, fade * (1 - (double)n / length) * 0.75));
    }
  }
}
bool matrixArrive(Stage& s, const Flight& f, double t) {
  const double p = done(f, t);
  if (p >= 1) return true;
  if (p > 0) {
    const double head = f.y * p;
    for (int n = 0; n < 4; ++n)
      s.c.put(f.x, head - n, code(f.n + n, (int)(t * 20)), n ? faded(s, {61, 255, 143}, 1 - n * 0.22) : WHITE);
  }
  return false;
}
void matrixBurst(Stage& s, double age) {  // two walls of code part from the middle
  for (int side : {-1, 1}) {
    const int row = (int)(s.cy + side * age * s.h * 0.75);
    for (int k = 0; k < 3; ++k)
      for (int x = 0; x < s.w; ++x)
        s.c.put(x, row - side * k, code(x + k * 101, (int)(age * 24)),
                faded(s, k ? RGB{61, 255, 143} : RGB{220, 255, 230}, (1 - age / 1.1) * (1 - k * 0.28)));
  }
}

// ---- Sakura: cherry trees grow and flower under a pale moon. ----
void sakuraBack(Stage& s, double t) {
  const double grown = ease((t - 0.1) / 1.6), bloom = ease((t - 1.0) / 2.0);
  disc(s, s.cx, 2, 7, faded(s, {255, 227, 238}, 0.35));
  for (int x = 0; x < s.w; ++x) {
    const int top = s.h - 2 - (int)(std::sin(x / 15.0 + 1) * 1.4 + 1.4);
    for (int y = top; y < s.h; ++y) s.c.put(x, y, y == top ? U'▒' : U'█', faded(s, {92, 42, 72}, y == top ? 1 : 0.6));
  }
  drift(s, t, U"•·°*,", 40, 2.2, 3, {255, 158, 199}, {255, 214, 232});
  const int side = std::clamp((s.w - 64) / 2, 9, 30), tall = (int)(s.h * 0.62);
  const RGB bark{128, 82, 104};
  for (int mirror : {1, -1}) {
    const double base = mirror > 0 ? side * 0.3 : s.w - 1 - side * 0.3;
    auto trunk = [&](int up) { return base + mirror * (up * 0.14 + std::sin(up / 4.0)); };
    const int reach = (int)(tall * grown);
    for (int up = 0; up < reach; ++up) s.c.write(trunk(up), s.h - 1 - up, up < tall / 3 ? U"██" : U"▐▌", bark);
    // Two limbs leave the trunk and climb toward the middle; flowers gather at their ends and the crown.
    const struct {
      int up, length;
      double size;
    } limbs[] = {{tall * 45 / 100, side * 2 / 3, 0.36}, {tall * 72 / 100, side / 2, 0.30}, {tall, 0, 0.55}};
    for (const auto& limb : limbs) {
      if (reach < limb.up) continue;
      for (int n = 1; n <= limb.length; ++n)
        s.c.put(trunk(limb.up) + mirror * n, s.h - 1 - limb.up - n / 3, mirror > 0 ? U'/' : U'\\', bark);
      const double px = trunk(limb.up) + mirror * limb.length, py = s.h - 1 - limb.up - limb.length / 3;
      const double radius = side * limb.size * bloom;
      for (int dy = -(int)(radius / 2); dy <= (int)(radius / 2); ++dy)
        for (int dx = -(int)radius; dx <= (int)radius; ++dx) {
          if (radius < 1 || dx * dx + 4.0 * dy * dy > radius * radius) continue;
          const double pick = noise(dx + 97, dy + limb.up * 89);
          if (pick > 0.76) continue;
          const double shimmer = 0.5 + 0.5 * std::sin(t * 2.2 + pick * 31);
          s.c.put(px + dx, py + dy, U"•*°○•·"[(int)(pick * 600) % 6],
                  mix(neon(s, pick + t * 0.03), WHITE, shimmer * 0.3));
        }
    }
  }
}
bool sakuraArrive(Stage& s, const Flight& f, double t) {  // blown in from the left as petals
  const double p = done(f, t);
  if (p >= 1) return true;
  if (p > 0)
    for (const auto& [lag, mark, light] : {std::tuple{0.10, U'·', 0.35}, {0.05, U'*', 0.6}, {0.0, U'•', 1.0}}) {
      const double away = std::pow(1 - std::max(0.0, p - lag), 2.0);
      s.c.put(f.x - away * s.w * 0.7, f.y + std::sin(p * 7 + f.n) * 3.5 * away - away * 5, mark,
              faded(s, neon(s, noise(f.n)), light));
    }
  return false;
}
void sakuraBurst(Stage& s, double age) {  // a shower of petals
  for (int n = 0; n < 260; ++n) {
    const double angle = n * 2.399, reach = std::max(0.0, 4 + age * 95 - n % 11 * 3);
    s.c.put(s.cx + std::cos(angle) * reach, s.cy + std::sin(angle) * reach * 0.5 + age * age * 6, U"•*°·"[n % 4],
            faded(s, mix(WHITE, neon(s, n / 23.0), age * 2), 1 - age / 1.1));
  }
}

const Scene SCENES[] = {
    {"void", voidBack, voidArrive, voidBurst},
    {"abyss", abyssBack, abyssArrive, abyssBurst},
    {"deepsea", deepBack, deepArrive, deepBurst},
    {"amber", amberBack, amberArrive, amberBurst},
    {"christmas", christmasBack, christmasArrive, christmasBurst},
    {"winter", winterBack, winterArrive, winterBurst},
    {"halloween", halloweenBack, halloweenArrive, halloweenBurst},
    {"dracula", draculaBack, draculaArrive, draculaBurst},
    {"cyberpunk", cyberBack, cyberArrive, cyberBurst},
    {"hyperwave", hyperBack, hyperArrive, hyperBurst},
    {"inferno", infernoBack, infernoArrive, infernoBurst},
    {"matrix", matrixBack, matrixArrive, matrixBurst},
    {"sakura", sakuraBack, sakuraArrive, sakuraBurst},
};
}  // namespace

const Scene* findScene(const std::string& name) {
  for (const Scene& scene : SCENES)
    if (name == scene.name) return &scene;
  return nullptr;
}
}  // namespace fx
