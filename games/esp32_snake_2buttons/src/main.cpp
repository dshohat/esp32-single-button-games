#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_LEFT = 4;
static constexpr uint8_t PIN_RIGHT = 16;
static constexpr uint8_t PIN_LED = 2;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

static constexpr uint8_t CELL = 4;
static constexpr uint8_t GRID_W = 31;
static constexpr uint8_t GRID_H = 13;
static constexpr int16_t BORDER_Y = 8;
static constexpr int16_t FIELD_X = 2;
static constexpr int16_t FIELD_Y = 10;
static constexpr uint16_t MAX_LEN = GRID_W * GRID_H;

static constexpr uint32_t START_STEP_MS = 180;
static constexpr uint32_t MIN_STEP_MS = 70;
static constexpr uint32_t STEP_SPEEDUP_MS = 4;
static constexpr uint32_t DEBOUNCE_MS = 20;
static constexpr uint32_t RESTART_LOCKOUT_MS = 800;
static constexpr uint32_t LED_FLASH_MS = 80;
static constexpr uint8_t TURN_QUEUE_SIZE = 2;

static constexpr int8_t DX[4] = {0, 1, 0, -1};  // up, right, down, left
static constexpr int8_t DY[4] = {-1, 0, 1, 0};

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
  bool consumePress() {
    const bool p = pressLatched;
    pressLatched = false;
    return p;
  }
};

struct Cell {
  uint8_t x;
  uint8_t y;
};

enum class GameState { Title, Playing, GameOver };

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Preferences prefs;
Button leftBtn(PIN_LEFT);
Button rightBtn(PIN_RIGHT);

GameState gameState = GameState::Title;
Cell body[MAX_LEN];  // ring buffer, body[headIdx] is the head
bool occupied[GRID_W][GRID_H];
uint16_t headIdx = 0;
uint16_t length = 0;
uint8_t dir = 1;
int8_t turnQueue[TURN_QUEUE_SIZE];
uint8_t turnCount = 0;
Cell food;
uint16_t score = 0;
uint16_t best = 0;
bool newBest = false;
bool won = false;
uint32_t stepMs = START_STEP_MS;
uint32_t lastStepAt = 0;
uint32_t gameOverAt = 0;
uint32_t ledOffAt = 0;

void clearPresses() {
  leftBtn.consumePress();
  rightBtn.consumePress();
}

uint16_t bodyIndex(uint16_t fromHead) {
  return (headIdx + MAX_LEN - fromHead) % MAX_LEN;
}

void drawSegment(const Cell& c) {
  display.fillRect(FIELD_X + c.x * CELL, FIELD_Y + c.y * CELL, CELL - 1, CELL - 1, SSD1306_WHITE);
}

void drawFood() {
  const int16_t x = FIELD_X + food.x * CELL;
  const int16_t y = FIELD_Y + food.y * CELL;
  display.drawFastVLine(x + 1, y, 3, SSD1306_WHITE);
  display.drawFastHLine(x, y + 1, 3, SSD1306_WHITE);
}

void drawScene() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.printf("SCORE %u", score);
  display.setCursor(80, 0);
  display.printf("BEST %u", best);
  display.drawRect(0, BORDER_Y, OLED_WIDTH, OLED_HEIGHT - BORDER_Y, SSD1306_WHITE);

  for (uint16_t i = 0; i < length; ++i) drawSegment(body[bodyIndex(i)]);
  if (!won) drawFood();
}

void drawTitle() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(34, 2);
  display.print("SNAKE");
  display.setTextSize(1);
  display.setCursor(10, 24);
  display.print("Left : turn left");
  display.setCursor(10, 34);
  display.print("Right: turn right");
  display.setCursor(0, 54);
  display.printf("BEST %u", best);
  display.setCursor(68, 54);
  display.print("Press btn");
  display.display();
}

void drawGameOver() {
  drawScene();
  display.fillRect(20, 18, 88, 38, SSD1306_BLACK);
  display.drawRect(20, 18, 88, 38, SSD1306_WHITE);
  display.setCursor(37, 22);
  display.print(won ? "YOU WIN!" : "GAME OVER");
  display.setCursor(28, 33);
  display.printf("Score %u", score);
  display.setCursor(28, 44);
  display.print(newBest ? "NEW BEST!" : "Press btn");
  display.display();
}

void placeFood() {
  uint16_t target = random(MAX_LEN - length);
  for (uint8_t y = 0; y < GRID_H; ++y) {
    for (uint8_t x = 0; x < GRID_W; ++x) {
      if (occupied[x][y]) continue;
      if (target == 0) {
        food = {x, y};
        return;
      }
      --target;
    }
  }
}

void startGame(uint32_t now) {
  memset(occupied, 0, sizeof(occupied));
  length = 3;
  headIdx = length - 1;
  const uint8_t midY = GRID_H / 2;
  for (uint8_t i = 0; i < length; ++i) {
    body[i] = {static_cast<uint8_t>(6 + i), midY};
    occupied[6 + i][midY] = true;
  }
  dir = 1;
  turnCount = 0;
  score = 0;
  newBest = false;
  won = false;
  stepMs = START_STEP_MS;
  lastStepAt = now;
  placeFood();
  gameState = GameState::Playing;
  clearPresses();
  drawScene();
  display.display();
  Serial.println("Game started");
}

void endGame(uint32_t now) {
  gameState = GameState::GameOver;
  gameOverAt = now;
  if (score > best) {
    best = score;
    newBest = true;
    prefs.putUShort("best", best);
  }
  Serial.printf("Game over: score=%u best=%u\n", score, best);
  drawGameOver();
}

void queueTurn(int8_t turn) {
  if (turnCount < TURN_QUEUE_SIZE) turnQueue[turnCount++] = turn;
}

void step(uint32_t now) {
  if (turnCount > 0) {
    dir = (dir + 4 + turnQueue[0]) % 4;
    for (uint8_t i = 1; i < turnCount; ++i) turnQueue[i - 1] = turnQueue[i];
    --turnCount;
  }

  const Cell head = body[headIdx];
  const int16_t nx = head.x + DX[dir];
  const int16_t ny = head.y + DY[dir];
  if (nx < 0 || ny < 0 || nx >= GRID_W || ny >= GRID_H) {
    endGame(now);
    return;
  }

  const bool eating = nx == food.x && ny == food.y;
  if (!eating) {
    // Tail moves away this step, so the head may enter its cell.
    const Cell tail = body[bodyIndex(length - 1)];
    occupied[tail.x][tail.y] = false;
  }
  if (occupied[nx][ny]) {
    endGame(now);
    return;
  }

  headIdx = (headIdx + 1) % MAX_LEN;
  body[headIdx] = {static_cast<uint8_t>(nx), static_cast<uint8_t>(ny)};
  occupied[nx][ny] = true;

  if (eating) {
    ++length;
    ++score;
    stepMs = max(MIN_STEP_MS, stepMs - STEP_SPEEDUP_MS);
    digitalWrite(PIN_LED, HIGH);
    ledOffAt = now + LED_FLASH_MS;
    if (length == MAX_LEN) {
      won = true;
      endGame(now);
      return;
    }
    placeFood();
  }

  drawScene();
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LEFT, INPUT_PULLUP);
  pinMode(PIN_RIGHT, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);
  randomSeed(esp_random());

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }

  prefs.begin("snake", false);
  best = prefs.getUShort("best", 0);

  Serial.println("Snake ready");
  drawTitle();
}

void loop() {
  const uint32_t now = millis();
  leftBtn.update(now);
  rightBtn.update(now);

  if (ledOffAt != 0 && static_cast<int32_t>(now - ledOffAt) >= 0) {
    digitalWrite(PIN_LED, LOW);
    ledOffAt = 0;
  }

  switch (gameState) {
    case GameState::Title:
      if (leftBtn.consumePress() | rightBtn.consumePress()) startGame(now);
      break;

    case GameState::Playing:
      if (leftBtn.consumePress()) queueTurn(-1);
      if (rightBtn.consumePress()) queueTurn(1);
      if (now - lastStepAt >= stepMs) {
        lastStepAt = now;
        step(now);
      }
      break;

    case GameState::GameOver:
      if (now - gameOverAt < RESTART_LOCKOUT_MS) {
        clearPresses();
      } else if (leftBtn.consumePress() | rightBtn.consumePress()) {
        gameState = GameState::Title;
        drawTitle();
      }
      break;
  }

  delay(1);
}
