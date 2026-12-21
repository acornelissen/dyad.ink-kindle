#pragma once
// Kindle, bare Oasis 3: turn the whole screen by 180 degrees when the Kindle
// is turned round for the other hand, as the stock reader does.
//
// The Oasis has its page-turn buttons on one long edge. Held with them on the
// right is the default ("upright"); turned round, they are on the left and
// everything CrossPoint shows is turned by 180 degrees: the panel image, the
// touch coordinates (before HalGPIO's panel-to-firmware mapping) and the two
// buttons, so the physically lower one is always "next". The firmware's own
// orientation setting works on top of this and knows nothing about it.
//
// The bma2x2 accelerometer's sysfs `value` file reads "x y z", about 1024 per
// g. Measured on one Oasis 3: buttons right, upright y = +780..+850; turned
// round y = -915..-935; flat on a table y = about -10. Rule: y >= +400 =
// upright, y <= -400 = turned round, anything else (flat, on its side, no
// reading) keeps the current state. A change needs two samples in a row.
//
// This header holds the decisions and the bounded reads; HalGPIO.cpp wires
// them up (CPK_AUTO_FLIP, CPK_TEST_ACCEL_PATH, the state across restarts).

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace kindle_flip {

constexpr int kThreshold = 400;      // |y| from which the hold is decided
constexpr int kSamplesToFlip = 2;    // the same new state this many times in a row
constexpr int kMinValue = -32768;    // each axis must fit a signed 16-bit value
constexpr int kMaxValue = 32767;
constexpr size_t kMaxValueBytes = 63;  // longer = not a reading
constexpr const char* kSensorName = "bma2x2";
constexpr const char* kInputRoot = "/sys/class/input";
constexpr const char* kStateFile = ".kindle-flip";  // in the data folder (the cwd)

struct Reading {
  int x = 0, y = 0, z = 0;
};

namespace detail {

inline bool isBlank(char c) { return c == ' ' || c == '\t'; }

// One signed decimal (optional + or -, 1..5 digits) in kMinValue..kMaxValue.
inline bool parseAxis(const char*& p, const char* end, int& out) {
  bool negative = false;
  if (p < end && (*p == '-' || *p == '+')) {
    negative = *p == '-';
    ++p;
  }
  long value = 0;
  int digits = 0;
  while (p < end && *p >= '0' && *p <= '9') {
    if (++digits > 5) return false;
    value = value * 10 + (*p - '0');
    ++p;
  }
  if (digits == 0) return false;
  if (negative) value = -value;
  if (value < kMinValue || value > kMaxValue) return false;
  out = static_cast<int>(value);
  return true;
}

}  // namespace detail

// "x y z": three integers separated by spaces or tabs, optional blanks
// before, optional blanks and one newline after; nothing else (no NUL, no
// fourth number, no other characters). False for anything else.
inline bool parseReading(const char* buf, size_t len, Reading& out) {
  if (!buf || len == 0 || len > kMaxValueBytes) return false;
  const char* p = buf;
  const char* end = buf + len;
  if (end[-1] == '\n') --end;
  while (p < end && detail::isBlank(*p)) ++p;
  int v[3];
  for (int i = 0; i < 3; ++i) {
    if (i > 0) {
      if (p >= end || !detail::isBlank(*p)) return false;
      while (p < end && detail::isBlank(*p)) ++p;
    }
    if (!detail::parseAxis(p, end, v[i])) return false;
  }
  while (p < end && detail::isBlank(*p)) ++p;
  if (p != end) return false;
  out = {v[0], v[1], v[2]};
  return true;
}

enum class Pose { Upright, Flipped, Unsure };

inline Pose poseFromY(int y) {
  if (y >= kThreshold) return Pose::Upright;
  if (y <= -kThreshold) return Pose::Flipped;
  return Pose::Unsure;
}

// The state at start-up (and at the restart after a wake): the reading if it
// is decisive, else the last known state.
inline bool initialFlipped(const Reading* r, bool last) {
  if (!r) return last;
  const Pose pose = poseFromY(r->y);
  if (pose == Pose::Unsure) return last;
  return pose == Pose::Flipped;
}

// While awake: one sample per call (nullptr = no reading). The state changes
// after kSamplesToFlip decisive samples in a row for the other state; a
// sample for the current state, an undecided one or no reading starts the
// count again.
class Tracker {
 public:
  explicit Tracker(bool flipped = false) : flipped_(flipped) {}

  bool flipped() const { return flipped_; }

  // True when this sample changed the state.
  bool sample(const Reading* r) {
    const Pose pose = r ? poseFromY(r->y) : Pose::Unsure;
    const bool other = pose != Pose::Unsure && (pose == Pose::Flipped) != flipped_;
    if (!other) {
      pending_ = 0;
      return false;
    }
    if (++pending_ < kSamplesToFlip) return false;
    pending_ = 0;
    flipped_ = !flipped_;
    return true;
  }

 private:
  bool flipped_;
  int pending_ = 0;
};

// Page-turn buttons: is this key "next page"? KEY_PAGEDOWN is next on an
// upright Oasis; CPK_PAGE_KEYS_SWAP=1 swaps that base mapping and turning
// the Kindle round swaps it again.
inline bool keyIsNext(bool pageDown, bool swapped, bool flipped) {
  bool next = pageDown;
  if (swapped) next = !next;
  if (flipped) next = !next;
  return next;
}

// Touch, in panel coordinates normalized to 0..1 (0 = left/top edge of the
// panel as the touch controller reports it): the point turned by 180 degrees.
// Pixel x of a panel W wide sits at x / (W - 1), so this is x -> W - 1 - x,
// the same move as rotate180() makes for the image.
inline void flipTouch(float& u, float& v) {
  u = 1.0f - u;
  v = 1.0f - v;
}

// A dense 8-bit image (row stride = width) turned by 180 degrees in place:
// pixel (x, y) moves to (w - 1 - x, h - 1 - y), which in row-major order is
// the whole buffer reversed.
inline void rotate180(uint8_t* px, size_t w, size_t h) {
  std::reverse(px, px + w * h);
}

// "0"/"1" (CPK_AUTO_FLIP, CPK_AUTO_FLIP_STATE): 0 or 1; -1 unset or empty;
// -2 anything else.
inline int parseSwitch(const char* v) {
  if (!v || !*v) return -1;
  if (std::strcmp(v, "0") == 0) return 0;
  if (std::strcmp(v, "1") == 0) return 1;
  return -2;
}

// The saved state file: "0" or "1", one optional newline. -1 otherwise.
inline int parseState(const char* buf, size_t len) {
  if (len == 2 && buf[1] == '\n') len = 1;
  if (len != 1) return -1;
  if (buf[0] == '0') return 0;
  if (buf[0] == '1') return 1;
  return -1;
}

// Reads at most `cap` bytes of a regular file (no FIFO or device, no symlink
// as the last component). Returns the byte count, or -1 if it cannot be
// read or holds more than `cap` bytes.
inline ssize_t readSmallFile(const char* path, char* buf, size_t cap) {
  if (!path || !*path) return -1;
  const int f = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
  if (f < 0) return -1;
  struct stat st{};
  if (fstat(f, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(f);
    return -1;
  }
  // One byte more than allowed, to tell "exactly cap" from "longer".
  ssize_t total = 0;
  while (static_cast<size_t>(total) <= cap) {
    const ssize_t n = read(f, buf + total, cap + 1 - static_cast<size_t>(total));
    if (n < 0) {
      close(f);
      return -1;
    }
    if (n == 0) break;
    total += n;
  }
  close(f);
  if (static_cast<size_t>(total) > cap) return -1;
  return total;
}

// One reading from the sensor's value file. False = no reading.
inline bool readValue(const char* path, Reading& out) {
  char buf[kMaxValueBytes + 1];
  const ssize_t n = readSmallFile(path, buf, kMaxValueBytes);
  if (n <= 0) return false;
  return parseReading(buf, static_cast<size_t>(n), out);
}

// The saved state (data folder): 0, 1 or -1 (missing or not "0"/"1").
inline int readState(const char* path) {
  char buf[4];
  const ssize_t n = readSmallFile(path, buf, 3);
  if (n <= 0) return -1;
  return parseState(buf, static_cast<size_t>(n));
}

// Saves the state as "0\n" or "1\n". Never follows a symlink at `path`.
inline bool writeState(const char* path, bool flipped) {
  const int f = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK,
                     0644);
  if (f < 0) return false;
  struct stat st{};
  bool ok = fstat(f, &st) == 0 && S_ISREG(st.st_mode);
  if (ok) ok = write(f, flipped ? "1\n" : "0\n", 2) == 2;
  close(f);
  return ok;
}

// The accelerometer's value file: <root>/input<N> whose `name` reads exactly
// "bma2x2" (one optional newline), resolved to its real folder, which must
// lie under /sys/devices/ (unless `root` is not the default, for tests).
// Empty if there is none.
inline std::string findSensorValuePath(const std::string& root = kInputRoot) {
  DIR* d = opendir(root.c_str());
  if (!d) return {};
  std::string found;
  while (const dirent* e = readdir(d)) {
    const char* n = e->d_name;
    if (std::strncmp(n, "input", 5) != 0 || !n[5] || std::strlen(n) > 10) continue;
    bool digits = true;
    for (const char* c = n + 5; *c; ++c) digits = digits && *c >= '0' && *c <= '9';
    if (!digits) continue;
    const std::string dir = root + "/" + n;
    char name[32];
    const ssize_t len = readSmallFile((dir + "/name").c_str(), name, sizeof(name) - 1);
    if (len <= 0) continue;
    size_t l = static_cast<size_t>(len);
    if (name[l - 1] == '\n') --l;
    if (l != std::strlen(kSensorName) || std::memcmp(name, kSensorName, l) != 0) continue;
    char real[PATH_MAX];
    if (!realpath(dir.c_str(), real)) continue;
    const std::string resolved(real);
    if (root == kInputRoot && resolved.compare(0, 13, "/sys/devices/") != 0) continue;
    found = resolved + "/value";
    break;
  }
  closedir(d);
  return found;
}

}  // namespace kindle_flip
