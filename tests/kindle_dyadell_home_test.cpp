// Tests for src/KindleDyadellHome.h: the Home files (read from storage anyone
// can edit) and the sentences.
// g++ -std=c++17 -Isrc tests/kindle_dyadell_home_test.cpp src/dyadink/LastLine.cpp -o /tmp/kdh && /tmp/kdh
#include "KindleDyadellHome.h"

#include <cstdio>
#include <string>

static int failures = 0;
#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);    \
      ++failures;                                                 \
    }                                                             \
  } while (0)

using namespace dyadell_home;

static Records sampleRecords() {
  Records r;
  r.log = reading_log::Log{20444, 600000, 20443, 3};
  r.stats.seconds = 4000000000u;  // past what a 32-bit long holds
  r.stats.pages = 1234;
  r.stats.daysRead = 40;
  r.stats.bestStreak = 7;
  r.stats.lastReadDay = 20444;
  r.stats.pets[0] = pet_stats::Pet{20400, 3600, 50};
  r.stats.hourSeconds[21] = 7200;
  return r;
}

static void prefs() {
  const Prefs d = parsePrefs("");
  CHECK(d.goalMinutes == kDefaultGoalMinutes && d.pet == 0);
  const Prefs p = parsePrefs(formatPrefs(Prefs{45, 2}));
  CHECK(p.goalMinutes == 45 && p.pet == 2);
  // Out of range, junk and overflow keep the defaults.
  const Prefs bad = parsePrefs("goal 121\npet 4\n");
  CHECK(bad.goalMinutes == kDefaultGoalMinutes && bad.pet == 0);
  CHECK(parsePrefs("goal -1\npet -1\n").goalMinutes == kDefaultGoalMinutes);
  CHECK(parsePrefs("goal 20x\n").goalMinutes == kDefaultGoalMinutes);
  CHECK(parsePrefs("goal 99999999999999999999\n").goalMinutes == kDefaultGoalMinutes);
  CHECK(parsePrefs("goal \n").goalMinutes == kDefaultGoalMinutes);
  CHECK(parsePrefs("goal 0\n").goalMinutes == 0);  // no goal
  CHECK(parsePrefs(std::string(kMaxFileBytes + 1, 'x')).goalMinutes == kDefaultGoalMinutes);
  CHECK(goalMs(0) == UINT32_MAX && goalMs(20) == 1200000u);
}

static void records() {
  const Records r = sampleRecords();
  Records back;
  CHECK(parseRecords(formatRecords(r), back));
  CHECK(back.log.day == 20444 && back.log.msToday == 600000 && back.log.streak == 3);
  CHECK(back.stats.seconds == 4000000000u && back.stats.pages == 1234 && back.stats.daysRead == 40);
  CHECK(back.stats.pets[0].adoptedDay == 20400 && back.stats.pets[0].pages == 50);
  CHECK(back.stats.hourSeconds[21] == 7200);

  const std::string good = formatRecords(r);
  Records out = r;
  CHECK(!parseRecords("", out));
  CHECK(!parseRecords(good.substr(0, good.size() / 2), out));  // torn
  CHECK(!parseRecords(good + "log 1 2 3 4\n", out));            // repeated
  CHECK(!parseRecords(good + "evil 1\n", out));                 // unknown
  std::string over = good;
  over.replace(over.find("log 20444 600000"), 16, "log 20444 999999999");  // past a day
  CHECK(!parseRecords(over, out));
  std::string neg = good;
  neg.replace(neg.find("total 4000000000"), 16, "total -4000000000");
  CHECK(!parseRecords(neg, out));
  std::string noPet = good;
  noPet.erase(noPet.find("pet 3 "), noPet.find('\n', noPet.find("pet 3 ")) - noPet.find("pet 3 ") + 1);
  CHECK(!parseRecords(noPet, out));
  std::string dupPet = good + "pet 1 -1 0 0\n";
  CHECK(!parseRecords(dupPet, out));
  std::string slot9 = good;
  slot9.replace(slot9.find("pet 8 "), 6, "pet 9 ");
  CHECK(!parseRecords(slot9, out));
  std::string spaces = good;
  spaces.replace(spaces.find("log "), 4, "log  ");
  CHECK(!parseRecords(spaces, out));
  CHECK(!parseRecords(good + std::string(kMaxFileBytes, '\n'), out));
  // A goal day after the log's day does not check out.
  Records later = r;
  later.log.lastGoalDay = r.log.day + 1;
  CHECK(!parseRecords(formatRecords(later), out));
  CHECK(out.stats.seconds == r.stats.seconds);  // untouched on failure
}

static void place() {
  Place p;
  p.path = "/books/A book.epub";
  p.chapter = "Chapter 3\x01 The \x1b[31mend";
  p.page = 3;
  p.pages = 12;
  p.minutesLeft = 8;
  p.line = "She closed the door.\nThen she left.";
  Place back;
  CHECK(parsePlace(formatPlace(p), back));
  CHECK(back.path == p.path && back.page == 3 && back.pages == 12 && back.minutesLeft == 8);
  CHECK(back.chapter.find('\x1b') == std::string::npos && back.chapter.find('\x01') == std::string::npos);
  CHECK(back.line.find('\n') == std::string::npos);  // one line in the file
  CHECK(placeSentence(back) == "Page 3 of 12 in this chapter, 8 min left.");

  Place out;
  CHECK(!parsePlace("", out));
  CHECK(!parsePlace("path books/x.epub\npage 1 2 3\n", out));    // relative
  CHECK(!parsePlace("path /x.epub\npage 5 2 3\n", out));         // page past the chapter
  CHECK(!parsePlace("path /x.epub\npage 1 2\n", out));           // short
  CHECK(!parsePlace("path /x.epub\n", out));                     // no page
  CHECK(!parsePlace("path /x.epub\npath /y.epub\npage 1 2 3\n", out));
  CHECK(!parsePlace("path /" + std::string(kMaxPathBytes, 'a') + "\npage 1 2 3\n", out));
  CHECK(!parsePlace("path /a\tb\npage 1 2 3\n", out));
  CHECK(parsePlace("path /x.epub\npage 1 2 -1\nline " + std::string(5000, 'w') + "\n", out) == false);  // too big
  CHECK(parsePlace("path /x.epub\npage 1 2 -1\nline " + std::string(1500, 'w') + "\n", out));
  CHECK(out.line.size() <= last_line::MAX_BYTES);
  // A chapter cut inside a character goes back to a whole one.
  std::string longChapter;
  while (longChapter.size() < kMaxChapterBytes + 10) longChapter += "\xC3\xA9";  // é
  CHECK(parsePlace("path /x.epub\nchapter a" + longChapter + "\npage 1 2 -1\n", out));
  CHECK(out.chapter.size() <= kMaxChapterBytes && (static_cast<unsigned char>(out.chapter.back()) == 0xA9));
  CHECK(placeSentence(Place{"/x", "", 0, 0, -1, ""}).empty());
  CHECK(placeSentence(Place{"/x", "", 2, 9, -1, ""}) == "Page 2 of 9 in this chapter.");
}

static void sentences() {
  CHECK(footText(0, 20) == "Goal: 20 minutes today");
  CHECK(footText(1, 20) == "1 of 20 minutes today");
  CHECK(footText(12, 20) == "12 of 20 minutes today");
  CHECK(footText(20, 20) == "20 minutes today, goal met");
  CHECK(footText(1, 1) == "1 minute today, goal met");
  CHECK(footText(12, 0) == "12 minutes today");
  CHECK(footText(0, 0) == "No reading yet today");
  CHECK(meterFilled(0, 20, 20) == 0 && meterFilled(12, 20, 20) == 12 && meterFilled(19, 20, 20) == 19);
  CHECK(meterFilled(25, 20, 20) == 20 && meterFilled(12, 0, 20) == 0 && meterFilled(5, 120, 20) == 0);
  std::tm t{};
  t.tm_year = 126;
  t.tm_mon = 11;
  t.tm_mday = 22;
  t.tm_wday = 2;
  CHECK(dateSentence(t) == "Tuesday 22 December.");
  CHECK(dayOf(t) == reading_log::dayNumber(2026, 12, 22));
  t.tm_mon = 12;
  CHECK(dateSentence(t).empty());
  CHECK(duration(65) == "1 h 5 min" && duration(0) == "1 min");
  CHECK(hoursMinutes(3 * 3600 + 5 * 60) == "3h 05m");
  CHECK(goalText(0) == "Off" && goalText(30) == "30 min");
}

int main() {
  prefs();
  records();
  place();
  sentences();
  if (failures) {
    std::printf("%d FAILED\n", failures);
    return 1;
  }
  std::printf("ALL PASS\n");
  return 0;
}
