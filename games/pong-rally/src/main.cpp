#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr int16_t SCREEN_WIDTH = 128;
static constexpr int16_t SCREEN_HEIGHT = 64;
static constexpr int16_t PLAY_TOP = 12;
static constexpr int16_t PADDLE_WIDTH = 26;
static constexpr int16_t PADDLE_HEIGHT = 4;
static constexpr int16_t PADDLE_Y = 56;
static constexpr int16_t BALL_RADIUS = 2;
static constexpr uint32_t FRAME_MS = 20;
static constexpr uint32_t DEBOUNCE_MS = 25;
static constexpr uint32_t LONG_PRESS_MS = 400;
static constexpr uint32_t HOLD_REPEAT_MS = 90;

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

enum class GameState { Ready, Playing, GameOver };

struct ButtonEvents {
  bool tap = false;
  bool moveRight = false;
};

GameState gameState = GameState::Ready;
float paddleX = (SCREEN_WIDTH - PADDLE_WIDTH) / 2.0f;
float ballX = SCREEN_WIDTH / 2.0f;
float ballY = 32.0f;
float ballVelocityX = 34.0f;
float ballVelocityY = 46.0f;
uint32_t score = 0;
uint32_t lastFrameAt = 0;
uint32_t rawButtonChangedAt = 0;
uint32_t pressStartedAt = 0;
uint32_t nextHoldMoveAt = 0;
uint32_t toneEndsAt = 0;
bool rawButtonState = HIGH;
bool stableButtonState = HIGH;
bool longPressActive = false;
bool tonePlaying = false;

void setTone(uint16_t frequency) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, frequency);
#else
  ledcWriteTone(0, frequency);
#endif
}

void playTone(uint16_t frequency, uint16_t durationMs, uint32_t now) {
  tonePlaying = true;
  toneEndsAt = now + durationMs;
  setTone(frequency);
}

void updateTone(uint32_t now) {
  if (tonePlaying && static_cast<int32_t>(now - toneEndsAt) >= 0) {
    tonePlaying = false;
    setTone(0);
  }
}

void initBuzzer() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 8);
#else
  ledcSetup(0, 2000, 8);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
}

ButtonEvents updateButton(uint32_t now) {
  ButtonEvents events;
  const bool reading = digitalRead(PIN_BUTTON);
  if (reading != rawButtonState) {
    rawButtonState = reading;
    rawButtonChangedAt = now;
  }

  if (now - rawButtonChangedAt >= DEBOUNCE_MS &&
      stableButtonState != rawButtonState) {
    stableButtonState = rawButtonState;
    if (stableButtonState == LOW) {
      pressStartedAt = now;
      nextHoldMoveAt = now + LONG_PRESS_MS;
      longPressActive = false;
    } else if (!longPressActive) {
      events.tap = true;
    }
  }

  if (stableButtonState == LOW) {
    if (!longPressActive && now - pressStartedAt >= LONG_PRESS_MS) {
      longPressActive = true;
      events.moveRight = true;
      nextHoldMoveAt = now + HOLD_REPEAT_MS;
    } else if (longPressActive &&
               static_cast<int32_t>(now - nextHoldMoveAt) >= 0) {
      events.moveRight = true;
      nextHoldMoveAt = now + HOLD_REPEAT_MS;
    }
  }
  return events;
}

void drawScene() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(2, 1);
  display.print("PONG");
  display.setCursor(94, 1);
  display.printf("%lu", static_cast<unsigned long>(score));
  display.drawFastHLine(0, PLAY_TOP - 1, SCREEN_WIDTH, SSD1306_WHITE);

  if (gameState == GameState::Ready) {
    display.setTextSize(2);
    display.setCursor(35, 20);
    display.print("PONG");
    display.setTextSize(1);
    display.setCursor(22, 43);
    display.print("TAP: LEFT");
    display.setCursor(16, 54);
    display.print("HOLD: RIGHT");
  } else {
    display.fillRoundRect(static_cast<int16_t>(paddleX), PADDLE_Y,
                          PADDLE_WIDTH, PADDLE_HEIGHT, 2, SSD1306_WHITE);
    display.fillCircle(static_cast<int16_t>(ballX), static_cast<int16_t>(ballY),
                       BALL_RADIUS, SSD1306_WHITE);
    if (gameState == GameState::GameOver) {
      display.fillRect(18, 20, 92, 28, SSD1306_BLACK);
      display.drawRect(18, 20, 92, 28, SSD1306_WHITE);
      display.setCursor(43, 26);
      display.print("MISSED!");
      display.setCursor(29, 38);
      display.print("TAP TO RETRY");
    }
  }
  display.display();
}

void resetGame(uint32_t now) {
  gameState = GameState::Playing;
  paddleX = (SCREEN_WIDTH - PADDLE_WIDTH) / 2.0f;
  ballX = SCREEN_WIDTH / 2.0f;
  ballY = 31.0f;
  ballVelocityX = 34.0f;
  ballVelocityY = 46.0f;
  score = 0;
  lastFrameAt = now;
  drawScene();
  playTone(1050, 55, now);
}

void movePaddleLeft() {
  paddleX -= 10.0f;
  if (paddleX < 2.0f) paddleX = 2.0f;
}

void movePaddleRight() {
  paddleX += 4.0f;
  const float rightLimit = SCREEN_WIDTH - PADDLE_WIDTH - 2.0f;
  if (paddleX > rightLimit) paddleX = rightLimit;
}

void updateGame(float deltaSeconds, uint32_t now) {
  ballX += ballVelocityX * deltaSeconds;
  ballY += ballVelocityY * deltaSeconds;

  if (ballX - BALL_RADIUS <= 0) {
    ballX = BALL_RADIUS;
    ballVelocityX = fabsf(ballVelocityX);
  } else if (ballX + BALL_RADIUS >= SCREEN_WIDTH) {
    ballX = SCREEN_WIDTH - BALL_RADIUS - 1;
    ballVelocityX = -fabsf(ballVelocityX);
  }

  if (ballY - BALL_RADIUS <= PLAY_TOP) {
    ballY = PLAY_TOP + BALL_RADIUS;
    ballVelocityY = fabsf(ballVelocityY);
  }

  const float paddleRight = paddleX + PADDLE_WIDTH;
  if (ballVelocityY > 0 && ballY + BALL_RADIUS >= PADDLE_Y &&
      ballY - BALL_RADIUS <= PADDLE_Y + PADDLE_HEIGHT &&
      ballX + BALL_RADIUS >= paddleX && ballX - BALL_RADIUS <= paddleRight) {
    ballY = PADDLE_Y - BALL_RADIUS;
    const float hitOffset =
        (ballX - (paddleX + PADDLE_WIDTH / 2.0f)) / (PADDLE_WIDTH / 2.0f);
    float speed = sqrtf(ballVelocityX * ballVelocityX +
                        ballVelocityY * ballVelocityY);
    if (speed < 115.0f) speed += 2.0f;
    ballVelocityX = hitOffset * speed * 0.78f;
    if (fabsf(ballVelocityX) < 15.0f) {
      ballVelocityX = ballVelocityX < 0 ? -15.0f : 15.0f;
    }
    ballVelocityY = -sqrtf(speed * speed - ballVelocityX * ballVelocityX);
    ++score;
    playTone(1250, 35, now);
    Serial.printf("Pong return, score: %lu\n", static_cast<unsigned long>(score));
  } else if (ballY - BALL_RADIUS > PADDLE_Y + PADDLE_HEIGHT) {
    gameState = GameState::GameOver;
    playTone(190, 220, now);
    Serial.printf("Pong game over, score: %lu\n", static_cast<unsigned long>(score));
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  initBuzzer();
  Wire.begin(PIN_SDA, PIN_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }

  rawButtonState = digitalRead(PIN_BUTTON);
  stableButtonState = rawButtonState;
  rawButtonChangedAt = millis();
  Serial.println("Pong ready");
  drawScene();
}

void loop() {
  const uint32_t now = millis();
  const ButtonEvents button = updateButton(now);
  updateTone(now);

  if (gameState == GameState::Ready || gameState == GameState::GameOver) {
    if (button.tap || button.moveRight) resetGame(now);
  } else {
    if (button.tap) movePaddleLeft();
    if (button.moveRight) movePaddleRight();
  }

  if (gameState == GameState::Playing && now - lastFrameAt >= FRAME_MS) {
    float deltaSeconds = (now - lastFrameAt) / 1000.0f;
    if (deltaSeconds > 0.05f) deltaSeconds = 0.05f;
    lastFrameAt = now;
    updateGame(deltaSeconds, now);
    drawScene();
  }
  delay(2);
}