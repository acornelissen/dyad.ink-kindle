#pragma once
// Kindle, bare system: credential files kept in the image, not on the shared
// FAT drive (which any computer can read over USB).
//
// The firmware keeps its credential stores in /.crosspoint/ on the storage.
// On a bare system the stores that hold secrets (KOReader sync account,
// OPDS catalogues, OPDS OAuth tokens) live in kCredDir instead: a folder
// owned by this user that nobody else can enter (0700), each file 0600,
// replaced atomically (a 0600 temp file made with O_EXCL|O_NOFOLLOW in the
// same folder, fsync, rename), read with O_NOFOLLOW|O_NONBLOCK, regular
// files only, size-capped. A copy left on the storage is untrusted (a planted
// file could send credentials to another server): it is overwritten with
// zeros and removed, never read.
//
// Used by KindleKosync.h (sync account) and KindleOpds.h (catalogues,
// tokens). Host-tested in tests/kindle_kosync_test.cpp and
// tests/kindle_opds_test.cpp.

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <string>

namespace kindle_private_file {

constexpr const char* kCredDir = "/etc/cxpoint";

// The credential folder: kCredDir, or CPK_TEST_CRED_DIR (tests; absolute;
// environment only, both launchers refuse it from crosspoint.conf).
inline std::string credDir() {
  const char* test = std::getenv("CPK_TEST_CRED_DIR");
  return test && test[0] == '/' ? std::string(test) : std::string(kCredDir);
}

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
// at most maxBytes.
inline Read readFile(const std::string& dir, const char* name, std::string& out, size_t maxBytes) {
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
      st.st_size > static_cast<off_t>(maxBytes)) {
    close(fd);
    return Read::Refused;
  }
  char buf[4096];
  while (true) {
    const ssize_t n = read(fd, buf, sizeof(buf));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 || out.size() + static_cast<size_t>(n) > maxBytes) {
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

// Replaces dir/name with data (at most maxBytes): temp file (0600,
// O_EXCL|O_NOFOLLOW) in the same folder, fsync, rename, fsync of the folder.
inline bool writeFile(const std::string& dir, const char* name, const std::string& data, size_t maxBytes) {
  if (data.size() > maxBytes) return false;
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

// One store kept privately on a bare system.
struct Store {
  const char* file;        // name in the credential folder
  const char* sharedFile;  // the firmware's path, storage-relative ("/.crosspoint/...")
  size_t maxBytes;         // read and write cap
};

// Start-up (every load) on a bare system: removes the storage copy, then
// reads the private file. The storage copy is never read.
inline Read loadBare(const Store& store, const std::string& sharedPath, const std::string& dir, std::string& json,
                     bool& wiped) {
  wiped = wipeShared(sharedPath);
  return readFile(dir, store.file, json, store.maxBytes);
}

// The storage path of a store's firmware file under `root` (the storage
// root, trailing slashes ignored).
inline std::string sharedPath(std::string root, const Store& store) {
  while (root.size() > 1 && root.back() == '/') root.pop_back();
  return root + store.sharedFile;
}

}  // namespace kindle_private_file
