#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <algorithm>
#include <esp_system.h>

#include "big_screen.h"

// DOJO DUEL: a one-button fighting game. Two fighters face each other and trade
// punches and kicks, block, and let a special attack loose once its bar is full.
// Beat one rival after another, or let a second player take the other fighter
// from the computer's keyboard.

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

// ---------------- Rules ----------------
// Times are in seconds and places in pixels of the kit's screen. The times of a
// move fall between two frames, which are 33 ms apart, so that a move takes the
// same number of frames every time.

static constexpr float MAX_HEALTH = 100.0f;
static constexpr float FULL_CHARGE = 100.0f;
static constexpr float ROUND_SECONDS = 60.0f;
static constexpr uint8_t ROUNDS_TO_WIN = 2;
static constexpr float INTRO_SECONDS = 1.7f;

static constexpr float FLOOR_Y = 54.0f;
static constexpr float HOME_X[2] = {51.0f, 77.0f};
static constexpr float ENTRY_X[2] = {25.0f, 103.0f};
static constexpr float REACH = 32.0f;  // blows land when the fighters are no further apart
static constexpr float WALK_SPEED = 26.0f;

static constexpr float PUNCH_HITS_AT = 0.09f;
static constexpr float PUNCH_CHAINS_AT = 0.15f;  // a kick asked for during a punch starts here
static constexpr float PUNCH_ENDS_AT = 0.32f;
static constexpr float KICK_HITS_AT = 0.22f;
static constexpr float CHAINED_KICK_HITS_AT = 0.15f;
static constexpr float KICK_RECOVERY = 0.32f;
static constexpr float BLOCKED_KICK_RECOVERY = 0.58f;
static constexpr float UPPER_HITS_AT = 0.15f;
static constexpr float UPPER_RECOVERY = 0.36f;
static constexpr float BLOCKED_UPPER_RECOVERY = 0.54f;
static constexpr float DASH_HITS_AT = 0.14f;
static constexpr float DASH_ENDS_AT = 0.44f;
static constexpr float HALF_CHARGE = 50.0f;
static constexpr float SPECIAL_FIRES_AT = 0.45f;
static constexpr float SPECIAL_ENDS_AT = 0.95f;
static constexpr float BLAST_SPEED = 45.0f;
static constexpr float MEGA_BLAST_SPEED = 62.0f;
// A blow leaves its victim unable to act for a little less time than the attacker
// needs to strike again, so that every further blow can be blocked.
static constexpr float PUNCH_STUN = 0.29f;
static constexpr float KICK_STUN = 0.38f;
static constexpr float UPPER_STUN = 0.44f;
static constexpr float DASH_STUN = 0.44f;
static constexpr float BLOCK_STUN = 0.15f;
static constexpr float DOWN_SECONDS = 0.85f;
static constexpr float RISE_SECONDS = 0.40f;

static constexpr float PUNCH_DAMAGE = 6.0f;
static constexpr float KICK_DAMAGE = 11.0f;
static constexpr float UPPER_DAMAGE = 16.0f;
static constexpr float DASH_DAMAGE = 18.0f;
static constexpr float SPECIAL_DAMAGE = 26.0f;
static constexpr float MEGA_SPECIAL_DAMAGE = 38.0f;
static constexpr float BLOCKED_KICK_DAMAGE = 2.0f;
static constexpr float BLOCKED_UPPER_DAMAGE = 5.0f;
static constexpr float BLOCKED_DASH_DAMAGE = 6.0f;
static constexpr float BLOCKED_SPECIAL_DAMAGE = 8.0f;
static constexpr float BLOCKED_MEGA_DAMAGE = 14.0f;
static constexpr float COUNTER_DAMAGE = 6.0f;
static constexpr float STORM_BONUS_DAMAGE = 10.0f;

// What fills the special bar.
static constexpr float PUNCH_CHARGE = 10.0f;
static constexpr float KICK_CHARGE = 16.0f;
static constexpr float UPPER_CHARGE = 20.0f;
static constexpr float HURT_CHARGE = 8.0f;
static constexpr float BLOCK_CHARGE = 6.0f;
static constexpr float BLOCKED_CHARGE = 4.0f;
static constexpr float COUNTER_BONUS_CHARGE = 10.0f;

// Abilities unlocked one per match win in single-player mode.
enum AbilityBit : uint8_t {
  AB_UPPERCUT = 1 << 0,
  AB_COUNTER = 1 << 1,
  AB_DRAIN = 1 << 2,
  AB_FURY = 1 << 3,
  AB_MEGA = 1 << 4,
  AB_PHOENIX = 1 << 5,
  AB_STORM = 1 << 6,
};
static constexpr uint8_t MAX_ABILITIES = 7;

struct AbilityInfo {
  const char *name;
  const char *shortName;
  const char *oledTip;
  const char *screenTip;
};
static constexpr AbilityInfo ABILITIES[MAX_ABILITIES] = {
    {"UPPERCUT", "UPR", "TAP x3 / BTN2", "Tap x3, press E, or Button 2 (<50% bar)"},
    {"COUNTER", "CTR", "BLOCK ZAPS FOE", "Blocking shocks the rival for 6 dmg"},
    {"DRAIN", "DRN", "HITS HEAL YOU", "Every clean blow heals you"},
    {"FURY", "FRY", "+DMG & CHARGE", "+25% damage and +45% special charge"},
    {"MEGA BLAST", "MGA", "SUPER SPECIAL", "Huge high-speed special (38 dmg)"},
    {"PHOENIX", "PHX", "REVIVE 1x/RND", "Cheat death once per round with 35 HP + full bar"},
    {"SKY STORM", "STM", "3RD HIT ZAPS", "Every 3rd clean hit calls down sky lightning (+10 dmg)"},
};

// One button: down is the guard, a press shorter than TAP_SECONDS is a blow, and
// holding for SPECIAL_HOLD lets a full bar loose.
static constexpr float TAP_SECONDS = 0.20f;
static constexpr float SPECIAL_HOLD = 0.70f;
// A move asked for this long before the fighter is free still happens.
static constexpr float BUFFER_SECONDS = 0.20f;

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

// A random number from 0 up to 1.
static float chance() {
  return esp_random() * (1.0f / 4294967296.0f);
}

// The computer's fighters, easiest first. Whoever beats the last one meets it
// again, for as long as the run lasts.
struct Rival {
  const char *name;
  float pause;     // seconds between its moves, on average
  float guards;    // how often it chooses to guard rather than attack
  float blocks;    // how often it blocks a kick or a special that it sees coming
  float punishes;  // how often it hits back after blocking one
  float combos;    // how often it follows a punch with a kick
  float reacts;    // seconds it needs to react
};
static constexpr Rival RIVALS[] = {
    {"ROOKIE", 0.95f, 0.16f, 0.42f, 0.48f, 0.45f, 0.24f}, {"TORA", 0.76f, 0.24f, 0.58f, 0.65f, 0.62f, 0.20f},
    {"BRICK", 0.62f, 0.30f, 0.72f, 0.78f, 0.75f, 0.17f},  {"VIPER", 0.50f, 0.36f, 0.84f, 0.88f, 0.86f, 0.14f},
    {"MASTER", 0.40f, 0.40f, 0.92f, 0.95f, 0.92f, 0.11f}, {"SHOGUN", 0.33f, 0.44f, 0.96f, 0.98f, 0.96f, 0.09f},
};

// ---------------- Poses ----------------
// A fighter is eleven points joined by lines. A pose places them for a fighter
// that looks to the right: across and up from the spot between its feet. F is
// the arm and the leg nearer the rival, B the ones behind.

enum Joint : uint8_t { HEAD, NECK, HIP, ELBOW_F, HAND_F, ELBOW_B, HAND_B, KNEE_F, FOOT_F, KNEE_B, FOOT_B, JOINTS };

struct Pose {
  int8_t at[JOINTS][2];
};
//                              head      neck      hip      elbow F   hand F    elbow B   hand B    knee F   foot F   knee B   foot B
static constexpr Pose STAND = {{{3, 27}, {2, 22}, {0, 12}, {5, 17}, {8, 21}, {1, 16}, {5, 19}, {4, 6}, {6, 0}, {-3, 6}, {-6, 0}}};
static constexpr Pose STAND_LOW = {
    {{3, 26}, {2, 21}, {0, 11}, {5, 16}, {8, 20}, {1, 15}, {5, 18}, {5, 6}, {6, 0}, {-4, 6}, {-6, 0}}};
static constexpr Pose PUNCH_BACK = {
    {{2, 27}, {1, 22}, {0, 12}, {2, 18}, {6, 20}, {-1, 16}, {4, 19}, {4, 6}, {6, 0}, {-3, 6}, {-6, 0}}};
static constexpr Pose PUNCH_OUT = {
    {{6, 26}, {5, 22}, {2, 12}, {11, 22}, {18, 22}, {2, 17}, {6, 19}, {7, 6}, {8, 0}, {-2, 6}, {-6, 0}}};
static constexpr Pose KICK_UP = {
    {{-1, 27}, {-1, 22}, {0, 13}, {3, 17}, {6, 20}, {-4, 17}, {-1, 20}, {6, 13}, {5, 7}, {-1, 6}, {-2, 0}}};
static constexpr Pose KICK_OUT = {
    {{-3, 26}, {-2, 21}, {2, 13}, {2, 16}, {5, 19}, {-6, 17}, {-5, 21}, {9, 14}, {18, 16}, {0, 6}, {-1, 0}}};
static constexpr Pose GUARD = {
    {{0, 26}, {0, 21}, {-1, 11}, {6, 19}, {7, 26}, {4, 17}, {5, 24}, {4, 5}, {6, 0}, {-4, 5}, {-7, 0}}};
static constexpr Pose REEL = {
    {{-7, 25}, {-4, 21}, {-1, 12}, {1, 18}, {6, 22}, {-8, 17}, {-10, 21}, {3, 6}, {5, 0}, {-4, 6}, {-7, 0}}};
static constexpr Pose GATHER = {
    {{0, 25}, {-1, 20}, {-1, 10}, {2, 14}, {-3, 13}, {-6, 16}, {-4, 12}, {6, 5}, {7, 0}, {-5, 5}, {-8, 0}}};
static constexpr Pose THRUST = {
    {{7, 23}, {5, 19}, {1, 10}, {11, 19}, {17, 20}, {11, 17}, {17, 17}, {8, 5}, {9, 0}, {-4, 6}, {-8, 0}}};
static constexpr Pose FLOORED = {
    {{-16, 3}, {-12, 2}, {-2, 2}, {-9, 4}, {-5, 5}, {-10, 1}, {-6, 1}, {4, 6}, {9, 1}, {4, 2}, {10, 0}}};
static constexpr Pose CHEER = {
    {{0, 28}, {0, 23}, {0, 13}, {5, 25}, {6, 30}, {-5, 25}, {-6, 30}, {2, 6}, {3, 0}, {-2, 6}, {-3, 0}}};
static constexpr Pose SLUMP = {
    {{4, 24}, {2, 21}, {0, 12}, {3, 15}, {4, 10}, {0, 15}, {0, 10}, {2, 6}, {3, 0}, {-2, 6}, {-3, 0}}};
static constexpr Pose UPPER_LOW = {
    {{3, 21}, {2, 16}, {0, 8}, {4, 11}, {8, 10}, {-3, 13}, {-1, 16}, {6, 5}, {7, 0}, {-4, 5}, {-7, 0}}};
static constexpr Pose UPPER_HIGH = {
    {{4, 31}, {3, 26}, {1, 16}, {8, 30}, {11, 38}, {-3, 22}, {-5, 19}, {6, 11}, {6, 5}, {-2, 9}, {-4, 3}}};
static constexpr Pose DASH_LUNGE = {
    {{11, 22}, {8, 19}, {1, 11}, {15, 20}, {21, 21}, {-2, 16}, {-7, 17}, {9, 7}, {12, 1}, {-5, 6}, {-10, 0}}};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;

// ---------------- Sound ----------------

struct Note {
  uint16_t frequency;
  uint16_t ms;
};

static const Note SFX_TITLE[] = {{392, 120}, {523, 120}, {659, 120}, {784, 240}};
static const Note SFX_ROUND[] = {{523, 90}, {659, 90}, {784, 160}};
static const Note SFX_FIGHT[] = {{880, 260}};
static const Note SFX_PUNCH[] = {{196, 25}, {147, 35}};
static const Note SFX_KICK[] = {{165, 30}, {110, 55}};
static const Note SFX_UPPER[] = {{220, 30}, {330, 35}, {494, 55}};
static const Note SFX_BLOCK[] = {{1319, 20}, {988, 25}};
static const Note SFX_COUNTER[] = {{880, 25}, {1319, 30}, {1760, 45}};
static const Note SFX_SPECIAL[] = {{262, 60}, {392, 60}, {523, 60}, {784, 60}, {1047, 140}};
static const Note SFX_BLAST[] = {{131, 60}, {98, 80}, {65, 200}};
static const Note SFX_KO[] = {{392, 140}, {262, 140}, {131, 380}};
static const Note SFX_WIN[] = {{523, 100}, {659, 100}, {784, 100}, {1047, 300}};
static const Note SFX_LOSE[] = {{392, 160}, {330, 160}, {262, 160}, {196, 420}};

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
bool kitPress = false;
// Auto-detect physical Button 2 on any safe free GPIO wired to GND (e.g. D16).
static constexpr uint8_t BUTTON2_PINS[] = {2, 5, 12, 13, 14, 15, 16, 17, 18, 19, 25, 26, 27, 32, 33};
bool btn2Active[countOf(BUTTON2_PINS)] = {};
bool btn2Down[countOf(BUTTON2_PINS)] = {};
uint32_t btn2EdgeAt[countOf(BUTTON2_PINS)] = {};
int8_t detectedButton2Pin = -1;
bool button2Held = false;
bool kitPress2 = false;

#ifdef DUEL_DEBUG_HOOKS
// Stands in for a finger on the kit's button in tests.
bool testFinger = false;
#endif

void initButton2() {
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) pinMode(BUTTON2_PINS[i], INPUT_PULLUP);
  delay(8);
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) {
    bool high = true;
    for (int s = 0; s < 5; ++s) {
      if (digitalRead(BUTTON2_PINS[i]) != HIGH) high = false;
      delay(1);
    }
    btn2Active[i] = high;
  }
}

// Reports a press on its first edge, then ignores contact bounce for 25 ms.
void readButton() {
  static uint32_t edgeAt = 0;
  const uint32_t now = millis();
  bool down = digitalRead(PIN_BUTTON) == LOW;
#ifdef DUEL_DEBUG_HOOKS
  down = down || testFinger;
#endif
  if (down != buttonDown && now - edgeAt >= 25) {
    buttonDown = down;
    edgeAt = now;
    if (down) kitPress = true;
  }

  bool any2 = false;
  for (size_t i = 0; i < countOf(BUTTON2_PINS); ++i) {
    if (!btn2Active[i]) continue;
    const bool d2 = digitalRead(BUTTON2_PINS[i]) == LOW;
    if (d2 != btn2Down[i] && now - btn2EdgeAt[i] >= 25) {
      btn2Down[i] = d2;
      btn2EdgeAt[i] = now;
      if (d2) {
        if (detectedButton2Pin != static_cast<int8_t>(BUTTON2_PINS[i])) {
          detectedButton2Pin = static_cast<int8_t>(BUTTON2_PINS[i]);
          Serial.printf("Button 2 detected on GPIO %d\n", static_cast<int>(detectedButton2Pin));
        }
        kitPress2 = true;
      }
    }
    if (btn2Down[i]) any2 = true;
  }
  button2Held = any2;
}

// Shows the game in colour on a computer and takes its keys.
BigScreenLink bigScreen;

// ---------------- Fighters ----------------

enum class Act : uint8_t { Idle, Punch, Kick, Block, Hurt, Special, Down, Rise, Win, Lose, Uppercut, Dash };
enum : uint8_t { BLOW_NONE, BLOW_PUNCH, BLOW_KICK, BLOW_SPECIAL, BLOW_BLOCKED, BLOW_UPPER, BLOW_COUNTER, BLOW_DASH, BLOW_STORM };
enum : uint8_t { WANT_NONE, WANT_PUNCH, WANT_KICK, WANT_SPECIAL, WANT_UPPER, WANT_DASH };

// What a player, or the computer playing a fighter, asks for in one frame.
struct Commands {
  bool punch;
  bool kick;
  bool uppercut;
  bool dash;
  bool special;
  bool block;
};

struct Fighter {
  float health;
  float charge;
  float x;
  float shove;        // how far it is still to slide back from a blow
  Act act;
  float actTime;
  float stun;         // how long a Hurt lasts, or how much longer a blocked blow pins the guard
  bool struck;        // this move's blow has been dealt
  bool landed;        // ...and got through
  bool blocked;       // ...and met a guard
  bool chained;       // this kick follows a punch, so it comes out faster
  bool chainNext;     // a kick has been asked for during this punch
  uint8_t blow;       // the blow it deals this frame
  uint8_t wants;      // a move asked for a moment too early
  float wantsFor;
  uint8_t wins;
  uint8_t hurtCount;  // goes up with every blow that reaches it
  uint8_t hurtKind;   // what the last one was
  float joints[JOINTS][2];
  float from[JOINTS][2];
  const Pose *aim;
  float blendTime;
  float blendFor;
};

// What the computer keeps in mind while it plays a fighter.
struct Brain {
  float pause;       // until it next chooses a move
  float guardFor;    // how much longer it keeps its guard up
  float reactIn;     // until it answers what it has seen, or 0
  float reactGuard;  // how long that answer keeps the guard up
  Act seenAct;       // the rival's move it has already judged
  float seenTime;
  uint8_t seenHurts;
  bool follow;       // follow the punch with a kick if it gets through
  bool punished;
};

// The special attack on its way.
struct Blast {
  bool live;
  float x;
  float age;
  uint8_t owner;
  bool mega;
};

// A flash where a blow has just landed.
struct Spark {
  float x;
  float y;
  float left;
  bool guard;
};

enum class State : uint8_t { Title, Help, Intro, Fight, RoundEnd, MatchEnd };
enum : uint8_t { RESULT_NONE, RESULT_KO, RESULT_TIME };

State state = State::Title;
float stateTime = 0;
float gameClock = 0;
uint32_t frameCount = 0;

Fighter fighters[2];
Brain brains[2];
Blast blast;
Spark spark;

bool twoPlayers = false;
uint8_t stage = 0;  // which rival is next, counted from 0
uint8_t roundNumber = 1;
float timeLeft = ROUND_SECONDS;
uint8_t roundResult = RESULT_NONE;
int8_t roundWinner = -1;  // 0 or 1, or -1 for nobody
int8_t matchWinner = -1;
uint8_t runWins = 0;  // rivals beaten in a row
uint8_t bestWins = 0;
uint8_t playerAbilities = 0;  // bitmask of AbilityBit earned during this run
int8_t unlockedAbility = -1;  // ability index just gained on the current MatchEnd, or -1
bool phoenixUsed = false;
float phoenixFlash = 0;
uint8_t stormHits = 0;
float stormFlash = 0;
float stormX = 77.0f;
bool newBest = false;
bool saveRecords = true;
const char *banner = "";
float bannerFor = 0;
char roundText[20];

// What the two players ask for this frame, and whether either pressed anything.
Commands asked[2];
bool pressedOne = false;
bool pressedTwo = false;

// 1 for the left fighter, which looks right, and -1 for the right one.
static float toward(uint8_t side) {
  return side == 0 ? 1.0f : -1.0f;
}

bool hasAbility(uint8_t side, uint8_t bit) {
  return !twoPlayers && side == 0 && (playerAbilities & bit) != 0;
}

bool canUseUppercut(uint8_t side) {
  if (hasAbility(side, AB_UPPERCUT)) return true;
  // Tougher computer rivals (TORA+ or Round 2+) can also chain Uppercuts!
  return !twoPlayers && side == 1 && (stage >= 1 || roundNumber >= 2);
}

const Rival &rival(unsigned index) {
  return RIVALS[std::min<size_t>(index, countOf(RIVALS) - 1)];
}

// After round 1 the computer rival powers up even further: faster attacks,
// sharper blocks, and relentless combos and punishes.
Rival effectiveRival(unsigned index, uint8_t roundNum) {
  Rival skill = rival(index);
  if (roundNum <= 1) return skill;
  const uint8_t boost = roundNum >= 3 ? 2 : 1;
  skill.pause = fmaxf(0.24f, skill.pause * (boost == 1 ? 0.72f : 0.62f));
  skill.guards = fminf(0.48f, skill.guards + 0.06f * boost);
  skill.blocks = fminf(0.98f, skill.blocks + 0.14f * boost);
  skill.punishes = fminf(0.98f, skill.punishes + 0.14f * boost);
  skill.combos = fminf(0.98f, skill.combos + 0.14f * boost);
  skill.reacts = fmaxf(0.07f, skill.reacts * (boost == 1 ? 0.75f : 0.65f));
  return skill;
}

void setState(State next) {
  state = next;
  stateTime = 0;
}

void showBanner(const char *text, float seconds) {
  banner = text;
  bannerFor = seconds;
}

// Starts moving a fighter into a pose, to arrive after `seconds`.
void aimAt(Fighter &f, const Pose &pose, float seconds) {
  if (f.aim == &pose) return;
  memcpy(f.from, f.joints, sizeof(f.from));
  f.aim = &pose;
  f.blendTime = 0;
  f.blendFor = seconds;
}

void snapTo(Fighter &f, const Pose &pose) {
  f.aim = &pose;
  f.blendFor = 0;
  for (uint8_t j = 0; j < JOINTS; ++j) {
    f.joints[j][0] = f.from[j][0] = pose.at[j][0];
    f.joints[j][1] = f.from[j][1] = pose.at[j][1];
  }
}

void blend(Fighter &f, float dt) {
  f.blendTime += dt;
  float part = f.blendFor > 0 ? fminf(f.blendTime / f.blendFor, 1.0f) : 1.0f;
  // Quick at first and settling at the end.
  part = 1.0f - (1.0f - part) * (1.0f - part);
  for (uint8_t j = 0; j < JOINTS; ++j) {
    f.joints[j][0] = f.from[j][0] + (f.aim->at[j][0] - f.from[j][0]) * part;
    f.joints[j][1] = f.from[j][1] + (f.aim->at[j][1] - f.from[j][1]) * part;
  }
}

// The pose that goes with what a fighter is doing.
void choosePose(Fighter &f, uint8_t side) {
  switch (f.act) {
    case Act::Idle:
      // Both bob up and down, out of step with each other.
      aimAt(f, static_cast<int>((gameClock + side * 0.2f) / 0.4f) & 1 ? STAND_LOW : STAND, 0.35f);
      break;
    case Act::Punch:
      if (f.actTime < 0.04f) aimAt(f, PUNCH_BACK, 0.04f);
      else if (f.actTime < 0.20f) aimAt(f, PUNCH_OUT, 0.05f);
      else aimAt(f, STAND, 0.12f);
      break;
    case Act::Kick: {
      const float hitsAt = f.chained ? CHAINED_KICK_HITS_AT : KICK_HITS_AT;
      if (f.actTime < hitsAt - 0.07f) aimAt(f, KICK_UP, hitsAt - 0.07f);
      else if (f.actTime < hitsAt + 0.13f) aimAt(f, KICK_OUT, 0.06f);
      else aimAt(f, STAND, 0.18f);
      break;
    }
    case Act::Block:
      aimAt(f, GUARD, 0.06f);
      break;
    case Act::Hurt:
      if (f.actTime < 0.13f) aimAt(f, REEL, 0.05f);
      else aimAt(f, STAND, 0.16f);
      break;
    case Act::Special:
      if (f.actTime < SPECIAL_FIRES_AT) aimAt(f, GATHER, 0.2f);
      else if (f.actTime < SPECIAL_FIRES_AT + 0.3f) aimAt(f, THRUST, 0.05f);
      else aimAt(f, STAND, 0.2f);
      break;
    case Act::Down:
      aimAt(f, FLOORED, 0.28f);
      break;
    case Act::Rise:
      aimAt(f, STAND, RISE_SECONDS);
      break;
    case Act::Win:
      aimAt(f, CHEER, 0.3f);
      break;
    case Act::Lose:
      aimAt(f, SLUMP, 0.4f);
      break;
    case Act::Uppercut:
      if (f.actTime < 0.07f) aimAt(f, UPPER_LOW, 0.06f);
      else if (f.actTime < 0.32f) aimAt(f, UPPER_HIGH, 0.07f);
      else aimAt(f, STAND, 0.18f);
      break;
    case Act::Dash:
      if (f.actTime < 0.26f) aimAt(f, DASH_LUNGE, 0.05f);
      else aimAt(f, STAND, 0.16f);
      break;
  }
}

void begin(Fighter &f, Act act) {
  f.act = act;
  f.actTime = 0;
  f.stun = 0;
  f.struck = f.landed = f.blocked = f.chained = f.chainNext = false;
}

// Chooses what a fighter does next, now that it is free to act.
void recover(Fighter &f, uint8_t side, const Commands &orders) {
  const uint8_t wants = f.wants;
  f.wants = WANT_NONE;
  if (wants == WANT_SPECIAL && f.charge >= FULL_CHARGE) {
    begin(f, Act::Special);
    f.charge = 0;
    play(SFX_SPECIAL);
  } else if (wants == WANT_DASH && f.charge >= HALF_CHARGE) {
    begin(f, Act::Dash);
    f.charge = fmaxf(0.0f, f.charge - HALF_CHARGE);
    play(SFX_COUNTER);
  } else if (wants == WANT_UPPER && canUseUppercut(side)) {
    begin(f, Act::Uppercut);
  } else if (wants == WANT_KICK) {
    begin(f, Act::Kick);
  } else if (wants == WANT_PUNCH) {
    begin(f, Act::Punch);
  } else if (orders.block) {
    if (f.act != Act::Block) begin(f, Act::Block);
  } else if (f.act != Act::Idle) {
    begin(f, Act::Idle);
  }
}

// Moves a fighter's own move on by one frame. A blow that falls due is left in
// `blow` for the caller to deal, so that two blows in one frame both count.
void updateFighter(Fighter &f, uint8_t side, const Commands &orders, float dt) {
  f.actTime += dt;
  f.blow = BLOW_NONE;
  const bool canUpper = canUseUppercut(side);
  // A move asked for a moment too early is remembered for a short while.
  if (orders.special && f.charge >= FULL_CHARGE) {
    f.wants = WANT_SPECIAL;
    f.wantsFor = BUFFER_SECONDS;
  } else if (orders.dash && f.charge >= HALF_CHARGE) {
    f.wants = WANT_DASH;
    f.wantsFor = BUFFER_SECONDS;
  } else if (orders.uppercut && canUpper) {
    f.wants = WANT_UPPER;
    f.wantsFor = BUFFER_SECONDS;
  } else if (orders.kick) {
    f.wants = WANT_KICK;
    f.wantsFor = BUFFER_SECONDS;
  } else if (orders.punch) {
    f.wants = WANT_PUNCH;
    f.wantsFor = BUFFER_SECONDS;
  } else if (f.wants != WANT_NONE && (f.wantsFor -= dt) <= 0) {
    f.wants = WANT_NONE;
  }

  switch (f.act) {
    case Act::Idle:
      recover(f, side, orders);
      break;
    case Act::Block:
      if (f.stun > 0) f.stun -= dt;
      else recover(f, side, orders);
      break;
    case Act::Punch:
      if (!f.struck && f.actTime >= PUNCH_HITS_AT) {
        f.struck = true;
        f.blow = BLOW_PUNCH;
      }
      // Asking for another blow during a punch follows it with a kick.
      if (f.wants == WANT_PUNCH || f.wants == WANT_KICK) {
        f.chainNext = true;
        f.wants = WANT_NONE;
      }
      if (f.chainNext && f.actTime >= PUNCH_CHAINS_AT) {
        begin(f, Act::Kick);
        f.chained = true;
      } else if (f.actTime >= PUNCH_ENDS_AT) {
        recover(f, side, orders);
      }
      break;
    case Act::Kick: {
      const float hitsAt = f.chained ? CHAINED_KICK_HITS_AT : KICK_HITS_AT;
      if (!f.struck && f.actTime >= hitsAt) {
        f.struck = true;
        f.blow = BLOW_KICK;
      }
      // Chaining into an uppercut requires an explicit Uppercut / Button 2 command (or bot combo).
      if (canUpper && f.wants == WANT_UPPER) {
        f.chainNext = true;
        f.wants = WANT_NONE;
      }
      if (f.chainNext && f.actTime >= hitsAt + 0.08f) {
        begin(f, Act::Uppercut);
        f.chained = true;
      } else if (f.actTime >= hitsAt + (f.blocked ? BLOCKED_KICK_RECOVERY : KICK_RECOVERY)) {
        // A kick that met a guard leaves the kicker open for longer.
        recover(f, side, orders);
      }
      break;
    }
    case Act::Uppercut:
      if (!f.struck && f.actTime >= UPPER_HITS_AT) {
        f.struck = true;
        f.blow = BLOW_UPPER;
      }
      if (f.actTime >= UPPER_HITS_AT + (f.blocked ? BLOCKED_UPPER_RECOVERY : UPPER_RECOVERY)) {
        recover(f, side, orders);
      }
      break;
    case Act::Dash:
      if (!f.struck && f.actTime >= DASH_HITS_AT) {
        f.struck = true;
        f.blow = BLOW_DASH;
      }
      if (f.actTime >= DASH_ENDS_AT) recover(f, side, orders);
      break;
    case Act::Hurt:
      if (f.actTime >= f.stun) recover(f, side, orders);
      break;
    case Act::Special:
      if (!f.struck && f.actTime >= SPECIAL_FIRES_AT) {
        f.struck = true;
        f.blow = BLOW_SPECIAL;
      }
      if (f.actTime >= SPECIAL_ENDS_AT) recover(f, side, orders);
      break;
    case Act::Down:
      if (f.health > 0 && f.actTime >= DOWN_SECONDS) begin(f, Act::Rise);
      break;
    case Act::Rise:
      if (f.actTime >= RISE_SECONDS) recover(f, side, orders);
      break;
    case Act::Win:
    case Act::Lose:
      break;
  }
}

// Nothing reaches a fighter in the middle of its special, on the floor or getting up.
bool untouchable(const Fighter &f) {
  return f.act == Act::Special || f.act == Act::Down || f.act == Act::Rise || f.act == Act::Win ||
         f.act == Act::Lose;
}

// Deals the blow of the fighter on `side` to the other one. `guarded` says
// whether that one had its guard up.
void land(uint8_t side, uint8_t blow, bool guarded, bool megaBlast = false) {
  Fighter &from = fighters[side];
  Fighter &to = fighters[side ^ 1];
  if (untouchable(to)) return;
  if (blow != BLOW_SPECIAL && blow != BLOW_DASH && fabsf(from.x - to.x) > REACH) return;

  const float dmgMult = hasAbility(side, AB_FURY) ? 1.25f : 1.0f;
  const float fromChargeMult = hasAbility(side, AB_FURY) ? 1.45f : 1.0f;
  const float toChargeMult = hasAbility(side ^ 1, AB_FURY) ? 1.45f : 1.0f;

  ++to.hurtCount;
  spark.x = (blow == BLOW_SPECIAL || blow == BLOW_DASH) ? to.x : from.x + toward(side) * 17.0f;
  spark.y = FLOOR_Y - (blow == BLOW_KICK ? 16.0f : blow == BLOW_UPPER ? 27.0f : 21.0f);
  spark.left = 0.1f;
  spark.guard = guarded;
  if (guarded) {
    from.blocked = true;
    from.charge += BLOCKED_CHARGE * fromChargeMult;
    to.charge += BLOCK_CHARGE * toChargeMult;
    const float chip = blow == BLOW_KICK      ? BLOCKED_KICK_DAMAGE
                       : blow == BLOW_UPPER   ? BLOCKED_UPPER_DAMAGE
                       : blow == BLOW_DASH    ? BLOCKED_DASH_DAMAGE
                       : blow == BLOW_SPECIAL ? (megaBlast ? BLOCKED_MEGA_DAMAGE : BLOCKED_SPECIAL_DAMAGE)
                                              : 0.0f;
    to.health -= chip * dmgMult;
    to.stun = BLOCK_STUN;
    to.shove += blow == BLOW_PUNCH ? 1.5f : blow == BLOW_KICK ? 3.0f : blow == BLOW_UPPER ? 4.5f : blow == BLOW_DASH ? 6.5f : megaBlast ? 9.0f : 6.0f;
    to.hurtKind = BLOW_BLOCKED;
    if (hasAbility(side ^ 1, AB_COUNTER)) {
      to.charge += COUNTER_BONUS_CHARGE * toChargeMult;
      if (!untouchable(from)) {
        from.health = fmaxf(from.health - COUNTER_DAMAGE, 0);
        from.shove += 5.5f;
        ++from.hurtCount;
        from.hurtKind = BLOW_COUNTER;
        begin(from, Act::Hurt);
        from.stun = 0.30f;
        play(SFX_COUNTER);
      } else {
        play(SFX_BLOCK);
      }
    } else {
      play(SFX_BLOCK);
    }
  } else {
    from.landed = true;
    float heal = 0;
    if (blow == BLOW_PUNCH) {
      to.health -= PUNCH_DAMAGE * dmgMult;
      from.charge += PUNCH_CHARGE * fromChargeMult;
      heal = 3.0f;
      play(SFX_PUNCH);
    } else if (blow == BLOW_KICK) {
      to.health -= KICK_DAMAGE * dmgMult;
      from.charge += KICK_CHARGE * fromChargeMult;
      heal = 5.0f;
      play(SFX_KICK);
    } else if (blow == BLOW_UPPER) {
      to.health -= UPPER_DAMAGE * dmgMult;
      from.charge += UPPER_CHARGE * fromChargeMult;
      heal = 7.0f;
      play(SFX_UPPER);
    } else if (blow == BLOW_DASH) {
      to.health -= DASH_DAMAGE * dmgMult;
      heal = 6.0f;
      play(SFX_COUNTER);
    } else {
      to.health -= (megaBlast ? MEGA_SPECIAL_DAMAGE : SPECIAL_DAMAGE) * dmgMult;
      heal = 10.0f;
      play(SFX_BLAST);
    }
    if (hasAbility(side, AB_DRAIN) && from.health > 0) {
      from.health = fminf(from.health + heal, MAX_HEALTH);
    }
    // Sky Storm ability: every 3rd clean blow calls down a thunderbolt!
    if (hasAbility(side, AB_STORM)) {
      ++stormHits;
      if (stormHits >= 3) {
        stormHits = 0;
        to.health -= STORM_BONUS_DAMAGE * dmgMult;
        stormFlash = 0.36f;
        stormX = to.x;
        to.hurtKind = BLOW_STORM;
        play(SFX_COUNTER);
      }
    }
    to.charge += HURT_CHARGE * toChargeMult;
    // The special knocks its victim off its feet.
    begin(to, blow == BLOW_SPECIAL ? Act::Down : Act::Hurt);
    to.stun = blow == BLOW_PUNCH ? PUNCH_STUN : blow == BLOW_UPPER ? UPPER_STUN : blow == BLOW_DASH ? DASH_STUN : KICK_STUN;
    to.shove += blow == BLOW_PUNCH ? 2.5f : blow == BLOW_KICK ? 5.0f : blow == BLOW_UPPER ? 9.0f : blow == BLOW_DASH ? 11.0f : megaBlast ? 18.0f : 14.0f;
    if (to.hurtKind != BLOW_STORM) to.hurtKind = blow;
  }
  from.charge = fminf(from.charge, FULL_CHARGE);
  to.charge = fminf(to.charge, FULL_CHARGE);
  to.health = fmaxf(to.health, 0);
}

// Slides a fighter back from a blow, then walks it back to its place.
void moveFighter(Fighter &f, uint8_t side, float dt) {
  if (f.shove > 0) {
    const float step = fminf(f.shove, 70.0f * dt);
    f.shove -= step;
    f.x -= toward(side) * step;
  } else if (f.act != Act::Hurt && f.act != Act::Down) {
    f.x = approach(f.x, HOME_X[side], WALK_SPEED * dt);
  }
}

void moveBlast(float dt) {
  if (!blast.live) return;
  const float way = toward(blast.owner);
  const Fighter &target = fighters[blast.owner ^ 1];
  blast.age += dt;
  blast.x += way * (blast.mega ? MEGA_BLAST_SPEED : BLAST_SPEED) * dt;
  const float gap = (target.x - blast.x) * way;
  if (gap <= 1.0f && !untouchable(target)) {
    land(blast.owner, BLOW_SPECIAL, target.act == Act::Block, blast.mega);
    blast.live = false;
  } else if (gap < -12.0f || blast.age > 0.8f) {
    blast.live = false;
  }
}

// ---------------- The computer's fighter ----------------

// Chooses what the computer's fighter on `side` asks for this frame.
Commands think(uint8_t side, float dt) {
  const Fighter &me = fighters[side];
  const Fighter &foe = fighters[side ^ 1];
  Brain &brain = brains[side];
  const Rival skill = side == 1 ? effectiveRival(stage, roundNumber) : rival(stage);
  const bool harder = side == 1 && roundNumber >= 2;
  Commands orders = {};

  // Each move of the rival is judged once, when it starts.
  const bool fresh = foe.act != brain.seenAct || foe.actTime < brain.seenTime;
  brain.seenAct = foe.act;
  brain.seenTime = foe.actTime;
  if (fresh) {
    brain.punished = false;
    // A kick, uppercut, dash or special takes long enough to be seen coming.
    const bool special = foe.act == Act::Special;
    const bool heavy = (foe.act == Act::Kick && !foe.chained) || foe.act == Act::Uppercut || foe.act == Act::Dash;
    if ((special || heavy) && chance() < skill.blocks + (special ? 0.12f : 0.0f)) {
      brain.reactIn = skill.reacts * (0.75f + 0.35f * chance());
      brain.reactGuard = special ? 0.9f : 0.45f;
    }
  }
  if (brain.reactIn > 0 && (brain.reactIn -= dt) <= 0) brain.guardFor = fmaxf(brain.guardFor, brain.reactGuard);

  // After taking a blow it may cover up.
  if (brain.seenHurts != me.hurtCount) {
    brain.seenHurts = me.hurtCount;
    if (me.act == Act::Hurt && chance() < skill.guards + 0.32f) brain.guardFor = fmaxf(brain.guardFor, me.stun + 0.28f);
  }

  // A kick or uppercut that bounced off its guard leaves the rival open.
  if (foe.blocked && !brain.punished && (foe.act == Act::Kick || foe.act == Act::Uppercut) && me.act == Act::Block &&
      me.stun <= 0) {
    brain.punished = true;
    if (chance() < skill.punishes) {
      brain.guardFor = 0;
      brain.follow = true;
      orders.punch = true;
      return orders;
    }
  }

  // A punch that got through chains into kick, and tougher bots chain into Uppercut!
  if (me.act == Act::Punch && me.struck && brain.follow) {
    brain.follow = false;
    if (me.landed) orders.punch = true;
  } else if (me.act == Act::Kick && me.struck && me.landed && canUseUppercut(side) && chance() < skill.combos * 0.65f) {
    orders.uppercut = true;
  }

  if (brain.guardFor > 0) {
    brain.guardFor -= dt;
    orders.block = true;
  } else if ((me.act == Act::Idle || me.act == Act::Block) && (brain.pause -= dt) <= 0) {
    brain.pause = skill.pause * (0.45f + 0.9f * chance());
    if (untouchable(foe)) {
      // Wait for the rival to become vulnerable.
    } else if (me.charge >= FULL_CHARGE && chance() < (harder ? 0.90f : 0.72f)) {
      orders.special = true;
    } else if (me.charge >= HALF_CHARGE && (stage >= 2 || harder) && chance() < (harder ? 0.36f : 0.24f)) {
      orders.dash = true;
    } else if (fabsf(me.x - foe.x) > REACH) {
      // Closing distance.
    } else if (chance() < skill.guards) {
      brain.guardFor = 0.30f + 0.55f * chance();
      orders.block = true;
    } else if (chance() < (harder ? 0.24f : 0.20f)) {
      orders.kick = true;
    } else {
      orders.punch = true;
      brain.follow = chance() < skill.combos;
    }
  }
  return orders;
}

// ---------------- The players ----------------

// Works out what the two players ask for this frame.
void readPlayers(float dt) {
  static bool wasHeld = false;
  static float heldFor = 0;
  asked[0] = asked[1] = Commands{};

  // Button 1 (left, GPIO 4): down = pure guard (never fires specials), short tap = punch/kick.
  const bool screenPress = bigScreen.takePress();
  const bool pressed = kitPress || screenPress;
  kitPress = false;
  const bool pressedB2 = kitPress2;
  kitPress2 = false;
  const bool held = buttonDown || bigScreen.buttonDown();
  if (held) {
    heldFor = wasHeld ? heldFor + dt : 0;
    asked[0].block = true;
  } else if (wasHeld ? heldFor < TAP_SECONDS : pressed) {
    asked[0].punch = true;
  }
  wasHeld = held;
  pressedOne = pressed;
  pressedTwo = false;

  // Physical Button 2: fires 100% Ultimate Special, 50% Lightning Dash, or Uppercut/Kick!
  if (pressedB2) {
    if (state == State::Fight) {
      if (fighters[0].charge >= FULL_CHARGE) asked[0].special = true;
      else if (fighters[0].charge >= HALF_CHARGE) asked[0].dash = true;
      else if (canUseUppercut(0)) asked[0].uppercut = true;
      else asked[0].kick = true;
    }
  }

  // Keys on the computer: A S D W Q E (P1), J K L I U (P2).
  while (const char key = bigScreen.takeKey()) {
    switch (key) {
      case 'a':
        asked[0].punch = true;
        break;
      case 's':
        asked[0].kick = true;
        break;
      case 'e':
        asked[0].uppercut = true;
        break;
      case 'q':
        asked[0].dash = true;
        break;
      case 'w':
        asked[0].special = true;
        break;
      case 'j':
        asked[1].punch = true;
        break;
      case 'k':
        asked[1].kick = true;
        break;
      case 'u':
        asked[1].dash = true;
        break;
      case 'i':
        asked[1].special = true;
        break;
    }
    if (key == 'a' || key == 's' || key == 'd' || key == 'w' || key == 'e' || key == 'q') pressedOne = true;
    else pressedTwo = true;
  }
  if (bigScreen.keyHeld('d')) asked[0].block = true;
  if (bigScreen.keyHeld('l')) asked[1].block = true;
}

// ---------------- Rounds and matches ----------------

#ifdef DUEL_DEBUG_HOOKS
bool autopilot = false;  // the computer plays the left fighter too
bool dummy = false;      // the right fighter only does what a test orders
Commands forced = {};
#endif

void resetFighter(Fighter &f, float x) {
  f.health = MAX_HEALTH;
  f.x = x;
  f.shove = 0;
  f.blow = BLOW_NONE;
  f.wants = WANT_NONE;
  begin(f, Act::Idle);
  snapTo(f, STAND);
}

// The fighters walk in from the sides while the round is announced.
void startRound() {
  for (uint8_t side = 0; side < 2; ++side) {
    resetFighter(fighters[side], ENTRY_X[side]);
    brains[side] = Brain{};
    brains[side].pause = 0.5f;
    brains[side].seenHurts = fighters[side].hurtCount;
  }
  blast.live = false;
  spark.left = 0;
  phoenixUsed = false;
  phoenixFlash = 0;
  stormHits = 0;
  stormFlash = 0;
  timeLeft = ROUND_SECONDS;
  roundResult = RESULT_NONE;
  roundWinner = -1;
  snprintf(roundText, sizeof(roundText), "ROUND %u", static_cast<unsigned>(roundNumber));
  showBanner(roundText, 1.1f);
  setState(State::Intro);
  play(SFX_ROUND);
}

void startMatch(bool withSecondPlayer) {
  twoPlayers = withSecondPlayer;
  if (twoPlayers) playerAbilities = 0;
  unlockedAbility = -1;
  for (Fighter &f : fighters) {
    f.wins = 0;
    f.charge = 0;
  }
  roundNumber = 1;
  matchWinner = -1;
  newBest = false;
  startRound();
}

void showTitle() {
  twoPlayers = false;
  stage = 0;
  runWins = 0;
  playerAbilities = 0;
  unlockedAbility = -1;
  for (uint8_t side = 0; side < 2; ++side) {
    resetFighter(fighters[side], HOME_X[side]);
    fighters[side].wins = 0;
    fighters[side].charge = 0;
  }
  blast.live = false;
  bannerFor = 0;
  setState(State::Title);
}

void endRound(uint8_t result, int8_t winner) {
  roundResult = result;
  roundWinner = winner;
  if (winner >= 0) ++fighters[winner].wins;
  blast.live = false;
  showBanner(result == RESULT_KO ? "K.O." : "TIME UP", 1.6f);
  play(SFX_KO);
  setState(State::RoundEnd);
}

void fight(float dt) {
  timeLeft = fmaxf(0, timeLeft - dt);
  Commands orders[2] = {asked[0], twoPlayers ? asked[1] : think(1, dt)};
#ifdef DUEL_DEBUG_HOOKS
  if (autopilot) orders[0] = think(0, dt);
  if (dummy && !twoPlayers) {
    orders[1] = forced;
    forced.punch = forced.kick = forced.uppercut = forced.special = false;
  }
#endif
  for (uint8_t side = 0; side < 2; ++side) updateFighter(fighters[side], side, orders[side], dt);

  // Both blows of one frame are dealt, so that neither side wins a tie.
  const bool guarded[2] = {fighters[0].act == Act::Block, fighters[1].act == Act::Block};
  const uint8_t blows[2] = {fighters[0].blow, fighters[1].blow};
  moveBlast(dt);
  for (uint8_t side = 0; side < 2; ++side) {
    if (blows[side] == BLOW_SPECIAL) {
      // The special leaves the hands and takes a moment to arrive.
      blast = {true, fighters[side].x + toward(side) * 17.0f, 0, side, hasAbility(side, AB_MEGA)};
    } else if (blows[side] != BLOW_NONE) {
      land(side, blows[side], guarded[side ^ 1]);
    }
  }
  for (uint8_t side = 0; side < 2; ++side) moveFighter(fighters[side], side, dt);

  // Phoenix Second Wind: once per round, cheat death with 35 HP + full Special bar!
  if (fighters[0].health <= 0 && hasAbility(0, AB_PHOENIX) && !phoenixUsed) {
    phoenixUsed = true;
    phoenixFlash = 0.85f;
    fighters[0].health = 35.0f;
    fighters[0].charge = FULL_CHARGE;
    begin(fighters[0], Act::Idle);
    fighters[1].shove += 10.0f;
    showBanner("PHOENIX!", 1.0f);
    play(SFX_SPECIAL);
  }

  const bool out[2] = {fighters[0].health <= 0, fighters[1].health <= 0};
  if (out[0] || out[1]) {
    for (uint8_t side = 0; side < 2; ++side) {
      if (out[side] && fighters[side].act != Act::Down) begin(fighters[side], Act::Down);
    }
    endRound(RESULT_KO, out[0] && out[1] ? -1 : out[0] ? 1 : 0);
  } else if (timeLeft <= 0) {
    const float lead = fighters[0].health - fighters[1].health;
    endRound(RESULT_TIME, lead > 0 ? 0 : lead < 0 ? 1 : -1);
  }
}

void afterRound(float dt) {
  static const Commands nothing = {};
  for (uint8_t side = 0; side < 2; ++side) {
    Fighter &f = fighters[side];
    // Whatever a fighter was doing runs out, without hurting anyone.
    updateFighter(f, side, nothing, dt);
    moveFighter(f, side, dt);
    if (stateTime >= 0.7f && f.act == Act::Idle) {
      if (roundWinner == side) begin(f, Act::Win);
      else if (roundResult == RESULT_TIME) begin(f, Act::Lose);
    }
  }
  if (stateTime < 2.6f) return;

  int8_t champion = -1;
  for (int8_t side = 0; side < 2; ++side) {
    if (fighters[side].wins >= ROUNDS_TO_WIN) champion = side;
  }
  if (champion < 0) {
    ++roundNumber;
    startRound();
    return;
  }
  matchWinner = champion;
  unlockedAbility = -1;
  if (!twoPlayers && champion == 0) {
    if (runWins < UINT8_MAX) ++runWins;
    for (uint8_t i = 0; i < MAX_ABILITIES; ++i) {
      const uint8_t bit = static_cast<uint8_t>(1U << i);
      if ((playerAbilities & bit) == 0) {
        playerAbilities |= bit;
        unlockedAbility = static_cast<int8_t>(i);
        break;
      }
    }
    newBest = runWins > bestWins;
    if (newBest && saveRecords) {
      bestWins = runWins;
      prefs.putUChar("best", bestWins);
    }
  }
  if (twoPlayers || champion == 0) play(SFX_WIN);
  else play(SFX_LOSE);
  setState(State::MatchEnd);
}

// Moves the whole game on by one frame.
void step(float dt) {
  stateTime += dt;
  gameClock += dt;
  bannerFor = fmaxf(0, bannerFor - dt);
  spark.left = fmaxf(0, spark.left - dt);
  phoenixFlash = fmaxf(0, phoenixFlash - dt);
  stormFlash = fmaxf(0, stormFlash - dt);

  if (pressedTwo && !twoPlayers) {
    // A second player takes over the right fighter by pressing any of its keys.
    startMatch(true);
  } else {
    switch (state) {
      case State::Title:
        if (pressedOne) setState(State::Help);
        break;
      case State::Help:
        if (pressedOne && stateTime > 0.3f) startMatch(false);
        break;
      case State::Intro:
        for (uint8_t side = 0; side < 2; ++side) {
          fighters[side].x = approach(fighters[side].x, HOME_X[side], WALK_SPEED * dt);
        }
        if (stateTime >= INTRO_SECONDS) {
          setState(State::Fight);
          showBanner("FIGHT!", 0.6f);
          play(SFX_FIGHT);
        }
        break;
      case State::Fight:
        fight(dt);
        break;
      case State::RoundEnd:
        afterRound(dt);
        break;
      case State::MatchEnd:
        if ((pressedOne || pressedTwo) && stateTime > 1.2f) {
          if (twoPlayers && pressedTwo) {
            // The second player asks for a rematch; the first one goes back to the title.
            startMatch(true);
          } else if (!twoPlayers && matchWinner == 0) {
            if (stage < UINT8_MAX) ++stage;
            startMatch(false);
          } else {
            showTitle();
          }
        } else if (stateTime > 30.0f) {
          showTitle();
        }
        break;
    }
  }
  for (uint8_t side = 0; side < 2; ++side) {
    choosePose(fighters[side], side);
    blend(fighters[side], dt);
  }
}

// ---------------- Drawing ----------------

static constexpr int BAR_WIDTH = 53;

void printCentered(const char *text, int y, uint8_t size = 1) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
  display.setTextSize(1);
}

// A line `width` pixels thick.
void limb(int x0, int y0, int x1, int y1, int width, uint16_t colour) {
  const bool steep = abs(y1 - y0) > abs(x1 - x0);
  for (int i = 0; i < width; ++i) {
    const int shift = i - width / 2;
    if (steep) display.drawLine(x0 + shift, y0, x1 + shift, y1, colour);
    else display.drawLine(x0, y0 + shift, x1, y1 + shift, colour);
  }
}

void drawFighter(const Fighter &f, uint8_t side) {
  int px[JOINTS];
  int py[JOINTS];
  for (uint8_t j = 0; j < JOINTS; ++j) {
    px[j] = roundToInt(f.x + toward(side) * f.joints[j][0]);
    py[j] = roundToInt(FLOOR_Y - f.joints[j][1]);
  }
  const auto bone = [&px, &py](Joint a, Joint b, int width, uint16_t colour) {
    limb(px[a], py[a], px[b], py[b], width, colour);
  };
  const int toes = side == 0 ? 0 : -2;

  // The far arm and leg first, so that the near ones are drawn over them.
  bone(NECK, ELBOW_B, 1, SSD1306_WHITE);
  bone(ELBOW_B, HAND_B, 1, SSD1306_WHITE);
  display.fillRect(px[HAND_B] - 1, py[HAND_B] - 1, 2, 2, SSD1306_WHITE);
  bone(HIP, KNEE_B, 2, SSD1306_WHITE);
  bone(KNEE_B, FOOT_B, 2, SSD1306_WHITE);
  display.fillRect(px[FOOT_B] + toes, py[FOOT_B] - 1, 3, 2, SSD1306_WHITE);
  bone(NECK, HIP, 3, SSD1306_WHITE);
  display.fillCircle(px[HEAD], py[HEAD], 3, SSD1306_WHITE);
  // The right-hand fighter has a hollow head, to tell the two apart.
  if (side == 1) display.fillCircle(px[HEAD], py[HEAD], 1, SSD1306_BLACK);
  bone(HIP, KNEE_F, 2, SSD1306_WHITE);
  bone(KNEE_F, FOOT_F, 2, SSD1306_WHITE);
  display.fillRect(px[FOOT_F] + toes, py[FOOT_F] - 1, 3, 2, SSD1306_WHITE);
  // A dark edge keeps the near arm visible in front of the body.
  bone(NECK, ELBOW_F, 4, SSD1306_BLACK);
  bone(ELBOW_F, HAND_F, 4, SSD1306_BLACK);
  bone(NECK, ELBOW_F, 2, SSD1306_WHITE);
  bone(ELBOW_F, HAND_F, 2, SSD1306_WHITE);
  display.fillRect(px[HAND_F] - 1, py[HAND_F] - 1, 3, 3, SSD1306_WHITE);
}

void drawArena() {
  display.drawFastHLine(0, roundToInt(FLOOR_Y) + 1, OLED_WIDTH, SSD1306_WHITE);
  for (uint8_t side = 0; side < 2; ++side) drawFighter(fighters[side], side);
}

void drawHud() {
  static constexpr int SP_WIDTH = 52;
  for (uint8_t side = 0; side < 2; ++side) {
    const Fighter &f = fighters[side];
    const int left = side == 0 ? 0 : OLED_WIDTH - BAR_WIDTH;
    // Health bar at the top; what is left stays next to the clock.
    display.drawRect(left, 0, BAR_WIDTH, 6, SSD1306_WHITE);
    const int health = roundToInt((BAR_WIDTH - 2) * f.health / MAX_HEALTH);
    display.fillRect(side == 0 ? left + BAR_WIDTH - 1 - health : left + 1, 1, health, 4, SSD1306_WHITE);
    // One mark for each round won, just under the health bar.
    for (uint8_t i = 0; i < ROUNDS_TO_WIN; ++i) {
      const int x = side == 0 ? BAR_WIDTH - 3 - i * 5 : left + i * 5;
      if (i < f.wins) display.fillRect(x, 7, 3, 3, SSD1306_WHITE);
      else display.drawRect(x, 7, 3, 3, SSD1306_WHITE);
    }
    // Separate special ability bar along the bottom of the screen, below the floor.
    const int spLeft = side == 0 ? 0 : OLED_WIDTH - SP_WIDTH;
    const int charge = roundToInt((SP_WIDTH - 2) * f.charge / FULL_CHARGE);
    display.drawRect(spLeft, 58, SP_WIDTH, 6, SSD1306_WHITE);
    if (f.charge < FULL_CHARGE || (frameCount & 2)) {
      display.fillRect(side == 0 ? spLeft + 1 : spLeft + SP_WIDTH - 1 - charge, 59, charge, 4, SSD1306_WHITE);
    }
  }
  // Tiny dots under the left bar show how many abilities the player has unlocked.
  if (!twoPlayers) {
    for (uint8_t i = 0; i < MAX_ABILITIES; ++i) {
      if (playerAbilities & (1U << i)) display.fillRect(1 + i * 4, 8, 2, 2, SSD1306_WHITE);
    }
    // A small + mark on the right shows the bot powered up after round 1.
    if (roundNumber >= 2) {
      display.drawFastHLine(OLED_WIDTH - 4, 8, 3, SSD1306_WHITE);
      display.drawFastVLine(OLED_WIDTH - 3, 7, 3, SSD1306_WHITE);
    }
  }
  char text[12];
  snprintf(text, sizeof(text), "%02d", static_cast<int>(ceilf(timeLeft)));
  display.setCursor((OLED_WIDTH - 12) / 2, 0);
  display.print(text);
  display.setCursor((OLED_WIDTH - 12) / 2, 57);
  display.print("SP");
}

const char *resultText() {
  if (roundWinner < 0) return "DRAW";
  if (twoPlayers) return roundWinner == 0 ? "P1 WINS" : "P2 WINS";
  return roundWinner == 0 ? "YOU WIN" : "YOU LOSE";
}

// The words shown over the fight, if any.
const char *bannerText() {
  if (bannerFor > 0) return banner;
  if (state == State::RoundEnd && stateTime >= 1.6f) return resultText();
  return "";
}

void drawFight() {
  drawHud();
  const char *text = bannerText();
  if (text[0]) {
    const int width = static_cast<int>(strlen(text)) * 12;
    display.fillRect((OLED_WIDTH - width) / 2 - 2, 14, width + 3, 17, SSD1306_BLACK);
    printCentered(text, 15, 2);
  }
  drawArena();

  for (uint8_t side = 0; side < 2; ++side) {
    const Fighter &f = fighters[side];
    if (f.act == Act::Uppercut && f.actTime >= 0.07f && f.actTime <= 0.28f) {
      const int x = roundToInt(f.x + toward(side) * f.joints[HAND_F][0]);
      const int y = roundToInt(FLOOR_Y - f.joints[HAND_F][1]);
      display.drawCircle(x, y, 3, SSD1306_WHITE);
    }
    if (f.act == Act::Dash && f.actTime < 0.26f) {
      const int y = roundToInt(FLOOR_Y) - 18;
      display.drawFastHLine(roundToInt(f.x) - 10, y, 20, SSD1306_WHITE);
      display.drawFastHLine(roundToInt(f.x) - 8, y + 3, 16, SSD1306_WHITE);
    }
    if (f.act != Act::Special || f.struck) continue;
    // Sparks gather at the hands while the special builds up.
    const int x = roundToInt(f.x + toward(side) * f.joints[HAND_B][0]);
    const int y = roundToInt(FLOOR_Y - f.joints[HAND_B][1]);
    for (uint8_t i = 0; i < 5; ++i) {
      display.drawPixel(x + static_cast<int>(esp_random() % 9) - 4, y + static_cast<int>(esp_random() % 9) - 4,
                        SSD1306_WHITE);
    }
    display.drawCircle(x, y, 1 + static_cast<int>(f.actTime * 6), SSD1306_WHITE);
  }
  if (blast.live) {
    const int x = roundToInt(blast.x);
    const int y = roundToInt(FLOOR_Y) - 19;
    const int radius = (blast.mega ? 5 : 3) + static_cast<int>(frameCount & 1);
    display.fillCircle(x, y, radius, SSD1306_WHITE);
    display.drawCircle(x, y, radius + 2, SSD1306_WHITE);
    if (blast.mega) display.drawCircle(x, y, radius + 4, SSD1306_WHITE);
  }
  if (stormFlash > 0) {
    const int sx = roundToInt(stormX);
    display.drawLine(sx, 10, sx - 3, 28, SSD1306_WHITE);
    display.drawLine(sx - 3, 28, sx + 3, 38, SSD1306_WHITE);
    display.drawLine(sx + 3, 38, sx, roundToInt(FLOOR_Y), SSD1306_WHITE);
  }
  if (spark.left > 0) {
    const int x = roundToInt(spark.x);
    const int y = roundToInt(spark.y);
    if (spark.guard) {
      display.drawCircle(x, y, 3, SSD1306_WHITE);
    } else {
      display.drawLine(x - 3, y - 3, x + 3, y + 3, SSD1306_WHITE);
      display.drawLine(x - 3, y + 3, x + 3, y - 3, SSD1306_WHITE);
      display.drawFastHLine(x - 4, y, 9, SSD1306_WHITE);
      display.drawFastVLine(x, y - 4, 9, SSD1306_WHITE);
    }
  }
}

void drawTitle() {
  printCentered("DOJO DUEL", 0, 2);
  if (detectedButton2Pin >= 0) {
    char b2buf[20];
    snprintf(b2buf, sizeof(b2buf), "BTN 2 OK (D%d)", static_cast<int>(detectedButton2Pin));
    printCentered(b2buf, 57);
  }
  if (bestWins && (static_cast<int>(gameClock / 1.5f) & 1)) {
    char text[28];
    snprintf(text, sizeof(text), "BEST STREAK %u", static_cast<unsigned>(bestWins));
    printCentered(text, 16);
  } else if ((frameCount / 12) & 1) {
    printCentered("PRESS TO START", 16);
  }
  drawArena();
}

void drawHelp() {
  printCentered("HOW TO PLAY", 0);
  display.drawFastHLine(31, 9, 66, SSD1306_WHITE);
  printCentered("LEFT TAP = PUNCH/KICK", 12);
  printCentered("LEFT HOLD = BLOCK", 22);
  printCentered("RIGHT BTN = SUPER PWR", 32);
  printCentered("50%=DASH  100%=ULT!", 42);
  if ((frameCount / 12) & 1) printCentered("PRESS TO START", 55);
}

void drawMatchEnd() {
  char line[40];
  const char *invitation;
  if (twoPlayers) {
    printCentered(matchWinner == 0 ? "P1 WINS!" : "P2 WINS!", 0, 2);
    snprintf(line, sizeof(line), "ROUNDS %u-%u", static_cast<unsigned>(fighters[0].wins),
             static_cast<unsigned>(fighters[1].wins));
    invitation = "PRESS TO GO ON";
  } else if (matchWinner == 0) {
    printCentered("YOU WIN!", 0, 2);
    if (unlockedAbility >= 0 && ((static_cast<int>(stateTime / 1.8f) & 1) == 0)) {
      snprintf(line, sizeof(line), "+%s: %s", ABILITIES[unlockedAbility].name, ABILITIES[unlockedAbility].oledTip);
    } else {
      snprintf(line, sizeof(line), "NEXT: %s", rival(stage + 1).name);
    }
    invitation = "PRESS TO FIGHT";
  } else {
    printCentered("GAME OVER", 0, 2);
    snprintf(line, sizeof(line), "STREAK %u  BEST %u", static_cast<unsigned>(runWins),
             static_cast<unsigned>(bestWins));
    invitation = "PRESS TO GO ON";
  }
  printCentered(line, 16);
  drawArena();
  if (stateTime > 1.2f && ((frameCount / 12) & 1)) printCentered(invitation, 57);
}

void draw() {
  display.clearDisplay();
  switch (state) {
    case State::Title:
      drawTitle();
      break;
    case State::Help:
      drawHelp();
      break;
    case State::MatchEnd:
      drawMatchEnd();
      break;
    default:
      drawFight();
      break;
  }
}

// ---------------- Big screen ----------------

// Fixed facts about the game, sent once to the computer that draws it in colour.
void describeGame(BigScreenLink::Message &out) {
  out.printf(R"(,"keys":"asdwqejkliu","floor":%.0f,"health":%.0f,"charge":%.0f,"rounds":%u,"seconds":%.0f,"fires":%.2f)",
             FLOOR_Y, MAX_HEALTH, FULL_CHARGE, static_cast<unsigned>(ROUNDS_TO_WIN), ROUND_SECONDS, SPECIAL_FIRES_AT);
  out.printf(R"(,"names":[)");
  for (size_t i = 0; i < countOf(RIVALS); ++i) out.printf("%s\"%s\"", i ? "," : "", RIVALS[i].name);
  out.printf(R"(],"abilities":[)");
  for (size_t i = 0; i < MAX_ABILITIES; ++i) {
    out.printf(R"(%s["%s","%s","%s"])", i ? "," : "", ABILITIES[i].name, ABILITIES[i].shortName,
               ABILITIES[i].screenTip);
  }
  out.printf("]");
}

// What is happening right now, sent on every frame while a computer is listening.
// Each fighter is its place, health, special bar, rounds won, move, time in that
// move, blows taken and the kind of the last one, and then its eleven points.
void reportState() {
  if (!bigScreen.linked()) return;
  BigScreenLink::Message &out = bigScreen.state();
  out.printf(R"(,"st":%u,"in":%lu,"rd":%u,"tm":%.1f,"stg":%u,"two":%u,"res":%u,"rw":%d,"mw":%d)",
             static_cast<unsigned>(state), static_cast<unsigned long>(stateTime * 1000.0f),
             static_cast<unsigned>(roundNumber), timeLeft, static_cast<unsigned>(stage), twoPlayers ? 1U : 0U,
             static_cast<unsigned>(roundResult), static_cast<int>(roundWinner), static_cast<int>(matchWinner));
  out.printf(R"(,"run":%u,"best":%u,"nb":%u,"ab":%u,"ua":%d,"b2":%d,"b2d":%u,"px":%.2f,"sf":%.2f,"sx":%.1f,"bn":"%s")",
             static_cast<unsigned>(runWins), static_cast<unsigned>(bestWins), newBest ? 1U : 0U,
             static_cast<unsigned>(playerAbilities), static_cast<int>(unlockedAbility),
             static_cast<int>(detectedButton2Pin), button2Held ? 1U : 0U, phoenixFlash, stormFlash, stormX,
             bannerText());
  for (uint8_t side = 0; side < 2; ++side) {
    const Fighter &f = fighters[side];
    out.printf(R"(,"%c":[%.1f,%.0f,%.0f,%u,%u,%.2f,%u,%u)", 'a' + side, f.x, f.health, f.charge,
               static_cast<unsigned>(f.wins), static_cast<unsigned>(f.act), f.actTime,
               static_cast<unsigned>(f.hurtCount), static_cast<unsigned>(f.hurtKind));
    for (uint8_t j = 0; j < JOINTS; ++j) out.printf(",%.1f,%.1f", f.joints[j][0], f.joints[j][1]);
    out.printf("]");
  }
  out.printf(R"(,"bl":[%u,%.1f,%u,%.2f,%u])", blast.live ? 1U : 0U, blast.x, static_cast<unsigned>(blast.owner),
             blast.age, blast.mega ? 1U : 0U);
  bigScreen.sendState();
}

// ---------------- Test hooks ----------------

// Built only with -DDUEL_DEBUG_HOOKS: single-letter serial commands that set up
// situations for testing. Runs that use them are not saved.
#ifdef DUEL_DEBUG_HOOKS
bool paused = false;
uint8_t stepFrames = 0;
bool fast = false;  // the game runs at four times its speed

void handleDebugCommand(int command) {
  saveRecords = false;
  switch (command) {
    // A capital letter switches something on and the small letter switches it off.
    case 'A':
    case 'a':
      autopilot = command == 'A';
      break;
    case 'Z':
    case 'z':
      dummy = command == 'Z';
      forced = Commands{};
      break;
    case 'Q':
    case 'q':
      paused = command == 'Q';
      break;
    case 'N':
      ++stepFrames;
      break;
    case 'F':
    case 'f':
      fast = command == 'F';
      break;
    case 'S':
      showTitle();
      startMatch(false);
      break;
    case 't':
      showTitle();
      break;
    case 'G':
      // Skips the walk-in.
      if (state == State::Intro) {
        fighters[0].x = HOME_X[0];
        fighters[1].x = HOME_X[1];
        stateTime = INTRO_SECONDS;
      }
      break;
    case 'M':
      fighters[0].charge = fighters[1].charge = FULL_CHARGE;
      break;
    case 'H':
      fighters[1].health = 5;
      break;
    case 'h':
      fighters[0].health = 5;
      break;
    case 'T':
      timeLeft = 2.0f;
      break;
    case 'E':
      ++stage;
      break;
    case 'P':
      for (uint8_t i = 0; i < MAX_ABILITIES; ++i) {
        const uint8_t bit = static_cast<uint8_t>(1U << i);
        if ((playerAbilities & bit) == 0) {
          playerAbilities |= bit;
          break;
        }
      }
      break;
    case 'p':
      forced.punch = true;
      break;
    case 'c':
      forced.kick = true;
      break;
    case 'x':
      forced.special = true;
      break;
    case 'b':
      forced.block = !forced.block;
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
      bestWins = 0;
      break;
  }
}
#endif

// ---------------- Main ----------------

void setup() {
  bigScreen.begin("dojo-duel", 3, describeGame);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  initButton2();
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

  prefs.begin("dojoduel");
  bestWins = prefs.getUChar("best", 0);
  showTitle();
  play(SFX_TITLE);
  Serial.println("Dojo Duel ready");
}

void loop() {
  static uint32_t lastFrameAt = 0;
  updateSound();
  readButton();
#ifdef DUEL_DEBUG_HOOKS
  bigScreen.poll(handleDebugCommand);
#else
  bigScreen.poll();
#endif

  const uint32_t now = millis();
  if (now - lastFrameAt < FRAME_MS) {
    delay(1);
    return;
  }
  float dt = fminf((now - lastFrameAt) / 1000.0f, 0.1f);
  lastFrameAt = now;
  ++frameCount;
#ifdef DUEL_DEBUG_HOOKS
  // A paused game moves on one frame at a time, when a test asks for it.
  if (paused) {
    dt = stepFrames ? FRAME_MS / 1000.0f : 0;
    if (stepFrames) --stepFrames;
  }
#endif

#ifdef DUEL_DEBUG_HOOKS
  for (uint8_t extra = fast && dt > 0 ? 3 : 0; extra > 0; --extra) {
    readPlayers(dt);
    step(dt);
  }
#endif
  // Nothing is read while a test has the game paused, so that what was pressed
  // waits for the next frame that runs.
  if (dt > 0) {
    readPlayers(dt);
    step(dt);
  }
  draw();
  // Sent before the kit's own screen is refreshed, which takes most of a frame.
  reportState();
  bigScreen.sendPixels(display.getBuffer(), OLED_WIDTH * OLED_HEIGHT / 8);
  display.display();
}
