// dip-q1f.23: where the pet stands on the home screen.
#include <gtest/gtest.h>

#include <set>

#include "dyadink/HomePet.h"

namespace {
const home_pet::Ledge RULE{300, 200, 420};    // room beside a label
const home_pet::Ledge BOTTOM{740, 40, 440};   // above the button hints
const home_pet::Ledge NARROW{500, 100, 120};  // too short to stand on
}  // namespace

TEST(HomePet, StandsWhollyOnALedge) {
  const home_pet::Ledge ledges[] = {RULE, BOTTOM};
  for (uint32_t seed = 0; seed < 5000; seed += 7) {
    const auto s = home_pet::pick(ledges, 2, seed * 2654435761u);
    ASSERT_TRUE(s.found);
    const home_pet::Ledge& on = s.y == RULE.y ? RULE : BOTTOM;
    ASSERT_GE(s.x, on.left);
    ASSERT_LE(s.x + home_pet::WIDTH, on.right);
  }
}

TEST(HomePet, MovesAboutFromVisitToVisit) {
  const home_pet::Ledge ledges[] = {RULE, BOTTOM};
  std::set<int> rows, columns, facings;
  for (uint32_t seed = 1; seed < 200; ++seed) {
    const auto s = home_pet::pick(ledges, 2, seed * 2654435761u);
    rows.insert(s.y);
    columns.insert(s.x);
    facings.insert(s.flip);
  }
  EXPECT_EQ(rows.size(), 2u);
  EXPECT_GT(columns.size(), 20u);
  EXPECT_EQ(facings.size(), 2u);
}

TEST(HomePet, NeverOnALedgeTooShort) {
  const home_pet::Ledge ledges[] = {NARROW, RULE};
  for (uint32_t seed = 0; seed < 100; ++seed) EXPECT_EQ(home_pet::pick(ledges, 2, seed * 40503u).y, RULE.y);
  const home_pet::Ledge onlyNarrow[] = {NARROW};
  EXPECT_FALSE(home_pet::pick(onlyNarrow, 1, 12345).found);
  EXPECT_FALSE(home_pet::pick(nullptr, 0, 12345).found);
}
