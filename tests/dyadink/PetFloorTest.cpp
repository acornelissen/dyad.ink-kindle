// dip-q1f.23: what the cover pet stands on.
#include <gtest/gtest.h>

#include "dyadink/PetFloor.h"

using pet_floor::Floor;

TEST(PetFloor, LargeClockStandsOnTheHours) {
  EXPECT_EQ(pet_floor::choose(true, false, false, false), Floor::LARGE_CLOCK);
}

TEST(PetFloor, BookInfoStandsOnItsBarWhenItIsKnown) {
  EXPECT_EQ(pet_floor::choose(false, false, true, true), Floor::PROGRESS_BAR);
  EXPECT_EQ(pet_floor::choose(false, false, true, false), Floor::BAND);
}

TEST(PetFloor, OtherLayoutsStandOnTheBand) {
  EXPECT_EQ(pet_floor::choose(false, false, false, true), Floor::BAND);  // a bar from an earlier Book info
}

TEST(PetFloor, AColophonOnShowHasNoBarInAnyLayout) {
  // dip-q1f.36: the deck may be on Book info under the card, with its bar known.
  EXPECT_EQ(pet_floor::choose(false, true, true, true), Floor::BAND);
  EXPECT_EQ(pet_floor::choose(false, true, false, false), Floor::BAND);
}
