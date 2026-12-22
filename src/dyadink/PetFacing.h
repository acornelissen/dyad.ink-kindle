#pragma once

#include <cstdint>

#include "PetSprites.h"
#include "pet.h"

// The sleeping pet's Zzz the right way round whichever way it faces. Every
// sprite faces right and is mirrored to face left, which would turn its
// letters back to front, so the sleep pose has a second sprite for facing
// left, its letters reversed in place (scripts/gen_pets.py).
namespace pet_facing {

// The sprite `character` (PET_*) is drawn from in `frame`, mirrored or not.
inline const uint8_t* sprite(const int character, const int frame, const bool facingLeft) {
  if (frame == PET_FRAME_SLEEP && facingLeft) return pet_sprites::SLEEP_FACING_LEFT[character - 1];
  return pet_sprites::SPRITES[character - 1][frame];
}

// The ULP holds one sleep sprite, so it has to be the one for the way the
// pet faces the next time the ULP draws it asleep. These are the ULP's words
// (ulp/main.c) that decide what it draws.
constexpr uint32_t NOTHING_SHOWN = 0xFFFFFFFF;  // no pose's key: the ULP draws on its next minute
struct Ulp {
  int character;         // pet_character
  uint32_t minuteOfDay;  // minute_of_day: the minute just drawn, or due to be
  int32_t day;           // pet_day
  int32_t lastRead;
  int32_t lastGoal;
  int left;  // pet_left and pet_right
  int right;
  uint32_t shown;  // pet_shown
};

// The facing of the pose on display (pet_shown, a pet_pose_key) when it is
// asleep; -1 otherwise. The ULP drew it with the sleep sprite it held then,
// and draws it again only once the pose changes: if the sprite it holds now
// is not the one for this facing, it may be on display back to front.
inline int asleepOnDisplay(const Ulp& ulp) {
  if (ulp.shown == NOTHING_SHOWN || (ulp.shown & 0xF) != PET_FRAME_SLEEP) return -1;
  return static_cast<int>((ulp.shown >> 4) & 1);
}

// Whether the first sleep pose the ULP draws in the next `minutes` minutes
// faces left (1) or right (0); -1 when it draws none. Follows ulp/main.c
// minute by minute: the minute and at midnight the day counted on, the pose
// worked out, and drawn only when it differs from the one shown.
inline int nextSleepFacing(const Ulp& ulp, const int minutes) {
  uint32_t minute = ulp.minuteOfDay;  // unsigned, as the ULP counts
  uint32_t day = static_cast<uint32_t>(ulp.day);
  uint32_t shown = ulp.shown;
  for (int i = 0; i < minutes; ++i) {
    minute = (minute + 1) % (24 * 60);
    if (minute == 0) ++day;
    const auto today = static_cast<int32_t>(day);
    pet_pose pose{};
    pet_pose_at(ulp.character, static_cast<int>(minute), today, pet_mood(today, ulp.lastRead, ulp.lastGoal), ulp.left,
                ulp.right, &pose);
    const uint32_t key = pet_pose_key(&pose);
    if (key == shown) continue;
    shown = key;
    if (pose.frame == PET_FRAME_SLEEP) return pose.flip;
  }
  return -1;
}

// What the ULP is left as it takes the display back.
struct Fit {
  bool redraw;  // draw the sleeping pet on display again (pet_shown = NOTHING_SHOWN)
  int facing;   // the sleep sprite to leave it: 1 facing left, 0 right; -1 leave it be
};

// With `held` the facing of the sleep sprite the ULP holds (-1 neither): a
// sleeping pet on display that it may have drawn with the other sprite is
// drawn again, and the sprite is the one for the first sleep it draws in the
// next `minutes` minutes.
inline Fit fit(Ulp ulp, const int held, const int minutes) {
  Fit out{false, -1};
  const int shown = asleepOnDisplay(ulp);
  if (shown >= 0 && shown != held) {
    out.redraw = true;
    ulp.shown = NOTHING_SHOWN;
  }
  out.facing = nextSleepFacing(ulp, minutes);
  return out;
}

// ---- The ULP's sleep sprite: PET_FRAME_BYTES / 4 words of RTC memory, four
// bytes a word, the first in the low byte (as cover_pet copies its poses). ----
constexpr int SLEEP_WORDS = PET_FRAME_BYTES / 4;
static_assert(PET_FRAME_BYTES % 4 == 0, "the sleep sprite is whole words");

inline uint32_t wordOf(const uint8_t* b) {
  return static_cast<uint32_t>(b[0]) | static_cast<uint32_t>(b[1]) << 8 | static_cast<uint32_t>(b[2]) << 16 |
         static_cast<uint32_t>(b[3]) << 24;
}

inline void putSleepSprite(volatile uint32_t* words, const uint8_t* sprite) {
  for (int w = 0; w < SLEEP_WORDS; ++w) words[w] = wordOf(&sprite[4 * w]);
}

inline bool holdsSprite(const volatile uint32_t* words, const uint8_t* sprite) {
  for (int w = 0; w < SLEEP_WORDS; ++w) {
    if (words[w] != wordOf(&sprite[4 * w])) return false;
  }
  return true;
}

// Which of `character`'s sleep sprites the words hold: 1 facing left, 0 right,
// -1 neither.
inline int heldFacing(const volatile uint32_t* words, const int character) {
  if (holdsSprite(words, sprite(character, PET_FRAME_SLEEP, true))) return 1;
  return holdsSprite(words, sprite(character, PET_FRAME_SLEEP, false)) ? 0 : -1;
}

// The sleep sprite for `facingLeft`, written only when the words hold another.
inline void leaveFacing(volatile uint32_t* words, const int character, const bool facingLeft) {
  if (heldFacing(words, character) != (facingLeft ? 1 : 0)) {
    putSleepSprite(words, sprite(character, PET_FRAME_SLEEP, facingLeft));
  }
}

// After the main core draws `pose`: a sleep pose's sprite left to the ULP
// too, so the sprite it holds is the one on display.
inline void leaveSleepSprite(volatile uint32_t* words, const int character, const pet_pose& pose) {
  if (pose.frame == PET_FRAME_SLEEP) leaveFacing(words, character, pose.flip != 0);
}

// cover_pet::fitSleepFrame's work on the ULP's sleep sprite: fit() with the
// facing the words hold, and the sprite it asks for left in them. True when
// the ULP is to draw the pet on display again.
inline bool fitSleepWords(volatile uint32_t* words, const Ulp& ulp, const int minutes) {
  const Fit f = fit(ulp, heldFacing(words, ulp.character), minutes);
  if (f.facing >= 0) leaveFacing(words, ulp.character, f.facing == 1);
  return f.redraw;
}

// The ULP's minute and day read together. At midnight ulp/main.c stores the
// minute and then counts on the day, microseconds apart, so a read between
// gives the new minute with the old day. Taken when the tick and both words
// are unchanged after `settle` (long enough for the ULP to finish), else read
// again. Ulp gives ticks(), minuteOfDay(), petDay() and settle().
template <typename Words>
bool readMinuteAndDay(Words& ulp, uint32_t& minute, int32_t& day, const int attempts = 3) {
  for (int i = 0; i < attempts; ++i) {
    const uint32_t tick = ulp.ticks();
    const uint32_t m = ulp.minuteOfDay();
    const uint32_t d = ulp.petDay();
    ulp.settle();
    if (ulp.ticks() == tick && ulp.minuteOfDay() == m && ulp.petDay() == d) {
      minute = m;
      day = static_cast<int32_t>(d);
      return true;
    }
  }
  return false;
}

}  // namespace pet_facing
