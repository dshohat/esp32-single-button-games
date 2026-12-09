#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

static constexpr int16_t GROUND_Y = 58;
static constexpr int16_t PLAYER_X = 26;
static constexpr int16_t ENEMY_X = 102;
static constexpr int16_t MARKER_START_X = 92;
static constexpr int16_t IMPACT_X = 38;
static constexpr uint16_t HOLD_MS = 220;
static constexpr uint16_t DOUBLE_MS = 280;
static constexpr uint16_t JUMP_MS = 520;
static constexpr uint16_t LATE_MS = 70;
static constexpr uint8_t MAX_HEARTS = 3;
static constexpr uint8_t MAX_LEVEL = 20;
static constexpr uint8_t DEFEND_POINTS = 10;
static constexpr uint8_t STRIKE_POINTS = 25;
static constexpr uint8_t LEVEL_POINTS = 50;

enum class State { Title, Intro, Fight, Victory, GameOver, Complete };
enum class Phase { Rest, Windup, Open };
enum class Attack : uint8_t { Slash, High, Low };
enum class WeaponKind : uint8_t { Sword, Spear, Hammer, Axe, Twin };
struct Weapon {
  WeaponKind kind;
  const char* name;
  const char* tip;
  uint8_t slashPercent;
  uint8_t highPercent;  // the remaining attacks are low sweeps
};
static constexpr Weapon WEAPONS[] = {
    {WeaponKind::Sword, "sword", "Balanced attacks", 50, 25},
    {WeaponKind::Spear, "spear", "High thrusts: duck!", 25, 50},
    {WeaponKind::Hammer, "hammer", "No parry: duck, jump!", 0, 50},
    {WeaponKind::Axe, "axe", "Low sweeps: jump!", 35, 15},
    {WeaponKind::Twin, "twin blades", "Fast chains: parry!", 70, 15},
};
static constexpr uint8_t WEAPON_COUNT = sizeof(WEAPONS) / sizeof(WEAPONS[0]);

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
State state = State::Title;
Phase phase = Phase::Rest;
Attack attack = Attack::Slash;

bool buttonDown = false;
bool pressedEdge = false;
bool releasedEdge = false;
uint32_t buttonChangedAt = 0;

bool toneTimed = false;
uint32_t toneOffAt = 0;
uint16_t queuedHz = 0;
uint16_t queuedMs = 0;

uint8_t level = 1;
uint8_t hearts = MAX_HEARTS;
uint8_t enemyHp = 0;
uint8_t enemyMaxHp = 0;
uint8_t progress = 0;
uint8_t defensesNeeded = 0;
uint32_t score = 0;
uint32_t levelStartScore = 0;
uint32_t bestScore = 0;
const Weapon* weapon = &WEAPONS[0];

// Level timing: an attack lands exactly two beats after its warning tone.
uint16_t beatMs = 0;
uint16_t parryEarlyMs = 0;
uint16_t openMs = 0;

uint32_t windupAt = 0;
uint32_t phaseEndsAt = 0;
bool tickPlayed = false;
bool impactSampled = false;
bool crouchAtImpact = false;

uint32_t pressAt = 0;
uint32_t jumpAt = 0;
bool holdArmed = false;
bool doubleArmed = false;

uint32_t lungeUntil = 0;
uint32_t hurtUntil = 0;
uint32_t enemyHurtUntil = 0;
uint32_t enemyStrikeUntil = 0;
uint32_t sparkUntil = 0;
const char* popup = "";
uint32_t popupUntil = 0;
uint32_t deadline = 0;

void initBuzzer() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 8);
#else
  ledcSetup(0, 2000, 8);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
}

void setTone(uint16_t frequency) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, frequency);
#else
  ledcWriteTone(0, frequency);
#endif
}

void playTone(uint16_t frequency, uint16_t durationMs, uint16_t nextHz = 0, uint16_t nextMs = 0) {
  setTone(frequency);
  toneOffAt = millis() + durationMs;
  toneTimed = true;
  queuedHz = nextHz;
  queuedMs = nextMs;
}

void updateTone(uint32_t now) {
  if (!toneTimed || static_cast<int32_t>(now - toneOffAt) < 0) return;
  if (queuedMs > 0) {
    playTone(queuedHz, queuedMs);
  } else {
    setTone(0);
    toneTimed = false;
  }
}

void updateButton(uint32_t now) {
  pressedEdge = false;
  releasedEdge = false;
  const bool down = digitalRead(PIN_BUTTON) == LOW;
  // React on the first edge, then ignore bounce for 30 ms.
  if (down != buttonDown && now - buttonChangedAt >= 30) {
    buttonDown = down;
    buttonChangedAt = now;
    pressedEdge = down;
    releasedEdge = !down;
  }
}

bool before(uint32_t now, uint32_t moment) { return static_cast<int32_t>(now - moment) < 0; }

bool airborne(uint32_t now) { return now - jumpAt < JUMP_MS; }

bool crouching(uint32_t now) {
  return holdArmed && buttonDown && now - pressAt >= HOLD_MS && !airborne(now);
}

void showPopup(uint32_t now, const char* text) {
  popup = text;
  popupUntil = now + 600;
}

uint16_t cueHz() {
  // The warning pitch tells the attacks apart by ear.
  return attack == Attack::High ? 1200 : attack == Attack::Low ? 350 : 700;
}

void startLevel(uint32_t now) {
  // Everything tightens a little on each of the 20 levels.
  const uint8_t step = level - 1;
  beatMs = 450 - 6 * step;
  parryEarlyMs = 200 - 3 * step;
  openMs = 1500 - 35 * step;
  defensesNeeded = 3 + step / 6;
  enemyMaxHp = 2 + step / 7;
  enemyHp = enemyMaxHp;
  progress = 0;
  // The first three levels teach the moves against a sword; then the weapons rotate.
  weapon = &WEAPONS[level <= 3 ? 0 : (level - 3) % WEAPON_COUNT];
  levelStartScore = score;
  state = State::Intro;
  deadline = now + 2500;
}

void newGame(uint32_t now) {
  level = 1;
  hearts = MAX_HEARTS;
  score = 0;
  startLevel(now);
}

void startFight(uint32_t now) {
  pressAt = now - 60000;
  jumpAt = now - 60000;
  holdArmed = false;
  doubleArmed = false;
  lungeUntil = hurtUntil = enemyHurtUntil = enemyStrikeUntil = sparkUntil = popupUntil = now;
  phase = Phase::Rest;
  phaseEndsAt = now + 2 * beatMs;
  state = State::Fight;
}

void startWindup(uint32_t now) {
  const uint8_t roll = random(100);
  if (level == 1) {
    attack = Attack::Slash;
  } else if (level == 2) {
    attack = roll < 40 ? Attack::Low : Attack::Slash;
  } else {
    attack = roll < weapon->slashPercent                          ? Attack::Slash
             : roll < weapon->slashPercent + weapon->highPercent ? Attack::High
                                                                 : Attack::Low;
  }
  windupAt = now;
  tickPlayed = false;
  impactSampled = false;
  phase = Phase::Windup;
  playTone(cueHz(), 60);
}

void strikeEnemy(uint32_t now) {
  enemyHp--;
  score += STRIKE_POINTS;
  progress = 0;
  lungeUntil = now + 300;
  enemyHurtUntil = now + 400;
  if (enemyHp == 0) {
    score += LEVEL_POINTS * level;
    if (level == MAX_LEVEL && score > bestScore) bestScore = score;
    state = level == MAX_LEVEL ? State::Complete : State::Victory;
    deadline = now + 2200;
    playTone(1500, 150, 2200, 400);
    return;
  }
  phase = Phase::Rest;
  phaseEndsAt = now + 3 * beatMs;
  playTone(1800, 60, 2400, 100);
}

void handlePress(uint32_t now) {
  if (phase == Phase::Open) {
    strikeEnemy(now);
    return;
  }
  if (!airborne(now) && doubleArmed && now - pressAt <= DOUBLE_MS) {
    jumpAt = now;
    doubleArmed = false;
    holdArmed = false;
    return;
  }
  // Every other press is a parry right away; holding it on turns it into a duck.
  pressAt = now;
  doubleArmed = !airborne(now);
  holdArmed = true;
}

void resolveAttack(uint32_t now) {
  const uint32_t impactAt = windupAt + 2 * beatMs;
  const bool airAtImpact = impactAt - jumpAt < JUMP_MS;
  const int32_t pressOffset = static_cast<int32_t>(pressAt - impactAt);
  bool defended = false;
  switch (attack) {
    case Attack::Slash:
      defended = !airAtImpact && !crouchAtImpact && pressOffset >= -parryEarlyMs &&
                 pressOffset <= LATE_MS;
      break;
    case Attack::High:
      defended = crouchAtImpact;
      break;
    case Attack::Low:
      defended = airAtImpact;
      break;
  }
  enemyStrikeUntil = now + 200;
  phase = Phase::Rest;
  // The next attack starts on a beat; later levels and twin blades chain attacks.
  const uint8_t restBeats =
      weapon->kind == WeaponKind::Twin ? 1 : random(level >= 6 ? 1 : 2, level >= 16 ? 3 : 4);
  phaseEndsAt = impactAt + beatMs * restBeats;

  if (!defended) {
    hearts--;
    if (progress > 0) progress--;
    hurtUntil = now + 500;
    showPopup(now, "OUCH!");
    if (hearts > 0) {
      playTone(150, 250);
      return;
    }
    if (score > bestScore) bestScore = score;
    state = State::GameOver;
    deadline = now + 700;
    playTone(200, 200, 120, 500);
    Serial.printf("Defeated on level %u, score %lu\n", level, static_cast<unsigned long>(score));
    return;
  }

  progress++;
  score += DEFEND_POINTS;
  if (attack == Attack::Slash) sparkUntil = now + 150;
  if (progress >= defensesNeeded) {
    phase = Phase::Open;
    phaseEndsAt = now + openMs;
    popupUntil = now;
    playTone(900, 60, 1300, 120);
    return;
  }
  if (attack == Attack::Slash) {
    showPopup(now, "PARRY!");
    playTone(2000, 40, 2600, 30);
  } else {
    showPopup(now, attack == Attack::High ? "DUCKED!" : "JUMPED!");
    playTone(1500, 50);
  }
}

void updateFight(uint32_t now) {
  if (pressedEdge) handlePress(now);
  if (releasedEdge) holdArmed = false;
  if (state != State::Fight) return;

  switch (phase) {
    case Phase::Rest:
      if (!before(now, phaseEndsAt)) startWindup(now);
      break;

    case Phase::Windup: {
      const uint32_t elapsed = now - windupAt;
      if (!tickPlayed && elapsed >= beatMs) {
        tickPlayed = true;
        playTone(cueHz(), 20);
      }
      if (!impactSampled && elapsed >= 2u * beatMs) {
        impactSampled = true;
        crouchAtImpact = crouching(now);
      }
      // A parry may land a moment late, so judge the attack after a short grace.
      if (elapsed >= 2u * beatMs + LATE_MS) resolveAttack(now);
      break;
    }

    case Phase::Open:
      if (!before(now, phaseEndsAt)) {
        progress = 0;
        showPopup(now, "TOO SLOW");
        phase = Phase::Rest;
        phaseEndsAt = now + beatMs;
      }
      break;
  }
}

void drawCentered(const char* text, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int16_t>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
}

void drawFighter(int16_t x, int8_t facing, bool crouched, int16_t lift, int8_t swordDx,
                 int8_t swordDy, bool hat, WeaponKind kind) {
  const int16_t feet = GROUND_Y - lift;
  const int16_t hip = feet - (crouched ? 4 : 8);
  const int16_t shoulder = hip - (crouched ? 5 : 8);
  const int16_t head = shoulder - 3;
  const int16_t handX = x + facing * 4;
  const int16_t handY = shoulder + 3;
  display.drawLine(x, hip, x - 3, feet, SSD1306_WHITE);
  display.drawLine(x, hip, x + 3, feet, SSD1306_WHITE);
  display.drawFastVLine(x, shoulder, hip - shoulder, SSD1306_WHITE);
  display.drawCircle(x, head, 2, SSD1306_WHITE);
  if (hat) display.fillTriangle(x - 5, head - 2, x + 5, head - 2, x, head - 5, SSD1306_WHITE);
  display.drawLine(x, shoulder + 1, handX, handY, SSD1306_WHITE);

  const int16_t reachX = facing * swordDx;
  const int16_t tipX = handX + reachX;
  const int16_t tipY = handY + swordDy;
  switch (kind) {
    case WeaponKind::Sword:
      display.drawLine(handX, handY, tipX, tipY, SSD1306_WHITE);
      break;
    case WeaponKind::Spear:
      // Long shaft that runs through the hand, with a point at the far end.
      display.drawLine(handX - reachX / 2, handY - swordDy / 2, tipX + reachX / 2,
                       tipY + swordDy / 2, SSD1306_WHITE);
      display.fillCircle(tipX + reachX / 2, tipY + swordDy / 2, 1, SSD1306_WHITE);
      break;
    case WeaponKind::Hammer:
      display.drawLine(handX, handY, tipX, tipY, SSD1306_WHITE);
      display.fillRect(tipX - 2, tipY - 2, 5, 5, SSD1306_WHITE);
      break;
    case WeaponKind::Axe:
      display.drawLine(handX, handY, tipX, tipY, SSD1306_WHITE);
      display.fillTriangle(tipX, tipY, tipX + facing * 4, tipY - 2, tipX + facing * 4, tipY + 3,
                           SSD1306_WHITE);
      break;
    case WeaponKind::Twin:
      display.drawLine(handX, handY, handX + reachX * 2 / 3, handY + swordDy * 2 / 3,
                       SSD1306_WHITE);
      display.drawLine(handX - facing * 2, handY + 2, handX - facing * 2 + reachX * 2 / 3,
                       handY + 2 + swordDy * 2 / 3, SSD1306_WHITE);
      break;
  }
}

void drawHud() {
  char text[6];
  for (uint8_t i = 0; i < hearts; i++) display.fillRect(i * 6, 1, 4, 5, SSD1306_WHITE);
  snprintf(text, sizeof(text), "L%u", level);
  drawCentered(text, 0, 1);
  for (uint8_t i = 0; i < enemyMaxHp; i++) {
    if (i < enemyHp) {
      display.fillRect(124 - i * 6, 1, 4, 5, SSD1306_WHITE);
    } else {
      display.drawRect(124 - i * 6, 1, 4, 5, SSD1306_WHITE);
    }
  }
  // Guard meter: fills with each defended attack, full means the enemy is open.
  const int16_t left = (OLED_WIDTH - (defensesNeeded * 10 - 2)) / 2;
  for (uint8_t i = 0; i < defensesNeeded; i++) {
    if (i < progress || phase == Phase::Open) {
      display.fillRect(left + i * 10, 9, 8, 3, SSD1306_WHITE);
    } else {
      display.drawRect(left + i * 10, 9, 8, 3, SSD1306_WHITE);
    }
  }
}

void drawFight(uint32_t now) {
  drawHud();
  display.drawFastHLine(0, GROUND_Y + 1, OLED_WIDTH, SSD1306_WHITE);
  for (int16_t y = 36; y < GROUND_Y; y += 3) display.drawPixel(IMPACT_X, y, SSD1306_WHITE);
  const bool blink = (now / 60) % 2 == 0;

  int16_t playerX = PLAYER_X;
  int16_t lift = 0;
  int8_t swordDx = 5, swordDy = -8;
  const bool crouched = crouching(now);
  if (airborne(now)) {
    const float t = (now - jumpAt) / static_cast<float>(JUMP_MS);
    lift = lroundf(64.0f * t * (1.0f - t));
  }
  if (before(now, lungeUntil)) {
    playerX += 10;
    swordDx = 12;
    swordDy = -1;
  } else if (now - pressAt < 150 && !crouched) {
    swordDx = 2;
    swordDy = -11;
  }
  if (!before(now, hurtUntil) || blink) {
    drawFighter(playerX, 1, crouched, lift, swordDx, swordDy, false, WeaponKind::Sword);
  }

  swordDx = 5;
  swordDy = -8;
  if (before(now, enemyStrikeUntil)) {
    swordDx = attack == Attack::Low ? 9 : 11;
    swordDy = attack == Attack::High ? -5 : attack == Attack::Low ? 10 : 1;
  } else if (phase == Phase::Windup) {
    swordDx = attack == Attack::High ? -9 : attack == Attack::Low ? -7 : -3;
    swordDy = attack == Attack::High ? -5 : attack == Attack::Low ? 6 : -11;
  } else if (phase == Phase::Open) {
    swordDx = 6;
    swordDy = 4;
  }
  if (!before(now, enemyHurtUntil) || blink) {
    drawFighter(ENEMY_X, -1, phase == Phase::Open, 0, swordDx, swordDy, true, weapon->kind);
  }

  if (phase == Phase::Windup) {
    // The marker flies at head, body or foot height and lands on the dotted line.
    float t = (now - windupAt) / (2.0f * beatMs);
    if (t > 1.0f) t = 1.0f;
    const int16_t x = MARKER_START_X - lroundf((MARKER_START_X - IMPACT_X) * t);
    const int16_t y = attack == Attack::High ? 40 : attack == Attack::Low ? 56 : 47;
    display.drawFastHLine(x, y, 9, SSD1306_WHITE);
    display.drawLine(x, y, x + 3, y - 3, SSD1306_WHITE);
    display.drawLine(x, y, x + 3, y + 3, SSD1306_WHITE);
    if (level <= 3) {
      drawCentered(attack == Attack::High  ? "DUCK: hold"
                   : attack == Attack::Low ? "JUMP: press 2x"
                                           : "PARRY: press",
                   14, 1);
    }
  }
  if (before(now, sparkUntil)) {
    display.drawLine(IMPACT_X - 3, 44, IMPACT_X + 3, 50, SSD1306_WHITE);
    display.drawLine(IMPACT_X - 3, 50, IMPACT_X + 3, 44, SSD1306_WHITE);
    display.drawFastHLine(IMPACT_X - 4, 47, 9, SSD1306_WHITE);
  }

  if (phase == Phase::Open) {
    if ((now / 150) % 2 == 0) drawCentered("STRIKE!", 14, 2);
  } else if (before(now, popupUntil)) {
    drawCentered(popup, 24, 1);
  }
}

void render(uint32_t now) {
  char text[22];
  display.clearDisplay();
  switch (state) {
    case State::Title:
      drawCentered("BLADE DUEL", 0, 2);
      drawCentered("Press = parry", 20, 1);
      drawCentered("Hold = duck", 29, 1);
      drawCentered("Double press = jump", 38, 1);
      drawCentered("Press to start", 54, 1);
      break;

    case State::Intro:
      snprintf(text, sizeof(text), "LEVEL %u", level);
      drawCentered(text, 2, 2);
      snprintf(text, sizeof(text), "Enemy: %s", weapon->name);
      drawCentered(text, 24, 1);
      drawCentered(level == 1   ? "Press to parry"
                   : level == 2 ? "New: press 2x to jump"
                   : level == 3 ? "New: hold to duck"
                                : weapon->tip,
                   36, 1);
      if (level <= 3) drawCentered("Fill the bar, strike", 48, 1);
      break;

    case State::Fight:
      drawFight(now);
      break;

    case State::Victory:
      drawCentered("VICTORY", 8, 2);
      snprintf(text, sizeof(text), "Level %u cleared", level);
      drawCentered(text, 34, 1);
      snprintf(text, sizeof(text), "Score %lu", static_cast<unsigned long>(score));
      drawCentered(text, 46, 1);
      break;

    case State::GameOver:
      drawCentered("DEFEATED", 0, 2);
      snprintf(text, sizeof(text), "Level %u", level);
      drawCentered(text, 22, 1);
      snprintf(text, sizeof(text), "Score %lu", static_cast<unsigned long>(score));
      drawCentered(text, 32, 1);
      snprintf(text, sizeof(text), "Best %lu", static_cast<unsigned long>(bestScore));
      drawCentered(text, 42, 1);
      drawCentered("Press: retry level", 54, 1);
      break;

    case State::Complete:
      drawCentered("YOU WIN!", 0, 2);
      snprintf(text, sizeof(text), "All %u levels beaten", MAX_LEVEL);
      drawCentered(text, 22, 1);
      snprintf(text, sizeof(text), "Score %lu", static_cast<unsigned long>(score));
      drawCentered(text, 32, 1);
      snprintf(text, sizeof(text), "Best %lu", static_cast<unsigned long>(bestScore));
      drawCentered(text, 42, 1);
      drawCentered("Press: play again", 54, 1);
      break;
  }
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  initBuzzer();
  Wire.begin(PIN_SDA, PIN_SCL);
  randomSeed(esp_random());

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false);
  Serial.println("Blade duel ready");
}

void loop() {
  const uint32_t now = millis();
  updateButton(now);
  updateTone(now);
  const bool timeUp = !before(now, deadline);

  switch (state) {
    case State::Title:
      if (pressedEdge) newGame(now);
      break;

    case State::Intro:
      if (timeUp) startFight(now);
      break;

    case State::Fight:
      updateFight(now);
      break;

    case State::Victory:
      if (!timeUp) break;
      level++;
      if (hearts < MAX_HEARTS) hearts++;
      startLevel(now);
      break;

    case State::GameOver:
      if (pressedEdge && timeUp) {
        // Retry the same level; points from the failed attempt do not count.
        hearts = MAX_HEARTS;
        score = levelStartScore;
        startLevel(now);
      }
      break;

    case State::Complete:
      if (pressedEdge && timeUp) newGame(now);
      break;
  }

  render(now);
}
