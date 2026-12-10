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

// Follows the kit's first game: no gravity, the bird rises at a steady speed for a
// moment after each press and otherwise sinks at a steady speed.
static constexpr int16_t BIRD_X = 30;
static constexpr int16_t BIRD_H = 9;
static constexpr float SPEED = 30.0f;  // walls and the sinking bird; estimated
static constexpr float RISE_SPEED = 3.0f * SPEED;
static constexpr uint16_t FLAP_MS = 185;
static constexpr uint16_t CRASH_MS = 500;
static constexpr int16_t WALL_W = 6;
static constexpr int16_t WALL_GAP = 30;
static constexpr int16_t WALL_SPACING = 32;
static constexpr uint8_t WALL_COUNT = 4;
static const char* const BIRD[BIRD_H] = {
    "....#####.....", "...#######....", "..######.###..", "#.###########.", "#############.",
    "####...#####..", "#.#########...", "...#######....", "....#####.....",
};

enum class State { Title, Play, Crashed };

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
State state = State::Title;

bool buttonDown = false;
bool pressedEdge = false;
uint32_t buttonChangedAt = 0;

bool toneTimed = false;
uint32_t toneOffAt = 0;

float wallX[WALL_COUNT];
uint8_t wallGapTop[WALL_COUNT];
float birdY = 22.0f;
bool rising = false;
uint32_t flapAt = 0;
uint32_t score = 0;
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

void playTone(uint16_t frequency, uint16_t durationMs) {
  setTone(frequency);
  toneOffAt = millis() + durationMs;
  toneTimed = true;
}

void updateTone(uint32_t now) {
  if (toneTimed && static_cast<int32_t>(now - toneOffAt) >= 0) {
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

void startGame() {
  score = 0;
  birdY = 22.0f;
  rising = false;
  for (uint8_t i = 0; i < WALL_COUNT; i++) {
    wallX[i] = OLED_WIDTH + (i + 1) * WALL_SPACING;
    wallGapTop[i] = random(8, 32);
  }
  state = State::Play;
}

void crash(uint32_t now) {
  state = State::Crashed;
  deadline = now + CRASH_MS;
  playTone(200, CRASH_MS);
  Serial.printf("Crash, score %lu\n", static_cast<unsigned long>(score));
}

void updatePlay(uint32_t now, float dt) {
  if (pressedEdge) {
    rising = true;
    flapAt = now;
    playTone(1000, 40);
  }
  if (rising && now - flapAt > FLAP_MS) rising = false;
  birdY += (rising ? -RISE_SPEED : SPEED) * dt;

  for (uint8_t i = 0; i < WALL_COUNT; i++) {
    wallX[i] -= SPEED * dt;
    // A point is scored when a wall leaves the screen, and the wall comes back on the right.
    if (wallX[i] < -7.0f) {
      score++;
      wallGapTop[i] = random(8, 32);
      wallX[i] = OLED_WIDTH;
    }
  }

  if (birdY > 63.0f || birdY < 0.0f) {
    crash(now);
    return;
  }
  // Only the bird's middle column is tested against a wall.
  const float middle = BIRD_X + 7;
  for (uint8_t i = 0; i < WALL_COUNT; i++) {
    if (wallX[i] <= middle && middle <= wallX[i] + WALL_W &&
        (birdY < wallGapTop[i] || birdY + 8.0f > wallGapTop[i] + WALL_GAP)) {
      crash(now);
      return;
    }
  }
}

void drawBird(int16_t x, int16_t y) {
  for (uint8_t r = 0; r < BIRD_H; r++) {
    for (uint8_t c = 0; BIRD[r][c] != '\0'; c++) {
      if (BIRD[r][c] == '#') display.drawPixel(x + c, y + r, SSD1306_WHITE);
    }
  }
}

void render() {
  display.clearDisplay();
  if (state == State::Title) {
    display.setTextSize(2);
    display.setCursor(0, 4);
    display.print("Flappy");
    drawBird(20, 30);
    display.setTextSize(1);
    display.setCursor(0, 44);
    display.print("press to start");
  } else {
    // The score is drawn first, so walls pass in front of it.
    display.setTextSize(1);
    display.setCursor(3, 2);
    display.print(static_cast<unsigned long>(score));
    for (uint8_t i = 0; i < WALL_COUNT; i++) {
      const int16_t x = lroundf(wallX[i]);
      display.fillRect(x, 0, WALL_W, OLED_HEIGHT, SSD1306_WHITE);
      display.fillRect(x, wallGapTop[i], WALL_W, WALL_GAP, SSD1306_BLACK);
    }
    drawBird(BIRD_X, lroundf(birdY));
    display.drawRect(0, 0, OLED_WIDTH, OLED_HEIGHT, SSD1306_WHITE);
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
  Serial.println("Flappy original ready");
  lastFrameAt = millis();
}

void loop() {
  const uint32_t now = millis();
  float dt = (now - lastFrameAt) / 1000.0f;
  if (dt > 0.05f) dt = 0.05f;
  lastFrameAt = now;

  updateButton(now);
  updateTone(now);

  switch (state) {
    case State::Title:
      if (pressedEdge) startGame();
      break;

    case State::Play:
      updatePlay(now, dt);
      break;

    case State::Crashed:
      if (static_cast<int32_t>(now - deadline) >= 0) state = State::Title;
      break;
  }

  render();
}
