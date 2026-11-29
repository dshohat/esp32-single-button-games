#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr int16_t SCREEN_WIDTH = 128;
static constexpr int16_t SCREEN_HEIGHT = 64;
static constexpr int16_t GROUND_Y = 54;
static constexpr int16_t PLAYER_X = 23;
static constexpr int16_t PLAYER_SIZE = 8;
static constexpr uint32_t FRAME_MS = 30;
static constexpr float GRAVITY = 980.0f;
static constexpr float JUMP_VELOCITY = -315.0f;

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

enum class GameState { Ready, Playing, GameOver };

struct Spike {
  float x;
  uint8_t width;
  uint8_t height;
  bool active;
  bool scored;
};

GameState gameState = GameState::Ready;
Spike spikes[3] = {};
float playerY = GROUND_Y - PLAYER_SIZE;
float playerVelocity = 0.0f;
float gameSpeed = 68.0f;
uint32_t score = 0;
uint32_t lastFrameAt = 0;
uint32_t buttonChangedAt = 0;
uint32_t toneEndsAt = 0;
bool rawButtonState = HIGH;
bool stableButtonState = HIGH;
bool tonePlaying = false;

void setTone(uint16_t frequency) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, frequency);
#else
  ledcWriteTone(0, frequency);
#endif
}

void playTone(uint16_t frequency, uint16_t durationMs, uint32_t now) {
  tonePlaying = true;
  toneEndsAt = now + durationMs;
  setTone(frequency);
}

void updateTone(uint32_t now) {
  if (tonePlaying && static_cast<int32_t>(now - toneEndsAt) >= 0) {
    tonePlaying = false;
    setTone(0);
  }
}

bool updateButton(uint32_t now) {
  const bool reading = digitalRead(PIN_BUTTON);
  if (reading != rawButtonState) {
    rawButtonState = reading;
    buttonChangedAt = now;
  }
  if (now - buttonChangedAt >= 25 && stableButtonState != rawButtonState) {
    stableButtonState = rawButtonState;
    return stableButtonState == LOW;
  }
  return false;
}

void initBuzzer() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 8);
#else
  ledcSetup(0, 2000, 8);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
}

void drawPlayer() {
  const int16_t y = static_cast<int16_t>(playerY);
  display.fillRect(PLAYER_X, y, PLAYER_SIZE, PLAYER_SIZE, SSD1306_WHITE);
  display.drawPixel(PLAYER_X + 2, y + 2, SSD1306_BLACK);
  display.drawPixel(PLAYER_X + 5, y + 5, SSD1306_BLACK);
}

void drawSpike(const Spike &spike) {
  const int16_t x = static_cast<int16_t>(spike.x);
  const int16_t top = GROUND_Y - spike.height;
  display.fillTriangle(x, GROUND_Y, x + spike.width / 2, top,
                       x + spike.width, GROUND_Y, SSD1306_WHITE);
  display.drawFastHLine(x + 2, GROUND_Y - 2, spike.width - 4, SSD1306_BLACK);
}

void drawScene() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.printf("SCORE %lu", static_cast<unsigned long>(score));
  display.drawFastHLine(0, GROUND_Y, SCREEN_WIDTH, SSD1306_WHITE);

  if (gameState == GameState::Ready) {
    display.setTextSize(2);
    display.setCursor(17, 18);
    display.print("DASH RUN");
    display.setTextSize(1);
    display.setCursor(20, 40);
    display.print("TAP TO START");
  } else {
    for (const Spike &spike : spikes) {
      if (spike.active) drawSpike(spike);
    }
    drawPlayer();
    if (gameState == GameState::GameOver) {
      display.fillRect(17, 19, 94, 29, SSD1306_BLACK);
      display.drawRect(17, 19, 94, 29, SSD1306_WHITE);
      display.setTextSize(1);
      display.setCursor(39, 25);
      display.print("CRASH!");
      display.setCursor(26, 37);
      display.print("TAP TO RETRY");
    }
  }
  display.display();
}

void resetGame(uint32_t now) {
  gameState = GameState::Playing;
  playerY = GROUND_Y - PLAYER_SIZE;
  playerVelocity = 0.0f;
  gameSpeed = 68.0f;
  score = 0;
  for (Spike &spike : spikes) spike.active = false;
  spikes[0] = {SCREEN_WIDTH + 12.0f, 11, 12, true, false};
  lastFrameAt = now;
  drawScene();
  playTone(1050, 65, now);
}

void spawnSpike() {
  int8_t freeIndex = -1;
  float rightmostEdge = SCREEN_WIDTH + 15.0f;
  for (uint8_t index = 0; index < 3; ++index) {
    if (!spikes[index].active && freeIndex < 0) freeIndex = index;
    if (spikes[index].active) {
      const float edge = spikes[index].x + spikes[index].width;
      if (edge > rightmostEdge) rightmostEdge = edge;
    }
  }
  if (freeIndex < 0) return;

  const uint8_t width = random(10, 14);
  const uint8_t height = random(10, 15);
  const float gap = random(43, 68);
  spikes[freeIndex] = {rightmostEdge + gap, width, height, true, false};
}

bool hitSpike(const Spike &spike) {
  const float playerRight = PLAYER_X + PLAYER_SIZE - 1;
  const float spikeRight = spike.x + spike.width;
  const int16_t playerBottom = static_cast<int16_t>(playerY) + PLAYER_SIZE;
  const int16_t spikeTop = GROUND_Y - spike.height;
  return playerRight > spike.x + 2 && PLAYER_X < spikeRight - 2 &&
         playerBottom > spikeTop + 2;
}

void updateGame(float deltaSeconds, uint32_t now) {
  playerVelocity += GRAVITY * deltaSeconds;
  playerY += playerVelocity * deltaSeconds;
  if (playerY >= GROUND_Y - PLAYER_SIZE) {
    playerY = GROUND_Y - PLAYER_SIZE;
    playerVelocity = 0.0f;
  }

  gameSpeed = min(138.0f, 68.0f + score * 1.15f);
  for (Spike &spike : spikes) {
    if (!spike.active) continue;
    spike.x -= gameSpeed * deltaSeconds;
    if (!spike.scored && spike.x + spike.width < PLAYER_X) {
      spike.scored = true;
      ++score;
      playTone(1450, 35, now);
    }
    if (hitSpike(spike)) {
      gameState = GameState::GameOver;
      playTone(190, 220, now);
      Serial.printf("Run ended, score: %lu\n", static_cast<unsigned long>(score));
      return;
    }
    if (spike.x + spike.width < 0) spike.active = false;
  }
  spawnSpike();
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
  rawButtonState = digitalRead(PIN_BUTTON);
  stableButtonState = rawButtonState;
  buttonChangedAt = millis();
  Serial.println("Geometry Dash ready");
  drawScene();
}

void loop() {
  const uint32_t now = millis();
  const bool pressed = updateButton(now);
  updateTone(now);

  if (pressed) {
    if (gameState == GameState::Playing) {
      if (playerY >= GROUND_Y - PLAYER_SIZE) {
        playerVelocity = JUMP_VELOCITY;
        playTone(850, 45, now);
      }
    } else {
      resetGame(now);
    }
  }

  if (gameState == GameState::Playing && now - lastFrameAt >= FRAME_MS) {
    const uint32_t elapsed = now - lastFrameAt;
    lastFrameAt = now;
    const float deltaSeconds = min(elapsed, static_cast<uint32_t>(50)) / 1000.0f;
    updateGame(deltaSeconds, now);
    drawScene();
  }
  delay(1);
}