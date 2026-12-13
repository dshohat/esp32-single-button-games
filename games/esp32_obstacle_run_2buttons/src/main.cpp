#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>
#include <math.h>

static constexpr uint8_t PIN_LEFT = 4;
static constexpr uint8_t PIN_RIGHT = 16;
static constexpr uint8_t PIN_LED = 2;
static constexpr uint32_t LED_ON_MS = 1000;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;
static constexpr uint32_t SERIAL_BAUD = 460800;

static constexpr uint32_t DEBOUNCE_MS = 15;
// Max gap between the two presses for them to count as a jump.
static constexpr uint32_t COMBO_WINDOW_MS = 70;
static constexpr uint32_t FRAME_MS = 30;
static constexpr uint32_t RETRY_DELAY_MS = 800;

static constexpr float FAR_D = 100.0f;
static constexpr float PERSPECTIVE_K = 20.0f;
static constexpr float VANISH_Y = 4.0f;
static constexpr float BASE_Y = 62.0f;
static constexpr float CENTER_X = 64.0f;
static constexpr float LANE_W = 40.0f;

static constexpr float START_SPEED = 28.0f;
static constexpr float MAX_SPEED = 70.0f;
static constexpr float SPEED_GAIN = 0.6f;

static constexpr uint32_t JUMP_MS = 650;
static constexpr float JUMP_HEIGHT = 16.0f;
static constexpr float JUMP_CLEAR = 6.0f;

static constexpr float TRAIN_HEIGHT = 34.0f;
static constexpr float BARRIER_HEIGHT = 10.0f;
static constexpr float BARRIER_LEN = 2.0f;
static constexpr uint8_t MAX_OBSTACLES = 32;

static constexpr uint32_t COIN_POINTS = 10;
static constexpr float COIN_SPACING = 6.0f;
static constexpr float COIN_GROUND_LIFT = 4.0f;
static constexpr float COIN_HIGH_LIFT = 16.0f;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

enum class GameState { Title, Playing, Crashed };
enum class Action { None, Left, Right, Jump };
enum class Kind : uint8_t { Barrier, Train, Coin };

struct Button {
  uint8_t pin;
  bool raw;
  bool stable;
  uint32_t changedAt;
};

struct Obstacle {
  bool active;
  Kind kind;
  uint8_t lane;
  float d;
  float len;
  float lift;
};

struct Box {
  int16_t l, r, t, b;
};

Button btnL{PIN_LEFT, HIGH, HIGH, 0};
Button btnR{PIN_RIGHT, HIGH, HIGH, 0};
uint8_t pendingBtn = 0;  // 0 none, 1 left, 2 right
uint32_t pendingAt = 0;
bool comboLock = false;

GameState state = GameState::Title;
Obstacle obstacles[MAX_OBSTACLES];
float speed = START_SPEED;
float distance = 0;
float sinceSpawn = 0;
float nextGap = 30;
uint8_t lane = 1;
float playerX = CENTER_X;
bool jumping = false;
uint32_t jumpStart = 0;
float jumpOff = 0;
uint32_t score = 0;
uint32_t coins = 0;
uint32_t best = 0;
bool newBest = false;
bool ledOn = false;
uint32_t ledOnAt = 0;
bool passedBest = false;
uint32_t crashedAt = 0;
uint32_t lastFrame = 0;
uint32_t lastTelemetry = 0;

bool updateButton(Button& b, uint32_t now) {
  const bool reading = digitalRead(b.pin);
  if (reading != b.raw) {
    b.raw = reading;
    b.changedAt = now;
  }
  if (now - b.changedAt >= DEBOUNCE_MS && b.stable != b.raw) {
    b.stable = b.raw;
    return b.stable == LOW;
  }
  return false;
}

bool isHeld(const Button& b) { return b.stable == LOW; }

Action readAction(uint32_t now) {
  const bool lp = updateButton(btnL, now);
  const bool rp = updateButton(btnR, now);

  if (comboLock) {
    if (!isHeld(btnL) && !isHeld(btnR)) comboLock = false;
    return Action::None;
  }

  if (pendingBtn == 0) {
    if (lp && rp) {
      comboLock = true;
      return Action::Jump;
    }
    if (lp) {
      pendingBtn = 1;
      pendingAt = now;
    } else if (rp) {
      pendingBtn = 2;
      pendingAt = now;
    }
  }

  if (pendingBtn != 0) {
    const bool otherHeld = pendingBtn == 1 ? isHeld(btnR) : isHeld(btnL);
    if (otherHeld) {
      pendingBtn = 0;
      comboLock = true;
      return Action::Jump;
    }
    if (now - pendingAt >= COMBO_WINDOW_MS) {
      const Action a = pendingBtn == 1 ? Action::Left : Action::Right;
      pendingBtn = 0;
      return a;
    }
  }
  return Action::None;
}

float scaleAt(float d) { return PERSPECTIVE_K / (PERSPECTIVE_K + d); }
float yAt(float d) { return VANISH_Y + (BASE_Y - VANISH_Y) * scaleAt(d); }
float xAt(float laneOffset, float d) { return CENTER_X + laneOffset * LANE_W * scaleAt(d); }
float laneX(uint8_t l, float d) { return xAt(static_cast<float>(l) - 1.0f, d); }

Box boxAt(uint8_t l, float d, float height) {
  const float s = scaleAt(d);
  const float cx = laneX(l, d);
  const float hw = LANE_W * 0.4f * s;
  const float bottom = yAt(d);
  return Box{static_cast<int16_t>(lroundf(cx - hw)), static_cast<int16_t>(lroundf(cx + hw)),
             static_cast<int16_t>(lroundf(bottom - height * s)), static_cast<int16_t>(lroundf(bottom))};
}

void fillQuad(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, int16_t x3,
              int16_t y3) {
  display.fillTriangle(x0, y0, x1, y1, x2, y2, SSD1306_BLACK);
  display.fillTriangle(x0, y0, x2, y2, x3, y3, SSD1306_BLACK);
  display.drawLine(x0, y0, x1, y1, SSD1306_WHITE);
  display.drawLine(x1, y1, x2, y2, SSD1306_WHITE);
  display.drawLine(x2, y2, x3, y3, SSD1306_WHITE);
  display.drawLine(x3, y3, x0, y0, SSD1306_WHITE);
}

void addObstacle(uint8_t l, Kind kind, float d = FAR_D, float lift = 0) {
  for (auto& o : obstacles) {
    if (o.active) continue;
    o.active = true;
    o.kind = kind;
    o.lane = l;
    o.d = d;
    o.len = kind == Kind::Train ? static_cast<float>(random(12, 23))
                                : (kind == Kind::Barrier ? BARRIER_LEN : 0);
    o.lift = lift;
    return;
  }
}

void spawnRow() {
  uint8_t kinds[3];  // 0 empty, 1 barrier, 2 train
  uint8_t trains = 0;
  uint8_t filled = 0;
  for (auto& k : kinds) {
    const long r = random(100);
    k = r < 30 ? 2 : (r < 55 ? 1 : 0);
    if (k == 2) trains++;
    if (k != 0) filled++;
  }
  // Always leave at least one lane without a train.
  if (trains == 3) kinds[random(3)] = 0;
  if (filled == 0) kinds[random(3)] = 1;
  for (uint8_t i = 0; i < 3; i++) {
    if (kinds[i] == 0 && random(100) < 50) {
      for (uint8_t c = 0; c < 3; c++) {
        addObstacle(i, Kind::Coin, FAR_D + c * COIN_SPACING, COIN_GROUND_LIFT);
      }
    }
    if (kinds[i] != 0) addObstacle(i, kinds[i] == 2 ? Kind::Train : Kind::Barrier);
    // Slightly nearer than the barrier so it sorts in front and draws on top.
    if (kinds[i] == 1 && random(100) < 40) {
      addObstacle(i, Kind::Coin, FAR_D - 0.01f, COIN_HIGH_LIFT);
    }
  }
}

void startGame(uint32_t now) {
  for (auto& o : obstacles) o.active = false;
  speed = START_SPEED;
  distance = 0;
  sinceSpawn = 0;
  nextGap = 30;
  lane = 1;
  playerX = laneX(lane, 0);
  jumping = false;
  jumpOff = 0;
  score = 0;
  coins = 0;
  newBest = false;
  passedBest = false;
  lastFrame = now;
  state = GameState::Playing;
  Serial.println("Run started");
}

float currentJump(uint32_t now) {
  if (!jumping) return 0;
  const float t = static_cast<float>(now - jumpStart) / JUMP_MS;
  if (t >= 1.0f) {
    jumping = false;
    return 0;
  }
  return JUMP_HEIGHT * 4.0f * t * (1.0f - t);
}

void crash(uint32_t now) {
  state = GameState::Crashed;
  crashedAt = now;
  if (score > best) {
    best = score;
    newBest = true;
  }
  Serial.printf("Crash! Score %lu (%lu coins), best %lu\n", static_cast<unsigned long>(score),
                static_cast<unsigned long>(coins), static_cast<unsigned long>(best));
}

void updateGame(uint32_t now, float dt) {
  speed = fminf(MAX_SPEED, speed + SPEED_GAIN * dt);
  const float step = speed * dt;
  distance += step;
  sinceSpawn += step;

  for (auto& o : obstacles) {
    if (!o.active) continue;
    o.d -= step;
    if (o.d + o.len < -4.0f) o.active = false;
  }

  if (sinceSpawn >= nextGap) {
    spawnRow();
    sinceSpawn = 0;
    nextGap = static_cast<float>(random(40, 58));
  }

  const float target = laneX(lane, 0);
  playerX += (target - playerX) * fminf(1.0f, dt * 18.0f);
  jumpOff = currentJump(now);

  for (auto& o : obstacles) {
    if (!o.active || o.lane != lane) continue;
    if (o.d > 1.0f || o.d + o.len < -1.0f) continue;
    if (o.kind == Kind::Coin) {
      if (o.lift < COIN_HIGH_LIFT || jumpOff >= JUMP_CLEAR) {
        o.active = false;
        coins++;
      }
      continue;
    }
    if (o.kind == Kind::Train || jumpOff < JUMP_CLEAR) {
      score = static_cast<uint32_t>(distance / 2.0f) + coins * COIN_POINTS;
      crash(now);
      return;
    }
  }
  score = static_cast<uint32_t>(distance / 2.0f) + coins * COIN_POINTS;
  // `best` only updates on crash, so this compares against previous runs.
  if (!passedBest && best > 0 && score > best) {
    passedBest = true;
    ledOn = true;
    ledOnAt = now;
    Serial.println("New high score!");
  }
}

void updateLed(uint32_t now) {
  if (ledOn && now - ledOnAt >= LED_ON_MS) ledOn = false;
  digitalWrite(PIN_LED, ledOn ? HIGH : LOW);
}

void drawRoad() {
  const int16_t yNear = lroundf(yAt(0));
  const int16_t yFar = lroundf(yAt(FAR_D));
  display.drawFastHLine(0, yFar, OLED_WIDTH, SSD1306_WHITE);
  for (float edge : {-1.5f, 1.5f}) {
    display.drawLine(lroundf(xAt(edge, 0)), yNear, lroundf(xAt(edge, FAR_D)), yFar, SSD1306_WHITE);
  }

  const float period = 12.0f;
  const float dash = 6.0f;
  for (float d = -fmodf(distance, period); d < FAR_D; d += period) {
    const float d0 = fmaxf(d, 0.0f);
    const float d1 = fminf(d + dash, FAR_D);
    if (d1 <= d0) continue;
    for (float div : {-0.5f, 0.5f}) {
      display.drawLine(lroundf(xAt(div, d0)), lroundf(yAt(d0)), lroundf(xAt(div, d1)),
                       lroundf(yAt(d1)), SSD1306_WHITE);
    }
  }
}

void drawTrain(const Obstacle& o) {
  const float dF = fmaxf(o.d, 0.0f);
  const float dB = fmaxf(o.d + o.len, dF + 0.1f);
  const Box f = boxAt(o.lane, dF, TRAIN_HEIGHT);
  const Box b = boxAt(o.lane, dB, TRAIN_HEIGHT);

  fillQuad(f.l, f.t, f.r, f.t, b.r, b.t, b.l, b.t);
  // Outer lanes show the side that faces the middle of the track.
  if (o.lane == 0) fillQuad(f.r, f.t, b.r, b.t, b.r, b.b, f.r, f.b);
  if (o.lane == 2) fillQuad(f.l, f.t, b.l, b.t, b.l, b.b, f.l, f.b);

  const int16_t w = f.r - f.l + 1;
  const int16_t h = f.b - f.t + 1;
  display.fillRect(f.l, f.t, w, h, SSD1306_BLACK);
  display.drawRect(f.l, f.t, w, h, SSD1306_WHITE);
  if (w >= 8) {
    const int16_t ww = max<int16_t>(1, w / 4);
    const int16_t wh = max<int16_t>(1, h / 5);
    const int16_t wy = f.t + h / 6;
    display.fillRect(f.l + w / 7, wy, ww, wh, SSD1306_WHITE);
    display.fillRect(f.r - w / 7 - ww + 1, wy, ww, wh, SSD1306_WHITE);
  }
}

void drawBarrier(const Obstacle& o) {
  const Box f = boxAt(o.lane, fmaxf(o.d, 0.0f), BARRIER_HEIGHT);
  const int16_t w = f.r - f.l + 1;
  const int16_t h = f.b - f.t + 1;
  const int16_t board = max<int16_t>(2, h * 45 / 100);
  display.fillRect(f.l, f.t, w, board, SSD1306_WHITE);
  for (int16_t x = f.l + 3; x + 2 < f.r; x += 6) {
    display.fillRect(x, f.t, 2, board, SSD1306_BLACK);
  }
  display.drawFastVLine(f.l + 1, f.t + board, h - board, SSD1306_WHITE);
  display.drawFastVLine(f.r - 1, f.t + board, h - board, SSD1306_WHITE);
}

void drawCoin(const Obstacle& o) {
  if (o.d < 0 || o.d > FAR_D) return;
  const float s = scaleAt(o.d);
  const int16_t cx = lroundf(laneX(o.lane, o.d));
  const int16_t cy = lroundf(yAt(o.d) - o.lift * s);
  const int16_t r = max<int16_t>(1, lroundf(3.0f * s));
  display.fillCircle(cx, cy, r, SSD1306_WHITE);
  if (r >= 3) display.drawFastVLine(cx, cy - r + 2, 2 * r - 3, SSD1306_BLACK);
}

void drawObstacles() {
  uint8_t order[MAX_OBSTACLES];
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_OBSTACLES; i++) {
    if (obstacles[i].active) order[n++] = i;
  }
  // Farthest first so nearer obstacles cover them.
  for (uint8_t i = 1; i < n; i++) {
    const uint8_t key = order[i];
    int8_t j = i - 1;
    while (j >= 0 && obstacles[order[j]].d < obstacles[key].d) {
      order[j + 1] = order[j];
      j--;
    }
    order[j + 1] = key;
  }
  for (uint8_t i = 0; i < n; i++) {
    const Obstacle& o = obstacles[order[i]];
    if (o.kind == Kind::Train) {
      drawTrain(o);
    } else if (o.kind == Kind::Barrier) {
      drawBarrier(o);
    } else {
      drawCoin(o);
    }
  }
}

void drawPlayer(uint32_t now) {
  const int16_t x = lroundf(playerX);
  const int16_t feet = static_cast<int16_t>(BASE_Y) - lroundf(jumpOff);
  const int16_t top = feet - 12;

  if (jumpOff > 0.5f) display.drawFastHLine(x - 3, static_cast<int16_t>(BASE_Y), 7, SSD1306_WHITE);
  display.fillRect(x - 4, top - 1, 9, 14, SSD1306_BLACK);
  display.fillCircle(x, top + 2, 2, SSD1306_WHITE);
  display.fillRect(x - 2, top + 5, 5, 4, SSD1306_WHITE);
  display.drawFastHLine(x - 4, top + 6, 9, SSD1306_WHITE);

  if (jumping) {
    display.drawLine(x - 1, top + 9, x - 3, feet - 1, SSD1306_WHITE);
    display.drawLine(x + 1, top + 9, x + 3, feet - 1, SSD1306_WHITE);
  } else if ((now / 120) % 2 == 0) {
    display.drawLine(x - 1, top + 9, x - 3, feet, SSD1306_WHITE);
    display.drawLine(x + 1, top + 9, x + 1, feet, SSD1306_WHITE);
  } else {
    display.drawLine(x - 1, top + 9, x - 1, feet, SSD1306_WHITE);
    display.drawLine(x + 1, top + 9, x + 3, feet, SSD1306_WHITE);
  }
}

void drawHud() {
  char buf[16];
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.print(score);
  display.fillCircle(50, 3, 3, SSD1306_WHITE);
  display.drawFastVLine(50, 1, 5, SSD1306_BLACK);
  display.setCursor(56, 0);
  display.print(coins);
  snprintf(buf, sizeof(buf), "HI %lu", static_cast<unsigned long>(best));
  display.setCursor(OLED_WIDTH - 6 * strlen(buf), 0);
  display.print(buf);
}

void printCentered(const char* text, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - 6 * size * strlen(text)) / 2, y);
  display.print(text);
}

void renderScene(uint32_t now) {
  display.clearDisplay();
  drawRoad();
  drawObstacles();
  drawPlayer(now);
  drawHud();
}

void renderCrash() {
  char buf[24];
  display.fillRect(10, 13, 108, 42, SSD1306_BLACK);
  display.drawRect(10, 13, 108, 42, SSD1306_WHITE);
  display.setTextColor(SSD1306_WHITE);
  printCentered("CRASH!", 17, 2);
  snprintf(buf, sizeof(buf), newBest ? "BEST! %lu Coins %lu" : "Score %lu Coins %lu",
           static_cast<unsigned long>(score), static_cast<unsigned long>(coins));
  printCentered(buf, 35, 1);
  printCentered("Press to retry", 45, 1);
  display.display();
}

void renderTitle() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  printCentered("SUBWAY", 4, 2);
  printCentered("DASH", 22, 2);
  printCentered("L:G4 R:G16 Both:jump", 42, 1);
  printCentered("Press to start", 54, 1);
  display.display();
}

// One "S ..." line per frame for the PC mirror in pc-viewer/; field order must match its parser.
void sendState() {
  char buf[1024];
  int n = snprintf(buf, sizeof(buf), "S %d %lu %lu %lu %d %d %ld %ld %d %ld %ld", static_cast<int>(state),
                   static_cast<unsigned long>(score), static_cast<unsigned long>(coins),
                   static_cast<unsigned long>(best), newBest ? 1 : 0, static_cast<int>(lane),
                   lroundf((playerX - CENTER_X) / LANE_W * 100.0f), lroundf(jumpOff * 10.0f),
                   jumping ? 1 : 0, lroundf(distance * 10.0f), lroundf(speed * 10.0f));
  for (const auto& o : obstacles) {
    if (!o.active || n >= static_cast<int>(sizeof(buf)) - 32) continue;
    const char k = o.kind == Kind::Train ? 'T' : (o.kind == Kind::Barrier ? 'B' : 'C');
    n += snprintf(buf + n, sizeof(buf) - n, " %c,%d,%ld,%ld,%ld", k, static_cast<int>(o.lane),
                  lroundf(o.d * 10.0f), lroundf(o.len * 10.0f), lroundf(o.lift * 10.0f));
  }
  buf[n++] = '\n';
  Serial.write(reinterpret_cast<const uint8_t*>(buf), n);
}

void setup() {
  // Large TX buffer so streaming state never stalls the game loop.
  Serial.setTxBufferSize(2048);
  Serial.begin(SERIAL_BAUD);
  pinMode(PIN_LEFT, INPUT_PULLUP);
  pinMode(PIN_RIGHT, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  Wire.begin(PIN_SDA, PIN_SCL);
  randomSeed(esp_random());

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }
  Serial.println("Subway Dash ready");
  renderTitle();
}

void loop() {
  const uint32_t now = millis();
  const Action action = readAction(now);

  switch (state) {
    case GameState::Title:
      if (action != Action::None) startGame(now);
      break;

    case GameState::Playing:
      if (action == Action::Left && lane > 0) lane--;
      if (action == Action::Right && lane < 2) lane++;
      if (action == Action::Jump && !jumping) {
        jumping = true;
        jumpStart = now;
      }
      if (now - lastFrame >= FRAME_MS) {
        const float dt = fminf((now - lastFrame) / 1000.0f, 0.05f);
        lastFrame = now;
        updateGame(now, dt);
        renderScene(now);
        if (state == GameState::Crashed) {
          renderCrash();
        } else {
          display.display();
        }
      }
      break;

    case GameState::Crashed:
      if (action != Action::None && now - crashedAt >= RETRY_DELAY_MS) startGame(now);
      break;
  }

  if (now - lastTelemetry >= FRAME_MS) {
    lastTelemetry = now;
    sendState();
  }
  updateLed(now);

  delay(1);
}
