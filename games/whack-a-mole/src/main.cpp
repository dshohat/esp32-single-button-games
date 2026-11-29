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
static constexpr uint32_t ROUND_LENGTH_MS = 30000;
static constexpr uint32_t MOLE_VISIBLE_MS = 850;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

enum class GameState { Ready, Playing, GameOver };
GameState gameState = GameState::Ready;
bool rawButtonState = HIGH;
bool stableButtonState = HIGH;
uint32_t buttonChangedAt = 0;
uint32_t roundEndsAt = 0;
uint32_t nextMoleAt = 0;
uint32_t moleExpiresAt = 0;
uint32_t toneEndsAt = 0;
uint32_t hits = 0;
uint32_t misses = 0;
int8_t activeMole = -1;
int8_t shownSeconds = -1;
bool tonePlaying = false;
constexpr int8_t MOLE_X[] = {25, 64, 103};

void setTone(uint16_t frequency) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, frequency);
#else
  ledcWriteTone(0, frequency);
#endif
}

void initBuzzer() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 8);
#else
  ledcSetup(0, 2000, 8);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
}

void beep(uint16_t frequency, uint16_t durationMs) {
  setTone(frequency);
  tonePlaying = true;
  toneEndsAt = millis() + durationMs;
}

void updateBuzzer(uint32_t now) {
  if (tonePlaying && static_cast<int32_t>(now - toneEndsAt) >= 0) {
    setTone(0);
    tonePlaying = false;
  }
}

bool wasPressed() {
  const bool reading = digitalRead(PIN_BUTTON);
  const uint32_t now = millis();
  bool pressed = false;

  if (reading != rawButtonState) {
    rawButtonState = reading;
    buttonChangedAt = now;
  }
  if (now - buttonChangedAt >= 30 && stableButtonState != rawButtonState) {
    stableButtonState = rawButtonState;
    pressed = stableButtonState == LOW;
  }
  return pressed;
}

void drawHole(uint8_t index, bool moleVisible) {
  const int16_t x = MOLE_X[index];
  display.drawCircle(x, 43, 12, SSD1306_WHITE);
  display.drawFastHLine(x - 9, 50, 19, SSD1306_WHITE);

  if (!moleVisible) return;

  display.fillCircle(x - 6, 34, 4, SSD1306_WHITE);
  display.fillCircle(x + 6, 34, 4, SSD1306_WHITE);
  display.fillCircle(x, 40, 10, SSD1306_WHITE);
  display.fillCircle(x - 3, 39, 1, SSD1306_BLACK);
  display.fillCircle(x + 3, 39, 1, SSD1306_BLACK);
  display.fillCircle(x, 44, 2, SSD1306_BLACK);
}

void drawPlayingScreen(uint32_t now) {
  const uint32_t remaining = roundEndsAt - now;
  const int8_t seconds = static_cast<int8_t>((remaining + 999) / 1000);
  shownSeconds = seconds;

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 2);
  display.printf("HITS %lu", static_cast<unsigned long>(hits));
  display.setCursor(82, 2);
  display.printf("TIME %02d", seconds);
  display.drawFastHLine(0, 13, OLED_WIDTH, SSD1306_WHITE);

  for (uint8_t index = 0; index < 3; ++index) {
    drawHole(index, activeMole == static_cast<int8_t>(index));
  }

  display.setCursor(0, 57);
  display.printf("MISSES %lu", static_cast<unsigned long>(misses));
  display.display();
}

void showReady() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(5, 6);
  display.println("WHACK-A");
  display.setCursor(29, 27);
  display.println("MOLE");
  display.setTextSize(1);
  display.setCursor(20, 54);
  display.println("Press to start");
  display.display();
}

void showGameOver() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(12, 4);
  display.println("TIME UP!");
  display.setTextSize(1);
  display.setCursor(22, 30);
  display.printf("Moles whacked: %lu", static_cast<unsigned long>(hits));
  display.setCursor(22, 42);
  display.printf("Misses: %lu", static_cast<unsigned long>(misses));
  display.setCursor(20, 56);
  display.println("Press to play again");
  display.display();
  Serial.printf("Round over: hits=%lu misses=%lu\n",
                static_cast<unsigned long>(hits),
                static_cast<unsigned long>(misses));
}

void startRound(uint32_t now) {
  hits = 0;
  misses = 0;
  activeMole = -1;
  shownSeconds = -1;
  roundEndsAt = now + ROUND_LENGTH_MS;
  nextMoleAt = now + 500;
  gameState = GameState::Playing;
  drawPlayingScreen(now);
  Serial.println("Whack-a-mole round started");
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

  showReady();
  Serial.println("Whack-a-mole ready");
}

void loop() {
  const uint32_t now = millis();
  const bool pressed = wasPressed();
  updateBuzzer(now);

  if (gameState == GameState::Ready) {
    if (pressed) startRound(now);
  } else if (gameState == GameState::Playing) {
    if (static_cast<int32_t>(now - roundEndsAt) >= 0) {
      activeMole = -1;
      gameState = GameState::GameOver;
      showGameOver();
      beep(900, 180);
    } else if (activeMole >= 0 && pressed) {
      ++hits;
      activeMole = -1;
      nextMoleAt = now + random(300, 750);
      drawPlayingScreen(now);
      beep(1500, 75);
    } else if (activeMole >= 0 &&
               static_cast<int32_t>(now - moleExpiresAt) >= 0) {
      ++misses;
      activeMole = -1;
      nextMoleAt = now + random(250, 600);
      drawPlayingScreen(now);
    } else if (activeMole < 0 && pressed) {
      ++misses;
      drawPlayingScreen(now);
    } else if (activeMole < 0 &&
               static_cast<int32_t>(now - nextMoleAt) >= 0) {
      activeMole = static_cast<int8_t>(random(0, 3));
      moleExpiresAt = now + MOLE_VISIBLE_MS;
      drawPlayingScreen(now);
      beep(700, 45);
    } else {
      const uint32_t remaining = roundEndsAt - now;
      const int8_t seconds = static_cast<int8_t>((remaining + 999) / 1000);
      if (seconds != shownSeconds) drawPlayingScreen(now);
    }
  } else if (gameState == GameState::GameOver && pressed) {
    startRound(now);
  }

  delay(5);
}