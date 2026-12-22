// The cover pet (dip-q1f.23): a small pet on the cover display, standing
// on a floor the layout gives it (the clock band, the bottom edge, the large
// clock's digits, Book info's progress bar) with the layout's page behind it.
// Shared by the ULP (ulp/main.c), which moves it through deep sleep, the main
// core (dyadink/CoverPet), which draws it while awake, and the host tests:
// plain C that also builds as C++. Rows are the Sharp's: 42 bytes, 1 = white.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PET_NONE 0
#define PET_HOWARD 1   // the duck
#define PET_BERNARD 2  // the cat
#define PET_BENNY 3    // the bookworm
#define PET_CHARACTERS 3

// A sprite is PET_COLS x PET_ROWS cells, each drawn as a PET_SCALE square, in
// two planes of PET_ROW_BYTES a row, leftmost cell in the MSB: the shape (1 =
// opaque) then the ink (1 = black, where opaque). Every sprite faces right.
#define PET_SCALE 2
#define PET_COLS 24
#define PET_ROWS 18
#define PET_ROW_BYTES 3
#define PET_PLANE_BYTES (PET_ROWS * PET_ROW_BYTES)
#define PET_FRAME_BYTES (2 * PET_PLANE_BYTES)
#define PET_WIDTH (PET_COLS * PET_SCALE)   // display columns
#define PET_HEIGHT (PET_ROWS * PET_SCALE)  // display rows: the strip over the floor
#define PET_LCD_WIDTH 336
#define PET_LCD_ROW_BYTES 42

// The poses each character has.
#define PET_FRAME_STAND 0
#define PET_FRAME_LOOK 1  // looks out at the reader
#define PET_FRAME_WALK_A 2
#define PET_FRAME_WALK_B 3
#define PET_FRAME_SLEEP 4
#define PET_FRAME_READ 5
#define PET_FRAME_TRICK 6  // its own: Howard's watch, Bernard's stretch, Benny's glasses
#define PET_FRAME_SULK 7
#define PET_FRAMES 8

// Fed by reading, never starved: the worst is a sulk.
#define PET_MOOD_MOPEY 0      // nothing read for three days or more
#define PET_MOOD_PECKISH 1    // nothing read today; something in the two days before
#define PET_MOOD_CONTENT 2    // read today, or met the goal yesterday
#define PET_MOOD_DELIGHTED 3  // met the goal today
#define PET_NO_DAY (-1)

// Mood on `today` (days since 1970), from the last day anything was read and
// the last day the reading goal was met (PET_NO_DAY for never).
int pet_mood(int32_t today, int32_t lastReadDay, int32_t lastGoalDay);

typedef struct {
  uint8_t frame;  // PET_FRAME_*
  uint8_t flip;   // 1: facing left
  int16_t x;      // display column of the sprite's left edge
} pet_pose;

// A character's day. Packed small: every byte the ULP keeps is a byte less
// for its stack (docs/dyadink-ulp-build.md), and it keeps only the chosen
// pet's row (pet_traits_of), never the table.
typedef struct {
  uint8_t wake;        // quarter hour of the day it gets up
  uint8_t bed;         // and goes to bed
  uint8_t speed;       // display columns a minute, walking
  uint8_t walk;        // percent of its waking quarter hours spent walking
  uint8_t hourly;      // does its trick on the hour
  uint8_t odds[4][4];  // the other quarter hours, by mood: percent idle, reading, napping, doing its trick;
                       // at most 100 a row, and what is left over it sulks
} pet_traits;
#define PET_TRAITS_WORDS ((sizeof(pet_traits) + 3) / 4)

// `character`'s row; Howard's for anything that is not a pet.
const pet_traits* pet_traits_of(int character);

// Where `character` is and what it does at `minuteOfDay` (0..1439) on `day`.
// It keeps its own hours, wanders the floor between display columns `left` and
// `right` (the range of its centre), and does more of what it likes the
// happier it is. The same inputs always give the same pose, so the ULP and the
// main core draw the same pet.
void pet_pose_at(int character, int minuteOfDay, int32_t day, int mood, int left, int right, pet_pose* out);

// The same, from `character`'s row `traits`; `character` (1..PET_CHARACTERS)
// only salts its choices. What the ULP calls, so that the linker leaves the
// table out of it.
void pet_pose_with(const pet_traits* traits, int character, int minuteOfDay, int32_t day, int mood, int left, int right,
                   pet_pose* out);

// A pose as one word, to tell whether the pet needs redrawing.
uint32_t pet_pose_key(const pet_pose* pose);

// Strip line `row` (0..PET_HEIGHT-1, the floor's row is PET_HEIGHT) of the
// pet in `pose`, drawn from `frames` (PET_FRAMES sprites, PET_FRAME_BYTES each)
// over `background`, that row of the page.
void pet_strip_line(const uint8_t* frames, const pet_pose* pose, int row, const uint8_t* background,
                    uint8_t out[PET_LCD_ROW_BYTES]);

#ifdef __cplusplus
}
#endif
