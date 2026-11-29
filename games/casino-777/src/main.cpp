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
static constexpr uint8_t REEL_COUNT = 3;
static constexpr uint8_t SYMBOL_COUNT = 10;
static constexpr uint8_t SEVEN_SYMBOL = 6;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

const char* const numberSymbols[7] = {"1", "2", "3", "4", "5", "6", "7"};
const uint32_t reelStopAfter[REEL_COUNT] = {1400, 2100, 2800};

uint8_t reelValues[REEL_COUNT] = {0, 0, 0};
uint32_t reelUpdatedAt[REEL_COUNT] = {0, 0, 0};
uint32_t spinStartedAt = 0;
uint32_t messageUntil = 0;
bool spinning = false;
bool showingWin = false;
bool rawButtonState = HIGH;
bool stableButtonState = HIGH;
uint32_t buttonChangedAt = 0;

void initBuzzer() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 8);
#else
  ledcSetup(0, 2000, 8);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
}

void playTone(uint16_t frequency, uint16_t durationMs) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, frequency);
#else
  ledcWriteTone(0, frequency);
#endif
  delay(durationMs);
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, 0);
#else
  ledcWriteTone(0, 0);
#endif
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

void drawReels(const char* status) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(39, 0);
  display.println("CASINO 777");

  for (uint8_t reel = 0; reel < REEL_COUNT; ++reel) {
    const int16_t left = 2 + reel * 42;
    display.drawRoundRect(left, 14, 40, 30, 3, SSD1306_WHITE);
    const uint8_t value = reelValues[reel];
    if (value < 7) {
      display.setTextSize(2);
      display.setCursor(left + 16, 22);
      display.println(numberSymbols[value]);
    } else if (value == 7) {
      display.fillCircle(left + 20, 29, 9, SSD1306_WHITE);
    } else if (value == 8) {
      display.fillTriangle(left + 20, 19, left + 10, 38, left + 30, 38,
                           SSD1306_WHITE);
    } else {
      display.fillRect(left + 11, 20, 18, 18, SSD1306_WHITE);
    }
  }

  display.setTextSize(1);
  display.setCursor(0, 53);
  display.println(status);
  display.display();
}

void showReady() {
  drawReels("PRESS BUTTON TO SPIN");
}

void startSpin() {
  spinning = true;
  showingWin = false;
  spinStartedAt = millis();
  for (uint8_t reel = 0; reel < REEL_COUNT; ++reel) {
    reelUpdatedAt[reel] = spinStartedAt;
    reelValues[reel] = random(SYMBOL_COUNT);
  }
  drawReels("SPINNING...");
  playTone(900, 45);
  Serial.println("Spin started");
}

void finishSpin() {
  spinning = false;
  showingWin = reelValues[0] == SEVEN_SYMBOL &&
               reelValues[1] == SEVEN_SYMBOL &&
               reelValues[2] == SEVEN_SYMBOL;
  messageUntil = millis() + (showingWin ? 4500 : 2600);
  if (showingWin) {
    drawReels("777 - JACKPOT!");
    playTone(1400, 100);
    playTone(1800, 100);
    playTone(2200, 180);
    Serial.println("WIN: 777");
  } else {
    drawReels("TRY AGAIN");
    playTone(500, 140);
    Serial.printf("Result indexes: %u %u %u\n", reelValues[0], reelValues[1],
            reelValues[2]);
  }
}

void updateSpin(uint32_t now) {
  bool allStopped = true;
  const uint32_t elapsed = now - spinStartedAt;

  for (uint8_t reel = 0; reel < REEL_COUNT; ++reel) {
    if (elapsed < reelStopAfter[reel]) {
      allStopped = false;
      if (now - reelUpdatedAt[reel] >= 85) {
        reelUpdatedAt[reel] = now;
        reelValues[reel] = random(SYMBOL_COUNT);
      }
    }
  }

  drawReels(allStopped ? "CHECKING..." : "SPINNING...");
  if (allStopped) finishSpin();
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

  Serial.println("Casino 777 ready");
  showReady();
}

void loop() {
  const uint32_t now = millis();

  if (wasPressed() && !spinning && now >= messageUntil) {
    startSpin();
  }
  if (spinning) updateSpin(now);
  if (!spinning && messageUntil != 0 && now >= messageUntil) {
    messageUntil = 0;
    showReady();
  }

  delay(10);
}