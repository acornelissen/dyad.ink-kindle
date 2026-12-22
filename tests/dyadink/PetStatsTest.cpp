// dip-q1f.23: the cover pet card's figures.
#include <gtest/gtest.h>

#include "../../ulp/pet.h"
#include "dyadink/PetStats.h"

static_assert(pet_stats::CHARACTERS == PET_CHARACTERS, "one count of characters");

namespace {
constexpr int32_t DAY = 20399;
}

TEST(PetStats, ReadingCountsForTheReaderAndThePet) {
  pet_stats::Stats s;
  pet_stats::add(s, PET_BENNY, DAY, 21, 60000, 2, 0);
  pet_stats::add(s, PET_BENNY, DAY, 21, 30000, 1, 0);
  pet_stats::add(s, PET_NONE, DAY + 1, 8, 60000, 2, 0);
  EXPECT_EQ(s.seconds, 150u);
  EXPECT_EQ(s.pages, 5u);
  EXPECT_EQ(s.daysRead, 2);
  EXPECT_EQ(s.lastReadDay, DAY + 1);
  EXPECT_EQ(s.pets[PET_BENNY - 1].seconds, 90u);
  EXPECT_EQ(s.pets[PET_BENNY - 1].pages, 3u);
  EXPECT_EQ(s.pets[PET_HOWARD - 1].seconds, 0u);
}

TEST(PetStats, AGapIsNotReading) {
  pet_stats::Stats s;
  pet_stats::add(s, PET_HOWARD, DAY, 10, 5u * 60 * 60 * 1000, 1, 0);  // left open for five hours
  EXPECT_EQ(s.seconds, pet_stats::MAX_MS_A_TURN / 1000);
}

TEST(PetStats, FavouriteHourIsTheHourReadMost) {
  pet_stats::Stats s;
  EXPECT_EQ(pet_stats::favouriteHour(s), -1);
  pet_stats::add(s, PET_NONE, DAY, 7, 60000, 1, 0);
  pet_stats::add(s, PET_NONE, DAY, 22, 50000, 1, 0);
  pet_stats::add(s, PET_NONE, DAY, 22, 50000, 1, 0);
  EXPECT_EQ(pet_stats::favouriteHour(s), 22);
  pet_stats::add(s, PET_NONE, DAY, 99, 600000, 1, 0);  // no hour: no clock
  EXPECT_EQ(pet_stats::favouriteHour(s), 22);
}

TEST(PetStats, BestStreakIsKept) {
  pet_stats::Stats s;
  pet_stats::add(s, PET_NONE, DAY, 9, 1000, 1, 6);
  pet_stats::add(s, PET_NONE, DAY + 9, 9, 1000, 1, 1);
  EXPECT_EQ(s.bestStreak, 6);
}

TEST(PetStats, DaysTogetherFromTheFirstChoice) {
  pet_stats::Stats s;
  pet_stats::adopt(s, PET_BERNARD, DAY);
  pet_stats::adopt(s, PET_BERNARD, DAY + 30);  // chosen again later: still together since the first time
  EXPECT_EQ(pet_stats::daysTogether(s.pets[PET_BERNARD - 1], DAY), 1);
  EXPECT_EQ(pet_stats::daysTogether(s.pets[PET_BERNARD - 1], DAY + 30), 31);
  EXPECT_EQ(pet_stats::daysTogether(s.pets[PET_HOWARD - 1], DAY), 0);
  // With no clock when chosen, the first day read with it counts.
  pet_stats::adopt(s, PET_HOWARD, pet_stats::NO_DAY);
  pet_stats::add(s, PET_HOWARD, DAY + 2, 9, 1000, 1, 0);
  EXPECT_EQ(s.pets[PET_HOWARD - 1].adoptedDay, DAY + 2);
}

TEST(PetStats, LevelsGrowWithReadingTogether) {
  pet_stats::Pet p;
  EXPECT_EQ(pet_stats::level(p), 1);
  p.seconds = 9 * 60;
  EXPECT_EQ(pet_stats::level(p), 1);
  p.seconds = 10 * 60;
  EXPECT_EQ(pet_stats::level(p), 2);
  p.seconds = 40 * 60;
  EXPECT_EQ(pet_stats::level(p), 3);
  p.seconds = 90 * 60;
  EXPECT_EQ(pet_stats::level(p), 4);
  p.seconds = UINT32_MAX;
  EXPECT_EQ(pet_stats::level(p), pet_stats::MAX_LEVEL);
}

TEST(PetStats, ARecordThatDoesNotCheckOut) {
  pet_stats::Stats s;
  EXPECT_TRUE(pet_stats::valid(s));
  s.pets[1].adoptedDay = -7;
  EXPECT_FALSE(pet_stats::valid(s));
}

TEST(PetStats, AdoptSaysWhetherItChangedAnything) {
  pet_stats::Stats s;
  EXPECT_TRUE(pet_stats::adopt(s, PET_BENNY, DAY));
  EXPECT_FALSE(pet_stats::adopt(s, PET_BENNY, DAY + 3));
  EXPECT_FALSE(pet_stats::adopt(s, PET_NONE, DAY));
  EXPECT_FALSE(pet_stats::adopt(s, PET_HOWARD, pet_stats::NO_DAY));
}

TEST(PetStats, LastFedIsTheLastReadingButNeverBeforeItWasChosen) {
  pet_stats::Stats s;
  s.lastReadDay = DAY - 10;
  EXPECT_EQ(pet_stats::lastFed(s, PET_HOWARD, pet_stats::NO_DAY, 0), DAY - 10);
  EXPECT_EQ(pet_stats::lastFed(s, PET_HOWARD, DAY, 60000), DAY);   // read today, by the log
  EXPECT_EQ(pet_stats::lastFed(s, PET_HOWARD, DAY, 0), DAY - 10);  // a log for today with nothing in it
  pet_stats::adopt(s, PET_BERNARD, DAY - 1);
  EXPECT_EQ(pet_stats::lastFed(s, PET_BERNARD, pet_stats::NO_DAY, 0), DAY - 1);  // new yesterday: peckish, not mopey
  EXPECT_EQ(pet_mood(DAY, pet_stats::lastFed(s, PET_BERNARD, pet_stats::NO_DAY, 0), PET_NO_DAY), PET_MOOD_PECKISH);
}

TEST(PetStats, TheSavedRecordHasRoomForMorePets) {
  EXPECT_GT(pet_stats::SLOTS, pet_stats::CHARACTERS);
  EXPECT_EQ(sizeof(pet_stats::Stats::pets) / sizeof(pet_stats::Pet), static_cast<size_t>(pet_stats::SLOTS));
}
