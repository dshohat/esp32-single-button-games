#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <algorithm>
#include <esp_system.h>

#include "big_screen.h"

// SPACE CHICKENS: a one-button shooter. The ship glides along the bottom and
// fires by itself. A press turns it round; holding the button launches a missile.
// Shoot the flock, dodge the eggs, catch the food and the gifts.

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

// Buzzer loudness: how much of each PWM cycle the pin stays high, out of 1024.
// 0 is silent, 1 is the quietest sound and 512 is the loudest.
static constexpr uint16_t BUZZER_DUTY = 0;

static constexpr uint32_t FRAME_MS = 33;

// The flock stands in a grid of cells and sways from side to side as one.
static constexpr uint8_t COLS = 8;
static constexpr uint8_t ROWS = 3;
static constexpr float CELL_WIDTH = 14.0f;
static constexpr float CELL_HEIGHT = 9.0f;
static constexpr float FLOCK_TOP = 13.0f;
static constexpr float FLOCK_SWAY = 7.0f;
static constexpr float FLOCK_SWAY_RATE = 0.9f;
// The last few chickens of a wave panic and fly right across the screen.
static constexpr uint8_t PANIC_COUNT = 3;
static constexpr float PANIC_MARGIN = 8.0f;
static constexpr float ENTRY_SECONDS = 1.0f;
static constexpr float ENTRY_DROP = 40.0f;
static constexpr float CHICKEN_HALF_WIDTH = 4.5f;
static constexpr float CHICKEN_HALF_HEIGHT = 3.5f;
static constexpr float BOSS_HALF_WIDTH = 12.0f;
static constexpr float BOSS_HALF_HEIGHT = 8.5f;

static constexpr float SHIP_Y = 59.0f;
static constexpr float SHIP_MIN_X = 6.0f;
static constexpr float SHIP_MAX_X = 121.0f;
static constexpr float GLIDE_SPEED = 44.0f;
static constexpr float STEER_SPEED = 62.0f;
static constexpr float MOUSE_SPEED = 110.0f;
static constexpr float BULLET_SPEED = 95.0f;
static constexpr float FIRE_EVERY = 0.30f;
static constexpr float DROP_SPEED = 26.0f;
static constexpr float HOLD_SECONDS = 0.45f;
static constexpr float SAFE_SECONDS = 2.0f;
static constexpr float BLAST_SECONDS = 0.5f;
static constexpr float INTRO_SECONDS = 1.4f;
static constexpr float CLEARED_SECONDS = 1.1f;

static constexpr uint8_t FOOD_CHANCE = 35;  // percent of chickens that drop food
static constexpr uint8_t FOOD_PER_MISSILE = 5;
static constexpr uint8_t MAX_MISSILES = 3;
static constexpr uint8_t MAX_POWER = 3;
static constexpr uint8_t START_LIVES = 3;
static constexpr uint8_t MAX_LIVES = 5;
static constexpr uint8_t MISSILE_BOSS_DAMAGE = 12;

template <typename T, size_t N>
constexpr size_t countOf(const T (&)[N]) {
  return N;
}

static int roundToInt(float value) {
  return static_cast<int>(lroundf(value));
}

static float approach(float value, float target, float step) {
  return value < target ? fminf(value + step, target) : fmaxf(value - step, target);
}

// Which cells hold a chicken at the start of a wave, one bit per column.
struct Formation {
  uint8_t rows[ROWS];
};
static constexpr Formation FORMATIONS[] = {
    {{0b01111110, 0b01111110, 0b00000000}},
    {{0b10101010, 0b01010101, 0b10101010}},
    {{0b11111111, 0b01111110, 0b00111100}},
    {{0b11111111, 0b11111111, 0b11111111}},
};
// After the formations comes the boss, and then they start again, faster.
static constexpr uint8_t WAVES_PER_ROUND = countOf(FORMATIONS) + 1;

// ---------------- Sprites ----------------

struct Sprite {
  const char *const *rows;
  uint8_t width;
  uint8_t height;
};

static const char *const CHICKEN_UP_ROWS[] = {
    "#..###..#",
    "#.#####.#",
    "###.#.###",
    ".#######.",
    "..#####..",
    "...#.#...",
    "..##.##..",
};
static const char *const CHICKEN_DOWN_ROWS[] = {
    "...###...",
    "..#####..",
    ".##.#.##.",
    "#########",
    "#.#####.#",
    "#..#.#..#",
    "..##.##..",
};
static const char *const BOSS_ROWS[] = {
    "..........#.#.#..........",
    "..........#####..........",
    ".........#######.........",
    "........#########........",
    ".......###########.......",
    "......###..###..###......",
    "......###..###..###......",
    "###...#############...###",
    "####..#####...#####..####",
    "#####..#####.#####..#####",
    ".######.#########.######.",
    "..#####################..",
    "...###################...",
    "....#################....",
    ".....###############.....",
    "......####.....####......",
    "......###.......###......",
    ".....####.......####.....",
};
static const char *const SHIP_ROWS[] = {
    ".....#.....",
    "....###....",
    "....###....",
    "..#.###.#..",
    ".#########.",
    "###########",
    "##..###..##",
};
static const char *const EGG_ROWS[] = {
    ".#.",
    "###",
    "###",
    ".#.",
};
static const char *const FOOD_ROWS[] = {
    ".###.",
    "#####",
    ".###.",
    "..#..",
    ".#.#.",
};
static const char *const GIFT_ROWS[] = {
    ".#.#.",
    "#####",
    "#.#.#",
    "#####",
    "#.#.#",
};
static const char *const HEART_ROWS[] = {
    ".#.#.",
    "#####",
    "#####",
    ".###.",
    "..#..",
};
static const char *const ROCKET_ROWS[] = {
    ".#.",
    "###",
    "###",
    "###",
    "#.#",
};
static const Sprite CHICKEN_UP = {CHICKEN_UP_ROWS, 9, 7};
static const Sprite CHICKEN_DOWN = {CHICKEN_DOWN_ROWS, 9, 7};
static const Sprite BOSS = {BOSS_ROWS, 25, 18};
static const Sprite SHIP = {SHIP_ROWS, 11, 7};
static const Sprite EGG = {EGG_ROWS, 3, 4};
static const Sprite FOOD = {FOOD_ROWS, 5, 5};
static const Sprite GIFT = {GIFT_ROWS, 5, 5};
static const Sprite HEART = {HEART_ROWS, 5, 5};
static const Sprite ROCKET = {ROCKET_ROWS, 3, 5};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;

// ---------------- Sound ----------------

struct Note {
  uint16_t frequency;
  uint16_t ms;
};

static const Note SFX_START[] = {{523, 90}, {659, 90}, {784, 90}, {1047, 200}};
static const Note SFX_TURN[] = {{880, 12}};
static const Note SFX_POP[] = {{1245, 20}, {830, 30}};
static const Note SFX_CATCH[] = {{988, 40}, {1319, 70}};
static const Note SFX_GIFT[] = {{784, 50}, {1047, 50}, {1319, 50}, {1568, 110}};
static const Note SFX_HIT[] = {{233, 60}, {165, 70}, {110, 160}};
static const Note SFX_BLAST[] = {{196, 50}, {131, 60}, {98, 80}, {65, 220}};
static const Note SFX_WAVE[] = {{659, 80}, {880, 80}, {1175, 160}};
static const Note SFX_OVER[] = {{392, 160}, {330, 160}, {262, 160}, {196, 420}};

const Note *sound = nullptr;
uint8_t soundLength = 0;
uint8_t soundIndex = 0;
uint32_t noteStartedAt = 0;

void setTone(uint16_t frequency) {
  if (BUZZER_DUTY == 0) return;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, frequency);
  if (frequency) ledcWrite(PIN_BUZZER, BUZZER_DUTY);
#else
  ledcWriteTone(0, frequency);
  if (frequency) ledcWrite(0, BUZZER_DUTY);
#endif
}

template <size_t N>
void play(const Note (&notes)[N]) {
  sound = notes;
  soundLength = N;
  soundIndex = 0;
  noteStartedAt = millis();
  setTone(notes[0].frequency);
}

void updateSound() {
  if (soundIndex >= soundLength || millis() - noteStartedAt < sound[soundIndex].ms) return;
  noteStartedAt += sound[soundIndex].ms;
  ++soundIndex;
  setTone(soundIndex < soundLength ? sound[soundIndex].frequency : 0);
}

// ---------------- Button ----------------

bool buttonDown = false;
bool kitPress = false;
#ifdef CHICKEN_DEBUG_HOOKS
// Stands in for a finger on the kit's button in tests.
bool testFinger = false;
#endif

// Reports a press on its first edge, then ignores contact bounce for 25 ms.
void readButton() {
  static uint32_t edgeAt = 0;
  bool down = digitalRead(PIN_BUTTON) == LOW;
#ifdef CHICKEN_DEBUG_HOOKS
  down = down || testFinger;
#endif
  if (down == buttonDown || millis() - edgeAt < 25) return;
  buttonDown = down;
  edgeAt = millis();
  if (down) kitPress = true;
}

// Shows the game in colour on a computer and takes its keys.
BigScreenLink bigScreen;

// ---------------- Game state ----------------

enum class State : uint8_t { Title, Help, Play, Over };
enum class Phase : uint8_t { Intro, Fight, Cleared };
enum : uint8_t { DROP_NONE, DROP_FOOD, DROP_GIFT };

struct Shot {
  float x;
  float y;
  bool live;
};
struct Drop {
  float x;
  float y;
  uint8_t kind;
};
// A short burst where something was hit. An age below zero means unused.
struct Pop {
  float x;
  float y;
  float age;
};

State state = State::Title;
Phase phase = Phase::Intro;
uint32_t stateStartedAt = 0;
uint32_t frameCount = 0;
float phaseTime = 0;

Shot bullets[12];
Shot eggs[10];
Drop drops[8];
Pop pops[6];

uint32_t score = 0;
uint32_t bestScore = 0;
bool newBest = false;
bool saveRecords = true;
uint8_t lives = START_LIVES;
uint8_t missiles = 1;
uint8_t food = 0;
uint8_t power = 1;
uint16_t wave = 1;

uint8_t alive[ROWS];
uint8_t flockCount = 0;
uint8_t killsThisWave = 0;
uint8_t giftAt = 0;
float flockTime = 0;
float flockX = 0;
float flockY = 0;
float flockVx = 0;
// The flock sways this far either side of this middle.
float swayMiddle = 0;
float swayReach = FLOCK_SWAY;
bool bossWave = false;
float bossX = 0;
float bossY = 0;
float bossVx = 0;
int16_t bossHp = 0;
int16_t bossMaxHp = 0;
float bossFlash = 0;

float shipX = OLED_WIDTH / 2;
float shipDir = 1;
float shipVx = 0;
// True while the computer steers the ship, with its arrow keys or with its mouse.
bool computerSteers = false;
bool followMouse = false;
float fireIn = 0;
float eggIn = 0;
float safeFor = 0;
float blastFor = 0;
float heldFor = 0;
bool holdUsed = false;

void setState(State next) {
  state = next;
  stateStartedAt = millis();
}

float chickenX(uint8_t col) {
  return OLED_WIDTH / 2 + (col - (COLS - 1) / 2.0f) * CELL_WIDTH + flockX;
}

float chickenY(uint8_t row) {
  return FLOCK_TOP + row * CELL_HEIGHT + flockY;
}

// How many times the boss has been beaten.
uint8_t roundNumber() {
  return (wave - 1) / WAVES_PER_ROUND;
}

float eggSpeed() {
  return fminf(48.0f, 26.0f + 2.0f * (wave - 1));
}

float eggEvery() {
  return bossWave ? fmaxf(0.8f, 1.4f - 0.1f * roundNumber()) : fmaxf(0.45f, 1.3f - 0.06f * (wave - 1));
}

void addPop(float x, float y) {
  Pop *slot = &pops[0];
  for (Pop &pop : pops) {
    if (pop.age < 0) {
      slot = &pop;
      break;
    }
    if (pop.age > slot->age) slot = &pop;
  }
  *slot = {x, y, 0};
}

void addDrop(float x, float y, uint8_t kind) {
  for (Drop &drop : drops) {
    if (drop.kind != DROP_NONE) continue;
    drop = {x, y, kind};
    return;
  }
}

void addEgg(float x, float y) {
  for (Shot &egg : eggs) {
    if (egg.live) continue;
    egg = {x, y, true};
    return;
  }
}

void clearEggs() {
  for (Shot &egg : eggs) egg.live = false;
}

// ---------------- Gameplay ----------------

void moveFlock(float dt) {
  flockTime += dt;
  // The flock flies in from above, slowing down as it arrives.
  const float entry = 1.0f - fminf(flockTime / ENTRY_SECONDS, 1.0f);
  flockY = -entry * entry * ENTRY_DROP;
  if (bossWave) {
    bossX = OLED_WIDTH / 2 + sinf(flockTime * 0.8f) * 42.0f;
    bossVx = cosf(flockTime * 0.8f) * 42.0f * 0.8f;
    bossY = 26.0f + sinf(flockTime * 1.9f) * 3.0f + flockY;
    flockX = flockVx = 0;
  } else {
    float middle = 0;
    float reach = FLOCK_SWAY;
    if (flockCount > 0 && flockCount <= PANIC_COUNT) {
      // Sway as far as the outermost chickens can go without leaving the screen.
      uint8_t columns = 0;
      for (uint8_t row = 0; row < ROWS; ++row) columns |= alive[row];
      const int first = __builtin_ctz(columns);
      const int last = 31 - __builtin_clz(columns);
      const float home = OLED_WIDTH / 2 - (COLS - 1) / 2.0f * CELL_WIDTH;
      const float left = PANIC_MARGIN - (home + first * CELL_WIDTH);
      const float right = OLED_WIDTH - PANIC_MARGIN - (home + last * CELL_WIDTH);
      middle = (left + right) / 2;
      reach = (right - left) / 2;
    }
    swayMiddle = approach(swayMiddle, middle, 14.0f * dt);
    swayReach = approach(swayReach, reach, 14.0f * dt);
    const float swing = flockTime * FLOCK_SWAY_RATE;
    flockX = swayMiddle + sinf(swing) * swayReach;
    flockVx = cosf(swing) * swayReach * FLOCK_SWAY_RATE;
  }
}

void startWave() {
  const uint8_t step = (wave - 1) % WAVES_PER_ROUND;
  bossWave = step == WAVES_PER_ROUND - 1;
  memset(alive, 0, sizeof(alive));
  flockCount = 0;
  if (bossWave) {
    bossMaxHp = bossHp = 24 + 8 * std::min<int>(roundNumber(), 6);
    bossFlash = 0;
  } else {
    for (uint8_t row = 0; row < ROWS; ++row) {
      alive[row] = FORMATIONS[step].rows[row];
      flockCount += __builtin_popcount(alive[row]);
    }
    // One chicken in every wave carries a gift.
    giftAt = 2 + esp_random() % (flockCount - 3);
  }
  killsThisWave = 0;
  flockTime = 0;
  swayMiddle = 0;
  swayReach = FLOCK_SWAY;
  eggIn = eggEvery();
  clearEggs();
  phase = Phase::Intro;
  phaseTime = 0;
  moveFlock(0);
  play(SFX_WAVE);
}

void startGame() {
  score = 0;
  lives = START_LIVES;
  missiles = 1;
  food = 0;
  power = 1;
  wave = 1;
  newBest = false;
  shipX = OLED_WIDTH / 2;
  shipDir = 1;
  fireIn = safeFor = blastFor = heldFor = 0;
  // The press that starts the game must not also count as holding the button.
  holdUsed = true;
  for (Shot &bullet : bullets) bullet.live = false;
  for (Drop &drop : drops) drop.kind = DROP_NONE;
  for (Pop &pop : pops) pop.age = -1;
  startWave();
  setState(State::Play);
  play(SFX_START);
}

void catchDrop(uint8_t kind) {
  if (kind == DROP_FOOD) {
    score += 5;
    if (++food < FOOD_PER_MISSILE) {
      play(SFX_CATCH);
      return;
    }
    food = 0;
    if (missiles < MAX_MISSILES) ++missiles;
    else score += 50;
  } else if (power < MAX_POWER) {
    ++power;
  } else {
    score += 50;
  }
  play(SFX_GIFT);
}

void killChicken(uint8_t row, uint8_t col) {
  const float x = chickenX(col);
  const float y = chickenY(row);
  alive[row] &= ~(1 << col);
  --flockCount;
  ++killsThisWave;
  score += 10;
  addPop(x, y);
  if (killsThisWave == giftAt) addDrop(x, y, DROP_GIFT);
  else if (esp_random() % 100 < FOOD_CHANCE) addDrop(x, y, DROP_FOOD);
  play(SFX_POP);
}

void hurtBoss(int damage) {
  if (bossHp <= 0) return;
  bossHp -= damage;
  bossFlash = 0.12f;
  score += damage;
  if (bossHp > 0) return;
  bossHp = 0;
  score += 200;
  addPop(bossX - 7, bossY - 3);
  addPop(bossX + 7, bossY + 2);
  addPop(bossX, bossY);
  addDrop(bossX, bossY, DROP_GIFT);
  addDrop(bossX - 9, bossY, DROP_FOOD);
  addDrop(bossX + 9, bossY, DROP_FOOD);
  play(SFX_BLAST);
}

// A missile clears the eggs and the whole flock, or takes a bite out of the boss.
void launchMissile() {
  if (missiles == 0 || phase != Phase::Fight) return;
  --missiles;
  blastFor = BLAST_SECONDS;
  clearEggs();
  if (bossWave) {
    hurtBoss(MISSILE_BOSS_DAMAGE);
  } else {
    for (uint8_t row = 0; row < ROWS; ++row) {
      for (uint8_t col = 0; col < COLS; ++col) {
        if (alive[row] >> col & 1) killChicken(row, col);
      }
    }
  }
  play(SFX_BLAST);
}

void loseLife() {
  --lives;
  if (power > 1) --power;
  safeFor = SAFE_SECONDS;
  clearEggs();
  addPop(shipX, SHIP_Y);
  play(SFX_HIT);
  if (lives > 0) return;
  blastFor = 0;
  newBest = score > bestScore;
  if (newBest && saveRecords) {
    bestScore = score;
    prefs.putUInt("best", bestScore);
  }
  Serial.printf("Game over: %lu points, wave %u\n", static_cast<unsigned long>(score), static_cast<unsigned>(wave));
  play(SFX_OVER);
  setState(State::Over);
}

void fire() {
  static constexpr float OFFSETS[MAX_POWER][MAX_POWER] = {{0, 0, 0}, {-3, 3, 0}, {-4, 0, 4}};
  for (uint8_t i = 0; i < power; ++i) {
    for (Shot &bullet : bullets) {
      if (bullet.live) continue;
      bullet = {shipX + OFFSETS[power - 1][i], SHIP_Y - 5, true};
      break;
    }
  }
}

void layEgg() {
  if (bossWave) {
    if (bossHp <= 0) return;
    for (int i = -1; i <= 1; ++i) addEgg(bossX + i * 9.0f, bossY + BOSS_HALF_HEIGHT);
    return;
  }
  if (flockCount == 0) return;
  uint8_t pick = esp_random() % flockCount;
  for (uint8_t row = 0; row < ROWS; ++row) {
    for (uint8_t col = 0; col < COLS; ++col) {
      if (!(alive[row] >> col & 1) || pick-- > 0) continue;
      addEgg(chickenX(col), chickenY(row) + CHICKEN_HALF_HEIGHT);
      return;
    }
  }
}

void steerShip(float dt, bool pressed) {
  if (computerSteers) {
    // With the computer doing the steering, the button is free to be the missile.
    if (pressed) launchMissile();
    if (followMouse && bigScreen.pointer() >= 0) {
      // Head for the place under the mouse, slowing down on arrival.
      const float target = constrain(bigScreen.pointer() * (OLED_WIDTH / 255.0f), SHIP_MIN_X, SHIP_MAX_X);
      shipVx = constrain((target - shipX) * 12.0f, -MOUSE_SPEED, MOUSE_SPEED);
    } else {
      shipVx = bigScreen.steer() * STEER_SPEED;
    }
  } else {
    if (pressed) {
      shipDir = -shipDir;
      play(SFX_TURN);
    }
    if (!(buttonDown || bigScreen.buttonDown())) {
      heldFor = 0;
      holdUsed = false;
    } else if (!holdUsed && (heldFor += dt) >= HOLD_SECONDS) {
      holdUsed = true;
      launchMissile();
    }
    shipVx = shipDir * GLIDE_SPEED;
  }
  shipX += shipVx * dt;
  if (shipX < SHIP_MIN_X) {
    shipX = SHIP_MIN_X;
    shipDir = 1;
  } else if (shipX > SHIP_MAX_X) {
    shipX = SHIP_MAX_X;
    shipDir = -1;
  }
}

void moveBullets(float dt) {
  for (Shot &bullet : bullets) {
    if (!bullet.live) continue;
    bullet.y -= BULLET_SPEED * dt;
    if (bullet.y < -2) {
      bullet.live = false;
      continue;
    }
    if (phase != Phase::Fight) continue;
    if (bossWave) {
      if (bossHp > 0 && fabsf(bullet.x - bossX) <= BOSS_HALF_WIDTH && fabsf(bullet.y - bossY) <= BOSS_HALF_HEIGHT) {
        bullet.live = false;
        hurtBoss(1);
      }
      continue;
    }
    // Only the chicken whose cell the bullet is in can be hit.
    const int col = roundToInt((bullet.x - flockX - OLED_WIDTH / 2) / CELL_WIDTH + (COLS - 1) / 2.0f);
    const int row = roundToInt((bullet.y - flockY - FLOCK_TOP) / CELL_HEIGHT);
    if (col < 0 || col >= COLS || row < 0 || row >= ROWS || !(alive[row] >> col & 1)) continue;
    if (fabsf(bullet.x - chickenX(col)) > CHICKEN_HALF_WIDTH + 0.5f ||
        fabsf(bullet.y - chickenY(row)) > CHICKEN_HALF_HEIGHT + 1.5f) {
      continue;
    }
    bullet.live = false;
    killChicken(row, col);
  }
}

void updatePlay(float dt, bool pressed) {
  phaseTime += dt;
  safeFor = fmaxf(0, safeFor - dt);
  blastFor = fmaxf(0, blastFor - dt);
  bossFlash = fmaxf(0, bossFlash - dt);
  steerShip(dt, pressed);
  moveFlock(dt);

  if (phase == Phase::Intro) {
    if (phaseTime >= INTRO_SECONDS) {
      phase = Phase::Fight;
      phaseTime = 0;
    }
  } else if (phase == Phase::Fight) {
    if ((fireIn -= dt) <= 0) {
      fireIn = FIRE_EVERY;
      fire();
    }
    if ((eggIn -= dt) <= 0) {
      eggIn = eggEvery();
      layEgg();
    }
  }
  moveBullets(dt);

  const float fall = eggSpeed() * dt;
  for (Shot &egg : eggs) {
    if (!egg.live) continue;
    egg.y += fall;
    if (egg.y > OLED_HEIGHT + 2) {
      egg.live = false;
    } else if (safeFor <= 0 && fabsf(egg.x - shipX) < 5.5f && fabsf(egg.y - SHIP_Y) < 4.5f) {
      loseLife();
      if (state != State::Play) return;
    }
  }
  for (Drop &drop : drops) {
    if (drop.kind == DROP_NONE) continue;
    drop.y += DROP_SPEED * dt;
    if (drop.y > OLED_HEIGHT + 3) {
      drop.kind = DROP_NONE;
    } else if (fabsf(drop.x - shipX) < 8.0f && fabsf(drop.y - SHIP_Y) < 5.5f) {
      catchDrop(drop.kind);
      drop.kind = DROP_NONE;
    }
  }
  for (Pop &pop : pops) {
    if (pop.age >= 0 && (pop.age += dt) > 0.3f) pop.age = -1;
  }

  if (phase == Phase::Fight && (bossWave ? bossHp <= 0 : flockCount == 0)) {
    phase = Phase::Cleared;
    phaseTime = 0;
    score += 50;
    // Beating the boss earns a life.
    if (bossWave && lives < MAX_LIVES) ++lives;
  } else if (phase == Phase::Cleared && phaseTime >= CLEARED_SECONDS) {
    ++wave;
    startWave();
  }
}

// ---------------- Drawing ----------------

void printCentered(const char *text, int y, uint8_t size = 1) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
  display.setTextSize(1);
}

// Centred text on a cleared patch, for messages shown over the game.
void drawLabel(const char *text, int y) {
  const int width = static_cast<int>(strlen(text)) * 6;
  display.fillRect((OLED_WIDTH - width) / 2 - 3, y - 2, width + 5, 11, SSD1306_BLACK);
  printCentered(text, y);
}

// Draws a sprite with its middle on (centerX, centerY).
void drawSprite(const Sprite &sprite, float centerX, float centerY) {
  const int left = roundToInt(centerX) - sprite.width / 2;
  const int top = roundToInt(centerY) - sprite.height / 2;
  for (int y = 0; y < sprite.height; ++y) {
    for (int x = 0; x < sprite.width; ++x) {
      if (sprite.rows[y][x] == '#') display.drawPixel(left + x, top + y, SSD1306_WHITE);
    }
  }
}

void drawHud() {
  display.setCursor(0, 0);
  display.printf("%lu", static_cast<unsigned long>(score));
  // Food caught towards the next missile.
  for (uint8_t i = 0; i < FOOD_PER_MISSILE - 1; ++i) {
    if (i < food) display.fillRect(52 + i * 5, 2, 3, 3, SSD1306_WHITE);
    else display.drawPixel(53 + i * 5, 3, SSD1306_WHITE);
  }
  int x = OLED_WIDTH - 3;
  for (uint8_t i = 0; i < lives; ++i, x -= 6) drawSprite(HEART, x, 3);
  x -= 1;
  for (uint8_t i = 0; i < missiles; ++i, x -= 4) drawSprite(ROCKET, x, 3);
}

void drawPlay() {
  const Sprite &chicken = (frameCount / 6) & 1 ? CHICKEN_DOWN : CHICKEN_UP;
  for (uint8_t row = 0; row < ROWS; ++row) {
    for (uint8_t col = 0; col < COLS; ++col) {
      if (alive[row] >> col & 1) drawSprite(chicken, chickenX(col), chickenY(row));
    }
  }
  if (bossWave && bossHp > 0) {
    if (bossFlash <= 0 || (frameCount & 1)) drawSprite(BOSS, bossX, bossY);
    display.drawRect(44, 8, 40, 3, SSD1306_WHITE);
    display.drawFastHLine(45, 9, 38 * bossHp / bossMaxHp, SSD1306_WHITE);
  }
  for (const Shot &bullet : bullets) {
    if (bullet.live) display.drawFastVLine(roundToInt(bullet.x), roundToInt(bullet.y) - 1, 3, SSD1306_WHITE);
  }
  for (const Shot &egg : eggs) {
    if (egg.live) drawSprite(EGG, egg.x, egg.y);
  }
  for (const Drop &drop : drops) {
    if (drop.kind != DROP_NONE) drawSprite(drop.kind == DROP_FOOD ? FOOD : GIFT, drop.x, drop.y);
  }
  for (const Pop &pop : pops) {
    if (pop.age < 0) continue;
    const int reach = 1 + static_cast<int>(pop.age * 20);
    const int x = roundToInt(pop.x);
    const int y = roundToInt(pop.y);
    display.drawPixel(x - reach, y - reach, SSD1306_WHITE);
    display.drawPixel(x + reach, y - reach, SSD1306_WHITE);
    display.drawPixel(x - reach, y + reach, SSD1306_WHITE);
    display.drawPixel(x + reach, y + reach, SSD1306_WHITE);
  }
  if (safeFor <= 0 || (frameCount & 2)) drawSprite(SHIP, shipX, SHIP_Y);
  if (blastFor > 0) {
    display.drawCircle(roundToInt(shipX), roundToInt(SHIP_Y), roundToInt((BLAST_SECONDS - blastFor) * 260), SSD1306_WHITE);
  }
  drawHud();

  if (phase == Phase::Intro) {
    char text[16];
    if (bossWave) snprintf(text, sizeof(text), "MOTHER HEN!");
    else snprintf(text, sizeof(text), "WAVE %u", static_cast<unsigned>(wave));
    drawLabel(text, 40);
  }
}

void drawTitle() {
  printCentered("SPACE", 2, 2);
  printCentered("CHICKENS", 20, 2);
  const Sprite &chicken = (frameCount / 6) & 1 ? CHICKEN_DOWN : CHICKEN_UP;
  drawSprite(chicken, 14, 9);
  drawSprite(chicken, 113, 9);
  if (bestScore) {
    char text[20];
    snprintf(text, sizeof(text), "BEST %lu", static_cast<unsigned long>(bestScore));
    printCentered(text, 41);
  }
  if ((frameCount / 12) & 1) printCentered("PRESS TO START", 54);
}

void drawHelp() {
  printCentered("HOW TO PLAY", 0);
  display.drawFastHLine(31, 9, 66, SSD1306_WHITE);
  printCentered("TAP = TURN AROUND", 13);
  printCentered("HOLD = MISSILE", 23);
  printCentered("CATCH FOOD AND GIFTS", 33);
  printCentered("DODGE THE EGGS", 43);
  if ((frameCount / 12) & 1) printCentered("PRESS TO START", 55);
}

void drawOver(uint32_t inState) {
  char text[24];
  printCentered("GAME OVER", 3, 2);
  snprintf(text, sizeof(text), "SCORE %lu", static_cast<unsigned long>(score));
  printCentered(text, 26);
  if (newBest) {
    if ((frameCount / 8) & 1) printCentered("NEW BEST!", 37);
  } else {
    snprintf(text, sizeof(text), "BEST %lu", static_cast<unsigned long>(bestScore));
    printCentered(text, 37);
  }
  if (inState > 1200 && ((frameCount / 12) & 1)) printCentered("PRESS TO PLAY", 54);
}

// ---------------- Big screen ----------------

// Fixed facts about the game, sent once to the computer that draws it in colour.
void describeGame(BigScreenLink::Message &out) {
  out.printf(R"(,"steer":1,"pointer":1,"cols":%u,"rows":%u,"cellW":%.1f,"cellH":%.1f,"flockTop":%.1f,"shipY":%.1f)",
             static_cast<unsigned>(COLS), static_cast<unsigned>(ROWS), CELL_WIDTH, CELL_HEIGHT, FLOCK_TOP, SHIP_Y);
  out.printf(R"(,"shipMin":%.1f,"shipMax":%.1f,"bulletSpeed":%.1f,"dropSpeed":%.1f,"blast":%.2f)", SHIP_MIN_X,
             SHIP_MAX_X, BULLET_SPEED, DROP_SPEED, BLAST_SECONDS);
  out.printf(R"(,"foodPerMissile":%u,"maxMissiles":%u,"maxPower":%u)", static_cast<unsigned>(FOOD_PER_MISSILE),
             static_cast<unsigned>(MAX_MISSILES), static_cast<unsigned>(MAX_POWER));
}

// What is happening right now, sent on every frame while a computer is listening.
void reportState() {
  if (!bigScreen.linked()) return;
  BigScreenLink::Message &out = bigScreen.state();
  out.printf(R"(,"st":%u,"in":%lu,"ph":%u,"pt":%.2f,"wv":%u,"bs":%u,"sc":%lu,"best":%lu,"nb":%u)",
             static_cast<unsigned>(state), static_cast<unsigned long>(millis() - stateStartedAt),
             static_cast<unsigned>(phase), phaseTime, static_cast<unsigned>(wave), bossWave ? 1U : 0U,
             static_cast<unsigned long>(score), static_cast<unsigned long>(bestScore), newBest ? 1U : 0U);
  out.printf(R"(,"lv":%u,"ms":%u,"fd":%u,"pw":%u,"x":%.1f,"vx":%.1f,"inv":%.2f,"bl":%.2f,"kb":%u)",
             static_cast<unsigned>(lives), static_cast<unsigned>(missiles), static_cast<unsigned>(food),
             static_cast<unsigned>(power), shipX, shipVx, safeFor, blastFor, computerSteers ? 1U : 0U);
  out.printf(R"(,"fx":%.2f,"fy":%.2f,"fvx":%.2f,"boss":[%.1f,%.1f,%d,%d,%.1f,%u],"es":%.1f,"ch":[)", flockX, flockY,
             flockVx, bossX, bossY, static_cast<int>(bossHp), static_cast<int>(bossMaxHp), bossVx,
             bossFlash > 0 ? 1U : 0U, eggSpeed());
  for (uint8_t row = 0; row < ROWS; ++row) out.printf("%s%u", row ? "," : "", static_cast<unsigned>(alive[row]));
  const char *gap = "";
  out.printf(R"(],"b":[)");
  for (const Shot &bullet : bullets) {
    if (!bullet.live) continue;
    out.printf("%s[%.1f,%.1f]", gap, bullet.x, bullet.y);
    gap = ",";
  }
  gap = "";
  out.printf(R"(],"e":[)");
  for (const Shot &egg : eggs) {
    if (!egg.live) continue;
    out.printf("%s[%.1f,%.1f]", gap, egg.x, egg.y);
    gap = ",";
  }
  gap = "";
  out.printf(R"(],"dr":[)");
  for (const Drop &drop : drops) {
    if (drop.kind == DROP_NONE) continue;
    out.printf("%s[%.1f,%.1f,%u]", gap, drop.x, drop.y, static_cast<unsigned>(drop.kind));
    gap = ",";
  }
  out.printf("]");
  bigScreen.sendState();
}

// ---------------- Test hooks ----------------

// Built only with -DCHICKEN_DEBUG_HOOKS: single-letter serial commands that set up
// situations for testing. Games that use them are not saved as the best score.
#ifdef CHICKEN_DEBUG_HOOKS
bool autopilot = false;
bool invincible = false;

// Plays by itself: turns away from eggs, otherwise towards whatever is falling
// to be caught. Returns true when it wants the button pressed.
bool runAutopilot() {
  static uint32_t turnedAt = 0;
  if (computerSteers || millis() - turnedAt < 200) return false;
  float want = 0;
  uint8_t eggsNear = 0;
  for (const Shot &egg : eggs) {
    if (!egg.live) continue;
    if (egg.y > SHIP_Y - 30) ++eggsNear;
    if (want != 0 || egg.y < SHIP_Y - 24 || fabsf(egg.x - shipX) > 10) continue;
    want = egg.x < shipX ? 1 : -1;
    if (want > 0 && shipX > SHIP_MAX_X - 12) want = -1;
    if (want < 0 && shipX < SHIP_MIN_X + 12) want = 1;
  }
  if (want == 0) {
    for (const Drop &drop : drops) {
      if (drop.kind == DROP_NONE || fabsf(drop.x - shipX) < 3) continue;
      want = drop.x < shipX ? -1 : 1;
      break;
    }
  }
  if (eggsNear >= 4) launchMissile();
  if (want == 0 || want == shipDir) return false;
  turnedAt = millis();
  return true;
}

void handleDebugCommand(int command) {
  saveRecords = false;
  switch (command) {
    case 'A':
      autopilot = !autopilot;
      break;
    case 'I':
      invincible = !invincible;
      break;
    case 'S':
      startGame();
      break;
    case 'N':
      if (state != State::Play || phase != Phase::Fight) break;
      if (bossWave) {
        hurtBoss(bossHp);
      } else {
        for (uint8_t row = 0; row < ROWS; ++row) {
          for (uint8_t col = 0; col < COLS; ++col) {
            if (alive[row] >> col & 1) killChicken(row, col);
          }
        }
      }
      break;
    case 'B':
      if (state != State::Play) break;
      wave = (roundNumber() + 1) * WAVES_PER_ROUND;
      startWave();
      break;
    case 'M':
      missiles = MAX_MISSILES;
      break;
    case 'P':
      power = MAX_POWER;
      break;
    case 'F':
      catchDrop(DROP_FOOD);
      break;
    case 'L':
      if (state == State::Play) loseLife();
      break;
    case 'K':
      testFinger = true;
      break;
    case 'U':
      testFinger = false;
      break;
    case 'V':
      saveRecords = true;
      break;
    case 'R':
      prefs.remove("best");
      bestScore = 0;
      break;
  }
}
#endif

// ---------------- Main ----------------

void setup() {
  bigScreen.begin("space-chickens", 1, describeGame);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 10);
#else
  ledcSetup(0, 2000, 10);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
  Wire.begin(PIN_SDA, PIN_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false);

  prefs.begin("spacechick");
  bestScore = prefs.getUInt("best", 0);
  for (Pop &pop : pops) pop.age = -1;
  setState(State::Title);
  play(SFX_START);
  Serial.println("Space Chickens ready");
}

void loop() {
  static uint32_t lastFrameAt = 0;
  updateSound();
  readButton();
#ifdef CHICKEN_DEBUG_HOOKS
  bigScreen.poll(handleDebugCommand);
#else
  bigScreen.poll();
#endif

  const uint32_t now = millis();
  if (now - lastFrameAt < FRAME_MS) {
    delay(1);
    return;
  }
  const float dt = fminf((now - lastFrameAt) / 1000.0f, 0.1f);
  lastFrameAt = now;
  ++frameCount;
  const uint32_t inState = now - stateStartedAt;

  // Any key or mouse move on the computer hands it the steering, and the kit's
  // button takes it back. Outside a game the arrow keys are one more button.
  const bool screenPress = bigScreen.takePress();
  const int steered = bigScreen.takeSteer();
  const bool pointed = bigScreen.takePointed();
  bool pressed = kitPress || screenPress;
  if (screenPress || steered != 0 || pointed) computerSteers = true;
  if (kitPress || !bigScreen.linked()) computerSteers = false;
  if (steered != 0) {
    followMouse = false;
    if (state != State::Play) pressed = true;
  } else if (pointed) {
    followMouse = true;
  }
  kitPress = false;

  display.clearDisplay();
  switch (state) {
    case State::Title:
      drawTitle();
      if (pressed) setState(State::Help);
      break;

    case State::Help:
      drawHelp();
      if (pressed && inState > 300) startGame();
      break;

    case State::Play:
#ifdef CHICKEN_DEBUG_HOOKS
      if (autopilot && runAutopilot()) pressed = true;
      if (invincible) safeFor = fmaxf(safeFor, 0.5f);
#endif
      updatePlay(dt, pressed);
      drawPlay();
      break;

    case State::Over:
      drawOver(inState);
      if (pressed && inState > 1200) {
        startGame();
      } else if (inState > 30000) {
        setState(State::Title);
      }
      break;
  }
  // Sent before the kit's own screen is refreshed, which takes most of a frame.
  reportState();
  bigScreen.sendPixels(display.getBuffer(), OLED_WIDTH * OLED_HEIGHT / 8);
  display.display();
}
