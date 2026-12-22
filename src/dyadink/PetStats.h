#pragma once

#include <algorithm>
#include <cstdint>

// dip-q1f.23: what the cover pet's card shows. Each pet's days together and
// the reading done with it, which gives its level; and the reader's reading
// overall: time, pages, days read, the best goal streak and the hour they
// read most. Kept on the SD card (pace_store::loadPetStats).
namespace pet_stats {

constexpr int32_t NO_DAY = -1;
constexpr int CHARACTERS = 3;  // PET_CHARACTERS in ulp/pet.h; the reader includes this on every board
constexpr int SLOTS = 8;       // room kept in the saved record, so a new pet does not reset the others
constexpr uint32_t MAX_MS_A_TURN = 30u * 60 * 1000;  // reading_pace drops longer gaps anyway
constexpr int MAX_LEVEL = 99;

struct Pet {
  int32_t adoptedDay = NO_DAY;  // the day it was first chosen
  uint32_t seconds = 0;         // read while it was the pet
  uint32_t pages = 0;
};

struct Stats {
  Pet pets[SLOTS];
  uint32_t seconds = 0;  // read in all, since the stats began
  uint32_t pages = 0;
  uint16_t daysRead = 0;
  uint16_t bestStreak = 0;  // days in a row the reading goal was met
  int32_t lastReadDay = NO_DAY;
  uint32_t hourSeconds[24] = {};  // read in each hour of the day
};

inline bool isPet(const int character) { return character >= 1 && character <= CHARACTERS; }

// `character` chosen on `today`: the first time starts its days together.
// True when that changed anything.
inline bool adopt(Stats& s, const int character, const int32_t today) {
  if (!isPet(character) || today == NO_DAY) return false;
  Pet& p = s.pets[character - 1];
  if (p.adoptedDay != NO_DAY && p.adoptedDay <= today) return false;
  p.adoptedDay = today;
  return true;
}

// The last day anything was read: the stats', or the reading log's day,
// `logDay` with `logMs` read. The cover pet's mood and the cover's dust
// (dip-q1f.35) both count from it. With no pet the stats are not kept, and
// the log alone gives it (empty Stats).
inline int32_t lastRead(const Stats& s, const int32_t logDay, const uint32_t logMs) {
  int32_t read = s.lastReadDay;
  if (logDay != NO_DAY && logMs > 0) read = std::max(read, logDay);
  return read;
}

// The last day `character` was fed, for pet_mood(): the last day anything was
// read (lastRead), and never before it was first chosen, so a new pet is not
// hungry yet.
inline int32_t lastFed(const Stats& s, const int character, const int32_t logDay, const uint32_t logMs) {
  int32_t fed = lastRead(s, logDay, logMs);
  if (isPet(character)) fed = std::max(fed, s.pets[character - 1].adoptedDay);
  return fed;
}

// `ms` read over `pages` pages on `day` (NO_DAY: no clock), in `hour`, with
// `character` as the pet (0 for none), and the goal streak now.
inline void add(Stats& s, const int character, const int32_t day, const int hour, uint32_t ms, const uint32_t pages,
                const uint16_t streak) {
  ms = std::min(ms, MAX_MS_A_TURN);
  const uint32_t seconds = (ms + 500) / 1000;
  s.seconds += seconds;
  s.pages += pages;
  if (hour >= 0 && hour < 24) s.hourSeconds[hour] += seconds;
  if (day != NO_DAY && day > s.lastReadDay) {
    if (s.daysRead < UINT16_MAX) ++s.daysRead;
    s.lastReadDay = day;
  }
  s.bestStreak = std::max(s.bestStreak, streak);
  if (isPet(character)) {
    Pet& p = s.pets[character - 1];
    p.seconds += seconds;
    p.pages += pages;
    if (p.adoptedDay == NO_DAY && day != NO_DAY) p.adoptedDay = day;
  }
}

// The hour read most, or -1 before any reading.
inline int favouriteHour(const Stats& s) {
  int best = -1;
  uint32_t most = 0;
  for (int h = 0; h < 24; ++h) {
    if (s.hourSeconds[h] > most) {
      most = s.hourSeconds[h];
      best = h;
    }
  }
  return best;
}

// One level to start, then a level for each step on a gentle curve: ten
// minutes read together for level 2, forty for 3, an hour and a half for 4.
inline int level(const Pet& p) {
  const uint32_t minutes = p.seconds / 60;
  int n = 1;
  while (n < MAX_LEVEL && static_cast<uint32_t>(10 * n * n) <= minutes) ++n;
  return n;
}

// Days since it was first chosen, counting that day as the first.
inline int daysTogether(const Pet& p, const int32_t today) {
  if (p.adoptedDay == NO_DAY || today == NO_DAY || today < p.adoptedDay) return p.adoptedDay == NO_DAY ? 0 : 1;
  return static_cast<int>(today - p.adoptedDay) + 1;
}

// A record read back from the SD card is sane.
inline bool valid(const Stats& s) {
  if (s.lastReadDay < NO_DAY) return false;
  for (const Pet& p : s.pets) {
    if (p.adoptedDay < NO_DAY) return false;
  }
  return true;
}

}  // namespace pet_stats
