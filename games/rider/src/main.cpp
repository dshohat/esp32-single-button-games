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

static constexpr int16_t BIKE_SCREEN_X = 28;
static constexpr float START_Y = 48.0f;
static constexpr float FALL_Y = 72.0f;
static constexpr float GRAVITY = 60.0f;
static constexpr float GAS_ACCEL = 70.0f;
static constexpr float DRAG = 0.9f;
static constexpr float SPIN_MAX = 11.0f;
static constexpr float SPIN_ACCEL = 30.0f;
static constexpr float SPIN_BRAKE = 60.0f;
static constexpr float LEVEL_RATE = 2.0f;
static constexpr float LAND_TOLERANCE = 55.0f * DEG_TO_RAD;
static constexpr uint8_t MAX_NODES = 32;
static constexpr uint8_t FLIP_POINTS = 10;

enum class State { Title, Play, Crashed, GameOver };
struct Node {
  float x;
  float y;
  bool gapAfter;
};
struct Bike {
  float x, y, vx, vy, speed, angle, slope, spin, takeoffAngle;
  bool grounded;
};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
State state = State::Title;
Node nodes[MAX_NODES];  // track polyline, left to right
uint8_t nodeCount = 0;
Bike bike;

bool buttonDown = false;
bool pressedEdge = false;
uint32_t buttonChangedAt = 0;

bool toneTimed = false;
uint32_t toneOffAt = 0;
uint16_t engineHz = 0;

uint32_t flipBonus = 0;
uint32_t bestScore = 0;
char popup[16] = "";
uint32_t popupUntil = 0;
uint32_t airStartedAt = 0;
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
    engineHz = 0;
  }
}

void updateEngine(bool running) {
  if (toneTimed) return;
  const uint16_t hz = running ? 150 + static_cast<uint16_t>(bike.speed / 5.0f) * 10 : 0;
  if (hz == engineHz) return;
  engineHz = hz;
  setTone(hz);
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

float wrapAngle(float angle) {
  while (angle > PI) angle -= TWO_PI;
  while (angle <= -PI) angle += TWO_PI;
  return angle;
}

uint32_t currentScore() { return static_cast<uint32_t>(bike.x / 10.0f) + flipBonus; }

void addNode(float dx, float dy) {
  if (nodeCount == MAX_NODES) return;
  nodes[nodeCount] = {nodes[nodeCount - 1].x + dx, nodes[nodeCount - 1].y + dy, false};
  nodeCount++;
}

void addFeature() {
  const float y = nodes[nodeCount - 1].y;
  const uint8_t pick = random(100);
  const bool tooHigh = y <= 38.0f;
  const bool tooLow = y >= 52.0f;

  if (!tooHigh && !tooLow && pick < 45) {
    // Ramp, gap, lower landing strip. Gaps widen with distance.
    float widen = bike.x / 400.0f;
    if (widen > 10.0f) widen = 10.0f;
    addNode(30, 0);
    addNode(22, -10);
    nodes[nodeCount - 1].gapAfter = true;
    addNode(random(20, 27) + widen, random(6, 15));
    addNode(50, 0);
  } else if (tooLow || (!tooHigh && pick < 60 && y >= 44.0f)) {
    addNode(26, -10);
    addNode(22, 0);
  } else if (tooHigh || (pick < 75 && y <= 46.0f)) {
    addNode(26, 10);
    addNode(22, 0);
  } else {
    addNode(18, -8);
    addNode(18, 8);
    addNode(22, 0);
  }
}

void updateTrack() {
  const float camX = bike.x - BIKE_SCREEN_X;
  while (nodeCount > 2 && nodes[1].x < camX - 10.0f) {
    memmove(&nodes[0], &nodes[1], (nodeCount - 1) * sizeof(Node));
    nodeCount--;
  }
  while (nodes[nodeCount - 1].x < camX + OLED_WIDTH + 40.0f && nodeCount + 4 <= MAX_NODES) {
    addFeature();
  }
}

bool groundAt(float x, float& y, float& slope) {
  for (uint8_t i = 0; i + 1 < nodeCount; i++) {
    const Node& a = nodes[i];
    const Node& b = nodes[i + 1];
    if (x < a.x || x >= b.x) continue;
    if (a.gapAfter) return false;
    y = a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
    slope = atan2f(b.y - a.y, b.x - a.x);
    return true;
  }
  return false;
}

void newGame(uint32_t now) {
  nodes[0] = {-40.0f, START_Y, false};
  nodes[1] = {90.0f, START_Y, false};
  nodeCount = 2;
  bike = {0.0f, START_Y, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true};
  flipBonus = 0;
  popupUntil = now;
  updateTrack();
  state = State::Play;
}

void crash(uint32_t now) {
  if (currentScore() > bestScore) bestScore = currentScore();
  state = State::Crashed;
  deadline = now + 900;
  playTone(150, 400);
  Serial.printf("Crash, score %lu\n", static_cast<unsigned long>(currentScore()));
}

void updateGrounded(uint32_t now, float dt, bool gas) {
  bike.speed += ((gas ? GAS_ACCEL : 0.0f) + GRAVITY * sinf(bike.slope) - DRAG * bike.speed) * dt;
  if (bike.speed < 0.0f) bike.speed = 0.0f;
  bike.vx = bike.speed * cosf(bike.slope);
  bike.vy = bike.speed * sinf(bike.slope);

  const float nextX = bike.x + bike.vx * dt;
  const float freeY = bike.y + bike.vy * dt + 0.5f * GRAVITY * dt * dt;
  float groundY, slope;
  // Stay on the track unless it drops away faster than a free-flying bike would.
  if (groundAt(nextX, groundY, slope) && groundY <= freeY + 0.2f) {
    bike.x = nextX;
    bike.y = groundY;
    bike.slope = slope;
    bike.angle += wrapAngle(slope - bike.angle) * fminf(1.0f, 12.0f * dt);
    updateEngine(gas);
    return;
  }
  bike.x = nextX;
  bike.y = freeY;
  bike.vy += GRAVITY * dt;
  bike.grounded = false;
  bike.spin = 0.0f;
  bike.takeoffAngle = bike.angle;
  airStartedAt = now;
  updateEngine(false);
}

void updateAirborne(uint32_t now, float dt, bool gas) {
  const float prevX = bike.x;
  const float prevY = bike.y;
  bike.vy += GRAVITY * dt;
  bike.x += bike.vx * dt;
  bike.y += bike.vy * dt;

  if (gas) {
    bike.spin = fmaxf(bike.spin - SPIN_ACCEL * dt, -SPIN_MAX);
  } else {
    // Off the gas the bike brakes its spin and slowly rights itself.
    float target = -wrapAngle(bike.angle) * 8.0f;
    if (target > LEVEL_RATE) target = LEVEL_RATE;
    if (target < -LEVEL_RATE) target = -LEVEL_RATE;
    bike.spin = bike.spin < target ? fminf(bike.spin + SPIN_BRAKE * dt, target)
                                   : fmaxf(bike.spin - SPIN_BRAKE * dt, target);
  }
  bike.angle += bike.spin * dt;

  if (bike.y > FALL_Y) {
    crash(now);
    return;
  }
  float groundY, slope;
  if (!groundAt(bike.x, groundY, slope) || bike.y < groundY) return;

  float prevGroundY, prevSlope;
  const bool hitWall = !groundAt(prevX, prevGroundY, prevSlope) && prevY > groundY + 3.0f;
  if (hitWall || fabsf(wrapAngle(bike.angle - slope)) > LAND_TOLERANCE) {
    crash(now);
    return;
  }

  const long flips = lroundf((bike.takeoffAngle - bike.angle) / TWO_PI);
  bike.y = groundY;
  bike.slope = slope;
  bike.speed = fmaxf(0.0f, bike.vx * cosf(slope) + bike.vy * sinf(slope));
  bike.angle = wrapAngle(bike.angle);
  bike.grounded = true;

  if (flips > 0) {
    // Several flips in one jump are worth much more than the same flips apart.
    const uint32_t points = FLIP_POINTS * flips * flips;
    flipBonus += points;
    if (flips == 1) {
      snprintf(popup, sizeof(popup), "FLIP +%lu", static_cast<unsigned long>(points));
    } else {
      snprintf(popup, sizeof(popup), "%ld FLIPS +%lu", flips, static_cast<unsigned long>(points));
    }
    popupUntil = now + 1200;
    playTone(1800, 120);
  } else if (now - airStartedAt > 250) {
    playTone(220, 30);
  }
}

void drawCentered(const char* text, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int16_t>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
}

void drawBike(float camX) {
  const float fx = cosf(bike.angle);
  const float fy = sinf(bike.angle);
  const float cx = bike.x - camX;
  // Bike-local point: f px toward the front wheel, u px above the track.
  auto px = [&](float f, float u) { return static_cast<int16_t>(lroundf(cx + fx * f + fy * u)); };
  auto py = [&](float f, float u) {
    return static_cast<int16_t>(lroundf(bike.y + fy * f - fx * u));
  };
  display.drawCircle(px(-4, 2), py(-4, 2), 2, SSD1306_WHITE);
  display.drawCircle(px(4, 2), py(4, 2), 2, SSD1306_WHITE);
  display.drawLine(px(-4, 3), py(-4, 3), px(4, 3), py(4, 3), SSD1306_WHITE);
  display.drawLine(px(-1, 3), py(-1, 3), px(1, 7), py(1, 7), SSD1306_WHITE);
  display.drawLine(px(1, 6), py(1, 6), px(4, 5), py(4, 5), SSD1306_WHITE);
  display.fillCircle(px(1, 8), py(1, 8), 1, SSD1306_WHITE);
}

void drawGame(uint32_t now) {
  const float camX = bike.x - BIKE_SCREEN_X;
  for (uint8_t i = 0; i + 1 < nodeCount; i++) {
    const int16_t x0 = lroundf(nodes[i].x - camX);
    const int16_t y0 = lroundf(nodes[i].y);
    const int16_t x1 = lroundf(nodes[i + 1].x - camX);
    const int16_t y1 = lroundf(nodes[i + 1].y);
    if (x1 < 0 || x0 >= OLED_WIDTH) continue;
    if (nodes[i].gapAfter) {
      display.drawFastVLine(x0, y0, OLED_HEIGHT - y0, SSD1306_WHITE);
      display.drawFastVLine(x1, y1, OLED_HEIGHT - y1, SSD1306_WHITE);
    } else {
      display.drawLine(x0, y0, x1, y1, SSD1306_WHITE);
    }
  }
  drawBike(camX);

  char text[12];
  display.setTextSize(1);
  display.setCursor(0, 0);
  if (state == State::Crashed) {
    display.print("CRASH!");
  } else if (static_cast<int32_t>(now - popupUntil) < 0) {
    display.print(popup);
  }
  snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(currentScore()));
  display.setCursor(OLED_WIDTH - strlen(text) * 6, 0);
  display.print(text);
}

void render(uint32_t now) {
  display.clearDisplay();
  if (state == State::Title) {
    drawCentered("RIDER", 2, 2);
    drawCentered("Hold = gas", 24, 1);
    drawCentered("In air: hold = flip", 34, 1);
    drawCentered("Press to start", 52, 1);
  } else if (state == State::GameOver) {
    char text[20];
    drawCentered("GAME OVER", 2, 2);
    snprintf(text, sizeof(text), "Score %lu", static_cast<unsigned long>(currentScore()));
    drawCentered(text, 26, 1);
    snprintf(text, sizeof(text), "Best %lu", static_cast<unsigned long>(bestScore));
    drawCentered(text, 38, 1);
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
  Serial.println("Rider ready");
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
      if (bike.grounded) {
        updateGrounded(now, dt, buttonDown);
      } else {
        updateAirborne(now, dt, buttonDown);
      }
      updateTrack();
      break;

    case State::Crashed:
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
