#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <algorithm>
#include <cmath>
#include <esp_system.h>

#include "big_screen.h"

// RAIL RUSH: a 3-lane 3D endless subway runner inspired by Subway Surfers.
// One button: tap switches lane (left-center-right bounce), hold jumps!
// Big screen keyboard: left/right switch lanes, W jumps, S rolls/fast-drops.

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

// Buzzer loudness: 0 is silent, 1 is quietest, 512 is loudest.
static constexpr uint16_t BUZZER_DUTY = 0;

static constexpr uint32_t FRAME_MS = 33;
static constexpr int HORIZON = 18;
static constexpr int ROAD_ROWS = 46;
static constexpr float DEPTH_POWER = 0.78f;
static constexpr float PLAYER_Z = 1.0f;
static constexpr float VIEW_FAR = 18.0f;

static constexpr float BASE_SPEED = 4.6f;
static constexpr float MAX_SPEED = 9.2f;
static constexpr float JUMP_VEL = 6.3f;
static constexpr float GRAVITY = -16.5f;
static constexpr float ROOF_Y = 1.0f;
static constexpr float JETPACK_Y = 2.25f;
static constexpr float HOLD_JUMP_SEC = 0.18f;

static constexpr int MAX_OBJS = 40;

enum ObjKind : uint8_t {
  OBJ_TRAIN = 0,
  OBJ_RAMP_TRAIN = 1,
  OBJ_LOW_BARRIER = 2,
  OBJ_HIGH_BARRIER = 3,
  OBJ_COIN = 4,
  OBJ_MAGNET = 5,
  OBJ_JETPACK = 6,
  OBJ_BOARD = 7,
};

struct Obj {
  bool used;
  uint8_t kind;
  uint8_t lane;   // 0=left, 1=center, 2=right
  float laneX;    // -1, 0, +1 (can slide toward player when magnetized!)
  float z;        // track position of front edge
  float len;      // length along track (trains ~4.8, barriers/coins ~0.3)
  float elev;     // vertical elevation (0=ground, 1=roof, 2.25=sky)
  float speed;    // 0 for static, negative for oncoming moving trains
  uint8_t colour; // paint variant 0..2
};

template <typename T, size_t N>
constexpr size_t countOf(const T (&)[N]) {
  return N;
}

static float approach(float v, float target, float step) {
  return v < target ? fminf(v + step, target) : fmaxf(v - step, target);
}

static float clamp_f(float v, float lo, float hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

static float laneToX(uint8_t lane) {
  return static_cast<float>(lane) - 1.0f;
}

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;
BigScreenLink bigScreen;

// ---------------- Sound ----------------

struct Note {
  uint16_t frequency;
  uint16_t ms;
};

static const Note SFX_TITLE[] = {{523, 80}, {659, 80}, {784, 80}, {1047, 160}};
static const Note SFX_LANE[] = {{740, 22}};
static const Note SFX_JUMP[] = {{440, 35}, {659, 45}};
static const Note SFX_COIN[] = {{1047, 25}, {1319, 35}};
static const Note SFX_POWER[] = {{523, 45}, {784, 45}, {1047, 65}, {1319, 100}};
static const Note SFX_SMASH[] = {{330, 40}, {196, 70}};
static const Note SFX_CRASH[] = {{220, 90}, {165, 110}, {110, 220}};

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

// ---------------- Buttons (Button 1 on GPIO 4 + optional auto-detected Button 2 for instant jump) ----------------

bool buttonDown = false;
bool kitPress = false;

static constexpr uint8_t BUTTON2_PINS[] = {2, 5, 12, 13, 14, 15, 16, 17, 18, 19, 25, 26, 27, 32, 33};
bool btn2Active[countOf(BUTTON2_PINS)] = {};
bool btn2Down[countOf(BUTTON2_PINS)] = {};
uint32_t btn2EdgeAt[countOf(BUTTON2_PINS)] = {};
bool btn2Press = false;

void initButtons() {
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) pinMode(BUTTON2_PINS[i], INPUT_PULLUP);
  delay(8);
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) {
    bool high = true;
    for (int s = 0; s < 4; ++s) {
      if (digitalRead(BUTTON2_PINS[i]) != HIGH) high = false;
      delay(1);
    }
    btn2Active[i] = high;
  }
}

void readButtons() {
  static uint32_t edgeAt = 0;
  const uint32_t now = millis();
  const bool down = digitalRead(PIN_BUTTON) == LOW;
  if (down != buttonDown && now - edgeAt >= 25) {
    buttonDown = down;
    edgeAt = now;
    if (down) kitPress = true;
  }
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) {
    if (!btn2Active[i]) continue;
    const bool d2 = digitalRead(BUTTON2_PINS[i]) == LOW;
    if (d2 != btn2Down[i] && now - btn2EdgeAt[i] >= 25) {
      btn2Down[i] = d2;
      btn2EdgeAt[i] = now;
      if (d2) btn2Press = true;
    }
  }
}

// ---------------- Game State ----------------

enum class State : uint8_t { Title, Help, Run, GameOver };

State state = State::Title;
float stateTime = 0;
float gameClock = 0;
uint32_t frameCount = 0;

float dist = 0;
float speed = BASE_SPEED;
uint8_t lane = 1;
int8_t bounceDir = 1;  // for 1-button ping-pong across 3 lanes
float laneX = 0.0f;
float py = 0.0f;
float vy = 0.0f;
float rollFor = 0.0f;
float jetpackFor = 0.0f;
float magnetFor = 0.0f;
float boardFor = 0.0f;
float safeFor = 0.0f;
float guardDist = 1.6f;  // how close the chasing Rail Guard is (0.8 = right behind, >3 = left behind)
float nextWaveZ = 10.0f;
float flashFor = 0.0f;

uint32_t score = 0;
uint32_t bestScore = 0;
uint16_t coins = 0;
bool newBest = false;
const char *banner = "";
float bannerFor = 0.0f;

// One-button tap vs hold detection
bool wasHeld = false;
float heldFor = 0.0f;
bool holdJumped = false;

Obj objs[MAX_OBJS];

void setState(State next) {
  state = next;
  stateTime = 0;
}

void showBanner(const char *text, float sec) {
  banner = text;
  bannerFor = sec;
}

void addObj(uint8_t kind, uint8_t ln, float z, float len, float elev, float spd, uint8_t col) {
  for (Obj &o : objs) {
    if (!o.used) {
      o.used = true;
      o.kind = kind;
      o.lane = ln;
      o.laneX = laneToX(ln);
      o.z = z;
      o.len = len;
      o.elev = elev;
      o.speed = spd;
      o.colour = col;
      return;
    }
  }
}

void spawnCoinTrail(uint8_t ln, float startZ, int count, float stepZ, float elev, bool arc) {
  for (int i = 0; i < count; ++i) {
    float e = elev;
    if (arc && count > 1) {
      const float t = static_cast<float>(i) / (count - 1);
      e += sinf(t * PI) * 0.95f;
    }
    addObj(OBJ_COIN, ln, startZ + i * stepZ, 0.3f, e, 0.0f, 0);
  }
}

void spawnSkyCoins() {
  const float baseZ = dist + 6.0f;
  uint8_t ln = lane;
  for (int i = 0; i < 16; ++i) {
    if (i % 5 == 0) ln = static_cast<uint8_t>(esp_random() % 3);
    addObj(OBJ_COIN, ln, baseZ + i * 2.1f, 0.3f, JETPACK_Y, 0.0f, 0);
  }
}

void spawnWave(float z) {
  const uint8_t pattern = static_cast<uint8_t>(esp_random() % 5);
  const uint8_t openLane = static_cast<uint8_t>(esp_random() % 3);
  const uint8_t laneA = (openLane + 1) % 3;
  const uint8_t laneB = (openLane + 2) % 3;

  if (pattern == 0) {
    // Classic Subway Surfers: 1 Ramp Train + 1 Parked Train + Low Barrier in open lane!
    addObj(OBJ_RAMP_TRAIN, laneA, z, 5.4f, 0.0f, 0.0f, static_cast<uint8_t>(esp_random() % 3));
    spawnCoinTrail(laneA, z + 1.8f, 4, 0.9f, ROOF_Y + 0.1f, false);
    addObj(OBJ_TRAIN, laneB, z + 0.8f, 4.6f, 0.0f, 0.0f, static_cast<uint8_t>(esp_random() % 3));
    addObj(OBJ_LOW_BARRIER, openLane, z + 2.0f, 0.35f, 0.0f, 0.0f, 0);
    spawnCoinTrail(openLane, z + 0.8f, 5, 0.65f, 0.0f, true);
  } else if (pattern == 1) {
    // Oncoming Express Train with headlights + Parked Train + clear coin lane!
    const float trainSpd = dist > 45.0f ? -2.4f : -1.4f;
    addObj(OBJ_TRAIN, laneA, z + 3.5f, 4.6f, 0.0f, trainSpd, 1);
    addObj(OBJ_TRAIN, laneB, z, 4.6f, 0.0f, 0.0f, 0);
    spawnCoinTrail(openLane, z + 0.5f, 5, 0.9f, 0.0f, false);
  } else if (pattern == 2) {
    // Hurdle Alley: low barriers + high gate + jump coin arcs!
    addObj(OBJ_LOW_BARRIER, laneA, z + 0.8f, 0.35f, 0.0f, 0.0f, 0);
    addObj(OBJ_HIGH_BARRIER, laneB, z + 0.8f, 0.35f, 0.0f, 0.0f, 0);
    spawnCoinTrail(laneA, z - 0.3f, 5, 0.55f, 0.0f, true);
    addObj(OBJ_LOW_BARRIER, openLane, z + 4.0f, 0.35f, 0.0f, 0.0f, 0);
    spawnCoinTrail(openLane, z + 2.8f, 5, 0.55f, 0.0f, true);
  } else if (pattern == 3) {
    // Twin Ramp Trains with a power-up waiting on the roof!
    addObj(OBJ_RAMP_TRAIN, laneA, z, 5.4f, 0.0f, 0.0f, 2);
    addObj(OBJ_RAMP_TRAIN, laneB, z + 1.5f, 5.4f, 0.0f, 0.0f, 0);
    const uint8_t pwr = static_cast<uint8_t>(OBJ_MAGNET + (esp_random() % 3));
    addObj(pwr, laneA, z + 3.6f, 0.4f, ROOF_Y + 0.1f, 0.0f, 0);
    spawnCoinTrail(openLane, z + 0.8f, 4, 1.0f, 0.0f, false);
  } else {
    // Slalom Train + High Barrier + ground power-up!
    addObj(OBJ_TRAIN, laneA, z + 0.5f, 4.8f, 0.0f, 0.0f, static_cast<uint8_t>(esp_random() % 3));
    addObj(OBJ_HIGH_BARRIER, laneB, z + 2.8f, 0.35f, 0.0f, 0.0f, 0);
    const uint8_t pwr = static_cast<uint8_t>(OBJ_MAGNET + (esp_random() % 3));
    addObj(pwr, openLane, z + 2.5f, 0.4f, 0.0f, 0.0f, 0);
    spawnCoinTrail(openLane, z + 0.5f, 3, 0.7f, 0.0f, false);
  }
}

void startRun() {
  dist = 0;
  speed = BASE_SPEED;
  lane = 1;
  bounceDir = 1;
  laneX = 0.0f;
  py = 0.0f;
  vy = 0.0f;
  rollFor = 0.0f;
  jetpackFor = 0.0f;
  magnetFor = 0.0f;
  boardFor = 0.0f;
  safeFor = 0.0f;
  guardDist = 1.2f;
  flashFor = 0.0f;
  score = 0;
  coins = 0;
  newBest = false;
  banner = "";
  bannerFor = 0.0f;
  wasHeld = false;
  heldFor = 0.0f;
  holdJumped = false;

  memset(objs, 0, sizeof(objs));
  nextWaveZ = 9.0f;
  for (int i = 0; i < 3; ++i) {
    spawnWave(nextWaveZ);
    nextWaveZ += 9.2f;
  }
  setState(State::Run);
  showBanner("GO!", 0.9f);
}

void triggerJump() {
  if (jetpackFor > 0) return;
  if (py <= 0.06f || fabsf(py - ROOF_Y) <= 0.08f) {
    vy = JUMP_VEL;
    rollFor = 0;
    play(SFX_JUMP);
  }
}

void triggerRoll() {
  if (jetpackFor > 0) return;
  rollFor = 0.55f;
  if (py > 0.05f && vy > -10.0f) vy = -12.0f;  // fast slam drop!
}

void switchLaneBounce() {
  if (lane == 0) bounceDir = 1;
  else if (lane == 2) bounceDir = -1;
  lane = static_cast<uint8_t>(lane + bounceDir);
  play(SFX_LANE);
}

void hitObstacle(Obj &o) {
  if (safeFor > 0 || jetpackFor > 0) return;
  if (boardFor > 0) {
    // Hoverboard absorbs the crash and blasts the obstacle!
    o.used = false;
    boardFor = 0.0f;
    safeFor = 1.25f;
    flashFor = 0.25f;
    showBanner("BOARD SAVED!", 1.0f);
    play(SFX_SMASH);
    return;
  }
  play(SFX_CRASH);
  newBest = score > bestScore;
  if (newBest) {
    bestScore = score;
    prefs.putUInt("best", bestScore);
  }
  setState(State::GameOver);
}

void updateRun(float dt) {
  bannerFor = fmaxf(0.0f, bannerFor - dt);
  rollFor = fmaxf(0.0f, rollFor - dt);
  magnetFor = fmaxf(0.0f, magnetFor - dt);
  boardFor = fmaxf(0.0f, boardFor - dt);
  safeFor = fmaxf(0.0f, safeFor - dt);
  flashFor = fmaxf(0.0f, flashFor - dt);

  if (jetpackFor > 0) {
    jetpackFor = fmaxf(0.0f, jetpackFor - dt);
    if (jetpackFor <= 0) safeFor = 1.4f;  // safe landing after jetpack ends
  }

  // Keyboard controls on the big screen (left/right switch lanes, W jumps, S rolls).
  const int steer = bigScreen.takeSteer();
  if (steer < 0 && lane > 0) {
    --lane;
    play(SFX_LANE);
  } else if (steer > 0 && lane < 2) {
    ++lane;
    play(SFX_LANE);
  }
  while (const char k = bigScreen.takeKey()) {
    if (k == 'w') triggerJump();
    else if (k == 's') triggerRoll();
  }
  if (btn2Press) {
    btn2Press = false;
    triggerJump();
  }

  // One-button control (GPIO 4, Space, click): Tap = bounce lane, Hold (>= 0.18s) = Jump!
  const bool pressed = kitPress || bigScreen.takePress();
  kitPress = false;
  const bool held = buttonDown || bigScreen.buttonDown();
  if (held) {
    heldFor = wasHeld ? heldFor + dt : 0.0f;
    if (!holdJumped && heldFor >= HOLD_JUMP_SEC) {
      holdJumped = true;
      triggerJump();
    }
  } else {
    if ((wasHeld && !holdJumped) || (!wasHeld && pressed)) {
      switchLaneBounce();
    }
    heldFor = 0.0f;
    holdJumped = false;
  }
  wasHeld = held;

  // Speed climbs smoothly with distance (extra fast during Jetpack!).
  const float baseTarget = fminf(MAX_SPEED, BASE_SPEED + dist * 0.011f);
  speed = approach(speed, jetpackFor > 0 ? baseTarget * 1.45f : baseTarget, 4.0f * dt);
  dist += speed * dt;
  laneX = approach(laneX, laneToX(lane), 11.0f * dt);
  guardDist = approach(guardDist, 4.0f, 0.35f * dt);
  score = static_cast<uint32_t>(dist * 10.0f) + static_cast<uint32_t>(coins) * 25U;

  // Determine floor height beneath runner (0 on rails, up to 1.0 on ramp/train roof).
  float floorY = 0.0f;
  for (Obj &o : objs) {
    if (!o.used) continue;
    if (o.speed != 0.0f) o.z += o.speed * dt;
    if (o.z + o.len < dist - 2.0f) {
      o.used = false;
      continue;
    }
    const bool sameLane = fabsf(o.laneX - laneX) < 0.45f;
    if (!sameLane) continue;
    if (o.kind == OBJ_RAMP_TRAIN && dist >= o.z - 0.3f && dist <= o.z + o.len) {
      const float along = dist - o.z;
      if (along < 1.5f) {
        floorY = fmaxf(floorY, clamp_f(along / 1.5f, 0.0f, 1.0f) * ROOF_Y);
      } else {
        floorY = fmaxf(floorY, ROOF_Y);
      }
    } else if (o.kind == OBJ_TRAIN && dist >= o.z - 0.1f && dist <= o.z + o.len && py >= 0.72f) {
      floorY = fmaxf(floorY, ROOF_Y);
    }
  }

  // Vertical motion (Jetpack flies high; otherwise smooth jump & roof landing).
  if (jetpackFor > 0) {
    py = approach(py, JETPACK_Y, 6.5f * dt);
    vy = 0;
  } else {
    vy += GRAVITY * dt;
    py += vy * dt;
    if (py <= floorY) {
      py = floorY;
      vy = 0;
    }
  }

  // Collectibles, magnet pull, and obstacle collisions.
  for (Obj &o : objs) {
    if (!o.used) continue;
    const float ahead = o.z - dist;

    if (o.kind == OBJ_COIN) {
      if (magnetFor > 0 && ahead > -0.8f && ahead < 6.0f) {
        o.laneX = approach(o.laneX, laneX, 9.0f * dt);
        o.elev = approach(o.elev, py, 6.0f * dt);
      }
      if (fabsf(ahead) < 0.75f && fabsf(o.laneX - laneX) < 0.55f && fabsf(o.elev - py) < 0.75f) {
        o.used = false;
        ++coins;
        play(SFX_COIN);
      }
      continue;
    }

    if (o.kind == OBJ_MAGNET || o.kind == OBJ_JETPACK || o.kind == OBJ_BOARD) {
      if (fabsf(ahead) < 0.85f && fabsf(o.laneX - laneX) < 0.55f && fabsf(o.elev - py) < 0.85f) {
        o.used = false;
        play(SFX_POWER);
        if (o.kind == OBJ_MAGNET) {
          magnetFor = 8.0f;
          showBanner("MAGNET!", 1.0f);
        } else if (o.kind == OBJ_JETPACK) {
          jetpackFor = 6.0f;
          spawnSkyCoins();
          showBanner("JETPACK!", 1.0f);
        } else {
          boardFor = 10.0f;
          showBanner("HOVERBOARD!", 1.0f);
        }
      }
      continue;
    }

    // Obstacles
    if (jetpackFor > 0) continue;
    if (fabsf(o.laneX - laneX) > 0.44f) continue;

    if (o.kind == OBJ_TRAIN) {
      if (dist >= o.z - 0.35f && dist <= o.z + o.len - 0.1f && py < 0.72f) {
        hitObstacle(o);
        if (state != State::Run) return;
      }
    } else if (o.kind == OBJ_RAMP_TRAIN) {
      // Side-slamming into the middle of a ramp train (past its front ramp) is a crash unless on top!
      if (dist >= o.z + 1.55f && dist <= o.z + o.len - 0.1f && py < 0.72f) {
        hitObstacle(o);
        if (state != State::Run) return;
      }
    } else if (o.kind == OBJ_LOW_BARRIER) {
      if (fabsf(ahead) < 0.42f && py < 0.48f) {
        hitObstacle(o);
        if (state != State::Run) return;
      }
    } else if (o.kind == OBJ_HIGH_BARRIER) {
      if (fabsf(ahead) < 0.42f && rollFor <= 0 && py < 0.85f) {
        hitObstacle(o);
        if (state != State::Run) return;
      }
    }
  }

  while (nextWaveZ < dist + VIEW_FAR + 10.0f) {
    spawnWave(nextWaveZ);
    const float gap = fmaxf(6.8f, 9.4f - dist * 0.008f);
    nextWaveZ += gap;
  }
}

void step(float dt) {
  stateTime += dt;
  gameClock += dt;

  if (state == State::Run) {
    updateRun(dt);
    return;
  }

  const bool pressed = kitPress || btn2Press || bigScreen.takePress() || bigScreen.takeSteer() != 0;
  kitPress = false;
  btn2Press = false;
  while (bigScreen.takeKey()) {}
  wasHeld = buttonDown || bigScreen.buttonDown();
  heldFor = 0;
  holdJumped = false;

  switch (state) {
    case State::Title:
      dist += 2.6f * dt;
      if (pressed) setState(State::Help);
      break;
    case State::Help:
      if (pressed && stateTime > 0.25f) startRun();
      break;
    case State::GameOver:
      if (pressed && stateTime > 0.9f) startRun();
      else if (stateTime > 30.0f) setState(State::Title);
      break;
    default:
      break;
  }
}

// ---------------- OLED Perspective Drawing ----------------

void printCentered(const char *text, int y, uint8_t size = 1) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
  display.setTextSize(1);
}

static void project(float lx, float zAhead, float elev, int &sx, int &sy, float &sc) {
  const float z = fmaxf(0.45f, zAhead + PLAYER_Z);
  sc = powf(z, -DEPTH_POWER);
  sx = 64 + static_cast<int>(lroundf(lx * 36.0f * sc));
  sy = HORIZON + static_cast<int>(lroundf(ROAD_ROWS * sc - elev * 20.0f * sc));
}

void drawTrackOled() {
  display.drawFastHLine(0, HORIZON, OLED_WIDTH, SSD1306_WHITE);
  // Perspective lane rails for all 3 tracks!
  for (int i = -3; i <= 3; i += 2) {
    const float edge = i * 0.5f;
    int x0, y0, x1, y1;
    float s0, s1;
    project(edge, VIEW_FAR, 0, x0, y0, s0);
    project(edge, -0.1f, 0, x1, y1, s1);
    display.drawLine(x0, y0, x1, y1, SSD1306_WHITE);
  }
  // Rushing wooden railway sleepers!
  const float off = fmodf(dist, 1.2f);
  for (float z = 1.2f - off; z < VIEW_FAR; z += 1.2f) {
    int xl, yl, xr, yr;
    float s;
    project(-1.5f, z, 0, xl, yl, s);
    project(1.5f, z, 0, xr, yr, s);
    if (yl > HORIZON && yl < OLED_HEIGHT) display.drawFastHLine(xl, yl, xr - xl, SSD1306_WHITE);
  }
}

void drawRunOled() {
  drawTrackOled();

  // Sort visible objects farthest first.
  int idx[MAX_OBJS];
  int cnt = 0;
  for (int i = 0; i < MAX_OBJS; ++i) {
    if (!objs[i].used) continue;
    const float ah = objs[i].z - dist;
    if (ah + objs[i].len < -0.2f || ah > VIEW_FAR) continue;
    idx[cnt++] = i;
  }
  std::sort(idx, idx + cnt, [](int a, int b) { return objs[a].z > objs[b].z; });

  for (int k = 0; k < cnt; ++k) {
    const Obj &o = objs[idx[k]];
    const float ah = fmaxf(0.05f, o.z - dist);
    int sx, sy;
    float sc;
    project(o.laneX, ah, o.elev, sx, sy, sc);
    if (o.kind == OBJ_TRAIN || o.kind == OBJ_RAMP_TRAIN) {
      const int w = std::max(4, static_cast<int>(lroundf(26.0f * sc)));
      const int h = std::max(4, static_cast<int>(lroundf(22.0f * sc)));
      display.fillRect(sx - w / 2, sy - h, w, h, SSD1306_BLACK);
      display.drawRect(sx - w / 2, sy - h, w, h, SSD1306_WHITE);
      if (o.kind == OBJ_RAMP_TRAIN) {
        display.drawLine(sx - w / 2, sy, sx, sy - h, SSD1306_WHITE);
        display.drawLine(sx + w / 2, sy, sx, sy - h, SSD1306_WHITE);
      } else if (o.speed < 0) {
        display.fillCircle(sx - w / 4, sy - h / 3, std::max(1, w / 8), SSD1306_WHITE);
        display.fillCircle(sx + w / 4, sy - h / 3, std::max(1, w / 8), SSD1306_WHITE);
      }
    } else if (o.kind == OBJ_LOW_BARRIER) {
      const int w = std::max(4, static_cast<int>(lroundf(26.0f * sc)));
      const int h = std::max(2, static_cast<int>(lroundf(8.0f * sc)));
      display.fillRect(sx - w / 2, sy - h, w, h, SSD1306_WHITE);
    } else if (o.kind == OBJ_HIGH_BARRIER) {
      const int w = std::max(4, static_cast<int>(lroundf(26.0f * sc)));
      const int h = std::max(2, static_cast<int>(lroundf(6.0f * sc)));
      const int topY = sy - static_cast<int>(lroundf(18.0f * sc));
      display.fillRect(sx - w / 2, topY, w, h, SSD1306_WHITE);
      display.drawFastVLine(sx - w / 2, topY, sy - topY, SSD1306_WHITE);
      display.drawFastVLine(sx + w / 2, topY, sy - topY, SSD1306_WHITE);
    } else if (o.kind == OBJ_COIN) {
      display.fillCircle(sx, sy - std::max(2, static_cast<int>(5 * sc)), std::max(1, static_cast<int>(3 * sc)),
                         SSD1306_WHITE);
    } else {
      // Power-up blinks!
      if ((frameCount / 3) & 1) {
        const int r = std::max(2, static_cast<int>(5 * sc));
        display.drawRect(sx - r, sy - r * 2, r * 2, r * 2, SSD1306_WHITE);
      }
    }
  }

  // Draw the runner!
  int rx, ry;
  float rsc;
  project(laneX, 0.0f, py, rx, ry, rsc);
  const int rh = rollFor > 0 ? 7 : 13;
  if (safeFor <= 0 || (frameCount & 2)) {
    display.fillCircle(rx, ry - rh - 2, 3, SSD1306_WHITE);
    display.fillRect(rx - 3, ry - rh + 1, 7, rh - 2, SSD1306_WHITE);
    if (boardFor > 0) display.fillRect(rx - 7, ry - 2, 15, 3, SSD1306_WHITE);
  }

  // Top HUD: score + coins.
  display.fillRect(0, 0, OLED_WIDTH, 9, SSD1306_BLACK);
  display.setCursor(0, 0);
  display.printf("%lu", static_cast<unsigned long>(score));
  char cbuf[12];
  snprintf(cbuf, sizeof(cbuf), "C:%u", static_cast<unsigned>(coins));
  display.setCursor(OLED_WIDTH - static_cast<int>(strlen(cbuf)) * 6, 0);
  display.print(cbuf);

  if (bannerFor > 0 && banner[0]) printCentered(banner, 10);
}

void draw() {
  display.clearDisplay();
  switch (state) {
    case State::Title:
      drawTrackOled();
      display.fillRect(0, 0, OLED_WIDTH, 18, SSD1306_BLACK);
      printCentered("RAIL RUSH", 1, 2);
      if (bestScore) {
        char buf[24];
        snprintf(buf, sizeof(buf), "BEST %lu", static_cast<unsigned long>(bestScore));
        printCentered(buf, 26);
      }
      if ((frameCount / 12) & 1) printCentered("PRESS TO RUN!", 46);
      break;
    case State::Help:
      printCentered("HOW TO PLAY", 0);
      display.drawFastHLine(28, 9, 72, SSD1306_WHITE);
      printCentered("TAP = CHANGE LANE", 14);
      printCentered("HOLD = JUMP TRAINS", 25);
      printCentered("RIDE RAMPS & COINS!", 36);
      printCentered("JETPACK MAGNET BOARD", 46);
      if ((frameCount / 12) & 1) printCentered("PRESS TO RUN", 56);
      break;
    case State::Run:
      drawRunOled();
      break;
    case State::GameOver:
      printCentered("BUSTED!", 4, 2);
      char buf[28];
      snprintf(buf, sizeof(buf), "SCORE %lu  C:%u", static_cast<unsigned long>(score), static_cast<unsigned>(coins));
      printCentered(buf, 26);
      if (newBest) printCentered("NEW HIGH SCORE!", 38);
      else {
        snprintf(buf, sizeof(buf), "BEST %lu", static_cast<unsigned long>(bestScore));
        printCentered(buf, 38);
      }
      if (stateTime > 0.9f && ((frameCount / 12) & 1)) printCentered("PRESS TO RUN AGAIN", 52);
      break;
  }
}

// ---------------- Big Screen ----------------

void describeGame(BigScreenLink::Message &out) {
  out.printf(R"(,"steer":1,"keys":"ws","horizon":%d,"rows":%d,"power":%.2f,"far":%.1f)", HORIZON, ROAD_ROWS,
             DEPTH_POWER, VIEW_FAR);
}

void reportState() {
  if (!bigScreen.linked()) return;
  BigScreenLink::Message &out = bigScreen.state();
  out.printf(R"(,"st":%u,"in":%lu,"d":%.2f,"v":%.2f,"x":%.2f,"ln":%u,"y":%.2f,"rl":%.2f)", static_cast<unsigned>(state),
             static_cast<unsigned long>(stateTime * 1000.0f), dist, speed, laneX, static_cast<unsigned>(lane), py,
             rollFor);
  out.printf(R"(,"jp":%.2f,"mg":%.2f,"bd":%.2f,"sf":%.2f,"gd":%.2f,"fl":%.2f)", jetpackFor, magnetFor, boardFor,
             safeFor, guardDist, flashFor);
  out.printf(R"(,"sc":%lu,"bs":%lu,"cn":%u,"nb":%u,"bn":"%s","bf":%.2f,"o":[)", static_cast<unsigned long>(score),
             static_cast<unsigned long>(bestScore), static_cast<unsigned>(coins), newBest ? 1U : 0U, banner,
             bannerFor);

  // Send up to 26 nearest visible objects to keep JSON compact and fast.
  int idx[MAX_OBJS];
  int cnt = 0;
  for (int i = 0; i < MAX_OBJS; ++i) {
    if (!objs[i].used) continue;
    const float ah = objs[i].z - dist;
    if (ah + objs[i].len < -0.5f || ah > VIEW_FAR + 1.0f) continue;
    idx[cnt++] = i;
  }
  std::sort(idx, idx + cnt, [](int a, int b) { return objs[a].z < objs[b].z; });
  const int sendCount = std::min(cnt, 26);
  for (int k = 0; k < sendCount; ++k) {
    const Obj &o = objs[idx[k]];
    out.printf("%s[%u,%.2f,%.2f,%.1f,%.2f,%u,%u]", k ? "," : "", static_cast<unsigned>(o.kind), o.laneX, o.z - dist,
               o.len, o.elev, static_cast<unsigned>(o.colour), o.speed < 0 ? 1U : 0U);
  }
  out.printf("]");
  bigScreen.sendState();
}

// ---------------- Main ----------------

void setup() {
  bigScreen.begin("rail-rush", 1, describeGame);
  initButtons();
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

  prefs.begin("railrush");
  bestScore = prefs.getUInt("best", 0);
  setState(State::Title);
  play(SFX_TITLE);
  Serial.println("Rail Rush ready");
}

void loop() {
  static uint32_t lastFrameAt = 0;
  updateSound();
  readButtons();
  bigScreen.poll();

  const uint32_t now = millis();
  if (now - lastFrameAt < FRAME_MS) {
    delay(1);
    return;
  }
  const float dt = fminf((now - lastFrameAt) / 1000.0f, 0.1f);
  lastFrameAt = now;
  ++frameCount;

  step(dt);
  draw();
  reportState();
  bigScreen.sendPixels(display.getBuffer(), OLED_WIDTH * OLED_HEIGHT / 8);
  display.display();
}
