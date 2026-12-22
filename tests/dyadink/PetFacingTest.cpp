// The sleeping pet's Zzz the right way round whichever way it faces: the
// sprite the main core draws, and the one it leaves the ULP.
#include <gtest/gtest.h>

#include <cstring>

#include "dyadink/PetFacing.h"

namespace {
constexpr int32_t DAY = 20399;  // 2025-11-07
constexpr int LEFT = PET_WIDTH / 2;
constexpr int RIGHT = PET_LCD_WIDTH - PET_WIDTH / 2;
constexpr uint32_t NOTHING_SHOWN = 0xFFFFFFFF;  // as cover_pet leaves it: the ULP redraws on its next minute
const int CHARACTERS[] = {PET_HOWARD, PET_BERNARD, PET_BENNY};
const int BED[] = {21 * 60 + 30, 23 * 60 + 30, 23 * 60 + 45};  // ulp/pet.c's TRAITS
const int WAKE[] = {6 * 60, 9 * 60, 10 * 60};

// The ULP's words with the pet read today, so content until midnight.
pet_facing::Ulp ulpAt(const int character, const int minute, const int32_t day = DAY) {
  return pet_facing::Ulp{character, static_cast<uint32_t>(minute), day, day, PET_NO_DAY, LEFT, RIGHT, NOTHING_SHOWN};
}

pet_pose poseOf(const pet_facing::Ulp& u, const int minute, const int32_t day) {
  pet_pose p{};
  pet_pose_at(u.character, minute, day, pet_mood(day, u.lastRead, u.lastGoal), u.left, u.right, &p);
  return p;
}

// The ULP's words with the pose at its minute already on the display.
pet_facing::Ulp shownAt(const int character, const int minute, const int32_t day = DAY) {
  pet_facing::Ulp u = ulpAt(character, minute, day);
  const pet_pose p = poseOf(u, minute, day);
  u.shown = pet_pose_key(&p);
  return u;
}
}  // namespace

TEST(PetFacing, TheMirroredSpriteOnlyAsleepFacingLeft) {
  for (const int c : CHARACTERS) {
    for (int frame = 0; frame < PET_FRAMES; ++frame) {
      EXPECT_EQ(pet_facing::sprite(c, frame, false), pet_sprites::SPRITES[c - 1][frame]);
      const uint8_t* left =
          frame == PET_FRAME_SLEEP ? pet_sprites::SLEEP_FACING_LEFT[c - 1] : pet_sprites::SPRITES[c - 1][frame];
      EXPECT_EQ(pet_facing::sprite(c, frame, true), left);
    }
    // Its letters reversed: not the same sprite.
    EXPECT_NE(
        memcmp(pet_sprites::SLEEP_FACING_LEFT[c - 1], pet_sprites::SPRITES[c - 1][PET_FRAME_SLEEP], PET_FRAME_BYTES),
        0);
  }
}

TEST(PetFacing, ClosedInTheEveningItIsTheNightsWay) {
  // From its walk home, the last quarter hour before bed.
  for (int i = 0; i < 3; ++i) {
    for (int32_t day = DAY; day < DAY + 60; ++day) {
      const pet_facing::Ulp u = shownAt(CHARACTERS[i], BED[i] - 15, day);
      const pet_pose night = poseOf(u, BED[i], day);
      ASSERT_EQ(night.frame, PET_FRAME_SLEEP);
      ASSERT_EQ(pet_facing::nextSleepFacing(u, 90), night.flip) << "character " << CHARACTERS[i] << " day " << day;
    }
  }
}

TEST(PetFacing, OneWayAllNightAcrossMidnight) {
  int each[2] = {};
  for (int i = 0; i < 3; ++i) {
    for (int32_t day = DAY; day < DAY + 60; ++day) {
      // A redraw due at 23:50: the night's way, which is still its way after
      // midnight, when the ULP has counted on the day.
      const pet_facing::Ulp u = ulpAt(CHARACTERS[i], 23 * 60 + 50, day);
      const int facing = pet_facing::nextSleepFacing(u, 30);
      ASSERT_EQ(facing, poseOf(u, BED[i], day).flip);
      ASSERT_EQ(facing, poseOf(u, WAKE[i] - 1, day + 1).flip);
      ++each[facing];
    }
  }
  EXPECT_GT(each[0], 0);  // both ways, night by night
  EXPECT_GT(each[1], 0);
}

TEST(PetFacing, ASleepAlreadyShownIsNotDrawnAgainUntilItWakes) {
  // Howard asleep and shown at 23:00: nothing new to draw before 06:00.
  const pet_facing::Ulp u = shownAt(PET_HOWARD, 23 * 60);
  EXPECT_EQ(pet_facing::nextSleepFacing(u, 24 * 60 - 23 * 60 + WAKE[0] - 1), -1);
}

TEST(PetFacing, WokenItsNextSleepIsANap) {
  int naps = 0;
  for (int32_t day = DAY; day < DAY + 60; ++day) {
    // Bernard, asleep and shown half an hour before he wakes.
    const pet_facing::Ulp u = shownAt(PET_BERNARD, WAKE[1] - 30, day);
    // A nap where he slept, facing the same way, is not drawn again.
    int expected = -1;
    uint32_t shown = u.shown;
    for (int m = WAKE[1] - 29; m <= WAKE[1] - 30 + 120 && expected < 0; ++m) {
      const pet_pose p = poseOf(u, m, day);
      if (pet_pose_key(&p) == shown) continue;
      shown = pet_pose_key(&p);
      if (p.frame == PET_FRAME_SLEEP) expected = p.flip;
    }
    ASSERT_EQ(pet_facing::nextSleepFacing(u, 120), expected) << "day " << day;
    naps += expected >= 0;
  }
  EXPECT_GT(naps, 10);
}

TEST(PetFacing, NoSleepAheadIsNone) {
  // Howard delighted never naps, and is up until 21:30.
  pet_facing::Ulp u = ulpAt(PET_HOWARD, 10 * 60);
  u.lastGoal = DAY;
  EXPECT_EQ(pet_facing::nextSleepFacing(u, 60), -1);
}

TEST(PetFacing, FollowsTheUlpsOwnCountWithTheClockUnset) {
  // No clock: the ULP counts from minute 0 of day 0 since it was loaded.
  for (const int c : CHARACTERS) {
    const pet_facing::Ulp u{c, 100, 0, PET_NO_DAY, PET_NO_DAY, LEFT, RIGHT, NOTHING_SHOWN};
    EXPECT_EQ(pet_facing::nextSleepFacing(u, 60), poseOf(u, 101, 0).flip);
  }
}

// What the ULP does with the sprite it is left: each minute, the pose drawn
// when it changed. Every sleep pose drawn before one facing the other way is
// drawn with the right sprite; a night, facing one way, always.
TEST(PetFacing, EverySleepTheUlpDrawsBeforeTheFacingTurnsReadsRight) {
  int drawn = 0;
  for (const int c : CHARACTERS) {
    for (int mood = PET_MOOD_MOPEY; mood <= PET_MOOD_DELIGHTED; ++mood) {
      for (int start = 0; start < 14 * 24 * 60; start += 37) {
        const int32_t day = DAY + start / (24 * 60);
        pet_facing::Ulp u = shownAt(c, start % (24 * 60), day);
        u.lastRead = mood >= PET_MOOD_CONTENT ? day : mood == PET_MOOD_PECKISH ? day - 1 : PET_NO_DAY;
        u.lastGoal = mood == PET_MOOD_DELIGHTED ? day : PET_NO_DAY;
        const pet_pose now = poseOf(u, static_cast<int>(u.minuteOfDay), day);
        u.shown = pet_pose_key(&now);
        const int left = pet_facing::nextSleepFacing(u, 90);
        uint32_t shown = u.shown;
        bool first = true;
        for (int i = 1; i <= 60; ++i) {
          const int m = static_cast<int>((u.minuteOfDay + i) % (24 * 60));
          const int32_t d = day + static_cast<int32_t>((u.minuteOfDay + i) / (24 * 60));
          const pet_pose p = poseOf(u, m, d);
          if (pet_pose_key(&p) == shown) continue;
          shown = pet_pose_key(&p);
          if (p.frame != PET_FRAME_SLEEP) continue;
          if (first) {
            ASSERT_EQ(p.flip, left) << "character " << c << " mood " << mood << " minute " << start;
            first = false;
          } else if (p.flip != left) {
            break;  // the facing turned within the hour: right again from the next wake
          }
          ++drawn;
        }
      }
    }
  }
  EXPECT_GT(drawn, 1000);
}

TEST(PetFacing, AsleepOnDisplayIsTheSleepPoseShown) {
  const pet_facing::Ulp asleep = shownAt(PET_HOWARD, 23 * 60);
  EXPECT_EQ(pet_facing::asleepOnDisplay(asleep), poseOf(asleep, 23 * 60, DAY).flip);
  pet_facing::Ulp due = asleep;
  due.shown = NOTHING_SHOWN;  // not drawn yet
  EXPECT_EQ(pet_facing::asleepOnDisplay(due), -1);
  pet_facing::Ulp awake = shownAt(PET_HOWARD, 12 * 60);  // delighted: no naps
  awake.lastGoal = DAY;
  const pet_pose noon = poseOf(awake, 12 * 60, DAY);
  awake.shown = pet_pose_key(&noon);
  EXPECT_EQ(pet_facing::asleepOnDisplay(awake), -1);
}

TEST(PetFacing, ASleepingPetHeldTheRightSpriteIsLeftAlone) {
  const pet_facing::Ulp u = shownAt(PET_HOWARD, 23 * 60);
  const int facing = pet_facing::asleepOnDisplay(u);
  const pet_facing::Fit fit = pet_facing::fit(u, facing, 90);
  EXPECT_FALSE(fit.redraw);
  EXPECT_EQ(fit.facing, -1);  // asleep till six: nothing more to draw
}

// The lid shut an hour before Bernard's bed, a nap facing one way just
// before the night facing the other: the nap is right, and the night,
// drawn with the nap's sprite, is drawn again right from the next wake.
TEST(PetFacing, ANightDrawnWithANapsSpriteIsPutRightAtTheNextWake) {
  int found = 0;
  for (int32_t day = DAY; day < DAY + 200; ++day) {
    pet_facing::Ulp u = shownAt(PET_BERNARD, BED[1] - 45, day);
    const pet_pose nap = poseOf(u, BED[1] - 30, day);
    const pet_pose night = poseOf(u, BED[1], day);
    if (nap.frame != PET_FRAME_SLEEP || nap.flip == night.flip ||
        poseOf(u, BED[1] - 45, day).frame == PET_FRAME_SLEEP) {
      continue;
    }
    ++found;
    const pet_facing::Fit closing = pet_facing::fit(u, 0, 90);
    EXPECT_FALSE(closing.redraw);
    EXPECT_EQ(closing.facing, nap.flip);
    // Twenty minutes into the night, the night on display, the nap's sprite held.
    u.minuteOfDay = BED[1] + 20;
    u.shown = pet_pose_key(&night);
    const pet_facing::Fit wake = pet_facing::fit(u, nap.flip, 90);
    EXPECT_TRUE(wake.redraw);
    EXPECT_EQ(wake.facing, night.flip);
  }
  EXPECT_GT(found, 0);
}

// pet_shown, not the pose at the ULP's minute, says what is on display.
TEST(PetFacing, AsleepOnDisplayReadsThePoseShown) {
  const pet_facing::Ulp night = shownAt(PET_HOWARD, 23 * 60);
  const int facing = poseOf(night, 23 * 60, DAY).flip;
  pet_facing::Ulp u = night;
  u.minuteOfDay = 12 * 60;  // another minute: still the night's pose on display
  EXPECT_EQ(pet_facing::asleepOnDisplay(u), facing);
  pet_pose standing{PET_FRAME_STAND, 1, 100};
  u.shown = pet_pose_key(&standing);
  EXPECT_EQ(pet_facing::asleepOnDisplay(u), -1);
  pet_pose asleepLeft{PET_FRAME_SLEEP, 1, 7};
  u.shown = pet_pose_key(&asleepLeft);
  EXPECT_EQ(pet_facing::asleepOnDisplay(u), 1);
  pet_pose asleepRight{PET_FRAME_SLEEP, 0, 300};
  u.shown = pet_pose_key(&asleepRight);
  EXPECT_EQ(pet_facing::asleepOnDisplay(u), 0);
}

namespace {
// The ULP's sleep sprite as RTC words, as cover_pet::copyFrames leaves it.
struct SleepWords {
  volatile uint32_t w[PET_FRAME_BYTES / 4] = {};
  explicit SleepWords(const uint8_t* bytes) { pet_facing::putSleepSprite(w, bytes); }
};

// The night's pose of `character` on `day`, and the ULP's words with it shown.
pet_facing::Ulp nightShown(const int character, const int32_t day, pet_pose& night) {
  pet_facing::Ulp u = shownAt(character, 23 * 60 + 55, day);
  night = poseOf(u, 23 * 60 + 55, day);
  return u;
}
}  // namespace

TEST(PetFacing, TheWordsHoldTheSpriteTheyWereGiven) {
  for (const int c : CHARACTERS) {
    SleepWords right(pet_facing::sprite(c, PET_FRAME_SLEEP, false));
    EXPECT_EQ(pet_facing::heldFacing(right.w, c), 0);
    SleepWords left(pet_facing::sprite(c, PET_FRAME_SLEEP, true));
    EXPECT_EQ(pet_facing::heldFacing(left.w, c), 1);
    SleepWords other(pet_facing::sprite(c, PET_FRAME_STAND, false));
    EXPECT_EQ(pet_facing::heldFacing(other.w, c), -1);
  }
}

// draw() of a sleeping pet facing left leaves the ULP that sprite too, so the
// hand-back that follows finds what the main core drew and draws nothing again.
TEST(PetFacing, AfterTheMainCoreDrawsALeftFacingSleepNoRedraw) {
  int nights = 0;
  for (const int c : CHARACTERS) {
    for (int32_t day = DAY; day < DAY + 20; ++day) {
      pet_pose night{};
      const pet_facing::Ulp u = nightShown(c, day, night);
      if (!night.flip) continue;
      ++nights;
      SleepWords copied(pet_facing::sprite(c, PET_FRAME_SLEEP, false));  // copyFrames: facing right
      EXPECT_TRUE(pet_facing::fitSleepWords(copied.w, u, 90));           // not told: drawn again
      SleepWords drawn(pet_facing::sprite(c, PET_FRAME_SLEEP, false));
      pet_facing::leaveSleepSprite(drawn.w, c, night);  // what draw() does now
      EXPECT_EQ(pet_facing::heldFacing(drawn.w, c), 1);
      EXPECT_FALSE(pet_facing::fitSleepWords(drawn.w, u, 90));
      EXPECT_EQ(pet_facing::heldFacing(drawn.w, c), 1);
    }
  }
  EXPECT_GT(nights, 5);
}

TEST(PetFacing, LeavingAPoseNotAsleepChangesNothing) {
  SleepWords words(pet_facing::sprite(PET_BENNY, PET_FRAME_SLEEP, true));
  const pet_pose standing{PET_FRAME_STAND, 0, 40};
  pet_facing::leaveSleepSprite(words.w, PET_BENNY, standing);
  EXPECT_EQ(pet_facing::heldFacing(words.w, PET_BENNY), 1);
}

TEST(PetFacing, FittingLeavesTheSpriteForTheNextSleepDrawn) {
  // Bernard closed in at his walk home: the night's sprite, whatever he held.
  for (int32_t day = DAY; day < DAY + 20; ++day) {
    const pet_facing::Ulp u = shownAt(PET_BERNARD, BED[1] - 15, day);
    const int night = poseOf(u, BED[1], day).flip;
    for (const bool heldLeft : {false, true}) {
      SleepWords words(pet_facing::sprite(PET_BERNARD, PET_FRAME_SLEEP, heldLeft));
      EXPECT_FALSE(pet_facing::fitSleepWords(words.w, u, 90));
      EXPECT_EQ(pet_facing::heldFacing(words.w, PET_BERNARD), night);
    }
  }
}

namespace {
// The ULP's minute, day and tick, with the ULP's midnight tick landing in the
// middle of the first read: minute 0 stored, the day not yet counted on.
struct TornAtMidnight {
  uint32_t tick = 100, minute = 1439, day = DAY;
  int reads = 0;
  uint32_t ticks() { return tick; }
  uint32_t minuteOfDay() {
    if (reads++ == 0) {
      ++tick;
      minute = 0;  // ulp/main.c: the minute first...
      return minute;
    }
    return minute;
  }
  uint32_t petDay() { return day; }
  void settle() {
    if (minute == 0 && day == DAY) ++day;  // ...then the day, microseconds later
  }
};
}  // namespace

TEST(PetFacing, AMidnightTickMidReadIsReadAgain) {
  TornAtMidnight ulp;
  uint32_t minute = 0;
  int32_t day = 0;
  ASSERT_TRUE(pet_facing::readMinuteAndDay(ulp, minute, day));
  EXPECT_EQ(minute, 0u);
  EXPECT_EQ(day, DAY + 1);
}

TEST(PetFacing, AMinuteStoredBeforeTheDayIsReadAgain) {
  // The tick already counted before the read began; the day counted on after.
  struct Between {
    uint32_t day = DAY;
    uint32_t ticks() { return 101; }
    uint32_t minuteOfDay() { return 0; }
    uint32_t petDay() { return day; }
    void settle() { day = DAY + 1; }
  } ulp;
  uint32_t minute = 0;
  int32_t day = 0;
  ASSERT_TRUE(pet_facing::readMinuteAndDay(ulp, minute, day));
  EXPECT_EQ(day, DAY + 1);
}

TEST(PetFacing, AQuietReadIsTakenAtOnce) {
  struct Quiet {
    int settles = 0;
    uint32_t ticks() { return 7; }
    uint32_t minuteOfDay() { return 600; }
    uint32_t petDay() { return DAY; }
    void settle() { ++settles; }
  } ulp;
  uint32_t minute = 0;
  int32_t day = 0;
  ASSERT_TRUE(pet_facing::readMinuteAndDay(ulp, minute, day));
  EXPECT_EQ(minute, 600u);
  EXPECT_EQ(day, DAY);
  EXPECT_EQ(ulp.settles, 1);
}

TEST(PetFacing, AReadThatNeverSettlesIsRefused) {
  struct Busy {
    uint32_t tick = 0;
    uint32_t ticks() { return tick++; }
    uint32_t minuteOfDay() { return 600; }
    uint32_t petDay() { return DAY; }
    void settle() {}
  } ulp;
  uint32_t minute = 0;
  int32_t day = 0;
  EXPECT_FALSE(pet_facing::readMinuteAndDay(ulp, minute, day));
}
