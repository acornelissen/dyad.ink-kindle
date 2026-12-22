#include "pet.h"

// The day is planned in quarter hours: each one a walk, or something done
// where it stands. Every choice is a hash of the day and the quarter hour, so
// the pet's day can be replayed from its first quarter hour at any minute.
#define QUARTER 15

#define DO_IDLE 0
#define DO_READ 1
#define DO_NAP 2
#define DO_TRICK 3
#define DO_SULK 4
#define DO_COUNT 5

typedef pet_traits traits;
typedef char odds_match[sizeof(((pet_traits*)0)->odds[0]) == DO_COUNT - 1 ? 1 : -1];  // DO_SULK is the rest

#define AT(h, m) (((h) * 60 + (m)) / QUARTER)

static const traits TRAITS[PET_CHARACTERS] = {
    // Howard: punctual and brisk. Up at six, in bed by half past nine, and
    // checks his watch on the hour.
    {AT(6, 0), AT(21, 30), 14, 45, 1, {{35, 0, 10, 5}, {45, 0, 5, 15}, {45, 20, 5, 30}, {25, 40, 0, 35}}},
    // Bernard: aloof. Keeps late hours and naps whenever he can.
    {AT(9, 0), AT(23, 30), 10, 20, 0, {{20, 0, 40, 0}, {30, 0, 45, 5}, {30, 15, 40, 15}, {20, 35, 20, 25}}},
    // Benny: a greedy night owl. Last up and last to bed, inches along, and
    // reads more than any of them once he is fed.
    {AT(10, 0), AT(23, 45), 4, 20, 0, {{30, 0, 20, 0}, {40, 10, 15, 5}, {30, 45, 5, 20}, {15, 60, 0, 25}}},
};

// Salts, so each choice draws its own number.
#define SALT_WALK 1
#define SALT_STEP 2
#define SALT_DO 3
#define SALT_LOOK 4
#define SALT_HOME 5

static uint32_t hash(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  h *= 0x297A2D39u;
  h ^= h >> 15;
  return h;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

int pet_mood(int32_t today, int32_t lastReadDay, int32_t lastGoalDay) {
  if (today == PET_NO_DAY) return PET_MOOD_CONTENT;
  if (lastGoalDay == today) return PET_MOOD_DELIGHTED;
  if (lastGoalDay != PET_NO_DAY && lastGoalDay == today - 1) return PET_MOOD_CONTENT;
  if (lastReadDay == PET_NO_DAY) return PET_MOOD_MOPEY;
  if (lastReadDay >= today) return PET_MOOD_CONTENT;  // today, or the clock went back
  return today - lastReadDay <= 2 ? PET_MOOD_PECKISH : PET_MOOD_MOPEY;
}

// Where it sleeps the night that starts on `day`.
static int home(int32_t day, uint32_t salt, int left, int right) {
  return left + (int)(hash((uint32_t)day, SALT_HOME, salt) % (uint32_t)(right - left + 1));
}

static int walks(const traits* t, int32_t day, int quarter, uint32_t salt) {
  return hash((uint32_t)day, (uint32_t)quarter, salt | SALT_WALK) % 100 < t->walk;
}

// Where a walk from `from` ends: three to ten minutes of steps one way or the
// other, turning back at the ends of the floor.
static int walk_end(const traits* t, int from, int32_t day, int quarter, uint32_t salt, int left, int right) {
  const uint32_t h = hash((uint32_t)day, (uint32_t)quarter, salt | SALT_STEP);
  int step = t->speed * (3 + (int)(h % 8));
  if ((h >> 16) & 1) step = -step;
  int to = from + step;
  if (to < left || to > right) to = from - step;
  return clampi(to, left, right);
}

const pet_traits* pet_traits_of(int character) {
  if (character < 1 || character > PET_CHARACTERS) character = PET_HOWARD;
  return &TRAITS[character - 1];
}

void pet_pose_at(int character, int minuteOfDay, int32_t day, int mood, int left, int right, pet_pose* out) {
  if (character < 1 || character > PET_CHARACTERS) character = PET_HOWARD;
  pet_pose_with(pet_traits_of(character), character, minuteOfDay, day, mood, left, right, out);
}

void pet_pose_with(const pet_traits* t, int character, int minuteOfDay, int32_t day, int mood, int left, int right,
                   pet_pose* out) {
  mood = clampi(mood, PET_MOOD_MOPEY, PET_MOOD_DELIGHTED);
  if (minuteOfDay < 0 || minuteOfDay >= 24 * 60) minuteOfDay = 0;
  if (right < left) right = left;
  const uint32_t salt = (uint32_t)character << 4;
  int frame = PET_FRAME_STAND;
  int flip = 0;
  int centre;

  const int wake = t->wake * QUARTER;
  const int bed = t->bed * QUARTER;
  if (minuteOfDay < wake || minuteOfDay >= bed) {
    const int32_t night = minuteOfDay < wake ? day - 1 : day;
    centre = home(night, salt, left, right);
    frame = PET_FRAME_SLEEP;
    flip = (int)(hash((uint32_t)night, SALT_HOME, salt | SALT_LOOK) & 1);
  } else {
    const int first = t->wake;
    const int last = t->bed - 1;  // its walk home to bed
    const int quarter = minuteOfDay / QUARTER;
    const int into = minuteOfDay % QUARTER;
    // Up where it slept, then each walk of the day so far.
    int at = home(day - 1, salt, left, right);
    for (int q = first; q < quarter; ++q) {
      if (walks(t, day, q, salt)) at = walk_end(t, at, day, q, salt, left, right);
    }
    const uint32_t h = hash((uint32_t)day, (uint32_t)quarter, salt | SALT_DO);
    flip = (int)((h >> 8) & 1);
    if (quarter == last || walks(t, day, quarter, salt)) {
      const int to = quarter == last ? home(day, salt, left, right) : walk_end(t, at, day, quarter, salt, left, right);
      const int distance = to > at ? to - at : at - to;
      int speed = t->speed;
      if (quarter == last && distance > speed * (QUARTER - 3)) speed = (distance + QUARTER - 4) / (QUARTER - 3);
      const int moved = speed * (into + 1);
      if (moved < distance) {
        centre = to > at ? at + moved : at - moved;
        frame = (into & 1) ? PET_FRAME_WALK_B : PET_FRAME_WALK_A;
      } else {
        centre = to;
        frame = into % 5 == 4 ? PET_FRAME_LOOK : PET_FRAME_STAND;
      }
      if (to != at) flip = to < at;
    } else {
      centre = at;
      const uint8_t* odds = t->odds[mood];
      int roll = (int)((h >> 9) % 100);
      int what = 0;
      while (what < DO_COUNT - 1 && roll >= odds[what]) roll -= odds[what++];
      switch (what) {
        case DO_READ:
          frame = PET_FRAME_READ;
          break;
        case DO_NAP:
          frame = PET_FRAME_SLEEP;
          break;
        case DO_TRICK:
          frame = into < 3 ? PET_FRAME_TRICK : PET_FRAME_STAND;
          break;
        case DO_SULK:
          frame = PET_FRAME_SULK;
          break;
        default:
          frame =
              hash((uint32_t)day, (uint32_t)minuteOfDay, salt | SALT_LOOK) % 4 == 0 ? PET_FRAME_LOOK : PET_FRAME_STAND;
          break;
      }
    }
    if (t->hourly && minuteOfDay % 60 == 0 && frame != PET_FRAME_SLEEP) frame = PET_FRAME_TRICK;
  }
  out->frame = (uint8_t)frame;
  out->flip = (uint8_t)flip;
  out->x = (int16_t)clampi(centre - PET_WIDTH / 2, 0, PET_LCD_WIDTH - PET_WIDTH);
}

uint32_t pet_pose_key(const pet_pose* pose) {
  return (uint32_t)pose->frame | (uint32_t)pose->flip << 4 | (uint32_t)(uint16_t)pose->x << 8;
}

void pet_strip_line(const uint8_t* frames, const pet_pose* pose, int row, const uint8_t* background,
                    uint8_t out[PET_LCD_ROW_BYTES]) {
  for (int b = 0; b < PET_LCD_ROW_BYTES; ++b) out[b] = background[b];
  if (row < 0 || row >= PET_HEIGHT || pose->frame >= PET_FRAMES) return;
  const uint8_t* shape = frames + pose->frame * PET_FRAME_BYTES + (row / PET_SCALE) * PET_ROW_BYTES;
  const uint8_t* ink = shape + PET_PLANE_BYTES;
  for (int col = 0; col < PET_COLS; ++col) {
    const int cell = pose->flip ? PET_COLS - 1 - col : col;
    const uint8_t bit = (uint8_t)(0x80 >> (cell & 7));
    if (!(shape[cell >> 3] & bit)) continue;
    const int white = !(ink[cell >> 3] & bit);
    for (int s = 0; s < PET_SCALE; ++s) {
      const int x = pose->x + col * PET_SCALE + s;
      if (x < 0 || x >= PET_LCD_WIDTH) continue;
      const uint8_t m = (uint8_t)(0x80 >> (x & 7));
      if (white) {
        out[x >> 3] |= m;
      } else {
        out[x >> 3] &= (uint8_t)~m;
      }
    }
  }
}
