# ALTR: design

## Intent
A C++ terminal version of Vantage (`..\vantage-main`) that looks and moves like qbittomon
(`..\qbit-torrent monitor`). Assumed why: a lighter app of the user's own, in that style.

## Goals (first version)
- Add (capture current login, or sign in new), switch, PLAY (Valorant or League), rename, delete accounts.
- Daily store, Night Market, featured bundles; locker; stats.
- Per-account login state and the 8 s sign-out watch while the app is open.
- Startup sequence (logo assembles from code rain), progress glint, status blink, header pulse,
  screen fade, switchable themes. Keyboard driven.

## Non-goals
Images, video, self-update, tray and background mode, notifications, tracker.gg, TCNO import.
Neither original project is modified.

## Approaches
- **Terminal app (chosen).** Same look as qbittomon; no pictures or video.
- Graphical window. Could show skin art, but does not look like qbittomon and is much more work.

## Decisions
- C++20, CMake, MSVC, vcpkg manifest: `ftxui`, `nlohmann-json`, `tomlplusplus`.
- Windows APIs for the rest: WinHTTP (HTTP), BCrypt and DPAPI (crypto), Tool Help (processes).
- One self-contained `altr.exe`: libraries and C++ runtime linked statically, themes compiled in.
- Theme files reuse qbittomon's TOML format.
- Behaviour follows the JavaScript source; where this document is silent, the source decides.
  Timing and drawing maths follow the Python source.

## Shared account data (builder's call, please check)
ALTR reads and writes Vantage's own folder, `%APPDATA%\valorant-account-manager`, in the same
format. Riot replaces the saved login token on use, so two separate copies would break each other.
- Format: JSON encrypted as Electron `safeStorage` does it: `v10` + 12-byte nonce + AES-256-GCM,
  with the key in `Local State`, protected by DPAPI. `Local State` is never rewritten if present.
- Before the first write, the `accounts` folder is copied to `accounts.pre-cpp`.
- It refuses to change accounts while `Vantage.exe` is running.
- Not yet verified: reading files written by the original Vantage (there were none on the build PC).

## Constraints and safety
- Keep the original's safeguards: backup before every switch (keep 5), path check inside the Riot
  Client folder, atomic writes with retry, confirm before switch and delete.
- Certificate checks are disabled for 127.0.0.1 only.
- Tokens and passwords are never logged or shown.

## Testing
One `ctest` executable with assert checks for pure logic (crypto round trip, token and storefront
parsing, launch decisions, animation maths). Switching and launching need a real Riot Client and are
checked by hand.
