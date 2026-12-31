#pragma once
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace win {
namespace fs = std::filesystem;

std::wstring wide(std::string_view text);
std::string narrow(std::wstring_view text);
std::string lower(std::string_view text);  // invariant, Unicode aware
fs::path env(const wchar_t* name);
std::string utf8(const fs::path& path);
fs::path u8(std::string_view text);

std::optional<std::string> tryRead(const fs::path& path);
void write(const fs::path& path, std::string_view data);        // creates parents
void writeAtomic(const fs::path& path, std::string_view data);  // temp + rename, with retry

struct Response {
  int status = 0;
  std::string body;
};
// Certificate checks are skipped only when the host is 127.0.0.1.
Response http(const std::string& method, const std::string& url, const std::vector<std::string>& headers = {},
              const std::string& body = {}, int timeoutMs = 15000);

std::set<std::string> runningImages();                                   // lower-cased exe names, this process excluded
int run(const std::wstring& commandLine);                                // hidden, returns exit code
void launch(const fs::path& executable, const std::wstring& args = {});  // detached
std::optional<std::string> classesDefault(const std::wstring& subkey);
// Name and bytes of every resource of this type built into the program.
std::vector<std::pair<std::string, std::string>> resources(const wchar_t* type);
// The console's input settings, and turning off click-and-drag highlighting (QuickEdit).
unsigned long inputMode();
void setInputMode(unsigned long mode);
void disableSelection();
// Resizes our own console window, in characters. Returns the old size, or {0, 0} if nothing was changed
// (maximised, or a terminal such as Windows Terminal that owns its size).
std::pair<int, int> resizeConsole(int columns, int rows);
void openInBrowser(const std::string& url);  // https addresses only
// One argument, quoted so the program receiving it reads exactly this text.
std::wstring quoteArg(const std::wstring& value);
// Writes "<name>.lnk" on the desktop, replacing one of the same name. Returns its path.
fs::path desktopShortcut(const std::wstring& name, const fs::path& target, const std::wstring& args);
fs::path exePath();
std::wstring title();  // of the console window
void setTitle(std::string_view text);
// Windows only left-aligns title bars, so the text is pushed to the middle with spaces. Gives how many
// put `text` midway between what is left of it (`before`) and the window buttons. Widths are in pixels.
int titlePadding(int window, int text, int hundredSpaces, int before, int buttons);
// Unchanged when there is no title bar of our own to measure, as inside Windows Terminal.
std::string centredTitle(const std::string& text);
}  // namespace win
