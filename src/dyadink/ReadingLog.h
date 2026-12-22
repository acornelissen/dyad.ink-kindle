#pragma once

#include <algorithm>
#include <cstdint>

// dip-q1f.12: minutes read each day against a daily goal, and the streak of
// days in a row that met it, for the cover band. Reading time is the timed
// page turns of reading_pace (skims, breaks and menus left out).
namespace reading_log {

constexpr int32_t NO_DAY = -1;
constexpr uint32_t DAY_MS = 24u * 60 * 60 * 1000;
constexpr uint16_t MAX_STREAK = 36600;  // a hundred years

struct Log {
  int32_t day = NO_DAY;  // the day msToday counts, days since 1970-01-01 local
  uint32_t msToday = 0;
  int32_t lastGoalDay = NO_DAY;  // the last day the goal was met
  uint16_t streak = 0;           // days in a row up to lastGoalDay
};

// Days since 1970-01-01 for a date in the proleptic Gregorian calendar.
constexpr int32_t dayNumber(int year, const int month, const int day) {
  year -= month <= 2 ? 1 : 0;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const int yoe = year - era * 400;
  const int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

// The date of a day number: dayNumber the other way.
struct Date {
  int year;
  int month;  // 1 to 12
  int day;    // 1 to 31
};
constexpr Date dateOf(const int32_t dayNumber) {
  const int32_t z = dayNumber + 719468;
  const int32_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int32_t doe = z - era * 146097;
  const int32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int32_t mp = (5 * doy + 2) / 153;
  const int day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  const int month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  return Date{static_cast<int>(yoe + era * 400 + (month <= 2 ? 1 : 0)), month, day};
}

// `ms` more read on `day`. A day before the log's (the clock set back) is
// ignored.
constexpr void add(Log& log, const int32_t day, const uint32_t ms, const uint32_t goalMs) {
  if (log.day != NO_DAY && day < log.day) return;
  if (day != log.day) {
    log.day = day;
    log.msToday = 0;
  }
  log.msToday = std::min(DAY_MS, log.msToday + ms);
  if (log.msToday >= goalMs && log.lastGoalDay != day) {
    log.streak = log.lastGoalDay == day - 1 ? static_cast<uint16_t>(std::min<int>(MAX_STREAK, log.streak + 1)) : 1;
    log.lastGoalDay = day;
  }
}

struct View {
  int percent;  // of today's goal, 0 to 100
  int streak;   // days in a row, still alive today or yesterday
};

constexpr View view(const Log& log, const int32_t today, const uint32_t goalMs) {
  const uint32_t ms = log.day == today ? log.msToday : 0;
  // Any reading at all shows on the ring: at least 1 once anything is counted.
  const int floored = goalMs == 0 ? 100 : static_cast<int>(std::min<uint64_t>(100, uint64_t{ms} * 100 / goalMs));
  const int percent = ms > 0 ? std::max(1, floored) : floored;
  const bool alive = log.lastGoalDay != NO_DAY && (log.lastGoalDay == today || log.lastGoalDay == today - 1);
  return View{percent, alive ? log.streak : 0};
}

// A saved log as loaded on `today` (NO_DAY when the clock is not set): one
// dated after today (the clock moved back since) would stop every day counting
// until that date, so it starts again; otherwise it is kept.
constexpr Log loaded(const Log& saved, const int32_t today) {
  return today != NO_DAY && saved.day != NO_DAY && saved.day > today ? Log{} : saved;
}

// A log read back from the SD card is sane.
constexpr bool valid(const Log& log) {
  return log.msToday <= DAY_MS && log.streak <= MAX_STREAK &&
         (log.lastGoalDay == NO_DAY || log.lastGoalDay <= log.day) && (log.day == NO_DAY || log.day >= 0);
}

}  // namespace reading_log
