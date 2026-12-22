// dip-q1f.23: the cover pet's day and drawing, the code the ULP runs.
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>

#include "../../ulp/pet.h"

namespace {
constexpr int32_t DAY = 20399;  // 2025-11-07
constexpr int LEFT = PET_WIDTH / 2;
constexpr int RIGHT = PET_LCD_WIDTH - PET_WIDTH / 2;
const int CHARACTERS[] = {PET_HOWARD, PET_BERNARD, PET_BENNY};

pet_pose at(const int character, const int minute, const int32_t day = DAY, const int mood = PET_MOOD_CONTENT,
            const int left = LEFT, const int right = RIGHT) {
  pet_pose p{};
  pet_pose_at(character, minute, day, mood, left, right, &p);
  return p;
}

int minuteOf(const int h, const int m) { return h * 60 + m; }

// Counts of each frame over `days` days at one mood.
struct Tally {
  int frames[PET_FRAMES] = {};
};
Tally tally(const int character, const int mood, const int days = 28) {
  Tally t;
  for (int d = 0; d < days; ++d) {
    for (int m = 0; m < 24 * 60; ++m) ++t.frames[at(character, m, DAY + d, mood).frame];
  }
  return t;
}

bool white(const uint8_t* line, const int x) { return (line[x / 8] >> (7 - x % 8)) & 1; }
}  // namespace

TEST(PetMood, FedByReading) {
  EXPECT_EQ(pet_mood(DAY, DAY, DAY), PET_MOOD_DELIGHTED);           // the goal met today
  EXPECT_EQ(pet_mood(DAY, DAY, PET_NO_DAY), PET_MOOD_CONTENT);      // read today
  EXPECT_EQ(pet_mood(DAY, DAY - 1, DAY - 1), PET_MOOD_CONTENT);     // the goal met yesterday
  EXPECT_EQ(pet_mood(DAY, DAY - 1, PET_NO_DAY), PET_MOOD_PECKISH);  // nothing yet today
  EXPECT_EQ(pet_mood(DAY, DAY - 2, DAY - 5), PET_MOOD_PECKISH);
  EXPECT_EQ(pet_mood(DAY, DAY - 3, DAY - 3), PET_MOOD_MOPEY);  // three days without
  EXPECT_EQ(pet_mood(DAY, PET_NO_DAY, PET_NO_DAY), PET_MOOD_MOPEY);
}

TEST(PetMood, NoClockOrAClockSetBackIsNoReproach) {
  EXPECT_EQ(pet_mood(PET_NO_DAY, PET_NO_DAY, PET_NO_DAY), PET_MOOD_CONTENT);
  EXPECT_EQ(pet_mood(DAY, DAY + 4, PET_NO_DAY), PET_MOOD_CONTENT);
}

TEST(PetDay, EachKeepsItsOwnHours) {
  // Howard: 06:00 to 21:30. Bernard: 09:00 to 23:30.
  // Benny: 10:00 to 23:45.
  EXPECT_EQ(at(PET_HOWARD, minuteOf(5, 59)).frame, PET_FRAME_SLEEP);
  EXPECT_EQ(at(PET_HOWARD, minuteOf(21, 30)).frame, PET_FRAME_SLEEP);
  EXPECT_EQ(at(PET_BERNARD, minuteOf(8, 59)).frame, PET_FRAME_SLEEP);
  EXPECT_EQ(at(PET_BERNARD, minuteOf(23, 30)).frame, PET_FRAME_SLEEP);
  EXPECT_EQ(at(PET_BENNY, minuteOf(9, 59)).frame, PET_FRAME_SLEEP);
  EXPECT_EQ(at(PET_BENNY, minuteOf(23, 45)).frame, PET_FRAME_SLEEP);
  // Awake at midday, at least some of the time across a month.
  for (const int c : CHARACTERS) {
    int awake = 0;
    for (int d = 0; d < 28; ++d) awake += at(c, minuteOf(12, 7), DAY + d).frame != PET_FRAME_SLEEP;
    EXPECT_GT(awake, 7) << c;
  }
}

TEST(PetDay, SleepsInOnePlaceAcrossMidnight) {
  for (const int c : CHARACTERS) {
    const pet_pose evening = at(c, minuteOf(23, 45), DAY);
    const pet_pose night = at(c, minuteOf(3, 0), DAY + 1);
    EXPECT_EQ(evening.frame, PET_FRAME_SLEEP) << c;
    EXPECT_EQ(night.x, evening.x) << c;
    EXPECT_EQ(night.flip, evening.flip) << c;
  }
}

// It walks: from one minute to the next, it never moves further than its own
// width, through the whole day and across midnight, at every mood.
TEST(PetDay, NeverJumps) {
  for (const int c : CHARACTERS) {
    for (int mood = PET_MOOD_MOPEY; mood <= PET_MOOD_DELIGHTED; ++mood) {
      for (int d = 0; d < 14; ++d) {
        pet_pose before = at(c, 24 * 60 - 1, DAY + d - 1, mood);
        for (int m = 0; m < 24 * 60; ++m) {
          const pet_pose now = at(c, m, DAY + d, mood);
          ASSERT_LE(std::abs(now.x - before.x), PET_WIDTH / 2) << c << " day " << d << " minute " << m;
          before = now;
        }
      }
    }
  }
}

TEST(PetDay, StaysOnItsFloor) {
  // Book info's progress bar, say: the centre stays between 100 and 180.
  for (const int c : CHARACTERS) {
    for (int m = 0; m < 24 * 60; m += 7) {
      const pet_pose p = at(c, m, DAY, PET_MOOD_CONTENT, 100, 180);
      EXPECT_GE(p.x + PET_WIDTH / 2, 100) << c << " " << m;
      EXPECT_LE(p.x + PET_WIDTH / 2, 180) << c << " " << m;
    }
  }
  // At the display's edges, the sprite is kept on the display.
  for (int m = 0; m < 24 * 60; m += 7) {
    const pet_pose p = at(PET_HOWARD, m, DAY, PET_MOOD_CONTENT, 0, PET_LCD_WIDTH);
    EXPECT_GE(p.x, 0);
    EXPECT_LE(p.x + PET_WIDTH, PET_LCD_WIDTH);
  }
  // A floor narrower than nothing (a book at 0%) holds it in one place.
  for (int m = 0; m < 24 * 60; m += 7) EXPECT_EQ(at(PET_BENNY, m, DAY, PET_MOOD_CONTENT, 40, 30).x, 40 - PET_WIDTH / 2);
}

TEST(PetDay, WalksSometimes) {
  for (const int c : CHARACTERS) {
    const Tally t = tally(c, PET_MOOD_CONTENT);
    EXPECT_GT(t.frames[PET_FRAME_WALK_A] + t.frames[PET_FRAME_WALK_B], 0) << c;
  }
}

TEST(PetDay, ReadingMakesItHappier) {
  for (const int c : CHARACTERS) {
    const Tally happy = tally(c, PET_MOOD_DELIGHTED);
    const Tally mopey = tally(c, PET_MOOD_MOPEY);
    EXPECT_EQ(happy.frames[PET_FRAME_SULK], 0) << c;
    EXPECT_GT(mopey.frames[PET_FRAME_SULK], 0) << c;
    EXPECT_EQ(mopey.frames[PET_FRAME_READ], 0) << c;
    EXPECT_GT(happy.frames[PET_FRAME_READ], 0) << c;
  }
}

TEST(PetDay, BernardNapsMost) {
  const auto naps = [](const int c) {
    // Asleep in the day, between noon and six.
    int n = 0;
    for (int d = 0; d < 28; ++d) {
      for (int m = minuteOf(12, 0); m < minuteOf(18, 0); ++m) n += at(c, m, DAY + d).frame == PET_FRAME_SLEEP;
    }
    return n;
  };
  EXPECT_GT(naps(PET_BERNARD), naps(PET_HOWARD));
  EXPECT_GT(naps(PET_BERNARD), naps(PET_BENNY));
}

TEST(PetDay, BennyReadsMostWhenFed) {
  const int benny = tally(PET_BENNY, PET_MOOD_DELIGHTED).frames[PET_FRAME_READ];
  for (const int c : {PET_HOWARD, PET_BERNARD}) {
    EXPECT_GT(benny, tally(c, PET_MOOD_DELIGHTED).frames[PET_FRAME_READ]) << c;
  }
}

TEST(PetDay, HowardChecksHisWatchOnTheHour) {
  for (int d = 0; d < 7; ++d) {
    for (int h = 7; h < 21; ++h) {
      const pet_pose p = at(PET_HOWARD, minuteOf(h, 0), DAY + d);
      if (p.frame != PET_FRAME_SLEEP) EXPECT_EQ(p.frame, PET_FRAME_TRICK) << d << " " << h;
    }
  }
}

// The ULP is given the chosen pet's row and draws from that alone.
TEST(PetDay, TheRowAloneGivesTheSamePose) {
  for (const int c : CHARACTERS) {
    pet_traits row;
    memcpy(&row, pet_traits_of(c), sizeof(row));
    for (int m = 0; m < 24 * 60; m += 11) {
      pet_pose fromRow{};
      pet_pose_with(&row, c, m, DAY + 2, PET_MOOD_CONTENT, LEFT, RIGHT, &fromRow);
      const pet_pose expected = at(c, m, DAY + 2);
      EXPECT_EQ(pet_pose_key(&fromRow), pet_pose_key(&expected)) << c << " " << m;
    }
  }
  EXPECT_EQ(pet_traits_of(PET_NONE), pet_traits_of(PET_HOWARD));
  EXPECT_EQ(pet_traits_of(PET_CHARACTERS + 1), pet_traits_of(PET_HOWARD));
}

TEST(PetDay, SameInputsSamePose) {
  for (int m = 0; m < 24 * 60; m += 13) {
    const pet_pose a = at(PET_BERNARD, m, DAY + 3, PET_MOOD_PECKISH);
    const pet_pose b = at(PET_BERNARD, m, DAY + 3, PET_MOOD_PECKISH);
    EXPECT_EQ(pet_pose_key(&a), pet_pose_key(&b));
  }
}

TEST(PetDay, NonsenseInputsStillGiveAPose) {
  pet_pose p{};
  pet_pose_at(9, 5000, DAY, 12, LEFT, RIGHT, &p);
  EXPECT_LT(p.frame, PET_FRAMES);
  EXPECT_GE(p.x, 0);
  EXPECT_LE(p.x + PET_WIDTH, PET_LCD_WIDTH);
}

TEST(PetKey, DiffersWhenThePoseDoes) {
  const pet_pose a{PET_FRAME_STAND, 0, 100};
  pet_pose b = a;
  b.frame = PET_FRAME_LOOK;
  pet_pose c = a;
  c.flip = 1;
  pet_pose d = a;
  d.x = 101;
  EXPECT_NE(pet_pose_key(&a), pet_pose_key(&b));
  EXPECT_NE(pet_pose_key(&a), pet_pose_key(&c));
  EXPECT_NE(pet_pose_key(&a), pet_pose_key(&d));
}

namespace {
// One frame: cell (0,0) black, cell (1,0) white, the rest clear.
struct Frames {
  uint8_t bytes[PET_FRAMES * PET_FRAME_BYTES] = {};
  Frames() {
    bytes[0] = 0xC0;                // shape: cells 0 and 1
    bytes[PET_PLANE_BYTES] = 0x80;  // ink: cell 0
  }
};
}  // namespace

TEST(PetStrip, DrawsOverThePageAtTwiceTheSize) {
  const Frames f;
  uint8_t page[PET_LCD_ROW_BYTES];
  memset(page, 0xAA, sizeof(page));  // a dithered cover
  uint8_t out[PET_LCD_ROW_BYTES];
  const pet_pose p{PET_FRAME_STAND, 0, 16};
  for (const int row : {0, 1}) {
    pet_strip_line(f.bytes, &p, row, page, out);
    EXPECT_FALSE(white(out, 16));
    EXPECT_FALSE(white(out, 17));
    EXPECT_TRUE(white(out, 18));
    EXPECT_TRUE(white(out, 19));
    for (int x = 20; x < PET_LCD_WIDTH; ++x) ASSERT_EQ(white(out, x), white(page, x)) << x;  // clear cells
    for (int x = 0; x < 16; ++x) ASSERT_EQ(white(out, x), white(page, x)) << x;
  }
  // Row 2 is the sprite's second row of cells: all clear.
  pet_strip_line(f.bytes, &p, 2, page, out);
  EXPECT_EQ(memcmp(out, page, sizeof(page)), 0);
}

TEST(PetStrip, FacingLeftIsTheMirror) {
  const Frames f;
  uint8_t page[PET_LCD_ROW_BYTES];
  memset(page, 0xFF, sizeof(page));
  uint8_t out[PET_LCD_ROW_BYTES];
  const pet_pose p{PET_FRAME_STAND, 1, 100};
  pet_strip_line(f.bytes, &p, 0, page, out);
  // Cell 0 lands in the last column pair, cell 1 beside it.
  EXPECT_FALSE(white(out, 100 + PET_WIDTH - 1));
  EXPECT_FALSE(white(out, 100 + PET_WIDTH - 2));
  EXPECT_TRUE(white(out, 100 + PET_WIDTH - 3));
  EXPECT_TRUE(white(out, 100));
}

TEST(PetStrip, OutsideTheStripOrTheDisplayIsLeftAlone) {
  const Frames f;
  uint8_t page[PET_LCD_ROW_BYTES];
  memset(page, 0x55, sizeof(page));
  uint8_t out[PET_LCD_ROW_BYTES];
  const pet_pose p{PET_FRAME_STAND, 1, PET_LCD_WIDTH - 2};  // all but one cell off the right edge
  pet_strip_line(f.bytes, &p, 0, page, out);
  EXPECT_EQ(memcmp(out, page, PET_LCD_ROW_BYTES - 1), 0);
  pet_strip_line(f.bytes, &p, PET_HEIGHT, page, out);
  EXPECT_EQ(memcmp(out, page, sizeof(page)), 0);
  const pet_pose bad{PET_FRAMES, 0, 0};
  pet_strip_line(f.bytes, &bad, 0, page, out);
  EXPECT_EQ(memcmp(out, page, sizeof(page)), 0);
}
