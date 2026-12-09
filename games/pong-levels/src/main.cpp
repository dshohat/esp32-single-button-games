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

static constexpr int16_t PADDLE_W = 24;
static constexpr int16_t PADDLE_H = 2;
static constexpr int16_t CPU_Y = 1;
static constexpr int16_t PLAYER_Y = OLED_HEIGHT - 1 - PADDLE_H;
static constexpr int16_t BALL = 3;
static constexpr float PADDLE_MAX_X = OLED_WIDTH - PADDLE_W;
static constexpr float BALL_MAX_X = OLED_WIDTH - BALL;

// Speeds are in pixels per second.
static constexpr float PLAYER_SPEED = 95.0f;
static constexpr float MAX_BALL_VX = 75.0f;

static constexpr uint8_t LEVEL_COUNT = 10;
static constexpr uint8_t POINTS_PER_LEVEL = 3;
static constexpr uint32_t DEBOUNCE_MS = 20;
static constexpr uint32_t FRAME_MS = 33;
static constexpr uint32_t SERVE_DELAY_MS = 800;
static constexpr uint32_t RESTART_LOCKOUT_MS = 1000;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
enum class GameState { Title, Serve, Playing, LevelEnd };
GameState gameState = GameState::Title;
uint8_t level = 1;
bool levelWon = false;
uint32_t stateChangedAt = 0;
uint32_t lastFrameAt = 0;

bool buttonHeld = false;
uint32_t buttonChangedAt = 0;
bool toneActive = false;
uint32_t toneEndsAt = 0;

float playerX = 0;
float cpuX = 0;
float ballX = 0;
float ballY = 0;
float ballVx = 0;
float ballVy = 0;
uint8_t playerScore = 0;
uint8_t cpuScore = 0;

// Difficulty ramps linearly from level 1 to LEVEL_COUNT.
float cpuSpeed() { return 38.0f + 4.0f * (level - 1); }
float serveSpeed() { return 40.0f + 3.0f * (level - 1); }
float maxBallSpeed() { return 90.0f + 5.0f * (level - 1); }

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

// Returns true on a new press; buttonHeld tracks the debounced level.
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
  display.setCursor(40, 0);
  display.print("PONG");
  display.setTextSize(1);
  display.setCursor(0, 20);
  display.print("Hold button = right");
  display.setCursor(0, 30);
  display.print("Release     = left");
  display.setCursor(0, 40);
  display.print("10 levels, 3 pts each");
  display.setCursor(0, 54);
  display.print("Press to start");
  display.display();
}

void drawLevelEnd() {
  const bool finished = levelWon && level == LEVEL_COUNT;
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(16, 4);
  if (finished) display.print("YOU WIN!");
  else display.printf("LEVEL %u", level);
  display.setTextSize(1);
  display.setCursor(0, 30);
  if (finished) {
    display.print("All 10 levels beaten");
  } else {
    display.printf("%s  You %u  CPU %u", levelWon ? "Clear!" : "Lost.", playerScore, cpuScore);
  }
  display.setCursor(0, 50);
  if (finished) display.print("Press to play again");
  else if (levelWon) display.printf("Press for level %u", level + 1);
  else display.print("Press to retry");
  display.display();
}

void drawGame() {
  display.clearDisplay();
  for (int16_t x = 0; x < OLED_WIDTH; x += 8) {
    display.drawFastHLine(x, OLED_HEIGHT / 2, 4, SSD1306_WHITE);
  }
  display.setTextSize(1);
  display.setCursor(0, OLED_HEIGHT / 2 - 10);
  display.printf("L%u", level);
  display.setCursor(OLED_WIDTH - 6, OLED_HEIGHT / 2 - 10);
  display.print(cpuScore);
  display.setCursor(OLED_WIDTH - 6, OLED_HEIGHT / 2 + 4);
  display.print(playerScore);
  display.fillRect(lroundf(cpuX), CPU_Y, PADDLE_W, PADDLE_H, SSD1306_WHITE);
  display.fillRect(lroundf(playerX), PLAYER_Y, PADDLE_W, PADDLE_H, SSD1306_WHITE);
  display.fillRect(lroundf(ballX), lroundf(ballY), BALL, BALL, SSD1306_WHITE);
  display.display();
}

void serve(bool towardPlayer) {
  ballX = BALL_MAX_X / 2.0f;
  ballY = (OLED_HEIGHT - BALL) / 2.0f;
  ballVx = random(15, 36) * (random(2) ? 1.0f : -1.0f);
  ballVy = towardPlayer ? serveSpeed() : -serveSpeed();
  stateChangedAt = millis();
  gameState = GameState::Serve;
}

void startLevel() {
  playerScore = 0;
  cpuScore = 0;
  playerX = PADDLE_MAX_X / 2.0f;
  cpuX = PADDLE_MAX_X / 2.0f;
  lastFrameAt = millis();
  serve(true);
}

// A lost level is retried; beating the last level restarts from level 1.
void advanceLevel() {
  if (levelWon) level = level < LEVEL_COUNT ? level + 1 : 1;
  startLevel();
}

void scorePoint(bool playerScored) {
  uint8_t& score = playerScored ? playerScore : cpuScore;
  ++score;
  Serial.printf("Level %u: you %u, CPU %u\n", level, playerScore, cpuScore);

  if (score >= POINTS_PER_LEVEL) {
    gameState = GameState::LevelEnd;
    levelWon = playerScored;
    stateChangedAt = millis();
    startTone(playerScored ? 1568 : 196, 400);
    drawLevelEnd();
  } else {
    startTone(playerScored ? 1047 : 262, 180);
    serve(!playerScored);
  }
}

void movePaddles(float dt) {
  playerX += (buttonHeld ? PLAYER_SPEED : -PLAYER_SPEED) * dt;
  playerX = constrain(playerX, 0.0f, PADDLE_MAX_X);

  const float cpuTarget =
      ballVy < 0 ? ballX + BALL / 2.0f - PADDLE_W / 2.0f : PADDLE_MAX_X / 2.0f;
  const float cpuStep = cpuSpeed() * dt;
  cpuX += constrain(cpuTarget - cpuX, -cpuStep, cpuStep);
  cpuX = constrain(cpuX, 0.0f, PADDLE_MAX_X);
}

void bounceOffPaddle(float paddleX, float direction) {
  const float offset =
      (ballX + BALL / 2.0f - (paddleX + PADDLE_W / 2.0f)) / (PADDLE_W / 2.0f);
  ballVx = constrain(offset, -1.0f, 1.0f) * MAX_BALL_VX;
  ballVy = direction * min(fabsf(ballVy) * 1.07f, maxBallSpeed());
  startTone(direction < 0 ? 880 : 660, 25);
}

void moveBall(float dt) {
  const float prevY = ballY;
  ballX += ballVx * dt;
  ballY += ballVy * dt;

  if (ballX < 0) {
    ballX = 0;
    ballVx = -ballVx;
    startTone(440, 15);
  } else if (ballX > BALL_MAX_X) {
    ballX = BALL_MAX_X;
    ballVx = -ballVx;
    startTone(440, 15);
  }

  const bool overPlayer = ballX + BALL > playerX && ballX < playerX + PADDLE_W;
  const bool overCpu = ballX + BALL > cpuX && ballX < cpuX + PADDLE_W;
  const float cpuEdge = CPU_Y + PADDLE_H;

  if (ballVy > 0 && overPlayer && prevY + BALL <= PLAYER_Y && ballY + BALL >= PLAYER_Y) {
    ballY = PLAYER_Y - BALL;
    bounceOffPaddle(playerX, -1.0f);
  } else if (ballVy < 0 && overCpu && prevY >= cpuEdge && ballY <= cpuEdge) {
    ballY = cpuEdge;
    bounceOffPaddle(cpuX, 1.0f);
  } else if (ballY >= OLED_HEIGHT) {
    scorePoint(false);
  } else if (ballY + BALL <= 0) {
    scorePoint(true);
  }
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
  Serial.println("Pong ready: hold = right, release = left");
  drawTitle();
}

void loop() {
  const uint32_t now = millis();
  const bool pressed = updateButton(now);
  updateTone(now);

  switch (gameState) {
    case GameState::Title:
      if (pressed) startLevel();
      break;

    case GameState::LevelEnd:
      if (pressed && now - stateChangedAt >= RESTART_LOCKOUT_MS) advanceLevel();
      break;

    case GameState::Serve:
    case GameState::Playing:
      if (now - lastFrameAt >= FRAME_MS) {
        const float dt = min((now - lastFrameAt) / 1000.0f, 0.05f);
        lastFrameAt = now;
        movePaddles(dt);
        if (gameState == GameState::Playing) {
          moveBall(dt);
        } else if (now - stateChangedAt >= SERVE_DELAY_MS) {
          gameState = GameState::Playing;
        }
        if (gameState != GameState::LevelEnd) drawGame();
      }
      break;
  }

  delay(1);
}
