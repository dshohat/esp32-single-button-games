#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr int16_t OLED_WIDTH = 128;
static constexpr int16_t OLED_HEIGHT = 64;

static constexpr int16_t CELL = 4;
static constexpr int16_t GRID_W = OLED_WIDTH / CELL;
static constexpr int16_t GRID_H = OLED_HEIGHT / CELL;
static constexpr uint16_t CELL_COUNT = GRID_W * GRID_H;

// Headings run clockwise (up, right, down, left), so a turn is added modulo 4.
static constexpr int8_t DX[4] = {0, 1, 0, -1};
static constexpr int8_t DY[4] = {-1, 0, 1, 0};
static constexpr uint8_t TURN_RIGHT = 1;
static constexpr uint8_t TURN_LEFT = 3;

static constexpr uint32_t DEBOUNCE_MS = 20;
static constexpr uint32_t DOUBLE_CLICK_MS = 250;
static constexpr uint32_t START_STEP_MS = 240;
static constexpr uint32_t MIN_STEP_MS = 140;
static constexpr uint32_t SPEEDUP_PER_FOOD_MS = 4;
static constexpr uint32_t RESTART_LOCKOUT_MS = 1000;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
enum class GameState { Title, Playing, GameOver };
GameState gameState = GameState::Title;
uint32_t stateChangedAt = 0;
uint32_t lastStepAt = 0;

bool buttonHeld = false;
uint32_t buttonChangedAt = 0;
bool clickPending = false;
uint32_t clickAt = 0;
bool toneActive = false;
uint32_t toneEndsAt = 0;

// Ring buffer of cell indices from tail to head.
uint16_t snake[CELL_COUNT];
uint16_t tailIndex = 0;
uint16_t snakeLength = 0;
bool occupied[CELL_COUNT];
uint8_t heading = 1;
uint8_t turnQueue[2];
uint8_t turnCount = 0;
uint16_t food = 0;
uint16_t score = 0;
uint16_t bestScore = 0;

void initBuzzer() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 8);
#else
  ledcSetup(0, 2000, 8);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
}

void writeTone(uint16_t frequency) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, frequency);
#else
  ledcWriteTone(0, frequency);
#endif
}

void startTone(uint16_t frequency, uint16_t durationMs) {
  writeTone(frequency);
  toneEndsAt = millis() + durationMs;
  toneActive = true;
}

void updateTone(uint32_t now) {
  if (toneActive && static_cast<int32_t>(now - toneEndsAt) >= 0) {
    writeTone(0);
    toneActive = false;
  }
}

// Returns true on a new press.
bool updateButton(uint32_t now) {
  const bool reading = digitalRead(PIN_BUTTON) == LOW;
  if (reading == buttonHeld || now - buttonChangedAt < DEBOUNCE_MS) return false;
  buttonHeld = reading;
  buttonChangedAt = now;
  return buttonHeld;
}

bool probeAddress(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

void drawTitle() {
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(34, 0);
  display.print("SNAKE");
  display.setTextSize(1);
  display.setCursor(0, 24);
  display.print("1 click  = turn left");
  display.setCursor(0, 34);
  display.print("2 clicks = turn right");
  display.setCursor(0, 52);
  display.print("Press to start");
  display.display();
}

void drawGameOver() {
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(10, 4);
  display.print("GAME OVER");
  display.setTextSize(1);
  display.setCursor(0, 30);
  display.printf("Score %u  Best %u", score, bestScore);
  display.setCursor(0, 50);
  display.print("Press to play again");
  display.display();
}

void drawGame() {
  display.clearDisplay();
  for (uint16_t i = 0; i < snakeLength; ++i) {
    const uint16_t cell = snake[(tailIndex + i) % CELL_COUNT];
    display.fillRect(cell % GRID_W * CELL, cell / GRID_W * CELL, CELL - 1, CELL - 1,
                     SSD1306_WHITE);
  }
  display.drawRect(food % GRID_W * CELL, food / GRID_W * CELL, CELL, CELL, SSD1306_WHITE);
  display.display();
}

void pushHead(uint16_t cell) {
  snake[(tailIndex + snakeLength) % CELL_COUNT] = cell;
  ++snakeLength;
  occupied[cell] = true;
}

void popTail() {
  occupied[snake[tailIndex]] = false;
  tailIndex = (tailIndex + 1) % CELL_COUNT;
  --snakeLength;
}

void placeFood() {
  do {
    food = random(CELL_COUNT);
  } while (occupied[food]);
}

void queueTurn(uint8_t turn) {
  if (turnCount < 2) turnQueue[turnCount++] = turn;
  startTone(turn == TURN_RIGHT ? 1000 : 500, 20);
}

uint32_t stepMs() {
  const uint32_t speedup = SPEEDUP_PER_FOOD_MS * score;
  return speedup >= START_STEP_MS - MIN_STEP_MS ? MIN_STEP_MS : START_STEP_MS - speedup;
}

void startGame() {
  memset(occupied, 0, sizeof(occupied));
  tailIndex = 0;
  snakeLength = 0;
  heading = 1;
  for (int16_t i = 0; i < 3; ++i) pushHead(GRID_H / 2 * GRID_W + GRID_W / 2 - 2 + i);
  turnCount = 0;
  clickPending = false;
  score = 0;
  placeFood();
  lastStepAt = millis();
  gameState = GameState::Playing;
  drawGame();
}

void endGame() {
  if (score > bestScore) bestScore = score;
  Serial.printf("Game over: score %u, best %u\n", score, bestScore);
  gameState = GameState::GameOver;
  stateChangedAt = millis();
  startTone(180, 400);
  drawGameOver();
}

void stepSnake() {
  if (turnCount > 0) {
    heading = (heading + turnQueue[0]) % 4;
    turnQueue[0] = turnQueue[1];
    --turnCount;
  }

  // The snake wraps around the screen edges.
  const uint16_t head = snake[(tailIndex + snakeLength - 1) % CELL_COUNT];
  const int16_t x = (head % GRID_W + DX[heading] + GRID_W) % GRID_W;
  const int16_t y = (head / GRID_W + DY[heading] + GRID_H) % GRID_H;
  const uint16_t next = y * GRID_W + x;
  const bool ate = next == food;

  // The tail moves away first, so following it into its old cell is legal.
  if (!ate) popTail();
  if (occupied[next]) {
    endGame();
    return;
  }
  pushHead(next);

  if (ate) {
    ++score;
    Serial.printf("Score: %u\n", score);
    if (snakeLength == CELL_COUNT) {
      endGame();
      return;
    }
    placeFood();
    startTone(1200, 60);
  }
  drawGame();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  initBuzzer();
  Wire.begin(PIN_SDA, PIN_SCL);
  randomSeed(esp_random());

  // display.begin() succeeds even with no display attached, so probe first.
  uint8_t oledAddress = 0;
  if (probeAddress(0x3C)) oledAddress = 0x3C;
  else if (probeAddress(0x3D)) oledAddress = 0x3D;

  if (oledAddress == 0 || !display.begin(SSD1306_SWITCHCAPVCC, oledAddress)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }
  display.setTextColor(SSD1306_WHITE);
  Serial.println("Snake ready: 1 click = left, 2 clicks = right");
  drawTitle();
}

void loop() {
  const uint32_t now = millis();
  const bool pressed = updateButton(now);
  updateTone(now);

  switch (gameState) {
    case GameState::Title:
      if (pressed) startGame();
      break;

    case GameState::GameOver:
      if (pressed && now - stateChangedAt >= RESTART_LOCKOUT_MS) startGame();
      break;

    case GameState::Playing:
      // A single click only counts once the double-click window has passed.
      if (pressed) {
        if (clickPending) {
          clickPending = false;
          queueTurn(TURN_RIGHT);
        } else {
          clickPending = true;
          clickAt = now;
        }
      } else if (clickPending && now - clickAt > DOUBLE_CLICK_MS) {
        clickPending = false;
        queueTurn(TURN_LEFT);
      }

      if (now - lastStepAt >= stepMs()) {
        lastStepAt = now;
        stepSnake();
      }
      break;
  }

  delay(1);
}
