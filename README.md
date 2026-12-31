# altr

**Switching made easy.** A fast, animated Riot account switcher for Windows that runs in the terminal.

Keep several Riot accounts in one place, switch between them, launch Valorant or League of Legends, and see each
account's store, locker, rank and penalties without opening the game. It is written in C++ and builds to a single
`altr.exe` with everything inside: no installer, no runtime, no DLLs.

```
 ▼▲ ALTR   ● Riot session active        token ━━━━━━━━━━━━━━━━╸─────── 42:00            store resets 01:47:35
╭─ ACCOUNTS ───────── by recent ─╮╭─ PROFILE ────────────────────────────────────────────────────────────────╮
│▌ ♥ TenZ                      ● ││ TenZ  TenZ#DEMO                                                          │
│▌ Radiant  LV 512               ││ Radiant 62 RR  ·  Level 512                                              │
│  ♥ SMURF             PENALTY ○ ││                                                                          │
│  Gold 1  LV 58                 ││  1 STORE   2 LOCKER   3 STATS                                            │
│  ♥ ALT               EXPIRED ○ ││                                                                          │
│  Silver 3  LV 31               ││ ╭─────────────────────────────────╮ ╭─ ♥ WISHLIST ────────────────────╮  │
│                                ││ │ Prime Vandal                    │ │ Reaver Sheriff                  │  │
│                                ││ │ 1775 VP               ♦ Premium │ │ 1775 VP               ♦ Premium │  │
│                                ││ ╰─────────────────────────────────╯ ╰─────────────────────────────────╯  │
╰────────────────────────────────╯╰──────────────────────────────────────────────────────────────────────────╯
 ACCOUNT   S  switch    P  play    R  refresh    A  add    E  rename    X  delete
 VIEW      L  all stores    W  wishlist    V  theme    T  settings    ?  all keys    Q  quit
```

*(The built-in demo, `altr --demo`, uses made-up data.)*

> **Unofficial.** altr is not endorsed by or affiliated with Riot Games. It relies on undocumented Riot endpoints that
> can change or stop working at any time, and using third-party tools may be against Riot's Terms of Service. Use it
> at your own risk.

## Contents

- [Features](#features)
- [Requirements](#requirements)
- [Build](#build)
- [Getting started](#getting-started)
- [Keys](#keys)
- [Command line](#command-line)
- [Privacy and security](#privacy-and-security)
- [Customising](#customising)
- [Troubleshooting](#troubleshooting)
- [Project layout](#project-layout)
- [Credits](#credits)
- [License](#license)

## Features

**Accounts**
- Switch accounts without typing a password again, then launch Valorant or League.
- One-click desktop shortcuts that switch to an account and start the game.
- Rename, delete, filter and sort.
- A countdown showing how long the current session token has left.

**Store**
- Daily offers, Night Market and featured bundles.
- Every account's store on one screen.
- A wishlist: matching skins are marked wherever they appear.
- The last store seen is kept per account and shown with its age after the session expires.

**Profile**
- Rank, RR, level and wallet (VP, Radianite, Kingdom Credits).
- Locker: loadout, owned skins and agents.
- Stats for competitive, unrated, swiftplay or all queues: win rate, K/D, ACS, ADR, headshots, agents, maps and
  recent matches.
- A rank rating graph over your recent ranked games.
- Queue timeouts, restrictions and warnings, with the time or games left.
- Opens the account's tracker.gg page in your browser.

**Interface**
- 13 themes, each with its own animated intro.
- Keyboard and mouse.
- Streamer mode, which hides Riot IDs.

Store, stats and penalty features are for Valorant. League of Legends support covers launching the game.

## Requirements

- Windows 10 or 11, 64-bit
- The Riot Client, installed and signed in at least once

To build it you also need:

- Visual Studio with the **Desktop development with C++** workload
- [vcpkg](https://github.com/microsoft/vcpkg) at `C:\vcpkg`
- CMake 3.25 or newer, if you build with CMake

## Build

```powershell
git clone https://github.com/wawa2009/valorant-account-manager.git
cd valorant-account-manager
```

### CMake

```powershell
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
ctest --test-dir build -C Release
```

The program is written to `dist\altr.exe`. Copy it anywhere and run it.

### Visual Studio

Open `altr.vcxproj`, choose **Release** and **x64**, and build. `tests.vcxproj` builds the test program.

The first build downloads and compiles the libraries (FTXUI, nlohmann/json and toml++), so it takes a while.

## Getting started

1. Run `altr --demo` to look around with fake data. Nothing is read or changed.
2. Sign in to the Riot Client with your first account and tick **Stay signed in**.
3. Run `altr`, press **A** and type a label for the account, then:
   - press **Tab** to save the account that is signed in now, or
   - press **Enter** to restart the Riot Client and sign in to a different one. It is saved once you have signed in.
4. Repeat for each account.
5. Select an account and press **S** to switch to it, or **P** to switch and play.

Two things to know:

- Switching and playing **close and restart the Riot Client**.
- **Never press Sign out** in the Riot Client. It invalidates the saved login on Riot's side. Switch with altr instead.

### When data refreshes

Riot's session tokens last about an hour.

- The **signed-in** account renews when you press **R**. If the Riot Client is closed, altr starts it in the system tray.
- **Other** accounts keep showing their last saved data until you switch to them.
- Penalties are only as current as the last fetch, so no `PENALTY` mark is not a guarantee.

Saved logins are only kept fresh while altr is open. It does not run in the background.

## Keys

Press **?** in the app for this list. Most items on screen can also be clicked, and the wheel scrolls.

| Key | Action |
|---|---|
| `Up` `Down` | Choose an account |
| `1` `2` `3` | Store, Locker, Stats |
| `PgUp` `PgDn` | Scroll |
| `S` | Switch to the account |
| `P` | Switch if needed, then play |
| `G` | Choose Valorant or League for Play |
| `R` / `Ctrl+R` | Refresh this account / all accounts |
| `A` `E` `X` | Add, rename, delete |
| `/` | Filter accounts |
| `O` | Change sort order |
| `U` | Change the stats queue |
| `F` | Open the tracker.gg page |
| `D` | Make a desktop shortcut |
| `M` | Night Market |
| `B`, `[` `]` | Bundles |
| `L` | All stores |
| `W` | Wishlist |
| `V` | Theme menu with live preview |
| `T` | Settings |
| `Z` | Animation: full, subtle or off |
| `I` | Replay the intro |
| `H` | Streamer mode |
| `Q` | Quit |

## Command line

| Command | What it does |
|---|---|
| `altr` | Opens the app |
| `altr --demo` | Fake data; reads and changes nothing |
| `altr --check` | Read-only check that this PC's saved accounts can be opened |
| `altr --switch "label"` | Switches to an account |
| `altr --play "label"` | Switches if needed and starts Valorant |
| `altr --play "label" --game lol` | The same for League of Legends |

`--switch` and `--play` are what the desktop shortcuts use. Close the app before using them.

## Privacy and security

- **No passwords.** You sign in through the Riot Client; altr saves the session it creates.
- **Encrypted at rest.** Saved sessions are encrypted with AES-256-GCM, using a key protected by Windows DPAPI, so
  they open only for your Windows user. Treat them like passwords all the same: never share these files.
- **Backups.** The live Riot Client session is backed up before each switch, keeping the last five.
- **Network.** altr talks to Riot's servers, the local Riot Client and [valorant-api.com](https://valorant-api.com)
  (names of skins, maps and agents). There is no telemetry and no server of its own. Certificate checks are turned off
  only for the local client at `127.0.0.1`.
- **Streamer mode** covers Riot IDs on screen and in the window title. It does not cover labels you typed yourself,
  so avoid using real usernames as labels.

| Location | Contents |
|---|---|
| `%APPDATA%\valorant-account-manager` | Saved accounts and session backups |
| `%LOCALAPPDATA%\altr` | Settings, wishlist, saved stores and cached game content |

The accounts folder uses the same format as the original Vantage app. Do not run both at once: altr refuses to change
accounts while `Vantage.exe` is running.

## Customising

### Themes

Built in: Void, Abyss, Deep Sea, Amber, Christmas, Winter, Halloween, Dracula, Cyberpunk, Hyperwave, Inferno, Matrix
and Sakura.

To add your own, copy [`themes/_template.toml`](themes/_template.toml) into a `themes` folder next to `altr.exe`,
rename it and change the colours. Set `scene` to choose its intro. Press **V** in the app to pick it.

### Name and branding

Edit [`src/brand.hpp`](src/brand.hpp) and rebuild:

```cpp
#define BRAND_NAME "altr"                     // header, window title, intro logo and messages
#define BRAND_TAGLINE "SWITCHING MADE EASY"   // under the intro logo
#define BRAND_ID "altr"                       // settings folder under %LOCALAPPDATA%
```

The large intro logo is drawn from the name. Changing `BRAND_ID` starts settings afresh; saved accounts are unaffected.

## Troubleshooting

| Problem | What to do |
|---|---|
| "Saved API session expired" | Press **S** to switch to that account |
| "Riot wants a new login" | Sign in to that account in the Riot Client; it is saved automatically |
| "Close the original Vantage first" | Quit Vantage from its tray icon |
| Riot Client not found | Start the Riot Client once, so Windows records where it lives |
| A game needs an update | Press **Update** in the Riot Client, then **P** again |
| The window does not resize or the title is not centred | These work in the classic console, not Windows Terminal |

## Project layout

| Path | Contents |
|---|---|
| `src/main.cpp`, `src/brand.hpp` | Entry point; name and tagline |
| `src/core` | Saved accounts, Riot's local and online APIs, switching and launching |
| `src/platform` | Windows calls and encryption |
| `src/gfx` | Animation, intro scenes and the logo |
| `src/ui` | Screens, keys and mouse |
| `themes` | Theme files, built into the exe |
| `tests` | Test program |
| `docs/design.md` | Design decisions |

## Credits

- **@wawa2009** — Author / Owner.
- **[Vantage](https://github.com/vgcarchive/vantage)**, my friend's original app (by @wawa2009). altr is a fork of it,
  and owes it the account switching and the way it talks to Riot.
- **Claude** (Anthropic's AI model), for assisting with the translation to C++ and porting features.
- The animation and themes are inspired by qbittomon.
- [FTXUI](https://github.com/ArthurSonzogni/FTXUI), [nlohmann/json](https://github.com/nlohmann/json) and
  [toml++](https://github.com/marzer/tomlplusplus).
- Game content from [valorant-api.com](https://valorant-api.com); endpoint notes from
  [valapidocs](https://valapidocs.techchrism.me).

Valorant, League of Legends, Riot Games and all associated properties are trademarks or registered trademarks of
Riot Games, Inc.

## License

Released under the [MIT License](LICENSE).
