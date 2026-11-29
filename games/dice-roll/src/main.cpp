#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;
static constexpr uint16_t FRAME_INTERVAL_MS = 85;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
enum class GameState { Ready, Rolling, Result };
GameState gameState = GameState::Ready;
bool rawButtonState = HIGH;
bool stableButtonState = HIGH;
uint32_t buttonChangedAt = 0;
uint32_t rollEndsAt = 0;
uint32_t nextFrameAt = 0;
uint8_t finalResult = 1;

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

void drawPip(int16_t x, int16_t y) {
  display.fillCircle(x, y, 3, SSD1306_WHITE);
}

void drawFace(uint8_t face, const char* caption) {
  static constexpr int16_t PIP_X[] = {48, 64, 80};
  static constexpr int16_t PIP_Y[] = {15, 28, 41};

  display.clearDisplay();
  display.drawRoundRect(35, 4, 58, 48, 7, SSD1306_WHITE);

  if (face == 1 || face == 3 || face == 5) {
    drawPip(PIP_X[1], PIP_Y[1]);
  }
  if (face >= 2) {
    drawPip(PIP_X[0], PIP_Y[0]);
    drawPip(PIP_X[2], PIP_Y[2]);
  }
  if (face >= 4) {
    drawPip(PIP_X[2], PIP_Y[0]);
    drawPip(PIP_X[0], PIP_Y[2]);
  }
  if (face == 6) {
    drawPip(PIP_X[0], PIP_Y[1]);
    drawPip(PIP_X[2], PIP_Y[1]);
  }

  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(44, 56);
  display.print(caption);
  display.display();
}

void showReady() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(40, 20);
  display.println("DICE ROLL");
  display.setCursor(31, 37);
  display.println("Press the button");
  display.display();
}

void startRoll(uint32_t now) {
  gameState = GameState::Rolling;
  rollEndsAt = now + random(1000, 3001);
  nextFrameAt = now;
  finalResult = static_cast<uint8_t>(random(1, 7));
  drawFace(static_cast<uint8_t>(random(1, 7)), "ROLLING...");
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Wire.begin(PIN_SDA, PIN_SCL);
  randomSeed(esp_random());

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }

  showReady();
  Serial.println("Dice roll ready");
}

void loop() {
  const uint32_t now = millis();
  const bool pressed = wasPressed();

  if (gameState != GameState::Rolling && pressed) {
    startRoll(now);
  }

  if (gameState == GameState::Rolling) {
    if (static_cast<int32_t>(now - rollEndsAt) >= 0) {
      gameState = GameState::Result;
      char caption[12];
      snprintf(caption, sizeof(caption), "RESULT: %u", finalResult);
      drawFace(finalResult, caption);
      Serial.printf("Dice result: %u\n", finalResult);
    } else if (static_cast<int32_t>(now - nextFrameAt) >= 0) {
      nextFrameAt = now + FRAME_INTERVAL_MS;
      drawFace(static_cast<uint8_t>(random(1, 7)), "ROLLING...");
    }
  }

  delay(5);
}