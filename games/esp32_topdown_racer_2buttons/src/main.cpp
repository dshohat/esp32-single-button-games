#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_LEFT = 4;
static constexpr uint8_t PIN_RIGHT = 16;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

static constexpr int16_t ROAD_LEFT = 34;
static constexpr int16_t ROAD_RIGHT = 94;  // exclusive
static constexpr int16_t LANE_WIDTH = 20;
static constexpr uint8_t LANE_COUNT = 3;
static constexpr int16_t CAR_W = 10;
static constexpr int16_t CAR_H = 14;
static constexpr int16_t PLAYER_Y = OLED_HEIGHT - CAR_H - 1;
static constexpr float PLAYER_MIN_X = ROAD_LEFT + 1;
static constexpr float PLAYER_MAX_X = ROAD_RIGHT - CAR_W - 1;

static constexpr float START_KMH = 150.0f;
static constexpr float MAX_KMH = 330.0f;
static constexpr float KMH_PER_SEC = 3.0f;
static constexpr float PX_PER_KMH = 0.5f;      // track scroll speed per km/h
static constexpr float RIVAL_RELATIVE = 0.55f; // rivals are slower, so they drift down toward you
static constexpr float STEER_SPEED = 95.0f;    // px/s
static constexpr float SCROLL_WRAP = 24.0f;    // LCM of curb (8) and lane-dash (12) periods

static constexpr uint32_t FRAME_MS = 25;
static constexpr uint32_t DEBOUNCE_MS = 20;
static constexpr uint32_t LIGHT_STEP_MS = 600;
static constexpr uint32_t RESTART_LOCKOUT_MS = 800;
static constexpr uint8_t MAX_RIVALS = 6;

struct Button {
  uint8_t pin;
  bool raw = HIGH;
  bool stable = HIGH;
  bool pressLatched = false;
  uint32_t changedAt = 0;

  explicit Button(uint8_t p) : pin(p) {}

  void update(uint32_t now) {
    const bool reading = digitalRead(pin);
    if (reading != raw) {
      raw = reading;
      changedAt = now;
    }
    if (now - changedAt >= DEBOUNCE_MS && stable != raw) {
      stable = raw;
      if (stable == LOW) pressLatched = true;
    }
  }
  bool held() const { return stable == LOW; }
  bool consumePress() {
    const bool p = pressLatched;
    pressLatched = false;
    return p;
  }
};

struct Rival {
  float y;
  uint8_t lane;
  bool active;
};

enum class GameState { Title, Lights, Racing, Crashed };

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;
Button leftBtn(PIN_LEFT);
Button rightBtn(PIN_RIGHT);

GameState gameState = GameState::Title;
Rival rivals[MAX_RIVALS];
float playerX = 0;
float speedKmh = START_KMH;
float scroll = 0;
float spawnDistance = 0;
uint16_t passes = 0;
uint16_t best = 0;
bool newBest = false;
uint32_t lastFrameAt = 0;
uint32_t stateStartedAt = 0;
uint32_t lightsOutDelay = 0;

int16_t laneX(uint8_t lane) {
  return ROAD_LEFT + lane * LANE_WIDTH + (LANE_WIDTH - CAR_W) / 2;
}

void clearPresses() {
  leftBtn.consumePress();
  rightBtn.consumePress();
}

void drawCar(int16_t x, int16_t y, bool rival) {
  display.fillRect(x, y, CAR_W, 2, SSD1306_WHITE);      // front wing
  display.fillRect(x + 4, y + 2, 2, 3, SSD1306_WHITE);  // nose
  display.fillRect(x, y + 3, 2, 4, SSD1306_WHITE);      // front wheels
  display.fillRect(x + 8, y + 3, 2, 4, SSD1306_WHITE);
  display.fillRect(x, y + 9, 2, 4, SSD1306_WHITE);      // rear wheels
  display.fillRect(x + 8, y + 9, 2, 4, SSD1306_WHITE);
  display.fillRect(x + 1, y + 12, 8, 2, SSD1306_WHITE); // rear wing
  if (rival) {
    display.drawRect(x + 3, y + 5, 4, 7, SSD1306_WHITE);
  } else {
    display.fillRect(x + 3, y + 5, 4, 7, SSD1306_WHITE);
    display.fillRect(x + 4, y + 7, 2, 2, SSD1306_BLACK); // cockpit
  }
}

void drawTrack() {
  const int16_t off = static_cast<int16_t>(scroll);

  display.drawFastVLine(ROAD_LEFT - 1, 0, OLED_HEIGHT, SSD1306_WHITE);
  display.drawFastVLine(ROAD_RIGHT, 0, OLED_HEIGHT, SSD1306_WHITE);

  // Red/white curbs shown as alternating filled blocks.
  for (int16_t y = -8 + off % 8; y < OLED_HEIGHT; y += 8) {
    display.fillRect(ROAD_LEFT - 4, y, 3, 4, SSD1306_WHITE);
    display.fillRect(ROAD_RIGHT + 2, y, 3, 4, SSD1306_WHITE);
  }

  for (uint8_t lane = 1; lane < LANE_COUNT; ++lane) {
    const int16_t x = ROAD_LEFT + lane * LANE_WIDTH;
    for (int16_t y = -12 + off % 12; y < OLED_HEIGHT; y += 12) {
      display.drawFastVLine(x, y, 6, SSD1306_WHITE);
    }
  }
}

void drawHud() {
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.print("SPD");
  display.setCursor(0, 10);
  display.print(static_cast<int>(speedKmh));
  display.setCursor(0, 20);
  display.print("km/h");

  display.setCursor(101, 0);
  display.print("PASS");
  display.setCursor(101, 10);
  display.print(passes);
  display.setCursor(101, 30);
  display.print("BEST");
  display.setCursor(101, 40);
  display.print(best);
}

void drawScene() {
  display.clearDisplay();
  drawTrack();
  for (const Rival& r : rivals) {
    if (r.active) drawCar(laneX(r.lane), static_cast<int16_t>(r.y), true);
  }
  drawCar(static_cast<int16_t>(playerX), PLAYER_Y, false);
  drawHud();
}

void drawTitle() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(22, 4);
  display.print("F1 RACE");
  drawCar(59, 24, false);
  display.setTextSize(1);
  display.setCursor(0, 28);
  display.printf("BEST %u", best);
  display.setCursor(4, 44);
  display.print("L/R buttons to steer");
  display.setCursor(22, 55);
  display.print("Press to start");
  display.display();
}

void drawLights(uint8_t litCount) {
  drawScene();
  display.fillRect(ROAD_LEFT + 2, 8, ROAD_RIGHT - ROAD_LEFT - 4, 14, SSD1306_BLACK);
  for (uint8_t i = 0; i < 5; ++i) {
    const int16_t cx = ROAD_LEFT + 8 + i * 11;
    if (i < litCount) {
      display.fillCircle(cx, 15, 4, SSD1306_WHITE);
    } else {
      display.drawCircle(cx, 15, 4, SSD1306_WHITE);
    }
  }
  display.display();
}

void drawCrash() {
  drawScene();
  display.fillRect(ROAD_LEFT - 4, 14, ROAD_RIGHT - ROAD_LEFT + 8, 36, SSD1306_BLACK);
  display.drawRect(ROAD_LEFT - 4, 14, ROAD_RIGHT - ROAD_LEFT + 8, 36, SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(ROAD_LEFT + 12, 18);
  display.print("CRASH!");
  display.setCursor(ROAD_LEFT + 2, 28);
  display.printf("Passed %u", passes);
  display.setCursor(ROAD_LEFT + 2, 38);
  display.print(newBest ? "NEW BEST!" : "Press btn");
  display.display();
}

void resetRace() {
  for (Rival& r : rivals) r.active = false;
  playerX = laneX(1);
  speedKmh = START_KMH;
  scroll = 0;
  spawnDistance = 20;
  passes = 0;
  newBest = false;
}

void startLights(uint32_t now) {
  resetRace();
  gameState = GameState::Lights;
  stateStartedAt = now;
  lightsOutDelay = random(400, 1500);
  clearPresses();
}

void spawnRival() {
  for (Rival& r : rivals) {
    if (!r.active) {
      r.active = true;
      r.lane = random(LANE_COUNT);
      r.y = -CAR_H;
      return;
    }
  }
}

bool overlaps(int16_t ax, int16_t ay, int16_t bx, int16_t by) {
  // Shrink hitboxes by 1px per side so grazing wheels feel fair.
  return ax + 1 < bx + CAR_W - 1 && bx + 1 < ax + CAR_W - 1 &&
         ay + 1 < by + CAR_H - 1 && by + 1 < ay + CAR_H - 1;
}

void crash(uint32_t now) {
  gameState = GameState::Crashed;
  stateStartedAt = now;
  if (passes > best) {
    best = passes;
    newBest = true;
    prefs.putUShort("best", best);
  }
  Serial.printf("Crash! passed=%u best=%u\n", passes, best);
  drawCrash();
}

void updateRace(float dt, uint32_t now) {
  speedKmh = min(MAX_KMH, speedKmh + KMH_PER_SEC * dt);
  const float scrollSpeed = speedKmh * PX_PER_KMH;
  scroll = fmodf(scroll + scrollSpeed * dt, SCROLL_WRAP);

  const int8_t steer = (rightBtn.held() ? 1 : 0) - (leftBtn.held() ? 1 : 0);
  playerX = constrain(playerX + steer * STEER_SPEED * dt, PLAYER_MIN_X, PLAYER_MAX_X);

  const float rivalSpeed = scrollSpeed * RIVAL_RELATIVE;
  const int16_t px = static_cast<int16_t>(playerX);
  for (Rival& r : rivals) {
    if (!r.active) continue;
    r.y += rivalSpeed * dt;
    if (r.y >= OLED_HEIGHT) {
      r.active = false;
      ++passes;
      continue;
    }
    if (overlaps(px, PLAYER_Y, laneX(r.lane), static_cast<int16_t>(r.y))) {
      crash(now);
      return;
    }
  }

  spawnDistance -= rivalSpeed * dt;
  if (spawnDistance <= 0) {
    spawnRival();
    // Gaps shrink as speed rises, but always leave room to weave between rows.
    const float t = (speedKmh - START_KMH) / (MAX_KMH - START_KMH);
    const int16_t minGap = 48 - static_cast<int16_t>(t * 14);
    spawnDistance = random(minGap, minGap + 26);
  }

  drawScene();
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LEFT, INPUT_PULLUP);
  pinMode(PIN_RIGHT, INPUT_PULLUP);
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);
  randomSeed(esp_random());

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }

  prefs.begin("f1race", false);
  best = prefs.getUShort("best", 0);

  Serial.println("F1 race ready");
  resetRace();
  drawTitle();
}

void loop() {
  const uint32_t now = millis();
  leftBtn.update(now);
  rightBtn.update(now);

  if (now - lastFrameAt < FRAME_MS) return;
  const float dt = min(0.1f, (now - lastFrameAt) / 1000.0f);
  lastFrameAt = now;

  switch (gameState) {
    case GameState::Title:
      if (leftBtn.consumePress() | rightBtn.consumePress()) startLights(now);
      break;

    case GameState::Lights: {
      const uint32_t elapsed = now - stateStartedAt;
      const uint32_t allLitAt = 5 * LIGHT_STEP_MS;
      if (elapsed >= allLitAt + lightsOutDelay) {
        gameState = GameState::Racing;
        clearPresses();
        drawScene();
        display.display();
      } else {
        drawLights(min<uint32_t>(5, elapsed / LIGHT_STEP_MS + 1));
      }
      break;
    }

    case GameState::Racing:
      updateRace(dt, now);
      break;

    case GameState::Crashed:
      if (now - stateStartedAt < RESTART_LOCKOUT_MS) {
        clearPresses();
      } else if (leftBtn.consumePress() | rightBtn.consumePress()) {
        gameState = GameState::Title;
        drawTitle();
      }
      break;
  }
}
