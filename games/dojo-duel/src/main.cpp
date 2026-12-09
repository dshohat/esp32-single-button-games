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

static constexpr float FLOOR_Y = 60.0f;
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
static constexpr float SPECIAL_FIRES_AT = 0.45f;
static constexpr float SPECIAL_ENDS_AT = 0.95f;
static constexpr float BLAST_SPEED = 45.0f;
// A blow leaves its victim unable to act for a little less time than the attacker
// needs to strike again, so that every further blow can be blocked.
static constexpr float PUNCH_STUN = 0.29f;
static constexpr float KICK_STUN = 0.38f;
static constexpr float BLOCK_STUN = 0.15f;
static constexpr float DOWN_SECONDS = 0.85f;
static constexpr float RISE_SECONDS = 0.40f;

static constexpr float PUNCH_DAMAGE = 6.0f;
static constexpr float KICK_DAMAGE = 11.0f;
static constexpr float SPECIAL_DAMAGE = 26.0f;
static constexpr float BLOCKED_KICK_DAMAGE = 2.0f;
static constexpr float BLOCKED_SPECIAL_DAMAGE = 8.0f;

// What fills the special bar.
static constexpr float PUNCH_CHARGE = 10.0f;
static constexpr float KICK_CHARGE = 16.0f;
static constexpr float HURT_CHARGE = 8.0f;
static constexpr float BLOCK_CHARGE = 6.0f;
static constexpr float BLOCKED_CHARGE = 4.0f;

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
    {"ROOKIE", 1.30f, 0.10f, 0.25f, 0.30f, 0.30f, 0.30f}, {"TORA", 1.00f, 0.18f, 0.45f, 0.50f, 0.50f, 0.25f},
    {"BRICK", 0.85f, 0.25f, 0.60f, 0.65f, 0.65f, 0.21f},  {"VIPER", 0.70f, 0.30f, 0.75f, 0.80f, 0.80f, 0.17f},
    {"MASTER", 0.55f, 0.35f, 0.88f, 0.92f, 0.90f, 0.13f},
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
static const Note SFX_BLOCK[] = {{1319, 20}, {988, 25}};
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

// ---------------- Button ----------------

bool buttonDown = false;
bool kitPress = false;
#ifdef DUEL_DEBUG_HOOKS
// Stands in for a finger on the kit's button in tests.
bool testFinger = false;
#endif

// Reports a press on its first edge, then ignores contact bounce for 25 ms.
void readButton() {
  static uint32_t edgeAt = 0;
  bool down = digitalRead(PIN_BUTTON) == LOW;
#ifdef DUEL_DEBUG_HOOKS
  down = down || testFinger;
#endif
  if (down == buttonDown || millis() - edgeAt < 25) return;
  buttonDown = down;
  edgeAt = millis();
  if (down) kitPress = true;
}

// Shows the game in colour on a computer and takes its keys.
BigScreenLink bigScreen;

// ---------------- Fighters ----------------

enum class Act : uint8_t { Idle, Punch, Kick, Block, Hurt, Special, Down, Rise, Win, Lose };
enum : uint8_t { BLOW_NONE, BLOW_PUNCH, BLOW_KICK, BLOW_SPECIAL, BLOW_BLOCKED };
enum : uint8_t { WANT_NONE, WANT_PUNCH, WANT_KICK, WANT_SPECIAL };

// What a player, or the computer playing a fighter, asks for in one frame.
struct Commands {
  bool punch;
  bool kick;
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

const Rival &rival(unsigned index) {
  return RIVALS[std::min<size_t>(index, countOf(RIVALS) - 1)];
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
  }
}

void begin(Fighter &f, Act act) {
  f.act = act;
  f.actTime = 0;
  f.stun = 0;
  f.struck = f.landed = f.blocked = f.chained = f.chainNext = false;
}

// Chooses what a fighter does next, now that it is free to act.
void recover(Fighter &f, const Commands &orders) {
  const uint8_t wants = f.wants;
  f.wants = WANT_NONE;
  if (wants == WANT_SPECIAL && f.charge >= FULL_CHARGE) {
    begin(f, Act::Special);
    f.charge = 0;
    play(SFX_SPECIAL);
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
void updateFighter(Fighter &f, const Commands &orders, float dt) {
  f.actTime += dt;
  f.blow = BLOW_NONE;
  // A move asked for a moment too early is remembered for a short while.
  if (orders.special && f.charge >= FULL_CHARGE) {
    f.wants = WANT_SPECIAL;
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
      recover(f, orders);
      break;
    case Act::Block:
      if (f.stun > 0) f.stun -= dt;
      else recover(f, orders);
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
        recover(f, orders);
      }
      break;
    case Act::Kick: {
      const float hitsAt = f.chained ? CHAINED_KICK_HITS_AT : KICK_HITS_AT;
      if (!f.struck && f.actTime >= hitsAt) {
        f.struck = true;
        f.blow = BLOW_KICK;
      }
      // A kick that met a guard leaves the kicker open for longer.
      if (f.actTime >= hitsAt + (f.blocked ? BLOCKED_KICK_RECOVERY : KICK_RECOVERY)) recover(f, orders);
      break;
    }
    case Act::Hurt:
      if (f.actTime >= f.stun) recover(f, orders);
      break;
    case Act::Special:
      if (!f.struck && f.actTime >= SPECIAL_FIRES_AT) {
        f.struck = true;
        f.blow = BLOW_SPECIAL;
      }
      if (f.actTime >= SPECIAL_ENDS_AT) recover(f, orders);
      break;
    case Act::Down:
      if (f.health > 0 && f.actTime >= DOWN_SECONDS) begin(f, Act::Rise);
      break;
    case Act::Rise:
      if (f.actTime >= RISE_SECONDS) recover(f, orders);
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
void land(uint8_t side, uint8_t blow, bool guarded) {
  Fighter &from = fighters[side];
  Fighter &to = fighters[side ^ 1];
  if (untouchable(to)) return;
  if (blow != BLOW_SPECIAL && fabsf(from.x - to.x) > REACH) return;

  ++to.hurtCount;
  spark.x = blow == BLOW_SPECIAL ? to.x : from.x + toward(side) * 17.0f;
  spark.y = FLOOR_Y - (blow == BLOW_KICK ? 16.0f : 21.0f);
  spark.left = 0.1f;
  spark.guard = guarded;
  if (guarded) {
    from.blocked = true;
    from.charge += BLOCKED_CHARGE;
    to.charge += BLOCK_CHARGE;
    to.health -= blow == BLOW_KICK ? BLOCKED_KICK_DAMAGE : blow == BLOW_SPECIAL ? BLOCKED_SPECIAL_DAMAGE : 0.0f;
    to.stun = BLOCK_STUN;
    to.shove += blow == BLOW_PUNCH ? 1.5f : blow == BLOW_KICK ? 3.0f : 6.0f;
    to.hurtKind = BLOW_BLOCKED;
    play(SFX_BLOCK);
  } else {
    from.landed = true;
    if (blow == BLOW_PUNCH) {
      to.health -= PUNCH_DAMAGE;
      from.charge += PUNCH_CHARGE;
      play(SFX_PUNCH);
    } else if (blow == BLOW_KICK) {
      to.health -= KICK_DAMAGE;
      from.charge += KICK_CHARGE;
      play(SFX_KICK);
    } else {
      to.health -= SPECIAL_DAMAGE;
      play(SFX_BLAST);
    }
    to.charge += HURT_CHARGE;
    // The special knocks its victim off its feet.
    begin(to, blow == BLOW_SPECIAL ? Act::Down : Act::Hurt);
    to.stun = blow == BLOW_PUNCH ? PUNCH_STUN : KICK_STUN;
    to.shove += blow == BLOW_PUNCH ? 2.5f : blow == BLOW_KICK ? 5.0f : 14.0f;
    to.hurtKind = blow;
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
  blast.x += way * BLAST_SPEED * dt;
  const float gap = (target.x - blast.x) * way;
  if (gap <= 1.0f && !untouchable(target)) {
    land(blast.owner, BLOW_SPECIAL, target.act == Act::Block);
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
  const Rival &skill = rival(stage);
  Commands orders = {};

  // Each move of the rival is judged once, when it starts.
  const bool fresh = foe.act != brain.seenAct || foe.actTime < brain.seenTime;
  brain.seenAct = foe.act;
  brain.seenTime = foe.actTime;
  if (fresh) {
    brain.punished = false;
    // A kick or a special takes long enough to be seen coming.
    const bool special = foe.act == Act::Special;
    if ((special || (foe.act == Act::Kick && !foe.chained)) && chance() < skill.blocks + (special ? 0.1f : 0.0f)) {
      brain.reactIn = skill.reacts * (0.8f + 0.4f * chance());
      brain.reactGuard = special ? 0.9f : 0.45f;
    }
  }
  if (brain.reactIn > 0 && (brain.reactIn -= dt) <= 0) brain.guardFor = fmaxf(brain.guardFor, brain.reactGuard);

  // After taking a blow it may cover up.
  if (brain.seenHurts != me.hurtCount) {
    brain.seenHurts = me.hurtCount;
    if (me.act == Act::Hurt && chance() < skill.guards + 0.3f) brain.guardFor = fmaxf(brain.guardFor, me.stun + 0.3f);
  }

  // A kick that bounced off its guard leaves the rival open. A blocked special
  // does not: nothing reaches its user until it is over.
  if (foe.blocked && !brain.punished && foe.act == Act::Kick && me.act == Act::Block && me.stun <= 0) {
    brain.punished = true;
    if (chance() < skill.punishes) {
      brain.guardFor = 0;
      brain.follow = true;
      orders.punch = true;
      return orders;
    }
  }

  // A punch that got through is followed by a kick.
  if (me.act == Act::Punch && me.struck && brain.follow) {
    brain.follow = false;
    if (me.landed) orders.punch = true;
  }

  if (brain.guardFor > 0) {
    brain.guardFor -= dt;
    orders.block = true;
  } else if ((me.act == Act::Idle || me.act == Act::Block) && (brain.pause -= dt) <= 0) {
    brain.pause = skill.pause * (0.5f + chance());
    if (untouchable(foe) || fabsf(me.x - foe.x) > REACH) {
      // Nothing to hit yet.
    } else if (me.charge >= FULL_CHARGE && chance() < 0.55f) {
      orders.special = true;
    } else if (chance() < skill.guards) {
      brain.guardFor = 0.35f + 0.6f * chance();
      orders.block = true;
    } else if (chance() < 0.18f) {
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

  // One button, on the kit or on the computer: down is the guard, a short press
  // is a blow, and a long one lets a full bar loose.
  const bool screenPress = bigScreen.takePress();
  const bool pressed = kitPress || screenPress;
  kitPress = false;
  const bool held = buttonDown || bigScreen.buttonDown();
  if (held) {
    heldFor = wasHeld ? heldFor + dt : 0;
    asked[0].block = true;
    asked[0].special = heldFor >= SPECIAL_HOLD;
  } else if (wasHeld ? heldFor < TAP_SECONDS : pressed) {
    // A press that came and went between two frames is a tap as well.
    asked[0].punch = true;
  }
  wasHeld = held;
  pressedOne = pressed;
  pressedTwo = false;

  // Keys on the computer: A S D W for the left fighter, J K L I for the right one.
  while (const char key = bigScreen.takeKey()) {
    switch (key) {
      case 'a':
        asked[0].punch = true;
        break;
      case 's':
        asked[0].kick = true;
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
      case 'i':
        asked[1].special = true;
        break;
    }
    if (key == 'a' || key == 's' || key == 'd' || key == 'w') pressedOne = true;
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
    forced.punch = forced.kick = forced.special = false;
  }
#endif
  for (uint8_t side = 0; side < 2; ++side) updateFighter(fighters[side], orders[side], dt);

  // Both blows of one frame are dealt, so that neither side wins a tie.
  const bool guarded[2] = {fighters[0].act == Act::Block, fighters[1].act == Act::Block};
  const uint8_t blows[2] = {fighters[0].blow, fighters[1].blow};
  moveBlast(dt);
  for (uint8_t side = 0; side < 2; ++side) {
    if (blows[side] == BLOW_SPECIAL) {
      // The special leaves the hands and takes a moment to arrive.
      blast = {true, fighters[side].x + toward(side) * 17.0f, 0, side};
    } else if (blows[side] != BLOW_NONE) {
      land(side, blows[side], guarded[side ^ 1]);
    }
  }
  for (uint8_t side = 0; side < 2; ++side) moveFighter(fighters[side], side, dt);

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
    updateFighter(f, nothing, dt);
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
  if (!twoPlayers && champion == 0) {
    if (runWins < UINT8_MAX) ++runWins;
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
  for (uint8_t side = 0; side < 2; ++side) {
    const Fighter &f = fighters[side];
    const int left = side == 0 ? 0 : OLED_WIDTH - BAR_WIDTH;
    // What is left of each bar stays next to the clock, as on the arcade machines.
    display.drawRect(left, 0, BAR_WIDTH, 6, SSD1306_WHITE);
    const int health = roundToInt((BAR_WIDTH - 2) * f.health / MAX_HEALTH);
    display.fillRect(side == 0 ? left + BAR_WIDTH - 1 - health : left + 1, 1, health, 4, SSD1306_WHITE);
    // The special bar, which blinks once it is full.
    const int charge = roundToInt(BAR_WIDTH * f.charge / FULL_CHARGE);
    if (f.charge < FULL_CHARGE || (frameCount & 2)) {
      display.fillRect(side == 0 ? left + BAR_WIDTH - charge : left, 7, charge, 2, SSD1306_WHITE);
    }
    // One mark for each round won.
    for (uint8_t i = 0; i < ROUNDS_TO_WIN; ++i) {
      const int x = side == 0 ? BAR_WIDTH - 3 - i * 5 : left + i * 5;
      if (i < f.wins) display.fillRect(x, 10, 3, 3, SSD1306_WHITE);
      else display.drawRect(x, 10, 3, 3, SSD1306_WHITE);
    }
  }
  char text[12];
  snprintf(text, sizeof(text), "%02d", static_cast<int>(ceilf(timeLeft)));
  display.setCursor((OLED_WIDTH - 12) / 2, 0);
  display.print(text);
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
    const int radius = 3 + static_cast<int>(frameCount & 1);
    display.fillCircle(x, y, radius, SSD1306_WHITE);
    display.drawCircle(x, y, radius + 2, SSD1306_WHITE);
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
  if (bestWins && (static_cast<int>(gameClock / 1.5f) & 1)) {
    char text[28];
    snprintf(text, sizeof(text), "BEST STREAK %u", static_cast<unsigned>(bestWins));
    printCentered(text, 19);
  } else if ((frameCount / 12) & 1) {
    printCentered("PRESS TO START", 19);
  }
  drawArena();
}

void drawHelp() {
  printCentered("HOW TO PLAY", 0);
  display.drawFastHLine(31, 9, 66, SSD1306_WHITE);
  printCentered("TAP = PUNCH", 12);
  printCentered("TAP TAP = PUNCH+KICK", 22);
  printCentered("HOLD = BLOCK", 32);
  printCentered("FULL BAR+HOLD=SPECIAL", 42);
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
    snprintf(line, sizeof(line), "NEXT: %s", rival(stage + 1).name);
    invitation = "PRESS TO FIGHT";
  } else {
    printCentered("GAME OVER", 0, 2);
    snprintf(line, sizeof(line), "STREAK %u  BEST %u", static_cast<unsigned>(runWins),
             static_cast<unsigned>(bestWins));
    invitation = "PRESS TO GO ON";
  }
  // The second line takes turns with the invitation to go on.
  printCentered(stateTime > 1.2f && (static_cast<int>(stateTime / 1.2f) & 1) ? invitation : line, 19);
  drawArena();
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
  out.printf(R"(,"keys":"asdwjkli","floor":%.0f,"health":%.0f,"charge":%.0f,"rounds":%u,"seconds":%.0f,"fires":%.2f)",
             FLOOR_Y, MAX_HEALTH, FULL_CHARGE, static_cast<unsigned>(ROUNDS_TO_WIN), ROUND_SECONDS, SPECIAL_FIRES_AT);
  out.printf(R"(,"names":[)");
  for (size_t i = 0; i < countOf(RIVALS); ++i) out.printf("%s\"%s\"", i ? "," : "", RIVALS[i].name);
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
  out.printf(R"(,"run":%u,"best":%u,"nb":%u,"bn":"%s")", static_cast<unsigned>(runWins),
             static_cast<unsigned>(bestWins), newBest ? 1U : 0U, bannerText());
  for (uint8_t side = 0; side < 2; ++side) {
    const Fighter &f = fighters[side];
    out.printf(R"(,"%c":[%.1f,%.0f,%.0f,%u,%u,%.2f,%u,%u)", 'a' + side, f.x, f.health, f.charge,
               static_cast<unsigned>(f.wins), static_cast<unsigned>(f.act), f.actTime,
               static_cast<unsigned>(f.hurtCount), static_cast<unsigned>(f.hurtKind));
    for (uint8_t j = 0; j < JOINTS; ++j) out.printf(",%.1f,%.1f", f.joints[j][0], f.joints[j][1]);
    out.printf("]");
  }
  out.printf(R"(,"bl":[%u,%.1f,%u,%.2f])", blast.live ? 1U : 0U, blast.x, static_cast<unsigned>(blast.owner),
             blast.age);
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
  bigScreen.begin("dojo-duel", 1, describeGame);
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
