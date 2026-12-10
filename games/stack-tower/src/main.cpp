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

static constexpr int16_t GROUND_Y = 63;
static constexpr int16_t BLOCK_H = 6;
static constexpr int16_t VISIBLE_HEIGHT = 48;
static constexpr int16_t START_WIDTH = 48;
static constexpr float SWING = 50.0f;
static constexpr float START_SPEED = 45.0f;
static constexpr float SPEED_PER_FLOOR = 2.5f;
static constexpr float MAX_SPEED = 130.0f;
static constexpr float GRAVITY = 250.0f;
static constexpr uint8_t KEPT_FLOORS = 12;
static constexpr uint8_t MAX_STREAK_BONUS = 5;

enum class State { Title, Play, Falling, GameOver };
struct Floor {
  int16_t x;
  int16_t w;
};
struct Debris {
  bool active;
  int16_t x;
  int16_t w;
  float height;  // bottom edge above the ground
  float vy;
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
bool sweeping = false;
uint32_t sweepStartedAt = 0;
uint16_t sweepFromHz = 0;
uint16_t sweepToHz = 0;
uint16_t sweepMs = 0;

Floor kept[KEPT_FLOORS];  // newest floors, indexed by floor number % KEPT_FLOORS
uint16_t floors = 0;      // includes the base
uint32_t score = 0;
uint32_t bestScore = 0;
uint8_t streak = 0;

float blockX = 0.0f;
float blockDir = 1.0f;
float blockMinX = 0.0f;
float blockMaxX = 0.0f;
int16_t blockW = START_WIDTH;
bool fromLeft = false;
float camera = 0.0f;  // height above the ground shown at the bottom of the screen
Debris debris = {};

char popup[14] = "";
uint32_t popupUntil = 0;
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
  sweeping = false;
  queuedHz = nextHz;
  queuedMs = nextMs;
}

// A tone that glides from one pitch to another, like a jump sound.
void playSweep(uint16_t fromHz, uint16_t toHz, uint16_t durationMs) {
  sweepFromHz = fromHz;
  sweepToHz = toHz;
  sweepMs = durationMs;
  sweepStartedAt = millis();
  sweeping = true;
  toneTimed = false;
  setTone(fromHz);
}

void updateTone(uint32_t now) {
  if (sweeping) {
    const uint32_t elapsed = now - sweepStartedAt;
    if (elapsed >= sweepMs) {
      setTone(0);
      sweeping = false;
    } else {
      setTone(sweepFromHz + (static_cast<int32_t>(sweepToHz) - sweepFromHz) *
                                static_cast<int32_t>(elapsed) / sweepMs);
    }
    return;
  }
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

const Floor& topFloor() { return kept[(floors - 1) % KEPT_FLOORS]; }

// The next block is as wide as the top floor and swings across it from alternating sides.
void startBlock() {
  const Floor& top = topFloor();
  const float centre = top.x + top.w / 2.0f;
  blockW = top.w;
  blockMinX = fmaxf(0.0f, centre - SWING - blockW / 2.0f);
  blockMaxX = fminf(OLED_WIDTH - blockW, centre + SWING - blockW / 2.0f);
  fromLeft = !fromLeft;
  blockX = fromLeft ? blockMinX : blockMaxX;
  blockDir = fromLeft ? 1.0f : -1.0f;
}

void newGame(uint32_t now) {
  kept[0] = {(OLED_WIDTH - START_WIDTH) / 2, START_WIDTH};
  floors = 1;
  score = 0;
  streak = 0;
  camera = 0.0f;
  debris.active = false;
  popupUntil = now;
  startBlock();
  state = State::Play;
}

void dropDebris(int16_t x, int16_t w) {
  debris = {true, x, w, static_cast<float>(floors * BLOCK_H), 0.0f};
}

void placeBlock(uint32_t now) {
  const Floor top = topFloor();
  const int16_t x = lroundf(blockX);
  const int16_t left = x > top.x ? x : top.x;
  const int16_t right = x + blockW < top.x + top.w ? x + blockW : top.x + top.w;

  if (right <= left) {
    dropDebris(x, blockW);
    if (score > bestScore) bestScore = score;
    state = State::Falling;
    deadline = now + 900;
    playTone(200, 200, 120, 500);
    Serial.printf("Game over: %u floors, score %lu\n", floors - 1,
                  static_cast<unsigned long>(score));
    return;
  }

  score++;
  if (abs(x - top.x) <= 1) {
    // A perfect drop keeps the full width, and drops in a row are worth more.
    kept[floors % KEPT_FLOORS] = top;
    if (streak < 255) streak++;
    score += streak > MAX_STREAK_BONUS ? MAX_STREAK_BONUS : streak;
    if (streak == 1) {
      strcpy(popup, "PERFECT");
    } else {
      snprintf(popup, sizeof(popup), "PERFECT x%u", streak);
    }
    popupUntil = now + 900;
    playSweep(600, 2000, 200);
  } else {
    kept[floors % KEPT_FLOORS] = {left, static_cast<int16_t>(right - left)};
    if (x < top.x) {
      dropDebris(x, top.x - x);
    } else {
      dropDebris(right, x + blockW - right);
    }
    streak = 0;
    playSweep(500, 1500, 160);
  }
  floors++;
  startBlock();
}

void updateWorld(float dt) {
  if (debris.active) {
    debris.vy += GRAVITY * dt;
    debris.height -= debris.vy * dt;
    if (debris.height < camera - BLOCK_H) debris.active = false;
  }
  const float target = fmaxf(0.0f, (floors + 1) * BLOCK_H - VISIBLE_HEIGHT);
  camera += (target - camera) * fminf(1.0f, 6.0f * dt);
}

void updatePlay(uint32_t now, float dt) {
  const float speed = fminf(MAX_SPEED, START_SPEED + SPEED_PER_FLOOR * floors);
  blockX += blockDir * speed * dt;
  if (blockX >= blockMaxX) {
    blockX = blockMaxX;
    blockDir = -1.0f;
  } else if (blockX <= blockMinX) {
    blockX = blockMinX;
    blockDir = 1.0f;
  }
  if (pressedEdge) placeBlock(now);
}

void drawCentered(const char* text, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int16_t>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
}

int16_t screenTop(float bottomHeight) {
  return lroundf(GROUND_Y - (bottomHeight + BLOCK_H - camera));
}

void drawGame(uint32_t now) {
  const int16_t groundY = lroundf(GROUND_Y + camera);
  if (groundY < OLED_HEIGHT) display.drawFastHLine(0, groundY, OLED_WIDTH, SSD1306_WHITE);

  for (uint16_t i = floors > KEPT_FLOORS ? floors - KEPT_FLOORS : 0; i < floors; i++) {
    const Floor& f = kept[i % KEPT_FLOORS];
    const int16_t top = screenTop(i * BLOCK_H);
    // One row is left dark between floors so each block stays visible.
    if (top < OLED_HEIGHT) display.fillRect(f.x, top, f.w, BLOCK_H - 1, SSD1306_WHITE);
  }
  if (state == State::Play) {
    display.fillRect(lroundf(blockX), screenTop(floors * BLOCK_H), blockW, BLOCK_H - 1,
                     SSD1306_WHITE);
  }
  if (debris.active) {
    display.drawRect(debris.x, screenTop(debris.height), debris.w, BLOCK_H - 1, SSD1306_WHITE);
  }

  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(static_cast<unsigned long>(score));
  if (static_cast<int32_t>(now - popupUntil) < 0) drawCentered(popup, 0, 1);
}

void render(uint32_t now) {
  display.clearDisplay();
  if (state == State::Title) {
    drawCentered("STACK", 4, 2);
    drawCentered("Press = place block", 28, 1);
    drawCentered("Overhang is cut off", 38, 1);
    drawCentered("Press to start", 52, 1);
  } else if (state == State::GameOver) {
    char text[20];
    drawCentered("GAME OVER", 0, 2);
    snprintf(text, sizeof(text), "Floors %u", floors - 1);
    drawCentered(text, 20, 1);
    snprintf(text, sizeof(text), "Score %lu", static_cast<unsigned long>(score));
    drawCentered(text, 30, 1);
    snprintf(text, sizeof(text), "Best %lu", static_cast<unsigned long>(bestScore));
    drawCentered(text, 40, 1);
    drawCentered("Press to play", 54, 1);
  } else {
    drawGame(now);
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
  Serial.println("Stack tower ready");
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
      if (pressedEdge) newGame(now);
      break;

    case State::Play:
      updatePlay(now, dt);
      updateWorld(dt);
      break;

    case State::Falling:
      updateWorld(dt);
      if (timeUp) {
        state = State::GameOver;
        deadline = now + 500;
      }
      break;

    case State::GameOver:
      if (pressedEdge && timeUp) newGame(now);
      break;
  }

  render(now);
}
