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

static constexpr int16_t SCOPE_X = 64;
static constexpr int16_t SCOPE_Y = 32;
static constexpr int16_t SCOPE_R = 31;
static constexpr float SWING_X = 28.0f;
static constexpr float SWING_Y = 17.0f;
static constexpr uint8_t SHOTS_PER_TURN = 3;
static constexpr uint8_t RING_COUNT = 5;
static constexpr uint8_t RING_RADIUS[RING_COUNT] = {2, 5, 8, 11, 14};
static constexpr uint8_t RING_POINTS[RING_COUNT] = {10, 7, 5, 3, 1};
// The target moves faster on every shot of a turn.
static constexpr float SHOT_SPEED[SHOTS_PER_TURN] = {1.0f, 1.3f, 1.6f};

enum class State { Title, Aim, ShotResult, TurnResult };
struct Hole {
  int8_t dx;
  int8_t dy;
};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
State state = State::Title;

bool buttonDown = false;
bool pressedEdge = false;
uint32_t buttonChangedAt = 0;

bool toneTimed = false;
uint32_t toneOffAt = 0;
uint16_t queuedHz = 0;
uint16_t queuedMs = 0;

float phaseX = 0, phaseY = 0, rateX = 0, rateY = 0;
float targetX = SCOPE_X, targetY = SCOPE_Y;
uint8_t shotsTaken = 0;
uint8_t shotPoints[SHOTS_PER_TURN];
uint8_t turnScore = 0;
uint8_t bestScore = 0;
bool newBest = false;
Hole holes[SHOTS_PER_TURN];
uint8_t holeCount = 0;

uint32_t deadline = 0;
uint32_t lastFrameAt = 0;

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
  const bool down = digitalRead(PIN_BUTTON) == LOW;
  // React on the first edge, then ignore bounce for 30 ms.
  if (down != buttonDown && now - buttonChangedAt >= 30) {
    buttonDown = down;
    buttonChangedAt = now;
    pressedEdge = down;
  }
}

void moveTarget(float dt) {
  phaseX += rateX * dt;
  phaseY += rateY * dt;
  targetX = SCOPE_X + SWING_X * sinf(phaseX);
  targetY = SCOPE_Y + SWING_Y * sinf(phaseY);
}

void startShot() {
  const float speed = SHOT_SPEED[shotsTaken];
  phaseX = random(0, 628) / 100.0f;
  phaseY = random(0, 628) / 100.0f;
  rateX = random(160, 241) / 100.0f * speed;
  rateY = random(260, 361) / 100.0f * speed;
  moveTarget(0.0f);
  state = State::Aim;
}

void startTurn() {
  shotsTaken = 0;
  turnScore = 0;
  holeCount = 0;
  startShot();
}

void fire(uint32_t now) {
  const float dx = SCOPE_X - targetX;
  const float dy = SCOPE_Y - targetY;
  const float distance = sqrtf(dx * dx + dy * dy);
  uint8_t points = 0;
  for (uint8_t i = 0; i < RING_COUNT; i++) {
    if (distance <= RING_RADIUS[i]) {
      points = RING_POINTS[i];
      break;
    }
  }
  if (points > 0) {
    holes[holeCount++] = {static_cast<int8_t>(lroundf(dx)), static_cast<int8_t>(lroundf(dy))};
  }

  shotPoints[shotsTaken++] = points;
  turnScore += points;
  state = State::ShotResult;
  deadline = now + 1200;
  if (points > 0) {
    playTone(2400, 30, 600 + points * 120, 120);
  } else {
    playTone(2400, 30, 150, 250);
  }
  Serial.printf("Shot %u: %u points\n", shotsTaken, points);
}

void endTurn(uint32_t now) {
  newBest = turnScore > bestScore;
  if (newBest) {
    bestScore = turnScore;
    playTone(1500, 120, 2000, 250);
  }
  state = State::TurnResult;
  deadline = now + 700;
  Serial.printf("Turn score %u, best %u\n", turnScore, bestScore);
}

void drawCentered(const char* text, int16_t centerX, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor(centerX - static_cast<int16_t>(strlen(text)) * 3 * size, y);
  display.print(text);
}

void drawTarget() {
  const int16_t x = lroundf(targetX);
  const int16_t y = lroundf(targetY);
  display.fillCircle(x, y, RING_RADIUS[0], SSD1306_WHITE);
  for (uint8_t i = 1; i < RING_COUNT; i++) display.drawCircle(x, y, RING_RADIUS[i], SSD1306_WHITE);
  for (uint8_t i = 0; i < holeCount; i++) {
    // Black ring keeps a hole visible inside the white bullseye.
    display.fillCircle(x + holes[i].dx, y + holes[i].dy, 2, SSD1306_BLACK);
    display.fillCircle(x + holes[i].dx, y + holes[i].dy, 1, SSD1306_WHITE);
  }
}

void drawScope() {
  // Black out everything outside the scope circle.
  for (int16_t y = 0; y < OLED_HEIGHT; y++) {
    const int16_t dy = y - SCOPE_Y;
    if (abs(dy) > SCOPE_R) {
      display.drawFastHLine(0, y, OLED_WIDTH, SSD1306_BLACK);
      continue;
    }
    const int16_t half = sqrtf(SCOPE_R * SCOPE_R - dy * dy);
    display.drawFastHLine(0, y, SCOPE_X - half, SSD1306_BLACK);
    display.drawFastHLine(SCOPE_X + half + 1, y, OLED_WIDTH - SCOPE_X - half - 1, SSD1306_BLACK);
  }
  display.drawCircle(SCOPE_X, SCOPE_Y, SCOPE_R, SSD1306_WHITE);

  display.drawFastHLine(SCOPE_X - SCOPE_R, SCOPE_Y, SCOPE_R - 3, SSD1306_WHITE);
  display.drawFastHLine(SCOPE_X + 4, SCOPE_Y, SCOPE_R - 3, SSD1306_WHITE);
  display.drawFastVLine(SCOPE_X, SCOPE_Y - SCOPE_R, SCOPE_R - 3, SSD1306_WHITE);
  display.drawFastVLine(SCOPE_X, SCOPE_Y + 4, SCOPE_R - 3, SSD1306_WHITE);
}

void drawGame() {
  char text[8];
  drawTarget();
  drawScope();

  drawCentered("AMMO", 15, 2, 1);
  for (uint8_t i = 0; i < SHOTS_PER_TURN - shotsTaken; i++) {
    display.fillRect(3 + i * 9, 13, 5, 9, SSD1306_WHITE);
  }
  drawCentered("BEST", 15, 44, 1);
  snprintf(text, sizeof(text), "%u", bestScore);
  drawCentered(text, 15, 54, 1);

  drawCentered("PTS", 113, 2, 1);
  snprintf(text, sizeof(text), "%u", turnScore);
  drawCentered(text, 113, 12, 2);

  if (state == State::ShotResult) {
    const uint8_t points = shotPoints[shotsTaken - 1];
    if (points == 0) {
      drawCentered("MISS", 113, 46, 1);
    } else {
      drawCentered(points == RING_POINTS[0] ? "BULL" : "HIT", 113, 38, 1);
      snprintf(text, sizeof(text), "%u", points);
      drawCentered(text, 113, 48, 2);
    }
  }
}

void render() {
  display.clearDisplay();
  if (state == State::Title) {
    drawCentered("SNIPER", 64, 2, 2);
    drawCentered("Hit the moving target", 64, 24, 1);
    drawCentered("3 shots per turn", 64, 34, 1);
    drawCentered("Press to start", 64, 52, 1);
  } else if (state == State::TurnResult) {
    char text[24];
    drawCentered("TURN OVER", 64, 0, 2);
    snprintf(text, sizeof(text), "%u + %u + %u = %u", shotPoints[0], shotPoints[1], shotPoints[2],
             turnScore);
    drawCentered(text, 64, 22, 1);
    if (newBest) {
      drawCentered("NEW BEST!", 64, 36, 1);
    } else {
      snprintf(text, sizeof(text), "Best %u", bestScore);
      drawCentered(text, 64, 36, 1);
    }
    drawCentered("Press: next turn", 64, 54, 1);
  } else {
    drawGame();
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
  Serial.println("Sniper ready");
  lastFrameAt = millis();
}

void loop() {
  const uint32_t now = millis();
  float dt = (now - lastFrameAt) / 1000.0f;
  if (dt > 0.05f) dt = 0.05f;
  lastFrameAt = now;

  updateButton(now);
  updateTone(now);
  const bool timeUp = static_cast<int32_t>(now - deadline) >= 0;

  switch (state) {
    case State::Title:
      if (pressedEdge) startTurn();
      break;

    case State::Aim:
      moveTarget(dt);
      if (pressedEdge) fire(now);
      break;

    case State::ShotResult:
      if (!timeUp) break;
      if (shotsTaken == SHOTS_PER_TURN) {
        endTurn(now);
      } else {
        startShot();
      }
      break;

    case State::TurnResult:
      if (pressedEdge && timeUp) startTurn();
      break;
  }

  render();
}
