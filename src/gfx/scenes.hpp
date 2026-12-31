#pragma once
#include "fx.hpp"

namespace fx {

struct Stage {
  Canvas& c;
  const Theme& look;
  int w, h, under;  // `under` is the first row below the logo
  double cx, cy;    // the logo's centre
};

struct Flight {
  double x, y;  // where it ends up
  int n;        // its number, for variety
  double start, length;
};
struct Scene {
  const char* name;
  void (*back)(Stage&, double t);
  bool (*arrive)(Stage&, const Flight&, double t);
  void (*burst)(Stage&, double age);  // the 1.1 seconds after the logo lands
};
const Scene* findScene(const std::string& name);  // nullptr when there is no such scene

}  // namespace fx
