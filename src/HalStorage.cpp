#include "HalStorage.h"

#include "KindlePrivacy.h"
#include "SimulatorStorageRoot.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>
#include <vector>

HalStorage HalStorage::instance;
HalStorage::HalStorage() {}

namespace {
using crosspoint_simulator::storageRoot;

// Kindle: these lines go to crosspoint.log, and a storage path can name a
// book or an author. Log it from the storage root ("/Books/..."), through the
// same scrubber as the firmware's lines (KindlePrivacy.h).
void logStorageProblem(const std::string &what, const std::string &path,
                       const std::string &detail) {
  std::string root = storageRoot();
  while (root.size() > 1 && root.back() == '/') {
    root.pop_back();
  }
  std::string shown = path;
  if (root.size() > 1 && path.compare(0, root.size(), root) == 0 &&
      (path.size() == root.size() || path[root.size()] == '/')) {
    shown = path.size() == root.size() ? "/" : path.substr(root.size());
  }
  std::string line = "[SIM] " + what + ": " + shown + detail;
  kindle_privacy::scrubLogLine(line);
  fprintf(stderr, "%s\n", line.c_str());
}

bool containsUnsafeSegment(const std::string &path) {
  std::stringstream stream(path);
  std::string segment;
  while (std::getline(stream, segment, '/')) {
    if (segment == "..") {
      return true;
    }
  }
  return false;
}

std::string resolveStoragePath(const char *path) {
  std::string logical = path ? std::string(path) : std::string("/");
  if (logical.empty()) {
    logical = "/";
  }
  if (containsUnsafeSegment(logical)) {
    logStorageProblem("rejected unsafe storage path", logical, "");
    return {};
  }
  while (!logical.empty() && logical.front() == '/') {
    logical.erase(logical.begin());
  }

  std::string root = storageRoot();
  while (root.size() > 1 && root.back() == '/') {
    root.pop_back();
  }
  if (logical.empty()) {
    return root;
  }
  return root + "/" + logical;
}

bool ensureParentDirectories(const std::string &full) {
  const size_t slash = full.find_last_of('/');
  if (slash == std::string::npos) {
    return true;
  }
  const std::string parent = full.substr(0, slash);
  if (parent.empty()) {
    return true;
  }
  for (size_t i = 1; i < parent.size(); ++i) {
    if (parent[i] == '/') {
      ::mkdir(parent.substr(0, i).c_str(), 0777);
    }
  }
  return ::mkdir(parent.c_str(), 0777) == 0 || errno == EEXIST;
}
} // namespace

// Kindle: dyad.ink 0ce668fc, before any transfer server runs. A Kindle
// can also have a plain text book called Vocabulary.txt. Only move the
// old writer's JSON Lines header, and never follow a link or replace a file.
static void adoptLegacyVocabulary() {
  const auto oldPath = resolveStoragePath("/Vocabulary.txt");
  const auto newPath = resolveStoragePath("/vocabulary.jsonl");
  struct stat st{};
  if (::lstat(newPath.c_str(), &st) == 0 || errno != ENOENT ||
      ::lstat(oldPath.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return;

  constexpr char prefix[] = "{\"v\":1,\"id\":\"";
  constexpr char suffix[] = "\",\"timestamp\":";
  constexpr size_t idStart = sizeof(prefix) - 1;
  constexpr size_t idEnd = idStart + 32;
  char header[idEnd + sizeof(suffix) - 1];
  const int fd = ::open(oldPath.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0) return;
  const auto n = ::read(fd, header, sizeof(header));
  ::close(fd);
  if (n != sizeof(header) || std::memcmp(header, prefix, idStart) ||
      std::memcmp(header + idEnd, suffix, sizeof(suffix) - 1)) return;
  for (size_t i = idStart; i < idEnd; ++i) {
    const char c = header[i];
    if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return;
  }
  if (::rename(oldPath.c_str(), newPath.c_str()) != 0)
    std::fprintf(stderr, "[kindle] could not move old vocabulary history\n");
}

bool HalStorage::begin() {
  const std::string root = storageRoot();
  for (size_t i = 1; i < root.size(); ++i) {
    if (root[i] == '/') {
      ::mkdir(root.substr(0, i).c_str(), 0777);
    }
  }
  if (::mkdir(root.c_str(), 0777) != 0 && errno != EEXIST) return false;
  adoptLegacyVocabulary();
  return true;
}
bool HalStorage::ready() const { return true; }
bool HalStorage::beginUsbDrive() { return false; }
bool HalStorage::disconnectUsbDriveHost() { return false; }
void HalStorage::endUsbDrive() {}
UsbDriveState HalStorage::usbDriveState() const {
  return UsbDriveState::Unsupported;
}
bool HalStorage::usbDriveHostSuspended() const { return false; }

class HalFile::Impl {
public:
  int fd = -1;
  std::string path;
  DIR *dir = nullptr;
  size_t directoryPosition = 0;

  bool open(const char *p, int flags) {
    path = p;
    // The simulator's FsApiConstants.h just includes <fcntl.h> and typedef int
    // oflag_t, so all O_* constants are already native POSIX values — pass them
    // straight through.
    fd = ::open(path.c_str(), flags, 0666);
    if (fd < 0) {
      const int err = errno;
      char detail[96];
      snprintf(detail, sizeof detail, " (flags=0x%x errno=%d %s)", flags, err,
               strerror(err));
      logStorageProblem("open failed", path, detail);
      errno = err;
    }
    return fd >= 0;
  }

  bool openAsDir(const char *p) {
    path = p;
    dir = opendir(p);
    directoryPosition = 0;
    return dir != nullptr;
  }

  bool isDir() const { return dir != nullptr; }
  bool isOpen() const { return fd >= 0 || dir != nullptr; }
};

HalFile::HalFile() : impl(new Impl()) {}
HalFile::~HalFile() {
  if (impl && impl->fd >= 0) {
    ::close(impl->fd);
    impl->fd = -1;
  }
}
HalFile::HalFile(HalFile &&other) : impl(std::move(other.impl)) {}
HalFile &HalFile::operator=(HalFile &&other) {
  if (this != &other) {
    if (impl && impl->fd >= 0) {
      ::close(impl->fd);
      impl->fd = -1;
    }
    impl = std::move(other.impl);
  }
  return *this;
}

void HalFile::flush() {
  if (impl && impl->fd >= 0)
    fsync(impl->fd);
}
bool HalFile::sync() {
  if (!impl || impl->fd < 0)
    return false;
  return fsync(impl->fd) == 0;
}
size_t HalFile::getName(char *name, size_t len) {
  if (!impl || impl->path.empty())
    return 0;
  size_t slash = impl->path.rfind('/');
  std::string fname =
      (slash == std::string::npos) ? impl->path : impl->path.substr(slash + 1);
  size_t n = std::min(fname.size(), len - 1);
  memcpy(name, fname.c_str(), n);
  name[n] = '\0';
  return n;
}
size_t HalFile::size() {
  if (!impl || impl->fd < 0)
    return 0;
  off_t cur = lseek(impl->fd, 0, SEEK_CUR);
  off_t end = lseek(impl->fd, 0, SEEK_END);
  lseek(impl->fd, cur, SEEK_SET);
  return end < 0 ? 0 : (size_t)end;
}
size_t HalFile::fileSize() { return size(); }
uint64_t HalFile::fileSize64() { return size(); }
uint32_t HalFile::modificationTime() {
  if (!impl || impl->path.empty())
    return 0;

  struct stat info{};
  const int result = (impl->fd >= 0) ? fstat(impl->fd, &info)
                                     : stat(impl->path.c_str(), &info);
  return result == 0 ? static_cast<uint32_t>(info.st_mtime) : 0;
}
bool HalFile::seek(size_t pos) {
  if (!impl || impl->fd < 0)
    return false;
  return lseek(impl->fd, (off_t)pos, SEEK_SET) >= 0;
}
bool HalFile::seek64(uint64_t pos) {
  if (!impl || impl->fd < 0)
    return false;
  if (pos > static_cast<uint64_t>(std::numeric_limits<off_t>::max()))
    return false;
  return lseek(impl->fd, static_cast<off_t>(pos), SEEK_SET) >= 0;
}
bool HalFile::seekCur(int64_t offset) {
  if (!impl || impl->fd < 0)
    return false;
  return lseek(impl->fd, (off_t)offset, SEEK_CUR) >= 0;
}
bool HalFile::seekSet(size_t offset) {
  if (!impl) return false;
  if (impl->dir) {
    // LibraryBuilder closes a parent directory while it walks a child, then
    // reopens and resumes it. A POSIX telldir cookie is not valid for a new
    // stream, so replay the stable count of raw directory entries instead.
    rewinddir(impl->dir);
    for (size_t i = 0; i < offset; ++i) {
      if (readdir(impl->dir) == nullptr) return false;
    }
    impl->directoryPosition = offset;
    return true;
  }
  if (impl->fd < 0) return false;
  return lseek(impl->fd, (off_t)offset, SEEK_SET) >= 0;
}
bool HalFile::truncate(uint64_t length) {
  if (!impl || impl->fd < 0 ||
      length > static_cast<uint64_t>(std::numeric_limits<off_t>::max()))
    return false;
  return ftruncate(impl->fd, static_cast<off_t>(length)) == 0;
}
int HalFile::available() const {
  if (!impl || impl->fd < 0)
    return 0;
  off_t cur = lseek(impl->fd, 0, SEEK_CUR);
  off_t end = lseek(impl->fd, 0, SEEK_END);
  lseek(impl->fd, cur, SEEK_SET);
  return (int)(end - cur);
}
size_t HalFile::position() const {
  if (!impl) return 0;
  if (impl->dir) return impl->directoryPosition;
  if (impl->fd < 0) return 0;
  off_t pos = lseek(impl->fd, 0, SEEK_CUR);
  return pos < 0 ? 0 : (size_t)pos;
}
int HalFile::read(void *buf, size_t count) {
  if (!impl || impl->fd < 0)
    return -1;
  ssize_t n = ::read(impl->fd, buf, count);
  return (int)n;
}
int HalFile::read() {
  if (!impl || impl->fd < 0)
    return -1;
  uint8_t c;
  return (::read(impl->fd, &c, 1) == 1) ? c : -1;
}
// Kindle: every byte or a short count (write() may stop early; EINTR retried).
size_t HalFile::write(const void *buf, size_t count) {
  if (!impl || impl->fd < 0)
    return 0;
  const char *p = static_cast<const char *>(buf);
  size_t done = 0;
  while (done < count) {
    const ssize_t n = ::write(impl->fd, p + done, count - done);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      break;
    done += static_cast<size_t>(n);
  }
  return done;
}
size_t HalFile::write(const uint8_t *buf, size_t count) {
  return write(static_cast<const void *>(buf), count);
}
size_t HalFile::write(uint8_t b) {
  if (!impl || impl->fd < 0)
    return 0;
  return (::write(impl->fd, &b, 1) == 1) ? 1 : 0;
}
bool HalFile::rename(const char *newPath) {
  if (!impl || impl->path.empty()) {
    return false;
  }
  const std::string resolved = resolveStoragePath(newPath);
  if (resolved.empty()) {
    return false;
  }
  close();
  ensureParentDirectories(resolved);
  return ::rename(impl->path.c_str(), resolved.c_str()) == 0;
}
bool HalFile::isDirectory() const { return impl && impl->isDir(); }
void HalFile::rewindDirectory() {
  if (impl && impl->dir) {
    rewinddir(impl->dir);
    impl->directoryPosition = 0;
  }
}
bool HalFile::close() {
  if (!impl)
    return true;
  if (impl->dir) {
    closedir(impl->dir);
    impl->dir = nullptr;
  }
  // Kindle: the real result (a delayed write error shows up here).
  bool ok = true;
  if (impl->fd >= 0) {
    ok = ::close(impl->fd) == 0;
    impl->fd = -1;
  }
  return ok;
}
HalFile HalFile::openNextFile() {
  if (!impl || !impl->dir)
    return HalFile();
  while (true) {
    struct dirent *entry = readdir(impl->dir);
    if (!entry)
      return HalFile();
    ++impl->directoryPosition;
    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
      continue; // skip . and ..

    std::string childFsPath = impl->path;
    if (childFsPath.back() != '/')
      childFsPath += '/';
    childFsPath += entry->d_name;

    HalFile child;
    struct stat st;
    if (stat(childFsPath.c_str(), &st) != 0)
      continue;

    if (S_ISDIR(st.st_mode)) {
      child.impl->openAsDir(childFsPath.c_str());
    } else {
      child.impl->open(childFsPath.c_str(), O_RDONLY);
    }
    return child;
  }
}
bool HalFile::isOpen() const {
  if (!impl)
    return false;
  return impl->isOpen();
}
HalFile::operator bool() const { return isOpen(); }

HalFile HalStorage::open(const char *path, const oflag_t oflag) {
  std::string full = resolveStoragePath(path);
  HalFile f;
  if (full.empty()) {
    return f;
  }
  if ((oflag & O_CREAT) != 0) {
    ensureParentDirectories(full);
  }
  struct stat st;
  if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
    f.impl->openAsDir(full.c_str());
  } else {
    f.impl->open(full.c_str(), oflag);
  }
  return f;
}
bool HalStorage::mkdir(const char *path, const bool /*pFlag*/) {
  std::string full = resolveStoragePath(path);
  if (full.empty()) {
    return false;
  }
  // Create all intermediate directories (mkdir -p semantics).
  for (size_t i = 1; i < full.size(); ++i) {
    if (full[i] == '/') {
      ::mkdir(full.substr(0, i).c_str(),
              0777); // ignore errors (may already exist)
    }
  }
  return ::mkdir(full.c_str(), 0777) == 0 || errno == EEXIST;
}
bool HalStorage::exists(const char *path) {
  std::string full = resolveStoragePath(path);
  if (full.empty()) {
    return false;
  }
  struct stat buffer;
  return (stat(full.c_str(), &buffer) == 0);
}
bool HalStorage::remove(const char *path) {
  std::string full = resolveStoragePath(path);
  if (full.empty()) {
    return false;
  }
  return ::remove(full.c_str()) == 0;
}
bool HalStorage::rename(const char *oldPath, const char *newPath) {
  std::string o = resolveStoragePath(oldPath);
  std::string n = resolveStoragePath(newPath);
  if (o.empty() || n.empty()) {
    return false;
  }
  ensureParentDirectories(n);
  return ::rename(o.c_str(), n.c_str()) == 0;
}
bool HalStorage::replaceFile(const char *tmpPath, const char *path) {
  return rename(tmpPath, path);
}
static bool removeDirRecursive(const std::string &full) {
  DIR *d = opendir(full.c_str());
  if (!d)
    return ::remove(full.c_str()) == 0; // might be a plain file
  struct dirent *entry;
  while ((entry = readdir(d)) != nullptr) {
    if (entry->d_name[0] == '.')
      continue;
    std::string child = full + "/" + entry->d_name;
    struct stat st;
    if (stat(child.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
      removeDirRecursive(child);
    } else {
      ::remove(child.c_str());
    }
  }
  closedir(d);
  return ::rmdir(full.c_str()) == 0;
}

bool HalStorage::rmdir(const char *path) {
  std::string full = resolveStoragePath(path);
  if (full.empty()) {
    return false;
  }
  return removeDirRecursive(full);
}
bool HalStorage::removeDir(const char *path) {
  std::string full = resolveStoragePath(path);
  if (full.empty()) {
    return false;
  }
  return removeDirRecursive(full);
}

String HalStorage::readFile(const char *path) {
  HalFile f = open(path, O_RDONLY);
  if (!f)
    return String("");
  size_t s = f.size();
  std::string content(s, '\0');
  f.read((void *)content.data(), s);
  return String(content);
}
bool HalStorage::readFileToStream(const char *path, Print &out,
                                  size_t chunkSize) {
  HalFile f = open(path, O_RDONLY);
  if (!f)
    return false;
  std::vector<char> buf(chunkSize);
  int n;
  while ((n = f.read(buf.data(), chunkSize)) > 0) {
    out.write(reinterpret_cast<const uint8_t *>(buf.data()), n);
  }
  return true;
}
size_t HalStorage::readFileToBuffer(const char *path, char *buffer,
                                    size_t bufferSize, size_t maxBytes) {
  HalFile f = open(path, O_RDONLY);
  if (!f)
    return 0;
  size_t toRead = bufferSize - 1;
  if (maxBytes > 0 && maxBytes < toRead)
    toRead = maxBytes;
  int n = f.read(buffer, toRead);
  if (n < 0)
    n = 0;
  buffer[n] = '\0';
  return n;
}
bool HalStorage::readFileToString(const char *moduleName,
                                  const std::string &path, size_t cap,
                                  std::string &out) {
  out.clear();
  HalFile file;
  if (!openFileForRead(moduleName, path, file) || file.isDirectory())
    return false;
  const size_t size = file.fileSize();
  if (size == 0 || size > cap)
    return false;
  out.resize(size);
  if (file.read(out.data(), size) != static_cast<int>(size)) {
    out.clear();
    return false;
  }
  return true;
}
// Kindle: atomic. Settings and every store go through here; writing the
// file in place (O_TRUNC, then the bytes) left it empty or cut short when
// the storage filled up or the Kindle lost power mid-write. Now: a hidden
// temp file beside it, every byte checked, fsync, close checked, then
// rename over the old one (atomic on the Kindle's filesystems). On any
// failure the old file stays and the temp file is removed.
bool HalStorage::writeFile(const char *path, const String &content) {
  const std::string full = resolveStoragePath(path);
  if (full.empty())
    return false;
  ensureParentDirectories(full);
  const size_t slash = full.rfind('/');
  std::string tmp = full.substr(0, slash + 1) + "." + full.substr(slash + 1) + ".tmpXXXXXX";
  const int fd = mkstemp(&tmp[0]);
  if (fd < 0) {
    logStorageProblem("write failed", full, std::string(" (") + strerror(errno) + ")");
    return false;
  }
  const char *data = content.c_str();
  const size_t len = content.length();
  size_t done = 0;
  while (done < len) {
    const ssize_t n = ::write(fd, data + done, len - done);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      break;
    done += static_cast<size_t>(n);
  }
  const int writeErrno = errno;
  const bool synced = done == len && fsync(fd) == 0;
  const bool closed = ::close(fd) == 0;
  if (!synced || !closed || ::rename(tmp.c_str(), full.c_str()) != 0) {
    const int err = done < len ? writeErrno : errno;
    ::unlink(tmp.c_str());
    logStorageProblem("write failed", full, std::string(" (") + strerror(err) + ")");
    return false;
  }
  // The rename itself reaches the storage with the folder.
  const int dirFd = ::open(full.substr(0, slash ? slash : 1).c_str(), O_RDONLY | O_DIRECTORY);
  if (dirFd >= 0) {
    fsync(dirFd);
    ::close(dirFd);
  }
  return true;
}
bool HalStorage::ensureDirectoryExists(const char *path) { return mkdir(path); }

bool HalStorage::openFileForRead(const char *moduleName, const char *path,
                                 HalFile &file) {
  file = open(path, O_RDONLY);
  return file.isOpen();
}
bool HalStorage::openFileForRead(const char *moduleName,
                                 const std::string &path, HalFile &file) {
  return openFileForRead(moduleName, path.c_str(), file);
}
bool HalStorage::openFileForRead(const char *moduleName, const String &path,
                                 HalFile &file) {
  return openFileForRead(moduleName, path.c_str(), file);
}
bool HalStorage::openFileForWrite(const char *moduleName, const char *path,
                                  HalFile &file) {
  // O_RDWR, not O_WRONLY, to match SDCardManager::openFileForWrite on device
  // (O_RDWR | O_CREAT | O_TRUNC). Firmware reads back from a write handle while
  // it is still open -- Section::loadPageDuringBuild seeks into the .bin it is
  // building to render an already-written page. On a write-only fd that read
  // fails and the page renders blank.
  file = open(path, O_RDWR | O_CREAT | O_TRUNC);
  return file.isOpen();
}
bool HalStorage::openFileForWrite(const char *moduleName,
                                  const std::string &path, HalFile &file) {
  return openFileForWrite(moduleName, path.c_str(), file);
}
bool HalStorage::openFileForWrite(const char *moduleName, const String &path,
                                  HalFile &file) {
  return openFileForWrite(moduleName, path.c_str(), file);
}

std::vector<String> HalStorage::listFiles(const char *path, int maxFiles) {
  std::vector<String> result;
  std::string full = resolveStoragePath(path);
  if (full.empty()) {
    return result;
  }
  DIR *dir = opendir(full.c_str());
  if (!dir)
    return result;
  struct dirent *entry;
  while ((entry = readdir(dir)) != nullptr && (int)result.size() < maxFiles) {
    if (entry->d_name[0] == '.')
      continue; // skip . and ..
    result.push_back(String(entry->d_name));
  }
  closedir(dir);
  return result;
}

uint64_t HalStorage::sdTotalBytes() {
  struct statvfs vfs;
  
  if (statvfs(resolveStoragePath(NULL).c_str(), &vfs) != 0) {
    return 0;
  }
  
  return (uint64_t)vfs.f_blocks * ((vfs.f_frsize != 0) ? vfs.f_frsize : vfs.f_bsize);
}

bool HalStorage::sdUsedBytes(uint64_t& usedBytes) {
  struct statvfs vfs;

  if (statvfs(resolveStoragePath(NULL).c_str(), &vfs) != 0) {
    usedBytes = 0;
    return false;
  }

  uint64_t bsize = (vfs.f_frsize != 0) ? vfs.f_frsize : vfs.f_bsize;
  usedBytes = (uint64_t)(vfs.f_blocks - vfs.f_bfree) * bsize;
  
  return true;
}
