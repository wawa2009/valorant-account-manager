#include "actions.hpp"
#include "brand.hpp"
#include "store.hpp"
#include "ui.hpp"
#include "view.hpp"
#include "win.hpp"

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace {
std::filesystem::path exeDir() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(path).parent_path();
}

void print(fx::Canvas& canvas) {
  for (int y = 0; y < canvas.h; ++y) {
    std::wstring line;
    for (int x = 0; x < canvas.w; ++x) {
      const char32_t c = canvas.at(x, y).glyph;
      line += (wchar_t)(c < 0x10000 ? c : U'?');
    }
    puts(win::narrow(line).c_str());
  }
}

// What a desktop shortcut runs: switch to one account, and for --play start the game.
int oneClick() {
  int count = 0;
  wchar_t** raw = CommandLineToArgvW(GetCommandLineW(), &count);  // labels may not be ASCII
  std::vector<std::string> args;
  for (int n = 1; raw && n < count; ++n) args.push_back(win::narrow(raw[n]));
  LocalFree(raw);
  int code = 1;
  try {
    if (args.size() < 2) throw std::runtime_error("Say which account: --play \"label\"");
    const HANDLE only = CreateMutexW(nullptr, FALSE, L"Local\\" BRAND_ID);
    if (only && GetLastError() == ERROR_ALREADY_EXISTS)
      throw std::runtime_error(BRAND_NAME " is open. Press S or P in it, or close it and try again.");

    store::Store store(win::env(L"APPDATA") / "valorant-account-manager",
                       win::env(L"LOCALAPPDATA") / "Riot Games" / "Riot Client");
    store.beforeWrite = actions::refuseBesideOriginal;
    actions::Actions core(store);
    core.progress = [](const std::string& text) { puts(text.c_str()); };
    const std::string game = args.size() > 3 && args[2] == "--game" ? args[3] : "valorant";
    puts((args[0] == "--play" ? core.play(args[1], game) : core.switchTo(args[1])).c_str());
    while (core.waiting()) {  // Riot asked for a sign-in; finish once it happens
      Sleep(2000);
      if (const auto tick = core.tick(); !tick.notice.empty()) puts(tick.notice.c_str());
    }
    Sleep(3000);
    code = 0;
  } catch (const std::exception& error) {
    printf("Error: %s\nPress Enter to close.\n", error.what());
    getchar();
  }
  return code;
}
}  // namespace

int main(int argc, char** argv) {
  SetConsoleOutputCP(CP_UTF8);
  const std::string arg = argc > 1 ? argv[1] : "";
  const auto themes = exeDir() / "themes";
  try {
    if (arg == "--check") {  // read-only: proves this PC's saved accounts can be read
      store::Store store(win::env(L"APPDATA") / "valorant-account-manager",
                         win::env(L"LOCALAPPDATA") / "Riot Games" / "Riot Client");
      if (!std::filesystem::exists(store.data / "accounts" / "index.vam")) {
        puts("No saved accounts on this PC yet. Run " BRAND_NAME " and press A to add one.");
        return 0;
      }
      const auto index = store.list();
      int readable = 0;
      for (const auto& entry : index) {
        try {
          store.load(store::str(entry, "label")), ++readable;
        } catch (const std::exception&) {
        }
      }
      printf("Saved accounts in the index: %zu, readable: %d\n", index.size(), readable);
      return readable == (int)index.size() ? 0 : 1;
    }
    if (arg == "--snapshot") {
      fx::Canvas canvas;
      if (argc > 2) {
        fx::Theme theme;
        for (const auto& t : fx::loadThemes(themes))
          if (argc > 3 && t.name == argv[3]) theme = t;
        fx::Startup startup{theme};
        startup.draw(canvas, 110, 32, atof(argv[2]), {{U"√ ", U"Settings and themes loaded", fx::WHITE}});
      } else {
        auto state = view::demo();
        view::draw(canvas, 110, 32, state, fx::Theme{});
      }
      print(canvas);
      return 0;
    }
    if (arg == "--play" || arg == "--switch") return oneClick();
    const bool demo = arg == "--demo";
    if (!arg.empty() && !demo) {
      puts("Options: --demo | --check | --snapshot [seconds [theme]]");
      puts("         --play \"label\" [--game lol] | --switch \"label\"");
      return 2;
    }
    if (!demo) {
      CreateMutexW(nullptr, FALSE, L"Local\\" BRAND_ID);
      if (GetLastError() == ERROR_ALREADY_EXISTS) {
        puts(BRAND_NAME " is already running.");
        return 1;
      }
    }
    runUi(themes, demo);
    return 0;
  } catch (const std::exception& error) {
    fprintf(stderr, "Error: %s\n", error.what());
    return 1;
  }
}
