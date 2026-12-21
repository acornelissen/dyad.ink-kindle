#pragma once
// Kindle, bare system: KOReader sync (progress, bookmarks, clippings,
// reading sessions) without leaking the account.
//
// Credentials. The firmware keeps the whole account (user name, password,
// server URL, custom headers) in /.crosspoint/koreader.json on the storage,
// a FAT partition any computer can read over USB. On a bare system the file
// lives in the image instead: kCredDir / kCredFile, by the rules of
// KindlePrivateFile.h (0700 folder, 0600 file, atomic write, no symlinks, at
// most kMaxFileBytes). A koreader.json left on the storage is untrusted (a
// planted file could send the account to another server): it is overwritten
// with zeros and removed at start, never read. Framework: the firmware's
// file, unchanged.
//
// Server URL (owner's decision, one switch: kBareHttpsOnly). Bare: https
// only; a URL without a scheme means https (the firmware adds http://), and
// any other scheme makes the base URL empty, so no request is ever built
// (the hardened fetch refuses a URL without http(s)://). The sync and
// sign-in screens show kHttpRefusedText instead of bringing Wi-Fi up.
//
// Sync on sleep (bare): the link comes up through the Wi-Fi helper and the
// whole sync, joining included, gets kSleepSyncCapMs; then the link goes
// down before the suspend.
//
// Host-tested in tests/kindle_kosync_test.cpp.

#include <cctype>
#include <cstring>
#include <string>

#include "KindlePrivateFile.h"

namespace kindle_kosync {

constexpr const char* kCredDir = kindle_private_file::kCredDir;
constexpr const char* kCredFile = "koreader.json";
constexpr const char* kSharedFile = "/.crosspoint/koreader.json";  // the firmware's path, storage-relative
constexpr size_t kMaxFileBytes = 16 * 1024;

constexpr bool kBareHttpsOnly = true;
constexpr const char* kHttpRefusedText = "Sync server must use https://";

// Sync on sleep: joining Wi-Fi and every request together.
constexpr long kSleepSyncCapMs = 20 * 1000;

// The credential folder (kCredDir, or CPK_TEST_CRED_DIR for tests).
using kindle_private_file::credDir;

// --- the URL rule -------------------------------------------------------

inline bool hasScheme(const std::string& url, const char* scheme) {
  const size_t n = std::strlen(scheme);
  if (url.size() < n + 3 || url.compare(n, 3, "://") != 0) return false;
  for (size_t i = 0; i < n; ++i)
    if (std::tolower(static_cast<unsigned char>(url[i])) != scheme[i]) return false;
  return true;
}

// The base URL on this system. `setting` is the configured server URL,
// `upstream` what the firmware's getBaseUrl() made of it (default server if
// empty, http:// added if no scheme, trailing slashes removed). Framework:
// upstream. Bare: https only; empty = refused.
inline std::string baseUrl(bool bare, const std::string& setting, const std::string& upstream) {
  if (!bare || !kBareHttpsOnly) return upstream;
  std::string url = upstream;
  if (!setting.empty() && setting.find("://") == std::string::npos && hasScheme(url, "http"))
    url = "https://" + url.substr(std::strlen("http://"));
  return hasScheme(url, "https") && url.size() > std::strlen("https://") ? url : std::string();
}

// --- the credential file (KindlePrivateFile.h) ----------------------------

using kindle_private_file::Read;
using kindle_private_file::wipeShared;

constexpr kindle_private_file::Store kStore{kCredFile, kSharedFile, kMaxFileBytes};

inline Read readFile(const std::string& dir, const char* name, std::string& out) {
  return kindle_private_file::readFile(dir, name, out, kMaxFileBytes);
}

inline bool writeFile(const std::string& dir, const char* name, const std::string& data) {
  return kindle_private_file::writeFile(dir, name, data, kMaxFileBytes);
}

// Start-up on a bare system: removes the storage copy, then reads the
// private file. The storage copy is never read.
inline Read loadBare(const std::string& sharedPath, const std::string& dir, std::string& json, bool& wiped) {
  return kindle_private_file::loadBare(kStore, sharedPath, dir, json, wiped);
}

}  // namespace kindle_kosync
