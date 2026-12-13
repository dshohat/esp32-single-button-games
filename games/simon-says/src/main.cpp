#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <algorithm>
#include <esp_system.h>

#include "big_screen.h"

// SIMON SAYS: a rapid-fire one-button gauntlet of Simon Says micro-challenges.
// Click 1 time, click 2 times, click when you see a spider, never click mountain,
// wait for green light, stop the clock, mash fast, hold & release, and watch out
// for fake orders when Simon didn't say!

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

// Buzzer loudness: 0 is silent, 1 is quietest, 512 is loudest.
static constexpr uint16_t BUZZER_DUTY = 0;

static constexpr uint32_t FRAME_MS = 33;
static constexpr uint8_t MAX_LIVES = 3;
static constexpr float ANNOUNCE_SECONDS = 1.35f;
static constexpr float FEEDBACK_SECONDS = 1.05f;

enum Icon : uint8_t {
  ICON_SPIDER = 0,
  ICON_MOUNTAIN = 1,
  ICON_CROWN = 2,
  ICON_ROCKET = 3,
  ICON_CACTUS = 4,
  ICON_GHOST = 5,
  ICON_BOLT = 6,
  ICON_SKULL = 7,
  ICON_COUNT = 8
};

static const char *const ICON_NAMES[ICON_COUNT] = {
    "SPIDER", "MOUNTAIN", "CROWN", "ROCKET", "CACTUS", "GHOST", "BOLT", "SKULL",
};

enum ChallengeKind : uint8_t {
  CH_TAP_EXACT = 0,
  CH_WATCH_ICON = 1,
  CH_NEVER_ICON = 2,
  CH_SECOND_ICON = 3,
  CH_DONT_CLICK = 4,
  CH_FAKE_OUT = 5,
  CH_HOLD_FILL = 6,
  CH_HOLD_ZONE = 7,
  CH_MASH = 8,
  CH_GREEN_LIGHT = 9,
  CH_STOP_AT = 10,
  CH_TIMING_BAR = 11,
  CH_COUNT = 12,
};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;
BigScreenLink bigScreen;

// ---------------- Sound ----------------

struct Note {
  uint16_t frequency;
  uint16_t ms;
};

static const Note SFX_TITLE[] = {{523, 90}, {659, 90}, {784, 90}, {1047, 180}};
static const Note SFX_ORDER[] = {{440, 70}, {659, 110}};
static const Note SFX_TAP[] = {{880, 30}};
static const Note SFX_OK[] = {{659, 55}, {988, 120}};
static const Note SFX_FAIL[] = {{220, 110}, {147, 240}};
static const Note SFX_OVER[] = {{392, 130}, {330, 130}, {262, 130}, {196, 320}};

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

enum class State : uint8_t { Title, Help, Announce, Play, Feedback, GameOver };

State state = State::Title;
float stateTime = 0;
float gameClock = 0;
uint32_t frameCount = 0;

uint16_t roundNum = 1;
uint32_t score = 0;
uint32_t bestScore = 0;
uint16_t bestRound = 0;
bool newBest = false;
uint8_t lives = MAX_LIVES;
uint16_t streak = 0;

// Current challenge state
uint8_t kind = CH_TAP_EXACT;
int8_t lastKind = -1;
bool simonSaid = true;
char orderLine1[26] = "";
char orderLine2[26] = "";
uint8_t targetIcon = ICON_SPIDER;
uint8_t targetCount = 1;
uint8_t progress = 0;

// Sequence / step state (used by Watch Icon, Never Icon, 2nd Icon, Stop Clock)
uint8_t seqIcons[6] = {};
uint8_t seqLen = 0;
uint8_t stepIdx = 0;
float stepLeft = 0;
float stepDur = 0.9f;
bool stepGap = false;
bool stepCleared = false;
uint8_t curIcon = ICON_SPIDER;
uint8_t seenTargets = 0;

// Meter / light / timing state
float meter = 0;
float meterDir = 1.0f;
float meterSpeed = 1.1f;
float zoneStart = 0.4f;
float zoneEnd = 0.7f;
bool startedHold = false;
uint8_t lightPhase = 0;  // 0=RED, 1=YELLOW, 2=GREEN
float phaseDurs[3] = {1.0f, 0.6f, 1.0f};
int8_t clockVal = 4;

float timeLeft = 3.0f;
float totalTime = 3.0f;
bool waitForRelease = false;

bool feedbackOk = true;
uint16_t feedbackPts = 0;
char feedbackMsg[36] = "";

void setState(State next) {
  state = next;
  stateTime = 0;
}

uint8_t randOtherIcon(uint8_t exclude) {
  uint8_t pick = static_cast<uint8_t>(esp_random() % (ICON_COUNT - 1));
  return pick >= exclude ? pick + 1 : pick;
}

float speedFactor() {
  // Smoothly speeds up from 1.0x at round 1 up to ~1.55x by round 25.
  return fminf(1.55f, 1.0f + (roundNum > 1 ? (roundNum - 1) * 0.025f : 0.0f));
}

void buildChallenge(uint8_t chosenKind, uint8_t forcedIcon, uint8_t forcedCount) {
  kind = chosenKind;
  lastKind = static_cast<int8_t>(chosenKind);
  simonSaid = chosenKind != CH_FAKE_OUT;
  targetIcon = forcedIcon < ICON_COUNT ? forcedIcon : static_cast<uint8_t>(esp_random() % ICON_COUNT);
  targetCount = forcedCount;
  progress = 0;
  seqLen = 0;
  stepIdx = 0;
  stepGap = false;
  stepCleared = false;
  seenTargets = 0;
  meter = 0;
  meterDir = 1.0f;
  startedHold = false;
  lightPhase = 0;
  orderLine1[0] = orderLine2[0] = '\0';

  const float spd = speedFactor();

  switch (kind) {
    case CH_TAP_EXACT:
      if (targetCount == 0) targetCount = static_cast<uint8_t>(1 + (esp_random() % 4));
      snprintf(orderLine1, sizeof(orderLine1), "CLICK %u %s!", static_cast<unsigned>(targetCount),
               targetCount == 1 ? "TIME" : "TIMES");
      snprintf(orderLine2, sizeof(orderLine2), "TAP %u %s FAST", static_cast<unsigned>(targetCount),
               targetCount == 1 ? "TIME" : "TIMES");
      totalTime = (1.9f + targetCount * 0.55f) / spd;
      break;

    case CH_WATCH_ICON: {
      snprintf(orderLine1, sizeof(orderLine1), "SEE %s? CLICK!", ICON_NAMES[targetIcon]);
      snprintf(orderLine2, sizeof(orderLine2), "ONLY ON %s", ICON_NAMES[targetIcon]);
      seqLen = 5;
      const uint8_t where = static_cast<uint8_t>(1 + (esp_random() % 3));  // index 1, 2, or 3
      for (uint8_t i = 0; i < seqLen; ++i) {
        seqIcons[i] = (i == where) ? targetIcon : randOtherIcon(targetIcon);
        if (i > 0 && i != where && seqIcons[i] == seqIcons[i - 1]) seqIcons[i] = randOtherIcon(targetIcon);
      }
      stepDur = fmaxf(0.62f, 1.02f / spd);
      curIcon = seqIcons[0];
      stepLeft = stepDur;
      totalTime = stepDur * seqLen + 0.5f;
      break;
    }

    case CH_NEVER_ICON: {
      snprintf(orderLine1, sizeof(orderLine1), "NEVER CLICK %s!", ICON_NAMES[targetIcon]);
      snprintf(orderLine2, sizeof(orderLine2), "CLICK ALL OTHERS");
      seqLen = roundNum >= 10 ? 4 : 3;
      const uint8_t banPos = static_cast<uint8_t>(esp_random() % seqLen);
      for (uint8_t i = 0; i < seqLen; ++i) {
        seqIcons[i] = (i == banPos) ? targetIcon : randOtherIcon(targetIcon);
      }
      stepDur = fmaxf(0.88f, 1.38f / spd);
      curIcon = seqIcons[0];
      stepLeft = stepDur;
      totalTime = stepDur * seqLen + 0.6f;
      break;
    }

    case CH_SECOND_ICON: {
      snprintf(orderLine1, sizeof(orderLine1), "CLICK 2ND %s!", ICON_NAMES[targetIcon]);
      snprintf(orderLine2, sizeof(orderLine2), "SKIP THE 1ST ONE");
      seqLen = 5;
      const uint8_t firstAt = static_cast<uint8_t>(esp_random() % 2);        // 0 or 1
      const uint8_t secondAt = static_cast<uint8_t>(firstAt + 2 + (esp_random() % 2));  // 2..4
      for (uint8_t i = 0; i < seqLen; ++i) {
        seqIcons[i] = (i == firstAt || i == secondAt) ? targetIcon : randOtherIcon(targetIcon);
      }
      stepDur = fmaxf(0.66f, 1.05f / spd);
      curIcon = seqIcons[0];
      seenTargets = curIcon == targetIcon ? 1 : 0;
      stepLeft = stepDur;
      totalTime = stepDur * seqLen + 0.5f;
      break;
    }

    case CH_DONT_CLICK:
      snprintf(orderLine1, sizeof(orderLine1), "DON'T CLICK!");
      snprintf(orderLine2, sizeof(orderLine2), "HANDS OFF!");
      totalTime = fmaxf(1.65f, 2.35f / sqrtf(spd));
      break;

    case CH_FAKE_OUT: {
      static const char *const FAKES[] = {"CLICK 1 TIME!", "CLICK 2 TIMES!", "PRESS NOW!", "HOLD BUTTON!"};
      snprintf(orderLine1, sizeof(orderLine1), "%s", FAKES[esp_random() % 4]);
      snprintf(orderLine2, sizeof(orderLine2), "(READ CAREFULLY!)");
      totalTime = fmaxf(1.75f, 2.40f / sqrtf(spd));
      break;
    }

    case CH_HOLD_FILL:
      snprintf(orderLine1, sizeof(orderLine1), "HOLD UNTIL FULL!");
      snprintf(orderLine2, sizeof(orderLine2), "KEEP HOLDING");
      meterSpeed = 1.05f;
      totalTime = fmaxf(2.1f, 2.85f / sqrtf(spd));
      break;

    case CH_HOLD_ZONE:
      snprintf(orderLine1, sizeof(orderLine1), "RELEASE IN GREEN!");
      snprintf(orderLine2, sizeof(orderLine2), "HOLD THEN LET GO");
      zoneStart = 0.54f;
      zoneEnd = fmaxf(0.76f, 0.85f - (spd - 1.0f) * 0.14f);
      meterSpeed = 0.65f * spd;
      totalTime = 3.4f;
      break;

    case CH_MASH:
      if (targetCount == 0) targetCount = static_cast<uint8_t>(std::min<uint16_t>(9, 6 + roundNum / 6));
      snprintf(orderLine1, sizeof(orderLine1), "MASH %u TIMES!", static_cast<unsigned>(targetCount));
      snprintf(orderLine2, sizeof(orderLine2), "TAP AS FAST AS YOU CAN");
      totalTime = (1.65f + targetCount * 0.24f) / sqrtf(spd);
      break;

    case CH_GREEN_LIGHT:
      snprintf(orderLine1, sizeof(orderLine1), "WAIT FOR GREEN!");
      snprintf(orderLine2, sizeof(orderLine2), "DON'T JUMP THE LIGHT");
      phaseDurs[0] = 0.70f + (esp_random() % 70) * 0.01f;  // RED
      phaseDurs[1] = 0.45f + (esp_random() % 55) * 0.01f;  // YELLOW bait
      phaseDurs[2] = fmaxf(0.68f, 1.15f / spd);            // GREEN window
      stepLeft = phaseDurs[0];
      totalTime = phaseDurs[0] + phaseDurs[1] + phaseDurs[2];
      break;

    case CH_STOP_AT:
      targetCount = (roundNum >= 14 && (esp_random() % 2)) ? 2 : 1;
      snprintf(orderLine1, sizeof(orderLine1), "STOP CLOCK AT %u!", static_cast<unsigned>(targetCount));
      snprintf(orderLine2, sizeof(orderLine2), "WAIT FOR %u THEN CLICK", static_cast<unsigned>(targetCount));
      clockVal = static_cast<int8_t>(targetCount + 3);  // e.g. 4..3..2..1..0
      stepDur = fmaxf(0.46f, 0.72f / spd);
      stepLeft = stepDur;
      totalTime = stepDur * (clockVal + 1);
      break;

    case CH_TIMING_BAR:
      snprintf(orderLine1, sizeof(orderLine1), "CLICK IN GREEN!");
      snprintf(orderLine2, sizeof(orderLine2), "TIME THE CURSOR");
      zoneStart = 0.36f + fminf(0.05f, (spd - 1.0f) * 0.08f);
      zoneEnd = 1.0f - zoneStart;
      meter = 0.05f;
      meterDir = 1.0f;
      meterSpeed = 1.10f * spd;
      totalTime = fmaxf(2.6f, 3.6f / sqrtf(spd));
      break;
  }

  timeLeft = totalTime;
  setState(State::Announce);
  play(SFX_ORDER);
}

void nextRound() {
  // Rounds 1-13 introduce all 12 challenge styles in a fun escalating sequence
  // (starting with Click 1 -> Click 2 -> Spider -> Never Mountain!).
  if (roundNum == 1) {
    buildChallenge(CH_TAP_EXACT, ICON_SPIDER, 1);
  } else if (roundNum == 2) {
    buildChallenge(CH_TAP_EXACT, ICON_SPIDER, 2);
  } else if (roundNum == 3) {
    buildChallenge(CH_WATCH_ICON, ICON_SPIDER, 0);
  } else if (roundNum == 4) {
    buildChallenge(CH_NEVER_ICON, ICON_MOUNTAIN, 0);
  } else if (roundNum == 5) {
    buildChallenge(CH_HOLD_FILL, ICON_BOLT, 0);
  } else if (roundNum == 6) {
    buildChallenge(CH_GREEN_LIGHT, ICON_ROCKET, 0);
  } else if (roundNum == 7) {
    buildChallenge(CH_FAKE_OUT, ICON_SKULL, 0);
  } else if (roundNum == 8) {
    buildChallenge(CH_TAP_EXACT, ICON_CROWN, 3);
  } else if (roundNum == 9) {
    buildChallenge(CH_SECOND_ICON, ICON_SPIDER, 0);
  } else if (roundNum == 10) {
    buildChallenge(CH_MASH, ICON_ROCKET, 6);
  } else if (roundNum == 11) {
    buildChallenge(CH_STOP_AT, ICON_BOLT, 1);
  } else if (roundNum == 12) {
    buildChallenge(CH_TIMING_BAR, ICON_CROWN, 0);
  } else if (roundNum == 13) {
    buildChallenge(CH_HOLD_ZONE, ICON_GHOST, 0);
  } else {
    // Endless shuffled gauntlet with no immediate back-to-back repeat.
    uint8_t nextKind = static_cast<uint8_t>(esp_random() % CH_COUNT);
    if (static_cast<int8_t>(nextKind) == lastKind) nextKind = static_cast<uint8_t>((nextKind + 1) % CH_COUNT);
    buildChallenge(nextKind, ICON_COUNT, 0);
  }
}

void startGame() {
  roundNum = 1;
  score = 0;
  lives = MAX_LIVES;
  streak = 0;
  newBest = false;
  lastKind = -1;
  nextRound();
}

void resolveRound(bool ok, const char *reason) {
  feedbackOk = ok;
  snprintf(feedbackMsg, sizeof(feedbackMsg), "%s", reason);
  if (ok) {
    ++streak;
    const uint16_t speedBonus = totalTime > 0 ? static_cast<uint16_t>(fmaxf(0.0f, timeLeft / totalTime) * 50.0f) : 0;
    feedbackPts = static_cast<uint16_t>(100 + speedBonus + std::min<uint16_t>(streak, 8) * 15);
    score += feedbackPts;
    play(SFX_OK);
  } else {
    streak = 0;
    feedbackPts = 0;
    if (lives > 0) --lives;
    play(SFX_FAIL);
  }
  setState(State::Feedback);
}

void endGame() {
  newBest = score > bestScore;
  if (newBest) {
    bestScore = score;
    prefs.putUInt("best", bestScore);
  }
  if (roundNum > bestRound) {
    bestRound = roundNum;
    prefs.putUShort("bestrnd", bestRound);
  }
  play(SFX_OVER);
  setState(State::GameOver);
}

void updatePlay(float dt, bool pressed, bool held) {
  if (waitForRelease && !held) waitForRelease = false;
  const bool activePress = pressed && !waitForRelease;
  const bool activeHeld = held && !waitForRelease;

  timeLeft = fmaxf(0.0f, timeLeft - dt);

  switch (kind) {
    case CH_TAP_EXACT:
    case CH_MASH:
      if (activePress) {
        ++progress;
        if (progress >= targetCount) {
          resolveRound(true, kind == CH_MASH ? "SUPER SPEED!" : "NICE!");
          return;
        }
        play(SFX_TAP);
      }
      if (timeLeft <= 0) resolveRound(false, "TOO SLOW!");
      break;

    case CH_WATCH_ICON:
      if (stepGap) {
        stepLeft -= dt;
        if (stepLeft <= 0) {
          stepGap = false;
          curIcon = seqIcons[stepIdx];
          stepLeft = stepDur;
        }
        break;
      }
      if (activePress) {
        char msg[36];
        if (curIcon == targetIcon) {
          snprintf(msg, sizeof(msg), "CAUGHT %s!", ICON_NAMES[targetIcon]);
          resolveRound(true, msg);
        } else {
          snprintf(msg, sizeof(msg), "THAT WAS %s!", ICON_NAMES[curIcon]);
          resolveRound(false, msg);
        }
        return;
      }
      stepLeft -= dt;
      if (stepLeft <= 0) {
        if (curIcon == targetIcon) {
          char msg[36];
          snprintf(msg, sizeof(msg), "MISSED %s!", ICON_NAMES[targetIcon]);
          resolveRound(false, msg);
          return;
        }
        ++stepIdx;
        if (stepIdx >= seqLen) {
          resolveRound(false, "TOO SLOW!");
          return;
        }
        stepGap = true;
        stepLeft = 0.14f;
      }
      break;

    case CH_NEVER_ICON:
      if (stepGap) {
        stepLeft -= dt;
        if (stepLeft <= 0) {
          stepGap = false;
          stepCleared = false;
          curIcon = seqIcons[stepIdx];
          stepLeft = stepDur;
        }
        break;
      }
      if (activePress) {
        if (curIcon == targetIcon) {
          char msg[36];
          snprintf(msg, sizeof(msg), "NEVER CLICK %s!", ICON_NAMES[targetIcon]);
          resolveRound(false, msg);
          return;
        }
        if (!stepCleared) {
          stepCleared = true;
          ++progress;
          play(SFX_TAP);
          ++stepIdx;
          if (stepIdx >= seqLen) {
            char msg[36];
            snprintf(msg, sizeof(msg), "DODGED %s!", ICON_NAMES[targetIcon]);
            resolveRound(true, msg);
            return;
          }
          stepGap = true;
          stepLeft = 0.16f;
        }
        break;
      }
      stepLeft -= dt;
      if (stepLeft <= 0) {
        if (curIcon != targetIcon && !stepCleared) {
          char msg[36];
          snprintf(msg, sizeof(msg), "CLICK %s!", ICON_NAMES[curIcon]);
          resolveRound(false, msg);
          return;
        }
        ++progress;
        ++stepIdx;
        if (stepIdx >= seqLen) {
          char msg[36];
          snprintf(msg, sizeof(msg), "DODGED %s!", ICON_NAMES[targetIcon]);
          resolveRound(true, msg);
          return;
        }
        stepGap = true;
        stepLeft = 0.16f;
      }
      break;

    case CH_SECOND_ICON:
      if (stepGap) {
        stepLeft -= dt;
        if (stepLeft <= 0) {
          stepGap = false;
          curIcon = seqIcons[stepIdx];
          if (curIcon == targetIcon) ++seenTargets;
          stepLeft = stepDur;
        }
        break;
      }
      if (activePress) {
        if (curIcon == targetIcon && seenTargets == 2) {
          resolveRound(true, "NAILED #2!");
        } else if (curIcon == targetIcon && seenTargets == 1) {
          resolveRound(false, "THAT WAS ONLY #1!");
        } else {
          char msg[36];
          snprintf(msg, sizeof(msg), "THAT WAS %s!", ICON_NAMES[curIcon]);
          resolveRound(false, msg);
        }
        return;
      }
      stepLeft -= dt;
      if (stepLeft <= 0) {
        if (curIcon == targetIcon && seenTargets == 2) {
          resolveRound(false, "MISSED #2!");
          return;
        }
        ++stepIdx;
        if (stepIdx >= seqLen) {
          resolveRound(false, "MISSED #2!");
          return;
        }
        stepGap = true;
        stepLeft = 0.14f;
      }
      break;

    case CH_DONT_CLICK:
      if (activePress) {
        resolveRound(false, "SIMON SAID DON'T!");
        return;
      }
      if (timeLeft <= 0) resolveRound(true, "IRON WILL!");
      break;

    case CH_FAKE_OUT:
      if (activePress) {
        resolveRound(false, "SIMON DIDN'T SAY!");
        return;
      }
      if (timeLeft <= 0) resolveRound(true, "FAKE-OUT DODGED!");
      break;

    case CH_HOLD_FILL:
      if (activeHeld) {
        meter = fminf(1.0f, meter + dt * meterSpeed);
        if (meter >= 1.0f) {
          resolveRound(true, "FULLY CHARGED!");
          return;
        }
      } else {
        meter = fmaxf(0.0f, meter - dt * 0.6f);
      }
      if (timeLeft <= 0) resolveRound(false, "HOLD LONGER!");
      break;

    case CH_HOLD_ZONE:
      if (activeHeld) {
        startedHold = true;
        meter += dt * meterSpeed;
        if (meter > 1.0f) {
          resolveRound(false, "OVERSHOT!");
          return;
        }
      } else if (startedHold) {
        if (meter >= zoneStart && meter <= zoneEnd) {
          resolveRound(true, "PERFECT RELEASE!");
        } else if (meter < zoneStart) {
          resolveRound(false, "TOO EARLY!");
        } else {
          resolveRound(false, "OVERSHOT!");
        }
        return;
      }
      if (timeLeft <= 0) resolveRound(false, "TOO SLOW!");
      break;

    case CH_GREEN_LIGHT:
      if (activePress) {
        if (lightPhase == 2) resolveRound(true, "FAST REFLEX!");
        else resolveRound(false, lightPhase == 0 ? "STILL RED!" : "WAIT FOR GREEN!");
        return;
      }
      stepLeft -= dt;
      if (stepLeft <= 0) {
        ++lightPhase;
        if (lightPhase >= 3) {
          resolveRound(false, "TOO SLOW!");
          return;
        }
        stepLeft = phaseDurs[lightPhase];
      }
      break;

    case CH_STOP_AT:
      if (activePress) {
        if (clockVal == static_cast<int8_t>(targetCount)) {
          char msg[36];
          snprintf(msg, sizeof(msg), "RIGHT ON %u!", static_cast<unsigned>(targetCount));
          resolveRound(true, msg);
        } else {
          char msg[36];
          snprintf(msg, sizeof(msg), "STOPPED ON %d!", static_cast<int>(clockVal));
          resolveRound(false, msg);
        }
        return;
      }
      stepLeft -= dt;
      if (stepLeft <= 0) {
        --clockVal;
        if (clockVal < 0) {
          resolveRound(false, "TOO LATE!");
          return;
        }
        stepLeft = stepDur;
      }
      break;

    case CH_TIMING_BAR:
      meter += meterDir * meterSpeed * dt;
      if (meter >= 1.0f) {
        meter = 1.0f;
        meterDir = -1.0f;
      } else if (meter <= 0.0f) {
        meter = 0.0f;
        meterDir = 1.0f;
      }
      if (activePress) {
        if (meter >= zoneStart && meter <= zoneEnd) resolveRound(true, "BULLSEYE!");
        else resolveRound(false, "MISSED GREEN!");
        return;
      }
      if (timeLeft <= 0) resolveRound(false, "TOO SLOW!");
      break;
  }
}

void step(float dt) {
  stateTime += dt;
  gameClock += dt;

  const bool pressed = kitPress || bigScreen.takePress();
  kitPress = false;
  const bool held = buttonDown || bigScreen.buttonDown();

  switch (state) {
    case State::Title:
      if (pressed) setState(State::Help);
      break;

    case State::Help:
      if (pressed && stateTime > 0.25f) startGame();
      break;

    case State::Announce:
      if (stateTime >= ANNOUNCE_SECONDS) {
        waitForRelease = held;
        setState(State::Play);
      }
      break;

    case State::Play:
      updatePlay(dt, pressed, held);
      break;

    case State::Feedback:
      if (stateTime >= FEEDBACK_SECONDS) {
        if (lives == 0) {
          endGame();
        } else {
          ++roundNum;
          nextRound();
        }
      }
      break;

    case State::GameOver:
      if (pressed && stateTime > 0.9f) startGame();
      else if (stateTime > 30.0f) setState(State::Title);
      break;
  }
}

// ---------------- OLED Drawing ----------------

void printCentered(const char *text, int y, uint8_t size = 1) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
  display.setTextSize(1);
}

void drawIconOled(uint8_t icon, int cx, int cy) {
  switch (icon) {
    case ICON_SPIDER:
      display.drawFastVLine(cx, cy - 11, 6, SSD1306_WHITE);
      display.fillCircle(cx, cy - 2, 4, SSD1306_WHITE);
      display.fillCircle(cx, cy + 5, 5, SSD1306_WHITE);
      display.drawPixel(cx - 2, cy - 3, SSD1306_BLACK);
      display.drawPixel(cx + 2, cy - 3, SSD1306_BLACK);
      for (int s = -1; s <= 1; s += 2) {
        display.drawLine(cx + s * 3, cy - 3, cx + s * 9, cy - 8, SSD1306_WHITE);
        display.drawLine(cx + s * 9, cy - 8, cx + s * 12, cy - 5, SSD1306_WHITE);
        display.drawLine(cx + s * 4, cy, cx + s * 11, cy - 2, SSD1306_WHITE);
        display.drawLine(cx + s * 11, cy - 2, cx + s * 13, cy + 2, SSD1306_WHITE);
        display.drawLine(cx + s * 4, cy + 3, cx + s * 11, cy + 4, SSD1306_WHITE);
        display.drawLine(cx + s * 11, cy + 4, cx + s * 12, cy + 9, SSD1306_WHITE);
      }
      break;
    case ICON_MOUNTAIN:
      display.fillTriangle(cx - 12, cy + 9, cx - 3, cy - 9, cx + 6, cy + 9, SSD1306_WHITE);
      display.fillTriangle(cx - 2, cy + 9, cx + 6, cy - 5, cx + 13, cy + 9, SSD1306_WHITE);
      display.drawLine(cx - 6, cy - 3, cx - 3, cy - 1, SSD1306_BLACK);
      display.drawLine(cx - 3, cy - 1, cx, cy - 3, SSD1306_BLACK);
      break;
    case ICON_CROWN:
      display.fillRect(cx - 10, cy + 4, 21, 5, SSD1306_WHITE);
      display.fillTriangle(cx - 10, cy + 4, cx - 11, cy - 6, cx - 3, cy + 4, SSD1306_WHITE);
      display.fillTriangle(cx - 5, cy + 4, cx, cy - 9, cx + 5, cy + 4, SSD1306_WHITE);
      display.fillTriangle(cx + 3, cy + 4, cx + 11, cy - 6, cx + 10, cy + 4, SSD1306_WHITE);
      break;
    case ICON_ROCKET:
      display.fillTriangle(cx, cy - 11, cx - 5, cy - 3, cx + 5, cy - 3, SSD1306_WHITE);
      display.fillRect(cx - 5, cy - 3, 11, 9, SSD1306_WHITE);
      display.fillCircle(cx, cy, 2, SSD1306_BLACK);
      display.fillTriangle(cx - 5, cy + 1, cx - 10, cy + 7, cx - 5, cy + 6, SSD1306_WHITE);
      display.fillTriangle(cx + 5, cy + 1, cx + 10, cy + 7, cx + 5, cy + 6, SSD1306_WHITE);
      break;
    case ICON_CACTUS:
      display.fillRoundRect(cx - 3, cy - 10, 7, 20, 3, SSD1306_WHITE);
      display.fillRoundRect(cx - 10, cy - 5, 4, 8, 2, SSD1306_WHITE);
      display.fillRect(cx - 8, cy, 6, 3, SSD1306_WHITE);
      display.fillRoundRect(cx + 7, cy - 7, 4, 9, 2, SSD1306_WHITE);
      display.fillRect(cx + 3, cy - 1, 6, 3, SSD1306_WHITE);
      break;
    case ICON_GHOST:
      display.fillCircle(cx, cy - 3, 8, SSD1306_WHITE);
      display.fillRect(cx - 8, cy - 3, 17, 10, SSD1306_WHITE);
      display.fillCircle(cx - 3, cy - 3, 2, SSD1306_BLACK);
      display.fillCircle(cx + 3, cy - 3, 2, SSD1306_BLACK);
      break;
    case ICON_BOLT:
      display.fillTriangle(cx + 3, cy - 11, cx - 7, cy + 1, cx + 1, cy + 1, SSD1306_WHITE);
      display.fillTriangle(cx - 1, cy - 1, cx + 7, cy - 1, cx - 4, cy + 11, SSD1306_WHITE);
      break;
    case ICON_SKULL:
      display.fillCircle(cx, cy - 2, 8, SSD1306_WHITE);
      display.fillRect(cx - 5, cy + 4, 11, 5, SSD1306_WHITE);
      display.fillCircle(cx - 3, cy - 2, 2, SSD1306_BLACK);
      display.fillCircle(cx + 3, cy - 2, 2, SSD1306_BLACK);
      break;
  }
}

void drawHeartOled(int x, int y, bool filled) {
  if (filled) {
    display.fillRect(x, y + 1, 5, 2, SSD1306_WHITE);
    display.drawPixel(x + 1, y, SSD1306_WHITE);
    display.drawPixel(x + 3, y, SSD1306_WHITE);
    display.drawFastHLine(x + 1, y + 3, 3, SSD1306_WHITE);
    display.drawPixel(x + 2, y + 4, SSD1306_WHITE);
  } else {
    display.drawPixel(x + 1, y, SSD1306_WHITE);
    display.drawPixel(x + 3, y, SSD1306_WHITE);
    display.drawPixel(x, y + 1, SSD1306_WHITE);
    display.drawPixel(x + 4, y + 1, SSD1306_WHITE);
    display.drawPixel(x + 2, y + 4, SSD1306_WHITE);
  }
}

void drawTopHud() {
  display.setCursor(0, 0);
  display.printf("R%u", static_cast<unsigned>(roundNum));
  char sc[16];
  snprintf(sc, sizeof(sc), "%lu", static_cast<unsigned long>(score));
  printCentered(sc, 0);
  for (uint8_t i = 0; i < MAX_LIVES; ++i) drawHeartOled(OLED_WIDTH - 20 + i * 7, 1, i < lives);
}

void drawPlayOled() {
  drawTopHud();
  const int barW = static_cast<int>(lroundf(OLED_WIDTH * (totalTime > 0 ? timeLeft / totalTime : 0)));
  display.drawRect(0, 9, OLED_WIDTH, 4, SSD1306_WHITE);
  if (barW > 2) display.fillRect(1, 10, barW - 2, 2, SSD1306_WHITE);

  printCentered(orderLine1, 15);

  switch (kind) {
    case CH_TAP_EXACT:
    case CH_MASH: {
      char buf[16];
      snprintf(buf, sizeof(buf), "%u / %u", static_cast<unsigned>(progress), static_cast<unsigned>(targetCount));
      printCentered(buf, 34, 2);
      break;
    }
    case CH_WATCH_ICON:
    case CH_NEVER_ICON:
    case CH_SECOND_ICON:
      if (!stepGap) {
        drawIconOled(curIcon, OLED_WIDTH / 2, 37);
        printCentered(ICON_NAMES[curIcon], 55);
      }
      break;
    case CH_DONT_CLICK:
    case CH_FAKE_OUT:
      printCentered(simonSaid ? "DON'T TOUCH!" : "DO THIS NOW!", 35);
      break;
    case CH_HOLD_FILL:
    case CH_HOLD_ZONE:
    case CH_TIMING_BAR: {
      display.drawRect(10, 36, 108, 12, SSD1306_WHITE);
      if (kind == CH_HOLD_ZONE || kind == CH_TIMING_BAR) {
        const int zx = 11 + static_cast<int>(lroundf(zoneStart * 106.0f));
        const int zw = static_cast<int>(lroundf((zoneEnd - zoneStart) * 106.0f));
        display.drawRect(zx, 34, zw, 16, SSD1306_WHITE);
      }
      if (kind == CH_TIMING_BAR) {
        const int cx = 11 + static_cast<int>(lroundf(meter * 104.0f));
        display.fillRect(cx, 37, 3, 10, SSD1306_WHITE);
      } else {
        const int fw = static_cast<int>(lroundf(fminf(1.0f, meter) * 106.0f));
        display.fillRect(11, 37, fw, 10, SSD1306_WHITE);
      }
      break;
    }
    case CH_GREEN_LIGHT:
      printCentered(lightPhase == 0 ? "RED - WAIT" : lightPhase == 1 ? "YELLOW..." : "GREEN! GO!", 34, 2);
      break;
    case CH_STOP_AT: {
      char buf[8];
      snprintf(buf, sizeof(buf), "%d", static_cast<int>(clockVal));
      printCentered(buf, 30, 3);
      break;
    }
  }
}

void draw() {
  display.clearDisplay();
  switch (state) {
    case State::Title:
      printCentered("SIMON SAYS", 1, 2);
      drawIconOled(static_cast<uint8_t>((frameCount / 30) % ICON_COUNT), OLED_WIDTH / 2, 33);
      if (bestScore && ((static_cast<int>(gameClock / 1.8f) & 1) == 1)) {
        char buf[24];
        snprintf(buf, sizeof(buf), "BEST %lu", static_cast<unsigned long>(bestScore));
        printCentered(buf, 55);
      } else if ((frameCount / 12) & 1) {
        printCentered("PRESS TO START", 55);
      }
      break;

    case State::Help:
      printCentered("HOW TO PLAY", 0);
      display.drawFastHLine(28, 9, 72, SSD1306_WHITE);
      printCentered("DO WHAT SIMON SAYS!", 14);
      printCentered("TAPS, HOLDS, PICTURES", 25);
      printCentered("TIMING & TRAPS!", 36);
      printCentered("NO 'SIMON SAYS'=TRAP!", 46);
      if ((frameCount / 12) & 1) printCentered("PRESS TO START", 56);
      break;

    case State::Announce:
      drawTopHud();
      printCentered(simonSaid ? "SIMON SAYS:" : "DO THIS NOW:", 16);
      printCentered(orderLine1, 31);
      printCentered(orderLine2, 46);
      break;

    case State::Play:
      drawPlayOled();
      break;

    case State::Feedback:
      drawTopHud();
      printCentered(feedbackOk ? "NICE!" : "OOPS!", 16, 2);
      printCentered(feedbackMsg, 38);
      if (feedbackOk && feedbackPts > 0) {
        char pts[20];
        snprintf(pts, sizeof(pts), "+%u  x%u", static_cast<unsigned>(feedbackPts), static_cast<unsigned>(streak));
        printCentered(pts, 53);
      }
      break;

    case State::GameOver:
      printCentered("GAME OVER", 0, 2);
      char line[28];
      snprintf(line, sizeof(line), "SCORE %lu  R%u", static_cast<unsigned long>(score),
               static_cast<unsigned>(roundNum));
      printCentered(line, 21);
      if (newBest) {
        printCentered("NEW HIGH SCORE!", 34);
      } else {
        snprintf(line, sizeof(line), "BEST %lu  R%u", static_cast<unsigned long>(bestScore),
                 static_cast<unsigned>(bestRound));
        printCentered(line, 34);
      }
      if (stateTime > 0.9f && ((frameCount / 12) & 1)) printCentered("PRESS TO PLAY AGAIN", 53);
      break;
  }
}

// ---------------- Big Screen ----------------

void describeGame(BigScreenLink::Message &out) {
  out.printf(R"(,"lives":%u,"icons":[)", static_cast<unsigned>(MAX_LIVES));
  for (uint8_t i = 0; i < ICON_COUNT; ++i) out.printf("%s\"%s\"", i ? "," : "", ICON_NAMES[i]);
  out.printf("]");
}

void reportState() {
  if (!bigScreen.linked()) return;
  BigScreenLink::Message &out = bigScreen.state();
  out.printf(R"(,"st":%u,"in":%lu,"rn":%u,"sc":%lu,"bs":%lu,"br":%u,"nb":%u,"hp":%u,"sk":%u)",
             static_cast<unsigned>(state), static_cast<unsigned long>(stateTime * 1000.0f),
             static_cast<unsigned>(roundNum), static_cast<unsigned long>(score), static_cast<unsigned long>(bestScore),
             static_cast<unsigned>(bestRound), newBest ? 1U : 0U, static_cast<unsigned>(lives),
             static_cast<unsigned>(streak));
  out.printf(R"(,"kd":%u,"ss":%u,"o1":"%s","o2":"%s","ti":%u,"tc":%u,"pg":%u)", static_cast<unsigned>(kind),
             simonSaid ? 1U : 0U, orderLine1, orderLine2, static_cast<unsigned>(targetIcon),
             static_cast<unsigned>(targetCount), static_cast<unsigned>(progress));
  out.printf(R"(,"ci":%u,"sg":%u,"si":%u,"sl":%u,"sn":%u,"mt":%.3f,"zs":%.2f,"ze":%.2f,"lp":%u,"cv":%d)",
             static_cast<unsigned>(curIcon), stepGap ? 1U : 0U, static_cast<unsigned>(stepIdx),
             static_cast<unsigned>(seqLen), static_cast<unsigned>(seenTargets), meter, zoneStart, zoneEnd,
             static_cast<unsigned>(lightPhase), static_cast<int>(clockVal));
  out.printf(R"(,"tl":%.2f,"td":%.2f,"ok":%u,"pt":%u,"ms":"%s")", timeLeft, totalTime, feedbackOk ? 1U : 0U,
             static_cast<unsigned>(feedbackPts), feedbackMsg);
  bigScreen.sendState();
}

// ---------------- Main ----------------

void setup() {
  bigScreen.begin("simon-says", 2, describeGame);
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

  prefs.begin("simonsays");
  bestScore = prefs.getUInt("best", 0);
  bestRound = prefs.getUShort("bestrnd", 0);
  setState(State::Title);
  play(SFX_TITLE);
  Serial.println("Simon Says v2 ready");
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
