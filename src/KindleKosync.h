#pragma once
// Kindle, bare system: KOReader sync (progress, bookmarks, clippings,
// reading sessions) without leaking the account.
//
// Credentials. The firmware keeps the whole account (user name, password,
// server URL, custom headers) in /.crosspoint/koreader.json on the storage,
// a FAT partition any computer can read over USB. On a bare system the file
// lives in the image instead: kCredDir (root only, 0700) / kCredFile (0600),
// replaced atomically (a 0600 temp file made with O_EXCL|O_NOFOLLOW in the
// same folder, fsync, rename), read with O_NOFOLLOW and at most kMaxFileBytes.
// A koreader.json left on the storage is untrusted (a planted file could
// send the account to another server): it is overwritten with zeros and
// removed at start, never read. Framework: the firmware's file, unchanged.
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

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

namespace kindle_kosync {

constexpr const char* kCredDir = "/etc/cxpoint";
constexpr const char* kCredFile = "koreader.json";
constexpr const char* kSharedFile = "/.crosspoint/koreader.json";  // the firmware's path, storage-relative
constexpr size_t kMaxFileBytes = 16 * 1024;

constexpr bool kBareHttpsOnly = true;
constexpr const char* kHttpRefusedText = "Sync server must use https://";

// Sync on sleep: joining Wi-Fi and every request together.
constexpr long kSleepSyncCapMs = 20 * 1000;

// The credential folder: kCredDir, or CPK_TEST_CRED_DIR (tests; absolute;
// environment only, both launchers refuse CPK_TEST_* from crosspoint.conf).
inline std::string credDir() {
  const char* test = std::getenv("CPK_TEST_CRED_DIR");
  return test && test[0] == '/' ? std::string(test) : std::string(kCredDir);
}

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

// --- the credential file --------------------------------------------------

enum class Read { Ok, Missing, Refused };

// Opens `dir` (no symlink) and checks it: a folder owned by this user that
// nobody else can enter. create: made 0700 when missing. -1 = refused/missing.
inline int openDir(const std::string& dir, bool create, bool& missing) {
  missing = false;
  int fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0 && errno == ENOENT) {
    if (!create) {
      missing = true;
      return -1;
    }
    if (mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) return -1;
    fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  }
  if (fd < 0) return -1;
  struct stat st{};
  if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

// Reads dir/name into out: a regular file owned by this user, no symlink,
// at most kMaxFileBytes.
inline Read readFile(const std::string& dir, const char* name, std::string& out) {
  out.clear();
  bool missing = false;
  const int dfd = openDir(dir, false, missing);
  if (dfd < 0) return missing ? Read::Missing : Read::Refused;
  // O_NONBLOCK: a FIFO planted here must not hang the start-up.
  const int fd = openat(dfd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  const int openErr = errno;
  close(dfd);
  if (fd < 0) return openErr == ENOENT ? Read::Missing : Read::Refused;
  struct stat st{};
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
      st.st_size > static_cast<off_t>(kMaxFileBytes)) {
    close(fd);
    return Read::Refused;
  }
  char buf[4096];
  while (true) {
    const ssize_t n = read(fd, buf, sizeof(buf));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 || out.size() + static_cast<size_t>(n) > kMaxFileBytes) {
      close(fd);
      std::fill(out.begin(), out.end(), '\0');
      out.clear();
      return Read::Refused;
    }
    if (n == 0) break;
    out.append(buf, static_cast<size_t>(n));
  }
  close(fd);
  return Read::Ok;
}

// Replaces dir/name with data: temp file (0600, O_EXCL|O_NOFOLLOW) in the
// same folder, fsync, rename, fsync of the folder.
inline bool writeFile(const std::string& dir, const char* name, const std::string& data) {
  if (data.size() > kMaxFileBytes) return false;
  bool missing = false;
  const int dfd = openDir(dir, true, missing);
  if (dfd < 0) return false;
  const std::string tmp = std::string(".") + name + ".tmp";
  unlinkat(dfd, tmp.c_str(), 0);  // a crash's leftover (a symlink is removed, not followed)
  const int fd = openat(dfd, tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0) {
    close(dfd);
    return false;
  }
  bool ok = fchmod(fd, 0600) == 0;
  size_t done = 0;
  while (ok && done < data.size()) {
    const ssize_t n = write(fd, data.data() + done, data.size() - done);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) ok = false;
    else done += static_cast<size_t>(n);
  }
  ok = ok && fsync(fd) == 0;
  ok = close(fd) == 0 && ok;
  ok = ok && renameat(dfd, tmp.c_str(), dfd, name) == 0;
  if (!ok) unlinkat(dfd, tmp.c_str(), 0);
  if (ok) fsync(dfd);
  close(dfd);
  return ok;
}

// The firmware's file on the storage: overwritten with zeros (a regular
// file; a symlink is removed without following it) and removed. True if
// something was removed.
inline bool wipeShared(const std::string& path) {
  struct stat st{};
  if (lstat(path.c_str(), &st) != 0) return false;
  if (S_ISREG(st.st_mode)) {
    const int fd = open(path.c_str(), O_WRONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat fst{};
    if (fd >= 0 && fstat(fd, &fst) == 0 && S_ISREG(fst.st_mode)) {
      static const char zeros[4096] = {};
      off_t left = fst.st_size;
      while (left > 0) {
        const ssize_t n = write(fd, zeros, left < static_cast<off_t>(sizeof(zeros)) ? left : sizeof(zeros));
        if (n <= 0) break;
        left -= n;
      }
      fsync(fd);
    }
    if (fd >= 0) close(fd);
  } else if (!S_ISLNK(st.st_mode)) {
    return false;  // a folder or a device: left alone
  }
  return unlink(path.c_str()) == 0;
}

// Start-up on a bare system: removes the storage copy, then reads the
// private file. The storage copy is never read.
inline Read loadBare(const std::string& sharedPath, const std::string& dir, std::string& json, bool& wiped) {
  wiped = wipeShared(sharedPath);
  return readFile(dir, kCredFile, json);
}

}  // namespace kindle_kosync
