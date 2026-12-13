#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

static constexpr int16_t GROUND_Y = 58;
static constexpr int16_t DINO_X = 10;
static constexpr int16_t DINO_SIZE = 16;
static constexpr float GRAVITY = 800.0f;             // px/s^2
static constexpr float JUMP_VELOCITY = 220.0f;       // px/s
static constexpr float SHORT_HOP_VELOCITY = 80.0f;   // upward speed kept when the button is released early
static constexpr float START_SPEED = 70.0f;          // px/s
static constexpr float MAX_SPEED = 170.0f;
static constexpr uint32_t FRAME_MS = 30;
static constexpr uint32_t DEBOUNCE_MS = 30;
static constexpr uint32_t JUMP_BUFFER_MS = 150;
static constexpr uint32_t RESTART_LOCKOUT_MS = 600;
static constexpr uint8_t MAX_OBSTACLES = 3;
static constexpr uint8_t PEBBLE_COUNT = 6;
static constexpr uint8_t CLOUD_COUNT = 2;

// 16x16 dino frames; rows 0-13 are shared, only the legs differ.
#define DINO_BODY                                                         \
  0x00, 0x7E, 0x00, 0xDF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xF8, 0x00, 0xFC, \
      0x81, 0xF0, 0x83, 0xF0, 0xCF, 0xF0, 0xFF, 0xE8, 0x7F, 0xE0, 0x3F,   \
      0xE0, 0x1F, 0xC0, 0x0C, 0xC0
static const uint8_t PROGMEM DINO_STAND[] = {DINO_BODY, 0x08, 0x40, 0x0C, 0x60};
static const uint8_t PROGMEM DINO_RUN_LEFT[] = {DINO_BODY, 0x0C, 0x40, 0x00, 0x60};
static const uint8_t PROGMEM DINO_RUN_RIGHT[] = {DINO_BODY, 0x08, 0x60, 0x0C, 0x00};

struct Obstacle {
  float x;
  uint8_t width;
  uint8_t height;
  bool doubleCactus;
  bool active;
};

struct Pebble {
  float x;
  uint8_t dy;
  uint8_t length;
};

struct Cloud {
  float x;
  uint8_t y;
};

struct Box {
  int16_t x, y, w, h;
};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;

enum class GameState { Title, Playing, GameOver };
GameState gameState = GameState::Title;

bool stableButtonState = HIGH;
uint32_t buttonChangedAt = 0;
bool jumpQueued = false;
uint32_t jumpPressedAt = 0;

bool toneOn = false;
uint32_t toneEndsAt = 0;

float dinoHeight = 0;
float dinoVelocity = 0;
float speed = START_SPEED;
float distance = 0;
float nextSpawnDistance = 0;
uint32_t score = 0;
uint32_t highScore = 0;
uint32_t lastMilestone = 0;
uint32_t lastFrameAt = 0;
uint32_t gameOverAt = 0;

Obstacle obstacles[MAX_OBSTACLES];
Pebble pebbles[PEBBLE_COUNT];
Cloud clouds[CLOUD_COUNT];

void initBuzzer() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 8);
#else
  ledcSetup(0, 2000, 8);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
}

void writeTone(uint16_t frequency) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, frequency);
#else
  ledcWriteTone(0, frequency);
#endif
}

void playTone(uint16_t frequency, uint16_t durationMs) {
  writeTone(frequency);
  toneOn = true;
  toneEndsAt = millis() + durationMs;
}

void updateTone(uint32_t now) {
  if (toneOn && static_cast<int32_t>(now - toneEndsAt) >= 0) {
    writeTone(0);
    toneOn = false;
  }
}

// Leading-edge debounce: react instantly, then ignore bounce for DEBOUNCE_MS.
bool updateButton(uint32_t now) {
  const bool reading = digitalRead(PIN_BUTTON);
  if (reading != stableButtonState && now - buttonChangedAt >= DEBOUNCE_MS) {
    stableButtonState = reading;
    buttonChangedAt = now;
    return stableButtonState == LOW;
  }
  return false;
}

bool buttonHeld() { return stableButtonState == LOW; }

bool overlaps(const Box& a, const Box& b) {
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

int16_t dinoTop() { return GROUND_Y - DINO_SIZE - static_cast<int16_t>(dinoHeight); }

void drawDino(int16_t top, const uint8_t* frame, bool dead) {
  display.drawBitmap(DINO_X, top, frame, DINO_SIZE, DINO_SIZE, SSD1306_WHITE);
  if (dead) {
    display.fillRect(DINO_X + 9, top, 3, 3, SSD1306_BLACK);
    display.drawPixel(DINO_X + 9, top, SSD1306_WHITE);
    display.drawPixel(DINO_X + 11, top, SSD1306_WHITE);
    display.drawPixel(DINO_X + 10, top + 1, SSD1306_WHITE);
    display.drawPixel(DINO_X + 9, top + 2, SSD1306_WHITE);
    display.drawPixel(DINO_X + 11, top + 2, SSD1306_WHITE);
  }
}

void drawCactus(int16_t x, uint8_t width, uint8_t height) {
  const int16_t top = GROUND_Y - height;
  const int16_t trunkX = x + (width - 3) / 2;
  const int16_t armWidth = trunkX - x;
  const int16_t armThickness = width >= 9 ? 2 : 1;

  display.fillRect(trunkX, top, 3, height, SSD1306_WHITE);

  const int16_t leftArmTop = top + height / 4;
  const int16_t leftArmLen = height / 3;
  display.fillRect(x, leftArmTop, armThickness, leftArmLen, SSD1306_WHITE);
  display.fillRect(x, leftArmTop + leftArmLen - 2, armWidth, 2, SSD1306_WHITE);

  const int16_t rightArmTop = top + height / 6;
  const int16_t rightArmLen = height / 3;
  display.fillRect(x + width - armThickness, rightArmTop, armThickness, rightArmLen, SSD1306_WHITE);
  display.fillRect(trunkX + 3, rightArmTop + rightArmLen - 2, armWidth, 2, SSD1306_WHITE);
}

void drawObstacle(const Obstacle& o) {
  const int16_t x = static_cast<int16_t>(o.x);
  if (o.doubleCactus) {
    drawCactus(x, 7, o.height);
    drawCactus(x + 8, 7, o.height);
  } else {
    drawCactus(x, o.width, o.height);
  }
}

void drawCloud(int16_t x, int16_t y) {
  display.fillRoundRect(x, y + 2, 14, 5, 2, SSD1306_WHITE);
  display.fillRoundRect(x + 3, y, 8, 5, 2, SSD1306_WHITE);
  display.fillRoundRect(x + 1, y + 3, 12, 3, 1, SSD1306_BLACK);
  display.fillRoundRect(x + 4, y + 1, 6, 3, 1, SSD1306_BLACK);
}

void drawGround() {
  display.drawFastHLine(0, GROUND_Y, OLED_WIDTH, SSD1306_WHITE);
  for (const Pebble& p : pebbles) {
    display.drawFastHLine(static_cast<int16_t>(p.x), GROUND_Y + 2 + p.dy, p.length, SSD1306_WHITE);
  }
}

void drawScore() {
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  if (highScore > 0) {
    display.setCursor(OLED_WIDTH - 14 * 6, 0);
    display.printf("HI %05lu %05lu", static_cast<unsigned long>(highScore),
                   static_cast<unsigned long>(score));
  } else {
    display.setCursor(OLED_WIDTH - 5 * 6, 0);
    display.printf("%05lu", static_cast<unsigned long>(score));
  }
}

void drawGame(bool dead) {
  display.clearDisplay();
  for (const Cloud& c : clouds) drawCloud(static_cast<int16_t>(c.x), c.y);
  drawGround();
  for (const Obstacle& o : obstacles) {
    if (o.active) drawObstacle(o);
  }

  const uint8_t* frame = DINO_STAND;
  if (!dead && dinoHeight <= 0) {
    frame = (static_cast<uint32_t>(distance / 6) % 2) ? DINO_RUN_LEFT : DINO_RUN_RIGHT;
  }
  drawDino(dinoTop(), frame, dead);
  drawScore();
}

void showTitle() {
  display.clearDisplay();
  drawGround();
  drawDino(GROUND_Y - DINO_SIZE, DINO_STAND, false);
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(10, 6);
  display.print("DINO JUMP");
  display.setTextSize(1);
  display.setCursor(36, 30);
  display.print("Press to start");
  display.setCursor(36, 42);
  display.printf("HI %05lu", static_cast<unsigned long>(highScore));
  display.display();
}

void resetScenery() {
  for (Pebble& p : pebbles) {
    p.x = random(0, OLED_WIDTH);
    p.dy = random(0, 4);
    p.length = random(1, 4);
  }
  for (uint8_t i = 0; i < CLOUD_COUNT; i++) {
    clouds[i].x = 30 + i * 60 + random(0, 20);
    clouds[i].y = random(10, 24);
  }
}

void startGame(uint32_t now) {
  gameState = GameState::Playing;
  dinoHeight = 0;
  dinoVelocity = 0;
  speed = START_SPEED;
  distance = 0;
  score = 0;
  lastMilestone = 0;
  nextSpawnDistance = 40;
  jumpQueued = false;
  for (Obstacle& o : obstacles) o.active = false;
  resetScenery();
  lastFrameAt = now;
  Serial.println("Game start");
}

void spawnObstacle() {
  for (Obstacle& o : obstacles) {
    if (o.active) continue;
    const long kind = random(0, score >= 100 ? 3 : 2);
    o.x = OLED_WIDTH;
    o.active = true;
    o.doubleCactus = kind == 2;
    if (kind == 0) {
      o.width = 7;
      o.height = 12;
    } else if (kind == 1) {
      o.width = 9;
      o.height = 17;
    } else {
      o.width = 15;
      o.height = 12;
    }
    const long minGap = static_cast<long>(speed * 0.9f) + 30;
    const long maxGap = static_cast<long>(speed * 1.8f) + 40;
    nextSpawnDistance = o.width + random(minGap, maxGap);
    return;
  }
}

bool hitObstacle() {
  const int16_t top = dinoTop();
  const Box dinoBoxes[] = {
      {DINO_X + 8, top, 8, 5},       // head
      {DINO_X + 2, static_cast<int16_t>(top + 6), 10, 7},  // body
      {DINO_X + 4, static_cast<int16_t>(top + 13), 7, 3},  // legs
  };
  for (const Obstacle& o : obstacles) {
    if (!o.active) continue;
    const Box cactus = {static_cast<int16_t>(o.x + 1), static_cast<int16_t>(GROUND_Y - o.height + 1),
                        static_cast<int16_t>(o.width - 2), static_cast<int16_t>(o.height - 1)};
    for (const Box& b : dinoBoxes) {
      if (overlaps(b, cactus)) return true;
    }
  }
  return false;
}

void gameOver(uint32_t now) {
  gameState = GameState::GameOver;
  gameOverAt = now;
  const bool newHigh = score > highScore;
  if (newHigh) {
    highScore = score;
    prefs.putUInt("hi", highScore);
  }

  drawGame(true);
  display.fillRect(18, 14, 92, 28, SSD1306_BLACK);
  display.drawRect(18, 14, 92, 28, SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(37, 18);
  display.print(newHigh ? "NEW HI-SCORE" : "GAME OVER");
  display.setCursor(22, 30);
  display.print("Press to retry");
  display.display();
  Serial.printf("Game over. Score: %lu  High: %lu\n", static_cast<unsigned long>(score),
                static_cast<unsigned long>(highScore));

  // Gameplay is stopped, so a short blocking sound is fine here.
  writeTone(300);
  delay(120);
  writeTone(180);
  delay(220);
  writeTone(0);
  toneOn = false;
}

void updateGame(float dt, uint32_t now) {
  const bool onGround = dinoHeight <= 0 && dinoVelocity <= 0;
  if (jumpQueued) {
    if (now - jumpPressedAt > JUMP_BUFFER_MS) {
      jumpQueued = false;
    } else if (onGround) {
      dinoVelocity = JUMP_VELOCITY;
      jumpQueued = false;
      playTone(880, 40);
    }
  }

  if (dinoHeight > 0 || dinoVelocity > 0) {
    if (!buttonHeld() && dinoVelocity > SHORT_HOP_VELOCITY) dinoVelocity = SHORT_HOP_VELOCITY;
    dinoVelocity -= GRAVITY * dt;
    dinoHeight += dinoVelocity * dt;
    if (dinoHeight <= 0) {
      dinoHeight = 0;
      dinoVelocity = 0;
    }
  }

  const float step = speed * dt;
  distance += step;
  score = static_cast<uint32_t>(distance / 8);
  speed = min(MAX_SPEED, START_SPEED + score * 0.12f);

  if (score / 100 > lastMilestone) {
    lastMilestone = score / 100;
    playTone(1320, 60);
  }

  for (Obstacle& o : obstacles) {
    if (!o.active) continue;
    o.x -= step;
    if (o.x + o.width < 0) o.active = false;
  }
  nextSpawnDistance -= step;
  if (nextSpawnDistance <= 0) spawnObstacle();

  for (Pebble& p : pebbles) {
    p.x -= step;
    if (p.x < -3) {
      p.x = OLED_WIDTH + random(0, 30);
      p.dy = random(0, 4);
      p.length = random(1, 4);
    }
  }
  for (Cloud& c : clouds) {
    c.x -= step * 0.2f;
    if (c.x < -16) {
      c.x = OLED_WIDTH + random(0, 60);
      c.y = random(10, 24);
    }
  }

  if (hitObstacle()) gameOver(now);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  initBuzzer();
  Wire.begin(PIN_SDA, PIN_SCL);
  randomSeed(esp_random());

  prefs.begin("dino-jump", false);
  highScore = prefs.getUInt("hi", 0);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }
  Serial.println("Dino jump ready");
  showTitle();
}

void loop() {
  const uint32_t now = millis();
  const bool pressed = updateButton(now);
  updateTone(now);

  switch (gameState) {
    case GameState::Title:
      if (pressed) startGame(now);
      break;

    case GameState::Playing:
      if (pressed) {
        jumpQueued = true;
        jumpPressedAt = now;
      }
      if (now - lastFrameAt >= FRAME_MS) {
        float dt = (now - lastFrameAt) / 1000.0f;
        if (dt > 0.05f) dt = 0.05f;
        lastFrameAt = now;
        updateGame(dt, now);
        if (gameState == GameState::Playing) {
          drawGame(false);
          display.display();
        }
      }
      break;

    case GameState::GameOver:
      if (pressed && now - gameOverAt >= RESTART_LOCKOUT_MS) startGame(now);
      break;
  }

  delay(1);
}
