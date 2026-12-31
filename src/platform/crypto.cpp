#include "crypto.hpp"
#include "win.hpp"

#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <wincrypt.h>

#include <nlohmann/json.hpp>
#include <stdexcept>

namespace crypto {
namespace {
using Bytes = PUCHAR;
Bytes bytes(std::string_view s) { return (PUCHAR)s.data(); }
void check(NTSTATUS status, const char* what) {
  if (status < 0) throw std::runtime_error(what);
}

std::string gcm(const std::string& key, std::string_view nonce, std::string_view input, std::string& tag,
                bool sealing) {
  BCRYPT_ALG_HANDLE alg{};
  BCRYPT_KEY_HANDLE handle{};
  check(BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0), "AES is unavailable.");
  BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
  check(BCryptGenerateSymmetricKey(alg, &handle, nullptr, 0, bytes(key), (ULONG)key.size(), 0), "Bad key.");
  BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
  BCRYPT_INIT_AUTH_MODE_INFO(info);
  info.pbNonce = bytes(nonce);
  info.cbNonce = (ULONG)nonce.size();
  info.pbTag = bytes(tag);
  info.cbTag = (ULONG)tag.size();
  std::string out(input.size(), 0);
  ULONG done = 0;
  NTSTATUS status = sealing ? BCryptEncrypt(handle, bytes(input), (ULONG)input.size(), &info, nullptr, 0, bytes(out),
                                            (ULONG)out.size(), &done, 0)
                            : BCryptDecrypt(handle, bytes(input), (ULONG)input.size(), &info, nullptr, 0, bytes(out),
                                            (ULONG)out.size(), &done, 0);
  BCryptDestroyKey(handle);
  BCryptCloseAlgorithmProvider(alg, 0);
  check(status, sealing ? "Encryption failed." : "Unable to decrypt saved data.");
  return out;
}

std::string dpapi(std::string_view input, bool protect) {
  DATA_BLOB in{(DWORD)input.size(), bytes(input)}, out{};
  BOOL ok = protect ? CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
                    : CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
  if (!ok) throw std::runtime_error("Windows could not unlock the account key for this user.");
  std::string result((char*)out.pbData, out.cbData);
  LocalFree(out.pbData);
  return result;
}
}  // namespace

std::string b64encode(std::string_view data) {
  DWORD n = 0;
  const DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
  CryptBinaryToStringA((const BYTE*)data.data(), (DWORD)data.size(), flags, nullptr, &n);
  std::string out(n, 0);
  CryptBinaryToStringA((const BYTE*)data.data(), (DWORD)data.size(), flags, out.data(), &n);
  out.resize(n);
  return out;
}

std::string b64decode(std::string_view text) {
  if (text.empty()) return {};
  std::string clean(text);
  for (char& c : clean) c = c == '-' ? '+' : c == '_' ? '/' : c;
  while (clean.size() % 4) clean += '=';
  DWORD n = 0;
  if (!CryptStringToBinaryA(clean.data(), (DWORD)clean.size(), CRYPT_STRING_BASE64, nullptr, &n, nullptr, nullptr))
    throw std::runtime_error("Invalid base64 data.");
  std::string out(n, 0);
  CryptStringToBinaryA(clean.data(), (DWORD)clean.size(), CRYPT_STRING_BASE64, (BYTE*)out.data(), &n, nullptr, nullptr);
  out.resize(n);
  return out;
}

std::string sha256hex(std::string_view data) {
  unsigned char hash[32];
  check(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, bytes(data), (ULONG)data.size(), hash, 32), "Hashing failed.");
  static const char* digits = "0123456789abcdef";
  std::string out;
  for (unsigned char b : hash) out += {digits[b >> 4], digits[b & 15]};
  return out;
}

std::string random(size_t n) {
  std::string out(n, 0);
  check(BCryptGenRandom(nullptr, bytes(out), (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG), "No random numbers.");
  return out;
}

std::string seal(const std::string& key, std::string_view plain) {
  std::string nonce = random(12), tag(16, 0);
  std::string cipher = gcm(key, nonce, plain, tag, true);
  return "v10" + nonce + cipher + tag;
}

std::string open(const std::string& key, std::string_view sealed) {
  if (sealed.size() < 31 || sealed.substr(0, 3) != "v10") throw std::runtime_error("Unable to decrypt saved data.");
  std::string tag(sealed.substr(sealed.size() - 16));
  return gcm(key, sealed.substr(3, 12), sealed.substr(15, sealed.size() - 31), tag, false);
}

std::string masterKey(const std::filesystem::path& dataDir, bool create) {
  const auto file = dataDir / "Local State";
  if (auto text = win::tryRead(file)) {
    auto state = nlohmann::json::parse(*text, nullptr, false);
    if (state.is_discarded() || !state.contains("os_crypt"))
      throw std::runtime_error("The account key file (Local State) is unreadable.");
    std::string blob = b64decode(state["os_crypt"].value("encrypted_key", ""));
    if (blob.substr(0, 5) != "DPAPI") throw std::runtime_error("Unknown account key format.");
    return dpapi(std::string_view(blob).substr(5), false);
  }
  if (!create) throw std::runtime_error("No saved account key yet.");
  std::string key = random(32);
  nlohmann::json state;
  state["os_crypt"]["encrypted_key"] = b64encode("DPAPI" + dpapi(key, true));
  win::writeAtomic(file, state.dump());
  return key;
}
}  // namespace crypto
