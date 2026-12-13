#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <algorithm>
#include <cmath>
#include <esp_system.h>

#include "big_screen.h"

// HELLGATE 93: a 1st-gen 1993-style 3D raycasting FPS for the ESP32 kit.
// Play with one button (auto-navigates corridors; tap = shotgun, hold = dodge
// & charge plasma) or take full 3D keyboard control on the big screen.

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;
static constexpr int VIEW_H = 48;  // bottom 16 px hold the classic 1993 HUD bar

// Buzzer loudness: 0 is silent, 1 is quietest, 512 is loudest.
static constexpr uint16_t BUZZER_DUTY = 0;

static constexpr uint32_t FRAME_MS = 33;
static constexpr int MAP_SIZE = 12;
static constexpr uint8_t LEVEL_COUNT = 3;
static constexpr int MAX_ENTITIES = 12;
static constexpr int MAX_SHOTS = 6;

static constexpr float FOV = 1.05f;
static constexpr float PLAYER_RADIUS = 0.28f;
static constexpr float SHOT_COOLDOWN = 0.34f;
static constexpr float HOLD_THRESHOLD = 0.24f;
static constexpr float PLASMA_HOLD_FULL = 0.72f;

enum EntKind : uint8_t {
  ENT_TROOPER = 0,
  ENT_IMP = 1,
  ENT_PINKY = 2,
  ENT_ORB = 3,
  ENT_BOSS = 4,
  ENT_BARREL = 5,
  ENT_MEDKIT = 6,
  ENT_ARMOR = 7,
};

struct Waypoint {
  float x;
  float y;
};

struct Spawn {
  uint8_t kind;
  float x;
  float y;
};

struct LevelDef {
  const char *code;
  const char *name;
  const char *grid[MAP_SIZE];
  float startX;
  float startY;
  float startAng;
  uint8_t wpCount;
  Waypoint wps[6];
  uint8_t spawnCount;
  Spawn spawns[11];
};

// Three classic 1993 12x12 levels: '0'=floor, '1'=steel, '2'=hell brick, '3'=nuke, '4'=exit.
static constexpr LevelDef LEVELS[LEVEL_COUNT] = {
    {
        "E1M1",
        "HANGAR",
        {
            "111111111111",
            "100001000041",
            "101101000001",
            "100000003001",
            "111001000001",
            "100001011001",
            "100000000001",
            "103001110001",
            "100001000001",
            "100001000001",
            "100000000001",
            "111111111111",
        },
        1.5f,
        9.6f,
        -1.5708f,
        6,
        {{1.5f, 6.5f}, {4.5f, 6.5f}, {4.5f, 3.5f}, {6.6f, 3.5f}, {6.8f, 2.0f}, {9.3f, 1.6f}},
        9,
        {
            {ENT_TROOPER, 1.5f, 5.8f},
            {ENT_BARREL, 3.4f, 6.4f},
            {ENT_IMP, 4.5f, 5.5f},
            {ENT_MEDKIT, 4.5f, 4.4f},
            {ENT_TROOPER, 4.5f, 2.3f},
            {ENT_IMP, 7.6f, 3.5f},
            {ENT_BARREL, 9.2f, 3.2f},
            {ENT_PINKY, 8.8f, 1.7f},
            {ENT_ARMOR, 6.6f, 1.6f},
        },
    },
    {
        "E1M2",
        "NUKE LAB",
        {
            "333333333333",
            "300030000043",
            "300030220003",
            "300000000003",
            "333003330003",
            "300000000003",
            "302003002003",
            "300003000003",
            "333003000003",
            "300000003003",
            "300000000003",
            "333333333333",
        },
        1.5f,
        9.8f,
        0.0f,
        5,
        {{4.5f, 9.8f}, {4.5f, 5.5f}, {9.5f, 5.5f}, {9.5f, 3.5f}, {9.4f, 1.6f}},
        10,
        {
            {ENT_TROOPER, 4.6f, 9.6f},
            {ENT_BARREL, 5.8f, 9.5f},
            {ENT_IMP, 4.5f, 6.5f},
            {ENT_MEDKIT, 6.4f, 5.5f},
            {ENT_PINKY, 8.6f, 5.5f},
            {ENT_ORB, 9.5f, 7.2f},
            {ENT_BARREL, 9.5f, 4.3f},
            {ENT_IMP, 9.5f, 2.8f},
            {ENT_ORB, 7.5f, 1.6f},
            {ENT_ARMOR, 9.6f, 3.3f},
        },
    },
    {
        "E1M3",
        "HELLGATE",
        {
            "222222222222",
            "200004000002",
            "200000000002",
            "201000001002",
            "200000000002",
            "200000000002",
            "222200022222",
            "200000000002",
            "201000001002",
            "200000000002",
            "200000000002",
            "222222222222",
        },
        5.5f,
        10.2f,
        -1.5708f,
        3,
        {{5.5f, 7.7f}, {5.5f, 4.8f}, {5.5f, 1.9f}},
        10,
        {
            {ENT_IMP, 3.6f, 7.6f},
            {ENT_IMP, 7.4f, 7.6f},
            {ENT_BARREL, 5.5f, 8.1f},
            {ENT_MEDKIT, 5.5f, 9.0f},
            {ENT_ARMOR, 4.3f, 5.5f},
            {ENT_MEDKIT, 6.7f, 5.5f},
            {ENT_BARREL, 3.3f, 2.7f},
            {ENT_BARREL, 7.7f, 2.7f},
            {ENT_ORB, 2.4f, 2.0f},
            {ENT_BOSS, 5.5f, 2.2f},
        },
    },
};

struct Entity {
  bool used;
  uint8_t kind;
  float x;
  float y;
  int16_t hp;
  int16_t maxHp;
  float hurtFor;
  float attackIn;
  float deadFor;
  bool alive;
};

struct Fireball {
  bool live;
  float x;
  float y;
  float vx;
  float vy;
  uint8_t dmg;
  bool plasma;  // true = purple/cyan boss plasma, false = orange imp fireball
};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;
BigScreenLink bigScreen;

// ---------------- Sound ----------------

struct Note {
  uint16_t frequency;
  uint16_t ms;
};

static const Note SFX_TITLE[] = {{147, 110}, {147, 110}, {294, 110}, {147, 110}, {262, 110}, {147, 110}, {233, 220}};
static const Note SFX_SHOT[] = {{160, 28}, {95, 45}, {65, 65}};
static const Note SFX_PLASMA[] = {{523, 35}, {392, 40}, {262, 55}, {131, 90}};
static const Note SFX_BOOM[] = {{110, 50}, {73, 90}, {55, 140}};
static const Note SFX_HIT[] = {{330, 30}, {220, 45}};
static const Note SFX_OUCH[] = {{185, 60}, {123, 95}};
static const Note SFX_PICKUP[] = {{587, 50}, {880, 90}};
static const Note SFX_WIN[] = {{294, 90}, {370, 90}, {440, 90}, {587, 240}};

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

void readButton() {
  static uint32_t edgeAt = 0;
  const bool down = digitalRead(PIN_BUTTON) == LOW;
  if (down == buttonDown || millis() - edgeAt < 25) return;
  buttonDown = down;
  edgeAt = millis();
  if (down) kitPress = true;
}

// ---------------- Game State ----------------

enum class State : uint8_t { Title, Help, Play, LevelClear, Victory, Dead };

State state = State::Title;
float stateTime = 0;
float gameClock = 0;
uint32_t frameCount = 0;

uint8_t levelIdx = 0;
float px = 1.5f;
float py = 9.5f;
float pang = -1.5708f;
float bobPhase = 0;
int16_t health = 100;
int16_t armor = 25;
float plasmaCharge = 0;  // 0..1 while holding
float fireCooldown = 0;
float recoil = 0;
float muzzleFlash = 0;
bool plasmaFlash = false;
float hitMarkerFor = 0;
float damageFlash = 0;
float pickupFlash = 0;
float grinFor = 0;
float dodgeSign = 1.0f;
float manualTimer = 0;  // >0 when player is steering manually with keyboard
uint8_t wpIndex = 0;
float aimSweepPhase = 0;

uint16_t kills = 0;
uint16_t levelKills = 0;
uint16_t levelEnemies = 0;
uint32_t score = 0;
uint32_t bestScore = 0;
bool newBest = false;

Entity ents[MAX_ENTITIES];
Fireball shots[MAX_SHOTS];

// One-button tap vs hold tracker
bool wasHeld = false;
float heldFor = 0;

void setState(State next) {
  state = next;
  stateTime = 0;
}

static float wrapAngle(float a) {
  while (a > PI) a -= 2.0f * PI;
  while (a < -PI) a += 2.0f * PI;
  return a;
}

static float clamp_f(float v, float lo, float hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

uint8_t tileAt(int tx, int ty) {
  if (tx < 0 || tx >= MAP_SIZE || ty < 0 || ty >= MAP_SIZE) return 1;
  return static_cast<uint8_t>(LEVELS[levelIdx].grid[ty][tx] - '0');
}

bool solidAt(float x, float y) {
  const uint8_t t = tileAt(static_cast<int>(floorf(x)), static_cast<int>(floorf(y)));
  return t != 0;
}

bool canWalk(float x, float y) {
  return !solidAt(x - PLAYER_RADIUS, y - PLAYER_RADIUS) && !solidAt(x + PLAYER_RADIUS, y - PLAYER_RADIUS) &&
         !solidAt(x - PLAYER_RADIUS, y + PLAYER_RADIUS) && !solidAt(x + PLAYER_RADIUS, y + PLAYER_RADIUS);
}

void tryMove(float dx, float dy) {
  if (canWalk(px + dx, py)) px += dx;
  if (canWalk(px, py + dy)) py += dy;
}

bool hasLineOfSight(float x0, float y0, float x1, float y1) {
  const float dx = x1 - x0;
  const float dy = y1 - y0;
  const float dist = hypotf(dx, dy);
  const int steps = std::max(1, static_cast<int>(dist * 6.0f));
  for (int i = 1; i < steps; ++i) {
    const float t = static_cast<float>(i) / steps;
    if (solidAt(x0 + dx * t, y0 + dy * t)) return false;
  }
  return true;
}

bool isEnemyKind(uint8_t k) {
  return k <= ENT_BOSS;
}

int16_t maxHpFor(uint8_t k) {
  switch (k) {
    case ENT_TROOPER: return 24;
    case ENT_IMP: return 36;
    case ENT_PINKY: return 54;
    case ENT_ORB: return 42;
    case ENT_BOSS: return 180;
    case ENT_BARREL: return 15;
    default: return 1;
  }
}

void loadLevel(uint8_t idx) {
  levelIdx = idx;
  const LevelDef &lv = LEVELS[levelIdx];
  px = lv.startX;
  py = lv.startY;
  pang = lv.startAng;
  wpIndex = 0;
  manualTimer = 0;
  bobPhase = 0;
  plasmaCharge = 0;
  fireCooldown = 0;
  recoil = 0;
  muzzleFlash = 0;
  damageFlash = 0;
  pickupFlash = 0;
  grinFor = 0;
  levelKills = 0;
  levelEnemies = 0;
  aimSweepPhase = 0;

  memset(ents, 0, sizeof(ents));
  memset(shots, 0, sizeof(shots));
  for (uint8_t i = 0; i < lv.spawnCount && i < MAX_ENTITIES; ++i) {
    Entity &e = ents[i];
    e.used = true;
    e.kind = lv.spawns[i].kind;
    e.x = lv.spawns[i].x;
    e.y = lv.spawns[i].y;
    e.maxHp = maxHpFor(e.kind);
    e.hp = e.maxHp;
    e.alive = true;
    e.attackIn = 1.1f + (esp_random() % 120) * 0.01f;
    if (isEnemyKind(e.kind)) ++levelEnemies;
  }
  setState(State::Play);
}

void startNewRun() {
  health = 100;
  armor = 25;
  kills = 0;
  score = 0;
  newBest = false;
  loadLevel(0);
}

void hurtPlayer(int16_t dmg) {
  if (armor > 0) {
    const int16_t absorbed = std::min<int16_t>(armor, dmg / 2);
    armor -= absorbed;
    dmg -= absorbed;
  }
  health = std::max<int16_t>(0, health - dmg);
  damageFlash = 0.32f;
  play(SFX_OUCH);
  if (health <= 0) {
    newBest = score > bestScore;
    if (newBest) {
      bestScore = score;
      prefs.putUInt("best", bestScore);
    }
    setState(State::Dead);
  }
}

void damageEntity(int idx, int16_t dmg);

void explodeBarrel(int idx) {
  const float bx = ents[idx].x;
  const float by = ents[idx].y;
  play(SFX_BOOM);
  muzzleFlash = fmaxf(muzzleFlash, 0.22f);
  for (int i = 0; i < MAX_ENTITIES; ++i) {
    if (i == idx || !ents[i].used || !ents[i].alive) continue;
    if (ents[i].kind >= ENT_MEDKIT) continue;
    if (hypotf(ents[i].x - bx, ents[i].y - by) <= 2.6f) {
      damageEntity(i, 65);
    }
  }
}

void damageEntity(int idx, int16_t dmg) {
  Entity &e = ents[idx];
  if (!e.used || !e.alive) return;
  e.hp -= dmg;
  e.hurtFor = 0.16f;
  hitMarkerFor = 0.18f;
  if (e.hp <= 0) {
    e.hp = 0;
    e.alive = false;
    e.deadFor = 0;
    if (e.kind == ENT_BARREL) {
      score += 50;
      explodeBarrel(idx);
    } else if (isEnemyKind(e.kind)) {
      ++kills;
      ++levelKills;
      score += e.kind == ENT_BOSS ? 1000 : e.kind == ENT_PINKY ? 200 : e.kind == ENT_ORB ? 175 : 120;
      grinFor = 0.85f;
    }
  }
}

void fireWeapon(bool superPlasma) {
  if (fireCooldown > 0) return;
  fireCooldown = superPlasma ? 0.45f : SHOT_COOLDOWN;
  recoil = 1.0f;
  muzzleFlash = superPlasma ? 0.22f : 0.14f;
  plasmaFlash = superPlasma;
  if (superPlasma) play(SFX_PLASMA);
  else play(SFX_SHOT);

  const float maxCone = superPlasma ? 0.42f : 0.28f;
  bool anyHit = false;
  if (superPlasma) {
    // Plasma blast hits ALL visible enemies & barrels inside a wide forward cone!
    for (int i = 0; i < MAX_ENTITIES; ++i) {
      Entity &e = ents[i];
      if (!e.used || !e.alive || e.kind >= ENT_MEDKIT) continue;
      const float dist = hypotf(e.x - px, e.y - py);
      if (dist > 8.5f) continue;
      const float angDiff = fabsf(wrapAngle(atan2f(e.y - py, e.x - px) - pang));
      if (angDiff <= maxCone && hasLineOfSight(px, py, e.x, e.y)) {
        damageEntity(i, 68);
        anyHit = true;
      }
    }
  } else {
    // Shotgun hits the closest target lined up near the center crosshair.
    int best = -1;
    float bestScore = 1e9f;
    for (int i = 0; i < MAX_ENTITIES; ++i) {
      Entity &e = ents[i];
      if (!e.used || !e.alive || e.kind >= ENT_MEDKIT) continue;
      const float dist = hypotf(e.x - px, e.y - py);
      if (dist > 7.5f) continue;
      const float angDiff = fabsf(wrapAngle(atan2f(e.y - py, e.x - px) - pang));
      const float widthBonus = (e.kind == ENT_BOSS ? 0.12f : 0.0f) + (dist < 1.8f ? 0.14f : 0.0f);
      if (angDiff <= maxCone + widthBonus && hasLineOfSight(px, py, e.x, e.y)) {
        const float rank = dist + angDiff * 3.0f;
        if (rank < bestScore) {
          bestScore = rank;
          best = i;
        }
      }
    }
    if (best >= 0) {
      const float dist = hypotf(ents[best].x - px, ents[best].y - py);
      const int16_t dmg = dist < 2.2f ? 32 : dist < 4.5f ? 22 : 14;
      damageEntity(best, dmg);
      anyHit = true;
    }
  }
  if (anyHit) {
    if (superPlasma) play(SFX_PLASMA);
    else play(SFX_HIT);
  }
}

void spawnFireball(float x, float y, uint8_t dmg, bool plasma) {
  for (Fireball &s : shots) {
    if (s.live) continue;
    const float dx = px - x;
    const float dy = py - y;
    const float d = fmaxf(0.1f, hypotf(dx, dy));
    const float spd = plasma ? 3.2f : 2.5f;
    s.live = true;
    s.x = x;
    s.y = y;
    s.vx = (dx / d) * spd;
    s.vy = (dy / d) * spd;
    s.dmg = dmg;
    s.plasma = plasma;
    return;
  }
}

void updateEnemies(float dt) {
  for (int i = 0; i < MAX_ENTITIES; ++i) {
    Entity &e = ents[i];
    if (!e.used) continue;
    if (!e.alive) {
      e.deadFor += dt;
      continue;
    }
    if (e.hurtFor > 0) e.hurtFor = fmaxf(0.0f, e.hurtFor - dt);

    const float dx = px - e.x;
    const float dy = py - e.y;
    const float dist = hypotf(dx, dy);

    // Pickups collect automatically when close.
    if (e.kind == ENT_MEDKIT || e.kind == ENT_ARMOR) {
      if (dist < 1.15f) {
        if (e.kind == ENT_MEDKIT) health = std::min<int16_t>(100, health + 30);
        else armor = std::min<int16_t>(100, armor + 35);
        score += 50;
        e.alive = false;
        e.used = false;
        pickupFlash = 0.25f;
        grinFor = 0.7f;
        play(SFX_PICKUP);
      }
      continue;
    }
    if (!isEnemyKind(e.kind)) continue;
    if (dist > 6.8f || !hasLineOfSight(e.x, e.y, px, py)) continue;

    // Move toward player (Pinky charges aggressively; shooters keep medium range).
    const float moveSpd = e.kind == ENT_PINKY ? 1.45f : e.kind == ENT_BOSS ? 0.55f : 0.45f;
    const float stopDist = e.kind == ENT_PINKY ? 0.9f : 2.6f;
    if (dist > stopDist) {
      const float stepX = (dx / dist) * moveSpd * dt;
      const float stepY = (dy / dist) * moveSpd * dt;
      if (!solidAt(e.x + stepX, e.y)) e.x += stepX;
      if (!solidAt(e.x, e.y + stepY)) e.y += stepY;
    }

    e.attackIn -= dt;
    if (e.attackIn <= 0) {
      if (e.kind == ENT_PINKY) {
        if (dist < 1.35f) {
          hurtPlayer(12);
          e.attackIn = 1.05f;
        } else {
          e.attackIn = 0.35f;
        }
      } else if (e.kind == ENT_TROOPER) {
        spawnFireball(e.x, e.y, 7, false);
        e.attackIn = 1.85f + (esp_random() % 70) * 0.01f;
      } else if (e.kind == ENT_IMP || e.kind == ENT_ORB) {
        spawnFireball(e.x, e.y, 10, e.kind == ENT_ORB);
        e.attackIn = 1.75f + (esp_random() % 80) * 0.01f;
      } else if (e.kind == ENT_BOSS) {
        spawnFireball(e.x, e.y, 14, true);
        e.attackIn = 1.30f + (esp_random() % 60) * 0.01f;
      }
    }
  }

  for (Fireball &s : shots) {
    if (!s.live) continue;
    s.x += s.vx * dt;
    s.y += s.vy * dt;
    if (solidAt(s.x, s.y)) {
      s.live = false;
      continue;
    }
    if (hypotf(s.x - px, s.y - py) < 0.42f) {
      s.live = false;
      hurtPlayer(s.dmg);
    }
  }
}

void updatePlay(float dt) {
  fireCooldown = fmaxf(0.0f, fireCooldown - dt);
  recoil = fmaxf(0.0f, recoil - dt * 3.8f);
  muzzleFlash = fmaxf(0.0f, muzzleFlash - dt);
  hitMarkerFor = fmaxf(0.0f, hitMarkerFor - dt);
  damageFlash = fmaxf(0.0f, damageFlash - dt);
  pickupFlash = fmaxf(0.0f, pickupFlash - dt);
  grinFor = fmaxf(0.0f, grinFor - dt);
  manualTimer = fmaxf(0.0f, manualTimer - dt);

  // Optional keyboard navigation on the big screen (WASD / arrows).
  int turn = bigScreen.steer();
  if (bigScreen.keyHeld('a')) turn -= 1;
  if (bigScreen.keyHeld('d')) turn += 1;
  int fwd = 0;
  if (bigScreen.keyHeld('w')) fwd += 1;
  if (bigScreen.keyHeld('s')) fwd -= 1;
  if (turn != 0 || fwd != 0) manualTimer = 4.0f;

  // One-button input (GPIO 4, Space, click): tap = shotgun, hold = strafe-dodge + charge plasma.
  const bool pressed = kitPress || bigScreen.takePress();
  kitPress = false;
  const bool held = buttonDown || bigScreen.buttonDown();
  bool keyPlasma = false;
  while (const char k = bigScreen.takeKey()) {
    if (k == 'e' || k == 'q') keyPlasma = true;
  }

  bool dodging = false;
  if (held) {
    heldFor = wasHeld ? heldFor + dt : 0;
    if (!wasHeld) dodgeSign = -dodgeSign;
    if (heldFor >= HOLD_THRESHOLD) {
      dodging = true;
      plasmaCharge = fminf(1.0f, plasmaCharge + dt / PLASMA_HOLD_FULL);
    }
  } else {
    if (wasHeld) {
      if (plasmaCharge >= 1.0f) {
        plasmaCharge = 0;
        fireWeapon(true);
      } else if (heldFor < HOLD_THRESHOLD + 0.12f) {
        fireWeapon(false);
      }
    } else if (pressed) {
      fireWeapon(false);
    }
    heldFor = 0;
    plasmaCharge = fmaxf(0.0f, plasmaCharge - dt * 0.9f);
  }
  wasHeld = held;

  if (keyPlasma && plasmaCharge >= 0.95f) {
    plasmaCharge = 0;
    fireWeapon(true);
  }

  // Movement: manual if keyboard arrows/WASD used, otherwise smart corridor auto-navigation!
  if (manualTimer > 0) {
    pang = wrapAngle(pang + turn * 2.3f * dt);
    if (fwd != 0) {
      const float spd = 2.4f * fwd * dt;
      tryMove(cosf(pang) * spd, sinf(pang) * spd);
      bobPhase += dt * 8.0f;
    }
  } else {
    // Check for any visible live enemy ahead within combat distance.
    int targetIdx = -1;
    float bestDist = 5.4f;
    for (int i = 0; i < MAX_ENTITIES; ++i) {
      const Entity &e = ents[i];
      if (!e.used || !e.alive || !isEnemyKind(e.kind)) continue;
      const float d = hypotf(e.x - px, e.y - py);
      if (d < bestDist && hasLineOfSight(px, py, e.x, e.y)) {
        bestDist = d;
        targetIdx = i;
      }
    }

    if (dodging) {
      // Strafe perpendicular to current facing to dodge incoming fireballs!
      const float sx = -sinf(pang) * dodgeSign * 2.1f * dt;
      const float sy = cosf(pang) * dodgeSign * 2.1f * dt;
      if (!canWalk(px + sx, py + sy)) dodgeSign = -dodgeSign;
      else tryMove(sx, sy);
      bobPhase += dt * 7.0f;
    }

    if (targetIdx >= 0) {
      // Combat stance: smoothly aim toward enemy with subtle sweep across nearby targets/barrels.
      aimSweepPhase += dt * 2.1f;
      const float baseAng = atan2f(ents[targetIdx].y - py, ents[targetIdx].x - px);
      const float desired = wrapAngle(baseAng + sinf(aimSweepPhase) * 0.18f);
      const float diff = wrapAngle(desired - pang);
      pang = wrapAngle(pang + clamp_f(diff, -2.4f * dt, 2.4f * dt));
    } else {
      // Corridor auto-walk along level waypoints!
      const LevelDef &lv = LEVELS[levelIdx];
      if (wpIndex < lv.wpCount) {
        const float wx = lv.wps[wpIndex].x;
        const float wy = lv.wps[wpIndex].y;
        const float dist = hypotf(wx - px, wy - py);
        const float desired = atan2f(wy - py, wx - px);
        const float diff = wrapAngle(desired - pang);
        pang = wrapAngle(pang + (diff > 0 ? fminf(diff, 2.6f * dt) : fmaxf(diff, -2.6f * dt)));
        if (fabsf(diff) < 0.7f) {
          const float spd = 1.85f * dt;
          tryMove(cosf(pang) * spd, sinf(pang) * spd);
          bobPhase += dt * 8.0f;
        }
        if (dist < 0.55f) ++wpIndex;
      }
    }
  }

  updateEnemies(dt);
  if (state != State::Play) return;

  // Check if all enemies on this level are cleared and player is near exit (or boss slain!).
  bool anyBossAlive = false;
  bool anyEnemyAlive = false;
  for (int i = 0; i < MAX_ENTITIES; ++i) {
    if (!ents[i].used || !ents[i].alive) continue;
    if (isEnemyKind(ents[i].kind)) anyEnemyAlive = true;
    if (ents[i].kind == ENT_BOSS) anyBossAlive = true;
  }
  const bool nearExit =
      tileAt(static_cast<int>(floorf(px + cosf(pang) * 0.9f)), static_cast<int>(floorf(py + sinf(pang) * 0.9f))) ==
          4 ||
      wpIndex >= LEVELS[levelIdx].wpCount;
  if ((!anyEnemyAlive && nearExit) || (levelIdx == LEVEL_COUNT - 1 && !anyBossAlive && !anyEnemyAlive)) {
    score += 500 + health * 5;
    play(SFX_WIN);
    if (levelIdx + 1 >= LEVEL_COUNT) {
      newBest = score > bestScore;
      if (newBest) {
        bestScore = score;
        prefs.putUInt("best", bestScore);
      }
      setState(State::Victory);
    } else {
      setState(State::LevelClear);
    }
  }
}

void step(float dt) {
  stateTime += dt;
  gameClock += dt;

  if (state == State::Play) {
    updatePlay(dt);
    return;
  }

  const bool pressed = kitPress || bigScreen.takePress() || bigScreen.takeSteer() != 0;
  kitPress = false;
  while (bigScreen.takeKey()) {}
  wasHeld = buttonDown || bigScreen.buttonDown();
  heldFor = 0;

  switch (state) {
    case State::Title:
      if (pressed) setState(State::Help);
      break;
    case State::Help:
      if (pressed && stateTime > 0.25f) startNewRun();
      break;
    case State::LevelClear:
      if ((pressed && stateTime > 0.8f) || stateTime > 4.5f) loadLevel(levelIdx + 1);
      break;
    case State::Victory:
    case State::Dead:
      if (pressed && stateTime > 1.0f) startNewRun();
      else if (stateTime > 30.0f) setState(State::Title);
      break;
    default:
      break;
  }
}

// ---------------- OLED 3D Raycaster & Classic 1993 HUD ----------------

float zBuf[64];

void printCentered(const char *text, int y, uint8_t size = 1) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
  display.setTextSize(1);
}

void draw3DOled() {
  const float dirX = cosf(pang);
  const float dirY = sinf(pang);
  const float planeX = -dirY * tanf(FOV * 0.5f);
  const float planeY = dirX * tanf(FOV * 0.5f);

  // 64 vertical columns (2 px wide each) -> fast DDA raycasting under 0.6 ms!
  for (int col = 0; col < 64; ++col) {
    const float camX = 2.0f * col / 64.0f - 1.0f;
    const float rayX = dirX + planeX * camX;
    const float rayY = dirY + planeY * camX;

    int mapX = static_cast<int>(floorf(px));
    int mapY = static_cast<int>(floorf(py));
    const float dDistX = fabsf(rayX) < 1e-5f ? 1e5f : fabsf(1.0f / rayX);
    const float dDistY = fabsf(rayY) < 1e-5f ? 1e5f : fabsf(1.0f / rayY);
    int stepX = rayX < 0 ? -1 : 1;
    int stepY = rayY < 0 ? -1 : 1;
    float sideX = rayX < 0 ? (px - mapX) * dDistX : (mapX + 1.0f - px) * dDistX;
    float sideY = rayY < 0 ? (py - mapY) * dDistY : (mapY + 1.0f - py) * dDistY;

    uint8_t hitTile = 1;
    int side = 0;
    for (int iter = 0; iter < 20; ++iter) {
      if (sideX < sideY) {
        sideX += dDistX;
        mapX += stepX;
        side = 0;
      } else {
        sideY += dDistY;
        mapY += stepY;
        side = 1;
      }
      hitTile = tileAt(mapX, mapY);
      if (hitTile != 0) break;
    }

    const float perp = fmaxf(0.15f, side == 0 ? sideX - dDistX : sideY - dDistY);
    zBuf[col] = perp;
    const int lineH = static_cast<int>(VIEW_H / perp);
    const int y0 = std::max(0, VIEW_H / 2 - lineH / 2);
    const int y1 = std::min(VIEW_H - 1, VIEW_H / 2 + lineH / 2);
    const int x = col * 2;

    // Wall outline + classic monochrome shading by side & tile type.
    display.drawPixel(x, y0, SSD1306_WHITE);
    display.drawPixel(x + 1, y0, SSD1306_WHITE);
    display.drawPixel(x, y1, SSD1306_WHITE);
    display.drawPixel(x + 1, y1, SSD1306_WHITE);
    if (hitTile == 4) {
      // Glowing striped exit door.
      for (int y = y0; y <= y1; y += 2) display.drawFastHLine(x, y, 2, SSD1306_WHITE);
    } else if (side == 0 && perp < 4.5f) {
      for (int y = y0; y <= y1; y += 2) display.drawPixel(x + ((y >> 1) & 1), y, SSD1306_WHITE);
    } else if (perp < 3.0f) {
      for (int y = y0; y <= y1; y += 3) display.drawPixel(x, y, SSD1306_WHITE);
    }
  }

  // Z-sorted sprites (enemies, barrels, pickups, fireballs).
  struct DrawItem {
    float x, y, dist;
    uint8_t kind;
    bool hurt;
    bool ball;
  };
  DrawItem list[MAX_ENTITIES + MAX_SHOTS];
  int count = 0;
  for (int i = 0; i < MAX_ENTITIES; ++i) {
    if (!ents[i].used || !ents[i].alive) continue;
    list[count++] = {ents[i].x, ents[i].y, hypotf(ents[i].x - px, ents[i].y - py), ents[i].kind, ents[i].hurtFor > 0,
                     false};
  }
  for (const Fireball &s : shots) {
    if (!s.live) continue;
    list[count++] = {s.x, s.y, hypotf(s.x - px, s.y - py), 0, false, true};
  }
  std::sort(list, list + count, [](const DrawItem &a, const DrawItem &b) { return a.dist > b.dist; });

  const float invDet = 1.0f / (planeX * dirY - dirX * planeY);
  for (int i = 0; i < count; ++i) {
    const float sx = list[i].x - px;
    const float sy = list[i].y - py;
    const float tx = invDet * (dirY * sx - dirX * sy);
    const float ty = invDet * (-planeY * sx + planeX * sy);
    if (ty <= 0.25f) continue;

    const int screenX = static_cast<int>(64.0f * (1.0f + tx / ty));
    const int col = screenX / 2;
    if (col < 0 || col >= 64 || ty >= zBuf[col]) continue;

    const int h = std::min(44, std::max(4, static_cast<int>((list[i].kind == ENT_BOSS ? 52.0f : 34.0f) / ty)));
    const int w = std::max(3, h * 2 / 3);
    const int cy = VIEW_H / 2 + (list[i].ball ? 0 : h / 10);
    if (list[i].ball) {
      display.fillCircle(screenX, cy, std::max(2, h / 5), SSD1306_WHITE);
    } else if (list[i].kind == ENT_BARREL) {
      display.fillRect(screenX - w / 3, cy, w * 2 / 3, h / 2, SSD1306_WHITE);
      display.drawFastHLine(screenX - w / 3, cy + h / 4, w * 2 / 3, SSD1306_BLACK);
    } else if (list[i].kind >= ENT_MEDKIT) {
      display.drawRect(screenX - w / 3, cy + h / 5, w * 2 / 3, h / 3, SSD1306_WHITE);
    } else {
      display.fillCircle(screenX, cy - h / 3, std::max(2, w / 3), SSD1306_WHITE);
      display.fillRect(screenX - w / 3, cy - h / 5, w * 2 / 3, h * 2 / 3, SSD1306_WHITE);
      if (!list[i].hurt) {
        display.drawPixel(screenX - 1, cy - h / 3, SSD1306_BLACK);
        display.drawPixel(screenX + 1, cy - h / 3, SSD1306_BLACK);
      }
    }
  }

  // Center crosshair + centered 1993 pump shotgun.
  display.drawFastHLine(61, VIEW_H / 2, 7, SSD1306_WHITE);
  display.drawFastVLine(64, VIEW_H / 2 - 3, 7, SSD1306_WHITE);
  const int gunY = VIEW_H - 13 + static_cast<int>(recoil * 6.0f + sinf(bobPhase) * 1.5f);
  display.fillRect(59, gunY, 10, 14, SSD1306_BLACK);
  display.drawRect(60, gunY, 8, 13, SSD1306_WHITE);
  display.fillRect(62, gunY + 2, 4, 11, SSD1306_WHITE);
  if (muzzleFlash > 0) {
    display.fillCircle(64, gunY - 3, plasmaFlash ? 7 : 5, SSD1306_WHITE);
  }

  // Classic 1993 bottom status bar (y = 48..63).
  display.fillRect(0, VIEW_H, OLED_WIDTH, OLED_HEIGHT - VIEW_H, SSD1306_BLACK);
  display.drawFastHLine(0, VIEW_H, OLED_WIDTH, SSD1306_WHITE);
  display.setCursor(2, 50);
  display.printf("HP %3d", static_cast<int>(health));
  display.setCursor(2, 57);
  display.printf("AR %3d", static_cast<int>(armor));

  // Mini Marine face in center box.
  display.drawRect(56, 49, 16, 14, SSD1306_WHITE);
  display.fillCircle(64, 56, 4, SSD1306_WHITE);
  display.drawPixel(62, 55, SSD1306_BLACK);
  display.drawPixel(66, 55, SSD1306_BLACK);
  display.drawFastHLine(62, damageFlash > 0 ? 59 : 58, 5, SSD1306_BLACK);

  display.setCursor(76, 50);
  display.printf("%s K%u", LEVELS[levelIdx].code, static_cast<unsigned>(kills));
  // Plasma charge bar at bottom right.
  display.drawRect(76, 58, 48, 5, SSD1306_WHITE);
  const int pw = static_cast<int>(lroundf(46.0f * plasmaCharge));
  if (pw > 0) display.fillRect(77, 59, pw, 3, SSD1306_WHITE);
}

void draw() {
  display.clearDisplay();
  switch (state) {
    case State::Title:
      printCentered("HELLGATE 93", 4, 2);
      printCentered("1ST-GEN 3D FPS", 24);
      if (bestScore) {
        char buf[24];
        snprintf(buf, sizeof(buf), "BEST %lu", static_cast<unsigned long>(bestScore));
        printCentered(buf, 37);
      }
      if ((frameCount / 12) & 1) printCentered("PRESS TO START", 52);
      break;
    case State::Help:
      printCentered("HOW TO PLAY", 0);
      display.drawFastHLine(28, 9, 72, SSD1306_WHITE);
      printCentered("TAP = FIRE SHOTGUN", 14);
      printCentered("HOLD = DODGE + PLASMA", 25);
      printCentered("SHOOT RED BARRELS!", 36);
      printCentered("CLEAR 3 LEVELS!", 46);
      if ((frameCount / 12) & 1) printCentered("PRESS TO START", 56);
      break;
    case State::Play:
      draw3DOled();
      break;
    case State::LevelClear:
      printCentered("LEVEL CLEAR!", 8, 2);
      printCentered(LEVELS[levelIdx].name, 28);
      printCentered("PRESS FOR NEXT MAP", 48);
      break;
    case State::Victory:
      printCentered("HELL CLEARED!", 4, 2);
      char vbuf[28];
      snprintf(vbuf, sizeof(vbuf), "SCORE %lu  KILLS %u", static_cast<unsigned long>(score),
               static_cast<unsigned>(kills));
      printCentered(vbuf, 28);
      if (stateTime > 1.0f && ((frameCount / 12) & 1)) printCentered("PRESS TO PLAY AGAIN", 50);
      break;
    case State::Dead:
      printCentered("YOU DIED", 6, 2);
      char dbuf[28];
      snprintf(dbuf, sizeof(dbuf), "SCORE %lu  KILLS %u", static_cast<unsigned long>(score),
               static_cast<unsigned>(kills));
      printCentered(dbuf, 28);
      if (stateTime > 1.0f && ((frameCount / 12) & 1)) printCentered("PRESS TO RETRY", 50);
      break;
  }
}

// ---------------- Big Screen ----------------

void describeGame(BigScreenLink::Message &out) {
  out.printf(R"(,"steer":1,"keys":"wasdqe","mapSize":%d,"levels":[)", MAP_SIZE);
  for (uint8_t l = 0; l < LEVEL_COUNT; ++l) {
    out.printf(R"(%s{"code":"%s","name":"%s","grid":")", l ? "," : "", LEVELS[l].code, LEVELS[l].name);
    for (int y = 0; y < MAP_SIZE; ++y) out.printf("%s", LEVELS[l].grid[y]);
    out.printf(R"("})");
  }
  out.printf("]");
}

void reportState() {
  if (!bigScreen.linked()) return;
  BigScreenLink::Message &out = bigScreen.state();
  out.printf(R"(,"st":%u,"in":%lu,"lv":%u,"x":%.2f,"y":%.2f,"a":%.3f,"bob":%.2f)", static_cast<unsigned>(state),
             static_cast<unsigned long>(stateTime * 1000.0f), static_cast<unsigned>(levelIdx), px, py, pang, bobPhase);
  out.printf(R"(,"hp":%d,"ar":%d,"pl":%.2f,"rc":%.2f,"mf":%.2f,"pf":%u,"hm":%.2f,"df":%.2f,"pk":%.2f,"gr":%.2f)",
             static_cast<int>(health), static_cast<int>(armor), plasmaCharge, recoil, muzzleFlash,
             plasmaFlash ? 1U : 0U, hitMarkerFor, damageFlash, pickupFlash, grinFor);
  out.printf(R"(,"kl":%u,"lk":%u,"le":%u,"sc":%lu,"bs":%lu,"nb":%u,"e":[)", static_cast<unsigned>(kills),
             static_cast<unsigned>(levelKills), static_cast<unsigned>(levelEnemies), static_cast<unsigned long>(score),
             static_cast<unsigned long>(bestScore), newBest ? 1U : 0U);
  bool first = true;
  for (int i = 0; i < MAX_ENTITIES; ++i) {
    const Entity &e = ents[i];
    if (!e.used) continue;
    if (!e.alive && e.deadFor > 0.65f) continue;
    out.printf("%s[%u,%.2f,%.2f,%d,%d,%u,%.2f]", first ? "" : ",", static_cast<unsigned>(e.kind), e.x, e.y,
               static_cast<int>(e.hp), static_cast<int>(e.maxHp), e.alive ? 1U : 0U,
               e.alive ? e.hurtFor : e.deadFor);
    first = false;
  }
  out.printf(R"(],"b":[)");
  first = true;
  for (const Fireball &s : shots) {
    if (!s.live) continue;
    out.printf("%s[%.2f,%.2f,%u]", first ? "" : ",", s.x, s.y, s.plasma ? 1U : 0U);
    first = false;
  }
  out.printf("]");
  bigScreen.sendState();
}

// ---------------- Main ----------------

void setup() {
  bigScreen.begin("hellgate-93", 1, describeGame);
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

  prefs.begin("hellgate93");
  bestScore = prefs.getUInt("best", 0);
  setState(State::Title);
  play(SFX_TITLE);
  Serial.println("Hellgate 93 ready");
}

void loop() {
  static uint32_t lastFrameAt = 0;
  updateSound();
  readButton();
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
