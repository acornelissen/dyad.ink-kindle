// Host test for the bare Oasis 3's 180-degree auto flip (KindleFlip.h):
// strict parsing of the accelerometer's "x y z" (limits, garbage, short and
// huge input = no reading), the thresholds and the two-sample rule (one
// stray sample does not flip, flat keeps the state), the start-up state,
// the page keys in both states with and without CPK_PAGE_KEYS_SWAP, the
// touch flip as the exact inverse of the image flip (Oasis 3 panel and odd
// sizes), the bounded file reads, the state file and the sensor search.
// Works in a fresh folder under KFL_DIR (default: $TMPDIR, else /tmp),
// removed at the end unless a check failed.
//   g++ -std=c++17 -Isrc tests/kindle_flip_test.cpp -o /tmp/kfl && /tmp/kfl
#include "KindleFlip.h"
#include "test_dir.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace kindle_flip;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static bool parses(const std::string& s, Reading* out = nullptr) {
  Reading r;
  const bool ok = parseReading(s.data(), s.size(), r);
  if (ok && out) *out = r;
  return ok;
}

static void writeBytes(const std::string& path, const std::string& bytes) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) {
    std::perror(path.c_str());
    std::exit(2);
  }
  std::fwrite(bytes.data(), 1, bytes.size(), f);
  std::fclose(f);
}

static Reading y(int value) {
  Reading r;
  r.y = value;
  return r;
}

// A pixel x on a panel W wide, as a touch: x / (W - 1); back to the
// nearest pixel.
static int pixelOf(float n, int extent) {
  return static_cast<int>(n * static_cast<float>(extent - 1) + 0.5f);
}

int main() {
  // --- parsing ---
  Reading r;
  expect(parses("12 850 600\n", &r) && r.x == 12 && r.y == 850 && r.z == 600, "plain reading");
  expect(parses("-3 -925 -510", &r) && r.x == -3 && r.y == -925 && r.z == -510,
         "negatives, no newline");
  expect(parses("+1 +2 +3\n", &r) && r.z == 3, "explicit plus signs");
  expect(parses("  1\t2   3  \n", &r) && r.y == 2, "blanks and tabs around and between");
  expect(parses("-32768 32767 0\n", &r) && r.x == -32768 && r.y == 32767, "limits accepted");
  expect(!parses("-32769 0 0\n"), "below -32768 refused");
  expect(!parses("0 32768 0\n"), "above 32767 refused");
  expect(!parses("0 0 000001\n"), "six digits refused");
  expect(!parses("0 99999999999999999999 0\n"), "huge number refused");
  expect(!parses(""), "empty refused");
  expect(!parses("\n"), "newline only refused");
  expect(!parses("1 2\n"), "two numbers refused");
  expect(!parses("1 2 3 4\n"), "four numbers refused");
  expect(!parses("1,2,3\n"), "commas refused");
  expect(!parses("1 2 3\n\n"), "two newlines refused");
  expect(!parses("1 2 x3\n"), "letter refused");
  expect(!parses("1 2 3x\n"), "trailing letter refused");
  expect(!parses("1 - 3\n"), "lone sign refused");
  expect(!parses("1 --2 3\n"), "double sign refused");
  expect(!parses("1 2\n3\n"), "newline inside refused");
  expect(!parses(std::string("1 2 3\0", 6)), "NUL refused");
  expect(!parses(std::string("1\0 2 3", 6)), "NUL inside refused");
  expect(!parses("1 2 0x3\n"), "hex refused");
  expect(!parses(std::string(70, ' ') + "1 2 3\n"), "longer than 63 bytes refused");
  {
    Reading keep;
    keep.x = 7;
    expect(!parseReading(nullptr, 0, keep) && keep.x == 7, "null buffer refused, output untouched");
    expect(!parseReading("1 2", 3, keep) && keep.x == 7, "refused input leaves output untouched");
  }

  // --- thresholds ---
  expect(poseFromY(400) == Pose::Upright, "y = +400 upright");
  expect(poseFromY(399) == Pose::Unsure, "y = +399 undecided");
  expect(poseFromY(-400) == Pose::Flipped, "y = -400 turned round");
  expect(poseFromY(-399) == Pose::Unsure, "y = -399 undecided");
  expect(poseFromY(-10) == Pose::Unsure, "flat (y = -10) undecided");
  expect(poseFromY(820) == Pose::Upright, "measured upright (+820)");
  expect(poseFromY(-925) == Pose::Flipped, "measured turned round (-925)");

  // --- start-up state ---
  {
    const Reading up = y(820), down = y(-925), flat = y(-10);
    expect(initialFlipped(&down, false), "start: decisive turned round wins over last upright");
    expect(!initialFlipped(&up, true), "start: decisive upright wins over last turned round");
    expect(initialFlipped(&flat, true) && !initialFlipped(&flat, false), "start: flat keeps last");
    expect(initialFlipped(nullptr, true) && !initialFlipped(nullptr, false),
           "start: no reading keeps last");
  }

  // --- two samples in a row ---
  {
    const Reading up = y(820), down = y(-925), flat = y(-10);
    Tracker t(false);
    expect(!t.sample(&down) && !t.flipped(), "one stray sample does not flip");
    expect(!t.sample(&up) && !t.flipped(), "back upright: still upright");
    expect(!t.sample(&down) && !t.flipped(), "a new first sample");
    expect(t.sample(&down) && t.flipped(), "second sample in a row flips");
    expect(!t.sample(&down) && t.flipped(), "further samples change nothing");
    expect(!t.sample(&flat) && !t.sample(&flat) && !t.sample(&flat) && t.flipped(),
           "flat keeps the state");
    expect(!t.sample(&up) && !t.sample(&flat) && !t.sample(&up) && t.flipped(),
           "an undecided sample breaks the run");
    expect(!t.sample(nullptr) && t.flipped(), "no reading keeps the state");
    expect(!t.sample(&up) && !t.sample(nullptr) && !t.sample(&up) && t.flipped(),
           "no reading breaks the run");
    expect(t.sample(&up) && !t.flipped(), "two upright in a row: upright again");
    Tracker s(true);
    expect(s.flipped() && !s.sample(&down) && s.flipped(), "starts turned round");
  }

  // --- page keys: lower button is next in both holds ---
  // Upright (buttons right): lower = KEY_PAGEDOWN. Turned round: the
  // physically lower button is the one that reports KEY_PAGEUP.
  expect(keyIsNext(true, false, false) && !keyIsNext(false, false, false),
         "upright: PAGEDOWN next, PAGEUP previous");
  expect(!keyIsNext(true, false, true) && keyIsNext(false, false, true),
         "turned round: PAGEUP next, PAGEDOWN previous");
  expect(!keyIsNext(true, true, false) && keyIsNext(false, true, false),
         "swap, upright: PAGEUP next");
  expect(keyIsNext(true, true, true) && !keyIsNext(false, true, true),
         "swap, turned round: PAGEDOWN next");

  // --- touch flip is the exact inverse of the image flip ---
  const int sizes[][2] = {{1264, 1680}, {1072, 1448}, {7, 5}, {9, 11}, {1, 3}, {401, 403}};
  for (const auto& sz : sizes) {
    const int w = sz[0], h = sz[1];
    std::vector<uint8_t> img(static_cast<size_t>(w) * h);
    for (size_t i = 0; i < img.size(); ++i) img[i] = static_cast<uint8_t>((i * 131u + 7u) & 0xFF);
    std::vector<uint8_t> turned = img;
    rotate180(turned.data(), w, h);
    bool imageOk = true, touchOk = true;
    for (int py = 0; py < h; ++py) {
      for (int px = 0; px < w; ++px) {
        // The image: what was at (px, py) is now at (w-1-px, h-1-py).
        const size_t from = static_cast<size_t>(py) * w + px;
        const size_t to = static_cast<size_t>(h - 1 - py) * w + (w - 1 - px);
        if (turned[to] != img[from]) imageOk = false;
        // The touch: a finger on the panel pixel where the image put (px, py)
        // turns back to (px, py), so it hits what the firmware drew there.
        float u = w > 1 ? static_cast<float>(w - 1 - px) / (w - 1) : 0.0f;
        float v = h > 1 ? static_cast<float>(h - 1 - py) / (h - 1) : 0.0f;
        flipTouch(u, v);
        const int bx = w > 1 ? pixelOf(u, w) : 0;
        const int by = h > 1 ? pixelOf(v, h) : 0;
        if (bx != px || by != py) touchOk = false;
        // ... and within float rounding of it, not half a pixel off.
        if (w > 1 && std::fabs(u * (w - 1) - px) > 1e-3f) touchOk = false;
        if (h > 1 && std::fabs(v * (h - 1) - py) > 1e-3f) touchOk = false;
      }
    }
    std::vector<uint8_t> twice = turned;
    rotate180(twice.data(), w, h);
    const std::string tag = std::to_string(w) + "x" + std::to_string(h);
    expect(imageOk, "image turned by 180 degrees, " + tag);
    expect(twice == img, "image turned twice is unchanged, " + tag);
    expect(touchOk, "touch flip lands on the same drawn pixel, " + tag);
  }
  {
    float u = 0.25f, v = 0.8f;
    flipTouch(u, v);
    flipTouch(u, v);
    expect(std::fabs(u - 0.25f) < 1e-6f && std::fabs(v - 0.8f) < 1e-6f, "touch flip twice = identity");
  }

  // --- switches and the state file contents ---
  expect(parseSwitch(nullptr) == -1 && parseSwitch("") == -1, "switch unset");
  expect(parseSwitch("0") == 0 && parseSwitch("1") == 1, "switch 0/1");
  expect(parseSwitch("yes") == -2 && parseSwitch("1 ") == -2 && parseSwitch("01") == -2 &&
             parseSwitch("2") == -2,
         "switch: anything else refused");
  expect(parseState("1\n", 2) == 1 && parseState("0", 1) == 0, "state 0/1");
  expect(parseState("1\n\n", 3) == -1 && parseState("x", 1) == -1 && parseState("", 0) == -1,
         "state: anything else refused");

  // --- files ---
  TestDir testDir("kfl", "KFL_DIR");
  if (testDir.path.empty()) return 2;
  const std::string& dir = testDir.path;
  const std::string value = dir + "/value";
  writeBytes(value, "4 -930 500\n");
  expect(readValue(value.c_str(), r) && r.y == -930, "value file read");
  writeBytes(value, "4 -930\n");
  expect(!readValue(value.c_str(), r), "short value file = no reading");
  writeBytes(value, "");
  expect(!readValue(value.c_str(), r), "empty value file = no reading");
  writeBytes(value, std::string(64, '1'));
  expect(!readValue(value.c_str(), r), "64-byte value file = no reading");
  writeBytes(value, "1 2 3\n" + std::string(100000, ' '));
  expect(!readValue(value.c_str(), r), "huge value file = no reading");
  writeBytes(value, std::string("1 2 3") + std::string(57, ' ') + "\n");
  expect(readValue(value.c_str(), r) && r.z == 3, "exactly 63 bytes still read");
  expect(!readValue((dir + "/missing").c_str(), r), "missing file = no reading");
  expect(!readValue(nullptr, r) && !readValue("", r), "no path = no reading");
  const std::string fifo = dir + "/fifo";
  expect(mkfifo(fifo.c_str(), 0600) == 0 && !readValue(fifo.c_str(), r),
         "FIFO refused without blocking");
  const std::string link = dir + "/link";
  writeBytes(value, "0 900 0\n");
  expect(symlink(value.c_str(), link.c_str()) == 0 && !readValue(link.c_str(), r),
         "symlink as the last component refused");
  expect(!readValue(dir.c_str(), r), "folder refused");

  const std::string state = dir + "/.kindle-flip";
  expect(readState(state.c_str()) == -1, "no state file = unknown");
  expect(writeState(state.c_str(), true) && readState(state.c_str()) == 1, "state saved: 1");
  expect(writeState(state.c_str(), false) && readState(state.c_str()) == 0, "state saved: 0");
  writeBytes(state, "1\n1\n");
  expect(readState(state.c_str()) == -1, "longer state file refused");
  const std::string target = dir + "/target";
  writeBytes(target, "keep");
  const std::string stateLink = dir + "/state-link";
  expect(symlink(target.c_str(), stateLink.c_str()) == 0 && !writeState(stateLink.c_str(), true),
         "state write refuses a symlink");
  {
    FILE* f = std::fopen(target.c_str(), "r");
    char buf[8] = {};
    const size_t n = f ? std::fread(buf, 1, sizeof(buf) - 1, f) : 0;
    if (f) std::fclose(f);
    expect(std::string(buf, n) == "keep", "symlink target untouched");
  }

  // --- sensor search ---
  const std::string root = dir + "/input";
  mkdir(root.c_str(), 0700);
  mkdir((root + "/input3").c_str(), 0700);
  writeBytes(root + "/input3/name", "cyttsp5_mt\n");
  mkdir((root + "/input6").c_str(), 0700);
  writeBytes(root + "/input6/name", "bma2x2\n");
  mkdir((root + "/input7x").c_str(), 0700);
  writeBytes(root + "/input7x/name", "bma2x2\n");
  mkdir((root + "/event6").c_str(), 0700);
  writeBytes(root + "/event6/name", "bma2x2\n");
  {
    const std::string found = findSensorValuePath(root);
    char real[PATH_MAX];
    const std::string want =
        std::string(realpath((root + "/input6").c_str(), real) ? real : "?") + "/value";
    expect(found == want, "sensor found by name: " + found);
  }
  writeBytes(root + "/input6/name", "bma2x2-other\n");
  expect(findSensorValuePath(root).empty(), "name must match exactly");
  writeBytes(root + "/input6/name", "BMA2X2\n");
  expect(findSensorValuePath(root).empty(), "name is case-sensitive");
  expect(findSensorValuePath(dir + "/nothing").empty(), "no input folder: none");

  std::printf("%s\n", failures ? "FAILED" : "all passed");
  testDir.keep = failures != 0;
  return failures ? 1 : 0;
}
