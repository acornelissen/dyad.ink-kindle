#pragma once
// Kindle: the rules behind Dyadell's Home (dyad.ink's Open book home, 04994b31,
// on one screen; drawing and storage glue in KindleDyadellHome.cpp). What is
// kept between runs, in three small text files in /.crosspoint/:
//   kindle-home.txt          the daily reading goal and the Home pet
//   kindle-home-records.txt  minutes read today, the goal streak, the pet's card
//   kindle-home-place.txt    where the last book closed was left
// Anyone can edit the storage, so every file is read bounded and strictly:
// numbers in range, text tidied (control characters out, length capped), a
// path absolute. A file that does not check out is ignored. Nothing here is
// logged: the place names a book, and the records are the reader's habits.

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

#include "dyadink/LastLine.h"
#include "dyadink/PetStats.h"
#include "dyadink/ReadingLog.h"

namespace dyadell_home {

constexpr size_t kMaxFileBytes = 2048;  // each file; a larger one is not read
constexpr int kMaxGoalMinutes = 120;
constexpr int kDefaultGoalMinutes = 20;  // dyad.ink's default
constexpr int kGoalStep = 5;
constexpr size_t kMaxPathBytes = 512;
constexpr size_t kMaxChapterBytes = 160;

struct Prefs {
  int goalMinutes = kDefaultGoalMinutes;  // 0 = no goal
  int pet = 0;                            // 0 = none, else PET_* (1..3)
};

struct Records {
  reading_log::Log log;
  pet_stats::Stats stats;
};

struct Place {
  std::string path;
  std::string chapter;
  int page = 0;          // 1-based, in the chapter
  int pages = 0;         // in the chapter, estimated
  int minutesLeft = -1;  // in the chapter; -1 unknown
  std::string line;      // the last sentence before the place
};

namespace detail {

// One whole decimal number in [lo, hi], nothing else.
inline bool number(const std::string& text, const long long lo, const long long hi, long long& out) {
  if (text.empty() || text.size() > 11) return false;
  const char* begin = text.c_str();
  if (!(*begin == '-' || (*begin >= '0' && *begin <= '9'))) return false;
  char* end = nullptr;
  errno = 0;
  const long long v = std::strtoll(begin, &end, 10);
  if (errno != 0 || end != begin + text.size() || v < lo || v > hi) return false;
  out = v;
  return true;
}

// Splits `line` at single spaces into at most `max` fields; false on more.
inline bool fields(const std::string& line, std::string* out, const size_t max, size_t& count) {
  count = 0;
  size_t at = 0;
  while (at <= line.size()) {
    const size_t space = line.find(' ', at);
    const size_t end = space == std::string::npos ? line.size() : space;
    if (count == max) return false;
    out[count++] = line.substr(at, end - at);
    if (space == std::string::npos) break;
    at = space + 1;
  }
  return true;
}

// The lines of `text` (no CRs), calling `each(key, rest)`; stops on false.
template <typename Each>
bool lines(const std::string& text, Each each) {
  if (text.size() > kMaxFileBytes) return false;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(at, end - at);
    at = end + 1;
    if (line.empty()) continue;
    const size_t space = line.find(' ');
    if (!each(line.substr(0, space), space == std::string::npos ? std::string() : line.substr(space + 1))) {
      return false;
    }
  }
  return true;
}

inline bool hasControl(const std::string& s) {
  for (const unsigned char c : s) {
    if (c < 0x20 || c == 0x7F) return true;
  }
  return false;
}

}  // namespace detail

// "goal <0..120>\npet <0..3>\n"; a missing or bad line keeps its default.
inline Prefs parsePrefs(const std::string& text) {
  Prefs p;
  detail::lines(text, [&p](const std::string& key, const std::string& rest) {
    long long v = 0;
    if (key == "goal" && detail::number(rest, 0, kMaxGoalMinutes, v)) p.goalMinutes = static_cast<int>(v);
    if (key == "pet" && detail::number(rest, 0, pet_stats::CHARACTERS, v)) p.pet = static_cast<int>(v);
    return true;
  });
  return p;
}

inline std::string formatPrefs(const Prefs& p) {
  return "goal " + std::to_string(p.goalMinutes) + "\npet " + std::to_string(p.pet) + "\n";
}

// The goal for reading_log: none never counts as met.
inline uint32_t goalMs(const int goalMinutes) {
  return goalMinutes > 0 ? static_cast<uint32_t>(goalMinutes) * 60000u : UINT32_MAX;
}

// log <day> <msToday> <lastGoalDay> <streak>
// total <seconds> <pages> <daysRead> <bestStreak> <lastReadDay>
// pet <slot 1..8> <adoptedDay> <seconds> <pages>      (one line a slot)
// hours <24 numbers>
inline std::string formatRecords(const Records& r) {
  std::string out;
  out += "log " + std::to_string(r.log.day) + " " + std::to_string(r.log.msToday) + " " +
         std::to_string(r.log.lastGoalDay) + " " + std::to_string(r.log.streak) + "\n";
  const auto& s = r.stats;
  out += "total " + std::to_string(s.seconds) + " " + std::to_string(s.pages) + " " + std::to_string(s.daysRead) +
         " " + std::to_string(s.bestStreak) + " " + std::to_string(s.lastReadDay) + "\n";
  for (int i = 0; i < pet_stats::SLOTS; ++i) {
    out += "pet " + std::to_string(i + 1) + " " + std::to_string(s.pets[i].adoptedDay) + " " +
           std::to_string(s.pets[i].seconds) + " " + std::to_string(s.pets[i].pages) + "\n";
  }
  out += "hours";
  for (const uint32_t h : s.hourSeconds) out += " " + std::to_string(h);
  return out + "\n";
}

// All four kinds of line, each once (a pet line once a slot), or false.
inline bool parseRecords(const std::string& text, Records& out) {
  constexpr long long kDay = 3000000;  // days: past year 9999
  constexpr long long kU32 = 4294967295LL;
  Records r;
  bool sawLog = false, sawTotal = false, sawHours = false;
  bool sawPet[pet_stats::SLOTS] = {};
  const bool ok = detail::lines(text, [&](const std::string& key, const std::string& rest) {
    std::string f[24];
    size_t n = 0;
    if (!detail::fields(rest, f, 24, n)) return false;
    long long v[24] = {};
    if (key == "log" && n == 4 && !sawLog) {
      if (!detail::number(f[0], -1, kDay, v[0]) || !detail::number(f[1], 0, reading_log::DAY_MS, v[1]) ||
          !detail::number(f[2], -1, kDay, v[2]) || !detail::number(f[3], 0, reading_log::MAX_STREAK, v[3])) {
        return false;
      }
      r.log = reading_log::Log{static_cast<int32_t>(v[0]), static_cast<uint32_t>(v[1]), static_cast<int32_t>(v[2]),
                               static_cast<uint16_t>(v[3])};
      sawLog = true;
      return true;
    }
    if (key == "total" && n == 5 && !sawTotal) {
      if (!detail::number(f[0], 0, kU32, v[0]) || !detail::number(f[1], 0, kU32, v[1]) ||
          !detail::number(f[2], 0, 65535, v[2]) || !detail::number(f[3], 0, 65535, v[3]) ||
          !detail::number(f[4], -1, kDay, v[4])) {
        return false;
      }
      r.stats.seconds = static_cast<uint32_t>(v[0]);
      r.stats.pages = static_cast<uint32_t>(v[1]);
      r.stats.daysRead = static_cast<uint16_t>(v[2]);
      r.stats.bestStreak = static_cast<uint16_t>(v[3]);
      r.stats.lastReadDay = static_cast<int32_t>(v[4]);
      sawTotal = true;
      return true;
    }
    if (key == "pet" && n == 4) {
      if (!detail::number(f[0], 1, pet_stats::SLOTS, v[0]) || sawPet[v[0] - 1] ||
          !detail::number(f[1], -1, kDay, v[1]) || !detail::number(f[2], 0, kU32, v[2]) ||
          !detail::number(f[3], 0, kU32, v[3])) {
        return false;
      }
      auto& pet = r.stats.pets[v[0] - 1];
      pet.adoptedDay = static_cast<int32_t>(v[1]);
      pet.seconds = static_cast<uint32_t>(v[2]);
      pet.pages = static_cast<uint32_t>(v[3]);
      sawPet[v[0] - 1] = true;
      return true;
    }
    if (key == "hours" && n == 24 && !sawHours) {
      for (int h = 0; h < 24; ++h) {
        if (!detail::number(f[h], 0, kU32, v[h])) return false;
        r.stats.hourSeconds[h] = static_cast<uint32_t>(v[h]);
      }
      sawHours = true;
      return true;
    }
    return false;  // an unknown, repeated or short line
  });
  if (!ok || !sawLog || !sawTotal || !sawHours) return false;
  for (const bool seen : sawPet) {
    if (!seen) return false;
  }
  if (!reading_log::valid(r.log) || !pet_stats::valid(r.stats)) return false;
  out = r;
  return true;
}

// path <absolute path>\nchapter <text>\npage <p> <pages> <minutesLeft>\nline <text>\n
// Text is tidied on the way out as on the way in.
inline std::string formatPlace(const Place& p) {
  return "path " + p.path + "\nchapter " + last_line::tidy(p.chapter).substr(0, kMaxChapterBytes) + "\npage " +
         std::to_string(p.page) + " " + std::to_string(p.pages) + " " + std::to_string(p.minutesLeft) + "\nline " +
         last_line::tidy(p.line) + "\n";
}

inline bool parsePlace(const std::string& text, Place& out) {
  Place p;
  bool sawPath = false, sawPage = false;
  const bool ok = detail::lines(text, [&](const std::string& key, const std::string& rest) {
    if (key == "path") {
      if (sawPath || rest.empty() || rest[0] != '/' || rest.size() > kMaxPathBytes || detail::hasControl(rest)) {
        return false;
      }
      p.path = rest;
      sawPath = true;
    } else if (key == "chapter") {
      p.chapter = last_line::tidy(rest).substr(0, kMaxChapterBytes);
    } else if (key == "line") {
      p.line = last_line::tidy(rest);
    } else if (key == "page") {
      std::string f[3];
      size_t n = 0;
      long long v[3] = {};
      if (!detail::fields(rest, f, 3, n) || n != 3 || !detail::number(f[0], 0, 65535, v[0]) ||
          !detail::number(f[1], 0, 65535, v[1]) || !detail::number(f[2], -1, 100000, v[2]) || v[0] > v[1]) {
        return false;
      }
      p.page = static_cast<int>(v[0]);
      p.pages = static_cast<int>(v[1]);
      p.minutesLeft = static_cast<int>(v[2]);
      sawPage = true;
    }
    return true;  // an unknown line is skipped
  });
  if (!ok || !sawPath || !sawPage) return false;
  // A chapter cut inside a character by the byte cap: back to a whole one.
  while (!p.chapter.empty() && (static_cast<unsigned char>(p.chapter.back()) & 0xC0) == 0x80) p.chapter.pop_back();
  if (!p.chapter.empty() && static_cast<unsigned char>(p.chapter.back()) >= 0xC0) p.chapter.pop_back();
  out = p;
  return true;
}

// Days since 1970-01-01 for a local date (reading_log's day numbers).
inline int32_t dayOf(const std::tm& t) { return reading_log::dayNumber(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday); }

// "Tuesday 22 December." (English only, as this port's other Home text).
inline std::string dateSentence(const std::tm& t) {
  static const char* const kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char* const kMonths[] = {"January", "February", "March",     "April",   "May",      "June",
                                        "July",    "August",   "September", "October", "November", "December"};
  if (t.tm_wday < 0 || t.tm_wday > 6 || t.tm_mon < 0 || t.tm_mon > 11 || t.tm_mday < 1 || t.tm_mday > 31) return {};
  return std::string(kDays[t.tm_wday]) + " " + std::to_string(t.tm_mday) + " " + kMonths[t.tm_mon] + ".";
}

// "45 min" or "1 h 5 min".
inline std::string duration(const int minutes) {
  if (minutes >= 60) return std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min";
  return std::to_string(minutes < 1 ? 1 : minutes) + " min";
}

// Today's reading for the foot of Home, short: "Goal: 20 minutes today",
// "12 of 20 minutes today", "25 minutes today, goal met"; with no goal
// "12 minutes today" or "No reading yet today".
inline std::string footText(const int minutesToday, const int goalMinutes) {
  const auto minutes = [](const int n) { return n == 1 ? std::string("1 minute") : std::to_string(n) + " minutes"; };
  if (goalMinutes <= 0) return minutesToday > 0 ? minutes(minutesToday) + " today" : "No reading yet today";
  if (minutesToday <= 0) return "Goal: " + minutes(goalMinutes) + " today";
  if (minutesToday >= goalMinutes) return minutes(minutesToday) + " today, goal met";
  return std::to_string(minutesToday) + " of " + minutes(goalMinutes) + " today";
}

// How many of `segments` the goal meter fills: whole segments read, all of
// them once the goal is met; none without a goal.
inline int meterFilled(const int minutesToday, const int goalMinutes, const int segments) {
  if (goalMinutes <= 0 || minutesToday <= 0 || segments <= 0) return 0;
  if (minutesToday >= goalMinutes) return segments;
  return static_cast<int>(static_cast<long long>(minutesToday) * segments / goalMinutes);
}

// "Page 3 of 12 in this chapter, 8 min left." or without the time; empty
// when the place has no pages.
inline std::string placeSentence(const Place& p) {
  if (p.pages <= 0 || p.page <= 0) return {};
  std::string out = "Page " + std::to_string(p.page) + " of " + std::to_string(p.pages) + " in this chapter";
  if (p.minutesLeft >= 0) out += ", " + duration(p.minutesLeft) + " left";
  return out + ".";
}

// "3h 05m" for the pet's card.
inline std::string hoursMinutes(const uint32_t seconds) {
  char text[24];
  std::snprintf(text, sizeof(text), "%luh %02lum", static_cast<unsigned long>(seconds / 3600),
                static_cast<unsigned long>(seconds / 60 % 60));
  return text;
}

// The goal row's value in Settings.
inline std::string goalText(const int goalMinutes) {
  return goalMinutes > 0 ? std::to_string(goalMinutes) + " min" : "Off";
}

}  // namespace dyadell_home
