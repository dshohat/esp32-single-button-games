#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <algorithm>
#include <esp_system.h>

#include "big_screen.h"

// TURBO KART: a one-button (or two-button) kart race seen from behind the kart.
// Button 1 changes lane; Button 2 triggers a saved power-up. Three laps against
// nine rivals; the best time is saved.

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

// The road is drawn in perspective. A point z ahead of the camera is drawn at
// z^-DEPTH_POWER of its full size, on row HORIZON + ROAD_ROWS times that scale.
// A power below 1 flattens true perspective a little, so things ahead grow sooner
// and leave more time to react. Distance along the track uses the same unit;
// across the track, 1.0 is half the road width.
static constexpr int HORIZON = 21;
static constexpr int ROAD_TOP = 23;
static constexpr int ROAD_ROWS = 42;
static constexpr int KART_ROW = 61;
static constexpr float ROAD_HALF_PX = 60.0f;
static constexpr float DEPTH_POWER = 0.75f;
static constexpr float FAR_Z = 14.0f;
static constexpr float VIEW_AHEAD = 12.5f;
static constexpr float ITEM_SCALE = 1.3f;
static constexpr float STRIPE_LENGTH = 0.35f;
static constexpr float DASH_LENGTH = 0.3f;

static constexpr float LAP_LENGTH = 66.0f;
static constexpr uint8_t LAPS = 3;
// The kart lines up this far before the start line, so the line is seen ahead.
static constexpr float START_GAP = 0.9f;
static constexpr float CRUISE = 2.2f;
static constexpr float TURBO_SPEED = CRUISE * 1.6f;
static constexpr float PAD_SPEED = CRUISE * 1.4f;
static constexpr float SPIN_SPEED = CRUISE * 0.25f;
static constexpr float TURBO_SECONDS = 2.4f;
static constexpr float PAD_SECONDS = 1.0f;

static constexpr uint8_t LANE_LEFT = 0;
static constexpr uint8_t LANE_RIGHT = 1;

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

// ---------------- Track ----------------

// Curvature along one lap; positive bends right. Values between points are blended.
struct Bend {
  float at;
  float curve;
};
static constexpr Bend BENDS[] = {
    {0, 0},       {8, 0},          {10, 0.06f}, {16, 0.06f},     {18, 0},        {24, 0},
    {26, -0.07f}, {32, -0.07f},    {34, 0},     {40, 0},         {41.5f, 0.05f}, {45, 0.05f},
    {47, -0.05f}, {50.5f, -0.05f}, {52, 0},     {LAP_LENGTH, 0},
};

enum class Item : uint8_t { Cone, Oil, Box, Pad };
struct TrackItem {
  float at;
  uint8_t lane;
  Item item;
  uint8_t fromLap;
};
// 32 track items (fills all 32 bits of usedItems[lap]). Extra cones and oil
// slicks appear on later laps, always leaving a clear path through every chicane.
static constexpr TrackItem TRACK[] = {
    {3.5f, LANE_RIGHT, Item::Box, 1},   {6.5f, LANE_RIGHT, Item::Cone, 1},  {9.0f, LANE_LEFT, Item::Oil, 1},
    {11.5f, LANE_RIGHT, Item::Cone, 1}, {12.3f, LANE_RIGHT, Item::Cone, 3}, {14.2f, LANE_LEFT, Item::Pad, 1},
    {16.8f, LANE_LEFT, Item::Cone, 1},  {17.6f, LANE_LEFT, Item::Cone, 2},  {19.8f, LANE_RIGHT, Item::Oil, 1},
    {22.4f, LANE_LEFT, Item::Box, 1},   {24.8f, LANE_RIGHT, Item::Cone, 1}, {27.2f, LANE_LEFT, Item::Cone, 1},
    {28.0f, LANE_LEFT, Item::Cone, 3},  {30.4f, LANE_RIGHT, Item::Oil, 1},  {32.8f, LANE_LEFT, Item::Pad, 1},
    {35.4f, LANE_RIGHT, Item::Cone, 1}, {36.2f, LANE_RIGHT, Item::Cone, 2}, {38.6f, LANE_LEFT, Item::Oil, 1},
    {41.0f, LANE_RIGHT, Item::Box, 1},  {43.6f, LANE_LEFT, Item::Cone, 1},  {44.4f, LANE_LEFT, Item::Cone, 3},
    {46.6f, LANE_RIGHT, Item::Cone, 1}, {47.4f, LANE_RIGHT, Item::Cone, 3}, {49.4f, LANE_LEFT, Item::Oil, 2},
    {51.6f, LANE_RIGHT, Item::Pad, 1},  {54.0f, LANE_LEFT, Item::Cone, 1},  {54.8f, LANE_LEFT, Item::Cone, 2},
    {57.0f, LANE_RIGHT, Item::Oil, 1},  {59.2f, LANE_LEFT, Item::Box, 1},   {61.4f, LANE_RIGHT, Item::Cone, 1},
    {62.2f, LANE_RIGHT, Item::Cone, 3}, {64.2f, LANE_LEFT, Item::Oil, 2},
};
static_assert(countOf(TRACK) <= 32, "usedItems bitmask holds at most 32 track items");

static constexpr uint8_t RIVAL_COUNT = 9;
static constexpr float RIVAL_CRUISE[RIVAL_COUNT] = {1.92f, 1.96f, 2.00f, 2.03f, 2.06f, 2.09f, 2.11f, 2.13f, 2.15f};
static constexpr float RIVAL_HEAD_START[RIVAL_COUNT] = {1.8f, 4.0f, 6.8f, 10.0f, 13.5f, 17.0f, 20.5f, 23.5f, 26.5f};

// ---------------- Sprites ----------------

struct Sprite {
  const char *const *rows;
  uint8_t width;
  uint8_t height;
};

static const char *const KART_ROWS[] = {
    "........#####........",
    ".......#######.......",
    ".......#######.......",
    ".......#.....#.......",
    ".......#######.......",
    "..#################..",
    "..#.....#####.....#..",
    "####.###########.####",
    "####.#.........#.####",
    "####.#..#####..#.####",
    "####.#.........#.####",
    "####.###########.####",
    "####...##...##...####",
    "####.............####",
    ".##...............##.",
};
static const char *const RIVAL_ROWS[] = {
    "..........#..........",
    ".........###.........",
    "........#####........",
    ".......#######.......",
    ".......#######.......",
    "........#####........",
    ".....###########.....",
    "####.###########.####",
    "#..#.##.......##.#..#",
    "#..#.##.......##.#..#",
    "#..#.###########.#..#",
    "#..#.###########.#..#",
    "#..#....#...#....#..#",
    "####.............####",
};
static const char *const CONE_ROWS[] = {
    ".....#.....",
    "....###....",
    "....###....",
    "...#####...",
    "...#...#...",
    "..#######..",
    "..#######..",
    ".##.....##.",
    ".#########.",
    "###########",
    "###########",
};
static const char *const OIL_ROWS[] = {
    "......#########......",
    "...###############...",
    ".####...........####.",
    "###...###....##...###",
    "###..........##...###",
    ".####....###....####.",
    "...###############...",
    "......#########......",
};
static const char *const BOX_ROWS[] = {
    "#############",
    "#...........#",
    "#...#####...#",
    "#..##...##..#",
    "#.......##..#",
    "#......##...#",
    "#.....##....#",
    "#.....##....#",
    "#...........#",
    "#.....##....#",
    "#.....##....#",
    "#...........#",
    "#############",
};
static const char *const PAD_ROWS[] = {
    "..........#..........",
    ".........###.........",
    "........#####........",
    ".......#######.......",
    "......####.####......",
    ".....####...####.....",
    "....####..#..####....",
    "...####..###..####...",
    "..####..#####..####..",
    ".####..#######..####.",
    "####..####.####..####",
};
static const Sprite KART = {KART_ROWS, 21, 15};
static const Sprite RIVAL = {RIVAL_ROWS, 21, 14};
static const Sprite CONE = {CONE_ROWS, 11, 11};
static const Sprite OIL = {OIL_ROWS, 21, 8};
static const Sprite BOX = {BOX_ROWS, 13, 13};
static const Sprite PAD = {PAD_ROWS, 21, 11};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;

// ---------------- Sound ----------------

struct Note {
  uint16_t frequency;
  uint16_t ms;
};

static const Note SFX_TITLE[] = {{659, 110}, {784, 110}, {988, 110}, {1319, 220},
                                 {0, 70},    {1175, 110}, {988, 110}, {1319, 330}};
static const Note SFX_COUNT[] = {{440, 120}};
static const Note SFX_GO[] = {{880, 320}};
static const Note SFX_LANE[] = {{988, 14}, {740, 18}};
static const Note SFX_TURBO[] = {{392, 40}, {523, 40}, {698, 40}, {932, 40}, {1245, 50}, {1661, 110}};
static const Note SFX_SHIELD[] = {{1047, 60}, {1568, 60}, {1047, 60}, {1568, 120}};
static const Note SFX_PAD[] = {{698, 40}, {988, 40}, {1397, 80}};
static const Note SFX_CRASH[] = {{233, 50}, {165, 60}, {117, 90}, {73, 170}};
static const Note SFX_OIL[] = {{494, 40}, {415, 40}, {494, 40}, {370, 70}};
static const Note SFX_BUMP[] = {{185, 40}, {139, 60}};
static const Note SFX_BLOCKED[] = {{1568, 40}, {1047, 80}};
static const Note SFX_SMASH[] = {{1245, 25}, {622, 45}};
static const Note SFX_GAIN[] = {{880, 50}, {1175, 90}};
static const Note SFX_LOSS[] = {{587, 50}, {440, 100}};
static const Note SFX_LAP[] = {{784, 80}, {988, 80}, {1175, 150}};
static const Note SFX_FINAL[] = {{784, 70}, {0, 30}, {784, 70}, {0, 30}, {1175, 220}};
static const Note SFX_FINISH[] = {{523, 100}, {659, 100}, {784, 100}, {1047, 200},
                                  {0, 60},    {880, 100}, {1047, 320}};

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

// ---------------- Buttons ----------------

bool buttonDown = false;
bool pressEvent = false;

// Free GPIO pins with internal pull-ups that Button 2 (wired to GND) may use.
static constexpr uint8_t BUTTON2_PINS[] = {2, 5, 12, 13, 14, 15, 16, 17, 18, 19, 25, 26, 27, 32, 33};
bool button2Active[countOf(BUTTON2_PINS)] = {};
bool button2Down[countOf(BUTTON2_PINS)] = {};
uint32_t button2EdgeAt[countOf(BUTTON2_PINS)] = {};
int8_t detectedButton2Pin = -1;
bool powerButtonDown = false;
bool powerPressEvent = false;

// Reports a press on its first edge, then ignores contact bounce for 25 ms.
void readButton() {
  static uint32_t edgeAt = 0;
  const bool down = digitalRead(PIN_BUTTON) == LOW;
  if (down == buttonDown || millis() - edgeAt < 25) return;
  buttonDown = down;
  edgeAt = millis();
  if (down) pressEvent = true;
}

void initPowerButton() {
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) pinMode(BUTTON2_PINS[i], INPUT_PULLUP);
  delay(10);
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) {
    bool steadyHigh = true;
    for (int sample = 0; sample < 5; ++sample) {
      if (digitalRead(BUTTON2_PINS[i]) != HIGH) steadyHigh = false;
      delay(1);
    }
    button2Active[i] = steadyHigh;
  }
}

void readPowerButton() {
  const uint32_t now = millis();
  bool anyDown = false;
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) {
    if (!button2Active[i]) continue;
    const bool down = digitalRead(BUTTON2_PINS[i]) == LOW;
    if (down != button2Down[i] && now - button2EdgeAt[i] >= 25) {
      button2Down[i] = down;
      button2EdgeAt[i] = now;
      if (down) {
        if (detectedButton2Pin != static_cast<int8_t>(BUTTON2_PINS[i])) {
          detectedButton2Pin = static_cast<int8_t>(BUTTON2_PINS[i]);
          Serial.printf("Button 2 detected on GPIO %d\n", static_cast<int>(detectedButton2Pin));
        }
        powerPressEvent = true;
      }
    }
    if (button2Down[i]) anyDown = true;
  }
  powerButtonDown = anyDown;
}

// Shows the game in colour on a computer and takes button presses from it.
BigScreenLink bigScreen;

// ---------------- Game state ----------------

enum class State : uint8_t { Title, Help, Countdown, Race, Finish, Result };
State state = State::Title;
uint32_t stateStartedAt = 0;
uint32_t frameCount = 0;

enum class Power : uint8_t { None, Turbo, Shield };

struct Rival {
  float dist;
  float cruise;
  float speed;
  float laneX;
  float stunnedFor;
  float steerCooldown;
  uint8_t lane;
};
Rival rivals[RIVAL_COUNT];

float dist = 0;
float speed = 0;
float laneX = -0.5f;
uint8_t lane = LANE_LEFT;
float turboFor = 0;
float padFor = 0;
float spinFor = 0;
float lockedFor = 0;
float safeFor = 0;
float bumpQuietFor = 0;
bool shield = false;
Power heldPower = Power::None;
uint8_t lapIndex = 0;
uint8_t place = RIVAL_COUNT + 1;
float raceSeconds = 0;
uint32_t finishMs = 0;
uint32_t bestMs = 0;
bool newBest = false;
bool saveRecords = true;
uint32_t usedItems[LAPS];
const char *banner = "";
float bannerFor = 0;
uint8_t countdownShown = 255;
float hillOffset = 0;

float rowZ[OLED_HEIGHT];
float rowScale[OLED_HEIGHT];
int16_t rowCenter[OLED_HEIGHT];
uint8_t hills[OLED_WIDTH];
float kartZ = 1.0f;

static const char *const ORDINAL[] = {"1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th", "9th", "10th"};

float curveAt(float at) {
  at = fmodf(at, LAP_LENGTH);
  if (at < 0) at += LAP_LENGTH;
  for (size_t i = 1; i < countOf(BENDS); ++i) {
    if (at > BENDS[i].at) continue;
    const float span = BENDS[i].at - BENDS[i - 1].at;
    const float blend = span > 0 ? (at - BENDS[i - 1].at) / span : 0;
    return BENDS[i - 1].curve + (BENDS[i].curve - BENDS[i - 1].curve) * blend;
  }
  return 0;
}

bool itemLive(uint8_t lapNumber, size_t index) {
  return lapNumber < LAPS && TRACK[index].fromLap <= lapNumber + 1 && !(usedItems[lapNumber] >> index & 1);
}

float itemAhead(uint8_t lapNumber, size_t index) {
  return lapNumber * LAP_LENGTH + TRACK[index].at - dist;
}

void showBanner(const char *text, float seconds) {
  banner = text;
  bannerFor = seconds;
}

void setState(State next) {
  state = next;
  stateStartedAt = millis();
}

uint8_t currentPlace() {
  uint8_t result = 1;
  for (const Rival &rival : rivals) {
    if (rival.dist > dist) ++result;
  }
  return result;
}

// ---------------- Gameplay ----------------

void resetRun() {
  dist = -START_GAP;
  speed = 0;
  lane = LANE_LEFT;
  laneX = -0.5f;
  turboFor = padFor = spinFor = lockedFor = safeFor = bumpQuietFor = bannerFor = 0;
  shield = false;
  heldPower = Power::None;
  lapIndex = 0;
  raceSeconds = 0;
  newBest = false;
  memset(usedItems, 0, sizeof(usedItems));
  for (uint8_t i = 0; i < RIVAL_COUNT; ++i) {
    Rival &rival = rivals[i];
    rival.dist = dist + RIVAL_HEAD_START[i];
    rival.cruise = RIVAL_CRUISE[i];
    rival.speed = 0;
    rival.lane = (i & 1) ? LANE_LEFT : LANE_RIGHT;
    rival.laneX = rival.lane == LANE_LEFT ? -0.5f : 0.5f;
    rival.stunnedFor = 0;
    rival.steerCooldown = 0.8f + 0.25f * (i % 4);
  }
  place = currentPlace();
}

void startRace() {
  resetRun();
  countdownShown = 255;
  setState(State::Countdown);
}

void advance(float dt) {
  dist += speed * dt;
  laneX = approach(laneX, lane == LANE_LEFT ? -0.5f : 0.5f, 5.5f * dt);
  hillOffset += curveAt(dist) * speed * dt * 110.0f;
  if (hillOffset >= OLED_WIDTH) hillOffset -= OLED_WIDTH;
  if (hillOffset < 0) hillOffset += OLED_WIDTH;
}

// Changing lane onto a rival shoves it back behind the kart.
void moveOver() {
  lane ^= 1;
  for (Rival &rival : rivals) {
    if (rival.lane != lane || fabsf(rival.dist - dist) >= 0.5f) continue;
    rival.dist = dist - 0.7f;
    rival.stunnedFor = 1.0f;
    if (turboFor <= 0) speed *= 0.85f;
    play(SFX_BUMP);
  }
}

void spinOut() {
  speed = SPIN_SPEED;
  spinFor = 0.9f;
  lockedFor = 0.6f;
  safeFor = 2.2f;
  turboFor = padFor = 0;
  play(SFX_CRASH);
}

void slideOnOil() {
  moveOver();
  lockedFor = 0.5f;
  safeFor = 0.9f;
  speed *= 0.75f;
  play(SFX_OIL);
}

void activateHeldPower() {
  if (heldPower == Power::Turbo) {
    heldPower = Power::None;
    turboFor = TURBO_SECONDS;
    spinFor = 0;
    lockedFor = 0;
    showBanner("TURBO!", 1.0f);
    play(SFX_TURBO);
  } else if (heldPower == Power::Shield) {
    heldPower = Power::None;
    shield = true;
    showBanner("SHIELD!", 1.0f);
    play(SFX_SHIELD);
  }
}

void touchItem(const TrackItem &item, uint32_t &used, uint32_t bit) {
  switch (item.item) {
    case Item::Box:
      used |= bit;
      if (heldPower != Power::None) {
        // Already holding a power: keep it and award a quick boost so the box is never wasted.
        padFor = fmaxf(padFor, 0.7f);
        showBanner("BOOST!", 0.7f);
        play(SFX_PAD);
      } else if (shield || esp_random() % 100 < 65) {
        heldPower = Power::Turbo;
        showBanner("GOT TURBO!", 1.0f);
        play(SFX_GAIN);
      } else {
        heldPower = Power::Shield;
        showBanner("GOT SHIELD!", 1.0f);
        play(SFX_GAIN);
      }
      break;
    case Item::Pad:
      used |= bit;
      padFor = PAD_SECONDS;
      play(SFX_PAD);
      break;
    case Item::Cone:
      if (turboFor > 0) {
        used |= bit;
        play(SFX_SMASH);
      } else if (safeFor > 0) {
        break;
      } else if (shield) {
        used |= bit;
        shield = false;
        safeFor = 1.0f;
        play(SFX_BLOCKED);
      } else {
        used |= bit;
        spinOut();
      }
      break;
    case Item::Oil:
      if (turboFor > 0 || safeFor > 0) break;
      if (shield) {
        shield = false;
        safeFor = 1.0f;
        play(SFX_BLOCKED);
      } else {
        slideOnOil();
      }
      break;
  }
}

void checkItems() {
  const uint8_t kartLane = laneX < 0 ? LANE_LEFT : LANE_RIGHT;
  for (uint8_t lapNumber = lapIndex; lapNumber <= lapIndex + 1; ++lapNumber) {
    for (size_t i = 0; i < countOf(TRACK); ++i) {
      if (!itemLive(lapNumber, i) || TRACK[i].lane != kartLane) continue;
      const bool pickup = TRACK[i].item == Item::Box || TRACK[i].item == Item::Pad;
      const float ahead = itemAhead(lapNumber, i);
      // Pickups are easier to touch than hazards.
      if (ahead < (pickup ? -0.2f : -0.12f) || ahead > (pickup ? 0.4f : 0.3f)) continue;
      touchItem(TRACK[i], usedItems[lapNumber], uint32_t{1} << i);
    }
  }
}

bool rivalHazardAhead(const Rival &r, uint8_t checkLane) {
  if (r.dist < 0) return false;
  const uint8_t rLap = static_cast<uint8_t>(r.dist / LAP_LENGTH);
  for (uint8_t lapNumber = rLap; lapNumber <= rLap + 1 && lapNumber < LAPS; ++lapNumber) {
    for (size_t i = 0; i < countOf(TRACK); ++i) {
      if (!itemLive(lapNumber, i) || TRACK[i].lane != checkLane) continue;
      if (TRACK[i].item != Item::Cone && TRACK[i].item != Item::Oil) continue;
      const float ahead = lapNumber * LAP_LENGTH + TRACK[i].at - r.dist;
      if (ahead > 0.2f && ahead < 2.2f) return true;
    }
  }
  return false;
}

void updateRivals(float dt) {
  for (uint8_t i = 0; i < RIVAL_COUNT; ++i) {
    Rival &rival = rivals[i];
    rival.stunnedFor = fmaxf(0, rival.stunnedFor - dt);
    rival.steerCooldown = fmaxf(0, rival.steerCooldown - dt);
    const uint8_t rLap = rival.dist < 0 ? 0 : std::min<uint8_t>(static_cast<uint8_t>(rival.dist / LAP_LENGTH), LAPS - 1);
    const float pace = rival.cruise * (1.0f + 0.02f * rLap);
    const float target = rival.stunnedFor > 0 ? pace * 0.45f : pace;
    rival.speed = approach(rival.speed, target, (rival.speed < target ? 2.0f : 3.0f) * dt);
    rival.dist += rival.speed * dt;

    const float ahead = rival.dist - dist;
    const uint8_t other = rival.lane ^ 1;
    // A rival catching the kart from behind pulls out to pass instead of ramming it.
    if (ahead < -0.4f && ahead > -2.5f && rival.lane == lane && rival.speed > speed) {
      rival.lane = other;
      rival.steerCooldown = 1.0f;
    } else if (rival.steerCooldown <= 0 && rival.stunnedFor <= 0) {
      if (rivalHazardAhead(rival, rival.lane) && !rivalHazardAhead(rival, other)) {
        // Rivals actively dodge cones and oil slicks.
        rival.lane = other;
        rival.steerCooldown = 1.1f;
      } else if (i >= 4 && ahead > 1.5f && ahead < 3.8f && speed > rival.speed && rival.lane != lane &&
                 !rivalHazardAhead(rival, lane)) {
        // Faster lead-pack rivals defend their line when you try to overtake.
        if (esp_random() % 100 < 55) rival.lane = lane;
        rival.steerCooldown = 2.5f;
      } else {
        // Pull around a slower rival directly ahead.
        for (uint8_t j = 0; j < RIVAL_COUNT; ++j) {
          if (j == i || rivals[j].lane != rival.lane) continue;
          const float gap = rivals[j].dist - rival.dist;
          if (gap > 0.1f && gap < 1.3f && rival.speed > rivals[j].speed && !rivalHazardAhead(rival, other)) {
            rival.lane = other;
            rival.steerCooldown = 1.2f;
            break;
          }
        }
      }
    }
    rival.laneX = approach(rival.laneX, rival.lane == LANE_LEFT ? -0.5f : 0.5f, 3.6f * dt);
  }
}

// A rival directly ahead blocks the kart unless a turbo knocks it aside.
void touchRivals() {
  const bool kartOnLeft = laneX < 0;
  for (Rival &rival : rivals) {
    const float ahead = rival.dist - dist;
    if ((rival.laneX < 0) != kartOnLeft || ahead < -0.15f || ahead > 0.75f) continue;
    if (turboFor > 0) {
      if (rival.lane != lane) continue;
      rival.lane ^= 1;
      rival.stunnedFor = 1.5f;
      play(SFX_BUMP);
    } else if (speed > rival.speed) {
      speed = rival.speed;
      if (bumpQuietFor <= 0) {
        bumpQuietFor = 1.0f;
        play(SFX_BUMP);
      }
    }
  }
}

void finishRace() {
  finishMs = static_cast<uint32_t>(raceSeconds * 1000.0f);
  newBest = bestMs == 0 || finishMs < bestMs;
  if (newBest && saveRecords) {
    bestMs = finishMs;
    prefs.putUInt("best", bestMs);
  }
  turboFor = padFor = spinFor = safeFor = 0;
  play(SFX_FINISH);
  Serial.printf("Finished %s in %lu ms\n", ORDINAL[place - 1], static_cast<unsigned long>(finishMs));
  setState(State::Finish);
}

void updateRace(float dt) {
  raceSeconds += dt;
  turboFor = fmaxf(0, turboFor - dt);
  padFor = fmaxf(0, padFor - dt);
  spinFor = fmaxf(0, spinFor - dt);
  lockedFor = fmaxf(0, lockedFor - dt);
  safeFor = fmaxf(0, safeFor - dt);
  bumpQuietFor = fmaxf(0, bumpQuietFor - dt);
  bannerFor = fmaxf(0, bannerFor - dt);

  if (powerPressEvent) {
    powerPressEvent = false;
    activateHeldPower();
  }
  if (pressEvent && lockedFor <= 0) {
    play(SFX_LANE);
    moveOver();
  }

  float target = CRUISE;
  if (spinFor > 0) target = SPIN_SPEED;
  else if (turboFor > 0) target = TURBO_SPEED;
  else if (padFor > 0) target = PAD_SPEED;
  const float gain = speed > target ? 3.0f : turboFor > 0 ? 5.0f : 1.8f;
  speed = approach(speed, target, gain * dt);
  advance(dt);

  updateRivals(dt);
  touchRivals();
  const uint8_t newPlace = currentPlace();
  if (newPlace < place) play(SFX_GAIN);
  else if (newPlace > place) play(SFX_LOSS);
  place = newPlace;

  checkItems();

  const uint8_t lapsDone = dist < 0 ? 0 : static_cast<uint8_t>(dist / LAP_LENGTH);
  if (lapsDone <= lapIndex) return;
  lapIndex = lapsDone;
  if (lapIndex >= LAPS) {
    finishRace();
  } else if (lapIndex == LAPS - 1) {
    showBanner("FINAL LAP!", 1.6f);
    play(SFX_FINAL);
  } else {
    showBanner("LAP 2", 1.4f);
    play(SFX_LAP);
  }
}

// ---------------- Drawing ----------------

void printCentered(const char *text, int y) {
  display.setCursor((OLED_WIDTH - static_cast<int>(strlen(text)) * 6) / 2, y);
  display.print(text);
}

// Centred text on a cleared patch, for messages shown over the road.
void drawLabel(const char *text, int y, uint8_t size = 1) {
  const int width = static_cast<int>(strlen(text)) * 6 * size;
  const int left = (OLED_WIDTH - width) / 2;
  display.fillRect(left - 3, y - 2, width + 5, 8 * size + 3, SSD1306_BLACK);
  display.setTextSize(size);
  display.setCursor(left, y);
  display.print(text);
  display.setTextSize(1);
}

void formatTime(char *out, size_t size, uint32_t ms, bool tenths) {
  const unsigned seconds = ms / 1000;
  if (tenths) {
    snprintf(out, size, "%u:%02u.%u", seconds / 60, seconds % 60, static_cast<unsigned>(ms % 1000 / 100));
  } else {
    snprintf(out, size, "%u:%02u", seconds / 60, seconds % 60);
  }
}

// Draws a sprite standing on baseY, shrunk to `scale`. Shapes too small to keep
// their detail are drawn as a block so that distant things stay visible.
void drawSprite(const Sprite &sprite, int centerX, int baseY, float scale, bool solid = false) {
  const int width = std::max(1, roundToInt(sprite.width * scale));
  const int height = std::max(1, roundToInt(sprite.height * scale));
  const int left = centerX - width / 2;
  const int top = baseY - height + 1;
  if (solid || width < 4 || height < 3) {
    display.fillRect(left, top, width, height, SSD1306_WHITE);
    return;
  }
  for (int y = 0; y < height; ++y) {
    const char *row = sprite.rows[(y * 2 + 1) * sprite.height / (height * 2)];
    for (int x = 0; x < width; ++x) {
      if (row[(x * 2 + 1) * sprite.width / (width * 2)] == '#') {
        display.drawPixel(left + x, top + y, SSD1306_WHITE);
      }
    }
  }
}

void drawHills() {
  const int shift = static_cast<int>(hillOffset);
  for (int x = 0; x < OLED_WIDTH; ++x) {
    display.drawPixel(x, HORIZON + 1 - hills[(x + shift) & (OLED_WIDTH - 1)], SSD1306_WHITE);
  }
}

void drawRoad() {
  display.drawFastHLine(0, HORIZON + 1, OLED_WIDTH, SSD1306_WHITE);
  float heading = 0;
  float lateral = 0;
  float previousZ = 1.0f;
  int center = OLED_WIDTH / 2;
  for (int y = OLED_HEIGHT - 1; y >= ROAD_TOP; --y) {
    // Past FAR_Z the road runs straight on to the horizon without stripes.
    const bool far = rowZ[y] > FAR_Z;
    const float z = far ? FAR_Z : rowZ[y];
    const float scale = rowScale[y];
    const float step = z - previousZ;
    if (!far) {
      heading += curveAt(dist + (z + previousZ) * 0.5f - kartZ) * step;
      lateral += heading * step;
      previousZ = z;
      center = OLED_WIDTH / 2 + roundToInt(lateral * ROAD_HALF_PX * scale);
    }

    const int half = roundToInt(ROAD_HALF_PX * scale);
    const int left = center - half;
    const int right = center + half;
    rowCenter[y] = center;

    const float along = dist + z - kartZ;
    // Rows that are close together in depth cannot show stripes without shimmering.
    const bool striped = !far && step < 0.12f;
    const bool band = striped && (static_cast<int32_t>(floorf(along / STRIPE_LENGTH)) & 1);
    const int edge = band ? std::max(1, roundToInt(5 * scale)) : 1;
    display.drawFastHLine(left - edge + 1, y, edge, SSD1306_WHITE);
    display.drawFastHLine(right, y, edge, SSD1306_WHITE);

    float dash = fmodf(along, DASH_LENGTH * 2);
    if (dash < 0) dash += DASH_LENGTH * 2;
    if (striped ? dash < DASH_LENGTH : (y & 1)) {
      const int width = scale > 0.6f ? 3 : scale > 0.3f ? 2 : 1;
      display.drawFastHLine(center - width / 2, y, width, SSD1306_WHITE);
    }

    if (band) {
      for (int x = (y & 1) * 2; x < left - edge - 1; x += 4) display.drawPixel(x, y, SSD1306_WHITE);
      for (int x = right + edge + 2 + (y & 1) * 2; x < OLED_WIDTH; x += 4) display.drawPixel(x, y, SSD1306_WHITE);
    }

    // Chequered line at the start of every lap, deepened where rows are far apart
    // so that it is not skipped.
    float lapPosition = fmodf(along, LAP_LENGTH);
    if (lapPosition < 0) lapPosition += LAP_LENGTH;
    const float lineDepth = fmaxf(0.8f, step);
    if (!far && lapPosition < lineDepth && along > -1.0f && along < LAPS * LAP_LENGTH + 1.0f && right > left) {
      const int phase = lapPosition < lineDepth / 2 ? 0 : 1;
      for (int x = left + 1; x < right; ++x) {
        if ((((x - left) * 12 / (right - left)) & 1) == phase) display.drawPixel(x, y, SSD1306_WHITE);
      }
    }
  }
}

static constexpr uint8_t SEEN_RIVAL = 4;
struct Seen {
  float ahead;
  float lateral;
  uint8_t kind;
  bool stunned;
};

void drawSeen(const Seen &seen) {
  const float z = seen.ahead + kartZ;
  if (z < 1.0f) return;
  const float scale = powf(z, -DEPTH_POWER);
  const int y = std::min(OLED_HEIGHT - 1, HORIZON + roundToInt(ROAD_ROWS * scale));
  if (y < ROAD_TOP) return;
  const int x = rowCenter[y] + roundToInt(seen.lateral * ROAD_HALF_PX * scale);

  if (seen.kind == SEEN_RIVAL) {
    if (!seen.stunned || (frameCount & 2)) drawSprite(RIVAL, x, y, scale);
    return;
  }
  // Pickups blink or shift so that they can be told from hazards at a distance.
  switch (static_cast<Item>(seen.kind)) {
    case Item::Cone:
      drawSprite(CONE, x, y, scale * ITEM_SCALE);
      break;
    case Item::Oil:
      drawSprite(OIL, x, y + roundToInt(4 * scale), scale);
      break;
    case Item::Box:
      drawSprite(BOX, x, y - roundToInt(5 * scale), scale * ITEM_SCALE, (frameCount >> 2) & 1);
      break;
    case Item::Pad:
      if ((frameCount / 3) & 1) drawSprite(PAD, x, y + roundToInt(7 * scale), scale * ITEM_SCALE);
      break;
  }
}

void drawTraffic() {
  Seen seen[28];
  uint8_t count = 0;
  auto add = [&](float ahead, float lateral, uint8_t kind, bool stunned) {
    if (ahead < -0.05f || ahead > VIEW_AHEAD || count >= countOf(seen)) return;
    uint8_t slot = count++;
    while (slot > 0 && seen[slot - 1].ahead < ahead) {
      seen[slot] = seen[slot - 1];
      --slot;
    }
    seen[slot] = {ahead, lateral, kind, stunned};
  };

  for (uint8_t lapNumber = lapIndex; lapNumber <= lapIndex + 1; ++lapNumber) {
    for (size_t i = 0; i < countOf(TRACK); ++i) {
      if (!itemLive(lapNumber, i)) continue;
      add(itemAhead(lapNumber, i), TRACK[i].lane == LANE_LEFT ? -0.5f : 0.5f,
          static_cast<uint8_t>(TRACK[i].item), false);
    }
  }
  for (const Rival &rival : rivals) add(rival.dist - dist, rival.laneX, SEEN_RIVAL, rival.stunnedFor > 0);

  // Farthest first, so nearer things are drawn over them.
  for (uint8_t i = 0; i < count; ++i) drawSeen(seen[i]);
}

void drawKart() {
  int x = rowCenter[KART_ROW] + roundToInt(laneX * ROAD_HALF_PX * rowScale[KART_ROW]);
  if (spinFor > 0) x += (frameCount & 2) ? 2 : -2;

  const bool blinkedOff = spinFor <= 0 && safeFor > 0 && (frameCount & 2);
  if (!blinkedOff) drawSprite(KART, x, KART_ROW, 1.0f);

  if (spinFor > 0) {
    const int starX = x + ((frameCount & 4) ? 9 : -9);
    display.drawLine(starX - 2, 42, starX + 2, 46, SSD1306_WHITE);
    display.drawLine(starX - 2, 46, starX + 2, 42, SSD1306_WHITE);
  }
  if (turboFor > 0 || padFor > 0) {
    const int reach = (turboFor > 0 ? 3 : 2) + static_cast<int>(esp_random() % 2);
    display.fillRect(x - 3, KART_ROW - 1, 2, reach, SSD1306_WHITE);
    display.fillRect(x + 2, KART_ROW - 1, 2, reach, SSD1306_WHITE);
  }
  if (shield) display.drawCircle(x, KART_ROW - 7, 13, SSD1306_WHITE);
}

void drawHud() {
  display.setCursor(0, 0);
  display.printf("LAP %u/%u", static_cast<unsigned>(std::min<uint8_t>(lapIndex + 1, LAPS)),
                 static_cast<unsigned>(LAPS));
  if (turboFor > 0) {
    if (frameCount & 2) printCentered("TURBO", 0);
  } else {
    char text[8];
    formatTime(text, sizeof(text), static_cast<uint32_t>(raceSeconds * 1000.0f), false);
    printCentered(text, 0);
  }
  const char *pos = ORDINAL[place - 1];
  display.setCursor(OLED_WIDTH - static_cast<int>(strlen(pos)) * 6, 0);
  display.print(pos);

  // Saved power slot under the lap counter: press Button 2 to use.
  if (heldPower != Power::None) {
    const char *tag = heldPower == Power::Turbo ? "B2:TURBO" : "B2:SHLD";
    const int w = static_cast<int>(strlen(tag)) * 6 + 4;
    display.fillRect(0, 9, w, 10, SSD1306_BLACK);
    if ((frameCount / 6) & 1) display.drawRect(0, 9, w, 10, SSD1306_WHITE);
    display.setCursor(2, 10);
    display.print(tag);
  }
}

void drawScene(bool traffic) {
  drawHills();
  drawRoad();
  if (traffic) drawTraffic();
  drawKart();
}

void drawTitle() {
  drawScene(false);
  display.fillRect(0, 0, OLED_WIDTH, 18, SSD1306_BLACK);
  display.setTextSize(2);
  display.setCursor(4, 1);
  display.print("TURBO KART");
  display.setTextSize(1);
  if (bestMs) {
    char time[12];
    char text[20];
    formatTime(time, sizeof(time), bestMs, true);
    snprintf(text, sizeof(text), "BEST %s", time);
    drawLabel(text, 25);
  }
  if ((frameCount / 12) & 1) drawLabel("PRESS TO START", 36);
}

void drawHelp() {
  printCentered("HOW TO PLAY", 0);
  display.drawFastHLine(31, 9, 66, SSD1306_WHITE);
  printCentered("BTN 1 = CHANGE LANE", 13);
  printCentered("BTN 2 = USE POWER", 23);
  printCentered("DODGE CONES AND OIL", 33);
  printCentered("PASS 9 RIVALS, 3 LAPS", 43);
  if ((frameCount / 12) & 1) printCentered("PRESS TO START", 55);
}

void drawResult(uint32_t inState) {
  char time[12];
  char text[24];
  printCentered("RACE FINISHED", 0);
  const char *pos = ORDINAL[place - 1];
  display.setTextSize(3);
  display.setCursor((OLED_WIDTH - static_cast<int>(strlen(pos)) * 18) / 2, 10);
  display.print(pos);
  display.setTextSize(1);

  formatTime(time, sizeof(time), finishMs, true);
  snprintf(text, sizeof(text), "TIME %s", time);
  printCentered(text, 37);
  if (newBest) {
    if ((frameCount / 8) & 1) printCentered("NEW RECORD!", 47);
  } else {
    formatTime(time, sizeof(time), bestMs, true);
    snprintf(text, sizeof(text), "BEST %s", time);
    printCentered(text, 47);
  }
  if (inState > 1500 && ((frameCount / 12) & 1)) printCentered("PRESS TO RACE", 56);
}

// ---------------- Big screen ----------------

// Fixed facts about the game, sent once to the computer that draws it in colour.
void describeGame(BigScreenLink::Message &out) {
  out.printf(R"(,"steer":1,"keys":"we","length":%.1f,"laps":%u,"turbo":%.2f)", LAP_LENGTH, static_cast<unsigned>(LAPS),
             TURBO_SECONDS);
  out.printf(R"(,"view":{"horizon":%d,"rows":%d,"kartRow":%d,"half":%.1f,"power":%.3f,"far":%.1f,"ahead":%.1f)",
             HORIZON, ROAD_ROWS, KART_ROW, ROAD_HALF_PX, DEPTH_POWER, FAR_Z, VIEW_AHEAD);
  out.printf(R"(,"itemScale":%.2f,"stripe":%.2f,"dash":%.2f},"bends":[)", ITEM_SCALE, STRIPE_LENGTH, DASH_LENGTH);
  for (size_t i = 0; i < countOf(BENDS); ++i) {
    out.printf("%s[%.2f,%.3f]", i ? "," : "", BENDS[i].at, BENDS[i].curve);
  }
  out.printf(R"(],"track":[)");
  for (size_t i = 0; i < countOf(TRACK); ++i) {
    out.printf("%s[%.2f,%u,%u,%u]", i ? "," : "", TRACK[i].at, static_cast<unsigned>(TRACK[i].lane),
               static_cast<unsigned>(TRACK[i].item), static_cast<unsigned>(TRACK[i].fromLap));
  }
  out.printf("]");
}

// What is happening right now, sent on every frame while a computer is listening.
void reportState() {
  if (!bigScreen.linked()) return;
  BigScreenLink::Message &out = bigScreen.state();
  out.printf(R"(,"st":%u,"in":%lu,"d":%.3f,"v":%.3f,"x":%.3f,"ln":%u)", static_cast<unsigned>(state),
             static_cast<unsigned long>(millis() - stateStartedAt), dist, speed, laneX, static_cast<unsigned>(lane));
  const bool b2Held = powerButtonDown || bigScreen.keyHeld('w') || bigScreen.keyHeld('e');
  out.printf(R"(,"tb":%.2f,"pd":%.2f,"sp":%.2f,"sf":%.2f,"sh":%u,"pw":%u,"b2":%d,"b2d":%u,"hl":%.1f)", turboFor, padFor,
             spinFor, safeFor, shield ? 1U : 0U, static_cast<unsigned>(heldPower),
             static_cast<int>(detectedButton2Pin), b2Held ? 1U : 0U, hillOffset);
  out.printf(R"(,"lap":%u,"pl":%u,"rt":%.2f,"fin":%lu,"best":%lu,"nb":%u,"bn":"%s","bf":%.2f,"u":[)",
             static_cast<unsigned>(lapIndex), static_cast<unsigned>(place), raceSeconds,
             static_cast<unsigned long>(finishMs), static_cast<unsigned long>(bestMs), newBest ? 1U : 0U, banner,
             bannerFor);
  for (uint8_t i = 0; i < LAPS; ++i) {
    out.printf("%s%lu", i ? "," : "", static_cast<unsigned long>(usedItems[i]));
  }
  out.printf(R"(],"r":[)");
  for (uint8_t i = 0; i < RIVAL_COUNT; ++i) {
    const Rival &rival = rivals[i];
    out.printf("%s[%.3f,%.3f,%.3f,%u,%.2f]", i ? "," : "", rival.dist, rival.speed, rival.laneX,
               static_cast<unsigned>(rival.lane), rival.stunnedFor);
  }
  out.printf("]");
  bigScreen.sendState();
}

// ---------------- Test hooks ----------------

// Built only with -DKART_DEBUG_HOOKS: single-letter serial commands that set up
// situations for testing. Runs that use them are not saved.
#ifdef KART_DEBUG_HOOKS
bool autopilot = false;

bool itemIn(uint8_t inLane, float from, float to, bool pickups) {
  for (uint8_t lapNumber = lapIndex; lapNumber <= lapIndex + 1; ++lapNumber) {
    for (size_t i = 0; i < countOf(TRACK); ++i) {
      if (!itemLive(lapNumber, i) || TRACK[i].lane != inLane) continue;
      const bool pickup = TRACK[i].item == Item::Box || TRACK[i].item == Item::Pad;
      const float ahead = itemAhead(lapNumber, i);
      if (pickup == pickups && ahead >= from && ahead <= to) return true;
    }
  }
  return false;
}

void runAutopilot() {
  static uint32_t switchedAt = 0;
  if (lockedFor > 0 || millis() - switchedAt < 250) return;
  const uint8_t other = lane ^ 1;
  bool blocked = false;
  for (const Rival &rival : rivals) {
    const float ahead = rival.dist - dist;
    if (rival.lane == lane && ahead > 0.2f && ahead < 1.3f && speed > rival.speed * 0.95f) blocked = true;
  }
  const bool danger = turboFor <= 0.4f && itemIn(lane, -0.1f, 1.5f, false);
  bool change = false;
  if (danger || blocked) {
    change = !itemIn(other, -0.35f, 1.3f, false);
  } else if (itemIn(other, 0.4f, 2.2f, true) && !itemIn(other, -0.35f, 2.4f, false) &&
             !itemIn(lane, -0.2f, 2.2f, true)) {
    change = true;
  }
  if (change) {
    pressEvent = true;
    switchedAt = millis();
  }
}

void handleDebugCommand(int command) {
  saveRecords = false;
  switch (command) {
    case 'A':
      autopilot = !autopilot;
      break;
    case 'W':
      if (state == State::Race) {
        dist = LAPS * LAP_LENGTH - 5.0f;
        lapIndex = LAPS - 1;
      }
      break;
    case 'T':
      turboFor = TURBO_SECONDS;
      break;
    case 'H':
      shield = true;
      break;
    case 'C':
      spinOut();
      break;
    case 'O':
      slideOnOil();
      break;
    case 'V':
      saveRecords = true;
      break;
    case 'R':
      prefs.remove("best");
      bestMs = 0;
      break;
  }
}
#endif

// ---------------- Main ----------------

void setup() {
  bigScreen.begin("turbo-kart", 3, describeGame);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  initPowerButton();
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

  for (int y = ROAD_TOP; y < OLED_HEIGHT; ++y) {
    rowScale[y] = static_cast<float>(y - HORIZON) / ROAD_ROWS;
    rowZ[y] = powf(rowScale[y], -1.0f / DEPTH_POWER);
  }
  kartZ = rowZ[KART_ROW];
  for (int x = 0; x < OLED_WIDTH; ++x) {
    const float angle = x * (2.0f * PI / OLED_WIDTH);
    const float height = 4.0f + 2.5f * sinf(2 * angle) + 1.5f * sinf(5 * angle + 1.3f) + sinf(9 * angle + 0.4f);
    hills[x] = static_cast<uint8_t>(constrain(roundToInt(height), 0, 8));
  }

  prefs.begin("turbokart");
  bestMs = prefs.getUInt("best", 0);
  resetRun();
  setState(State::Title);
  play(SFX_TITLE);
  Serial.println("Turbo Kart ready");
}

void loop() {
  static uint32_t lastFrameAt = 0;
  updateSound();
  readButton();
  readPowerButton();
#ifdef KART_DEBUG_HOOKS
  bigScreen.poll(handleDebugCommand);
#else
  bigScreen.poll();
#endif
  if (bigScreen.takePress()) pressEvent = true;
  while (const char key = bigScreen.takeKey()) {
    if (key == 'w' || key == 'e') powerPressEvent = true;
  }
  // On the computer the left and right keys pick a lane during a race, and act
  // as button 1 outside a race.
  const int steered = bigScreen.takeSteer();
  if (steered != 0 && (state != State::Race || (steered > 0) == (lane == LANE_LEFT))) pressEvent = true;

  const uint32_t now = millis();
  if (now - lastFrameAt < FRAME_MS) {
    delay(1);
    return;
  }
  const float dt = fminf((now - lastFrameAt) / 1000.0f, 0.1f);
  lastFrameAt = now;
  ++frameCount;
  const uint32_t inState = now - stateStartedAt;

  display.clearDisplay();
  switch (state) {
    case State::Title:
      speed = 1.6f;
      advance(dt);
      if (dist > LAP_LENGTH) dist -= LAP_LENGTH;
      drawTitle();
      if (pressEvent) setState(State::Help);
      break;

    case State::Help:
      drawHelp();
      if (pressEvent && inState > 300) startRace();
      break;

    case State::Countdown: {
      const uint8_t second = static_cast<uint8_t>(inState / 1000);
      drawScene(true);
      drawHud();
      if (second >= 3) {
        setState(State::Race);
        showBanner("GO!", 0.9f);
        play(SFX_GO);
      } else {
        if (second != countdownShown) {
          countdownShown = second;
          play(SFX_COUNT);
        }
        const char digit[2] = {static_cast<char>('3' - second), 0};
        drawLabel(digit, 27, 2);
      }
      break;
    }

    case State::Race:
#ifdef KART_DEBUG_HOOKS
      if (autopilot) runAutopilot();
#endif
      updateRace(dt);
      drawScene(true);
      drawHud();
      if (state == State::Finish) drawLabel("FINISH!", 27, 2);
      else if (bannerFor > 0) drawLabel(banner, 28);
      break;

    case State::Finish:
      speed = approach(speed, CRUISE, 3.0f * dt);
      advance(dt);
      updateRivals(dt);
      drawScene(true);
      drawHud();
      drawLabel("FINISH!", 27, 2);
      if (inState > 2500) setState(State::Result);
      break;

    case State::Result:
      drawResult(inState);
      if (pressEvent && inState > 1500) {
        startRace();
      } else if (inState > 30000) {
        resetRun();
        setState(State::Title);
      }
      break;
  }
  pressEvent = false;
  powerPressEvent = false;
  // Sent before the kit's own screen is refreshed, which takes most of a frame.
  reportState();
  bigScreen.sendPixels(display.getBuffer(), OLED_WIDTH * OLED_HEIGHT / 8);
  display.display();
}
