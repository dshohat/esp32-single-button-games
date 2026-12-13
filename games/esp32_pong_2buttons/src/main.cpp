#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

static constexpr uint8_t PIN_BTN_UP = 4;
static constexpr uint8_t PIN_BTN_DOWN = 16;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

static constexpr int16_t PADDLE_X = 4;
static constexpr int16_t PADDLE_W = 3;
static constexpr int16_t PADDLE_H = 16;
static constexpr int16_t BALL_SIZE = 3;
static constexpr int16_t TOP = 10;  // play field starts below the score bar
static constexpr float PADDLE_SPEED = 90.0f;  // px/s
static constexpr float BALL_START_SPEED = 60.0f;
static constexpr float BALL_MAX_SPEED = 160.0f;
static constexpr float SPEEDUP = 1.06f;
static constexpr uint8_t START_LIVES = 3;
static constexpr uint32_t FRAME_MS = 20;
static constexpr uint32_t DEBOUNCE_MS = 25;
static constexpr uint32_t RESTART_LOCKOUT_MS = 700;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

enum class GameState { Title, Serve, Playing, GameOver };
GameState gameState = GameState::Title;

struct Button {
  uint8_t pin;
  bool stable;
  bool lastRead;
  uint32_t changedAt;
  bool pressedEvent;
};
Button btnUp{PIN_BTN_UP, HIGH, HIGH, 0, false};
Button btnDown{PIN_BTN_DOWN, HIGH, HIGH, 0, false};

float paddleY = (OLED_HEIGHT + TOP - PADDLE_H) / 2.0f;
float ballX, ballY, ballVX, ballVY, ballSpeed;
uint16_t score = 0;
uint16_t best = 0;
uint8_t lives = START_LIVES;
uint32_t stateAt = 0;
uint32_t lastFrame = 0;

bool toneOn = false;
uint32_t toneEndsAt = 0;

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

void playTone(uint16_t frequency, uint16_t durationMs) {
  writeTone(frequency);
  toneOn = true;
  toneEndsAt = millis() + durationMs;
}

void updateTone(uint32_t now) {
  if (toneOn && static_cast<int32_t>(now - toneEndsAt) >= 0) {
    writeTone(0);
    toneOn = false;
  }
}

void updateButton(Button &b, uint32_t now) {
  bool reading = digitalRead(b.pin);
  if (reading != b.lastRead) {
    b.lastRead = reading;
    b.changedAt = now;
  }
  if (now - b.changedAt >= DEBOUNCE_MS && reading != b.stable) {
    b.stable = reading;
    if (b.stable == LOW) b.pressedEvent = true;
  }
}

bool held(const Button &b) { return b.stable == LOW; }

bool takeAnyPress() {
  bool pressed = btnUp.pressedEvent || btnDown.pressedEvent;
  btnUp.pressedEvent = btnDown.pressedEvent = false;
  return pressed;
}

void serveBall() {
  ballSpeed = BALL_START_SPEED;
  ballX = OLED_WIDTH - 20;
  ballY = random(TOP + 4, OLED_HEIGHT - 4 - BALL_SIZE);
  float angle = radians(random(-40, 41));
  ballVX = -ballSpeed * cosf(angle);
  ballVY = ballSpeed * sinf(angle);
}

void startGame(uint32_t now) {
  score = 0;
  lives = START_LIVES;
  paddleY = (OLED_HEIGHT + TOP - PADDLE_H) / 2.0f;
  serveBall();
  gameState = GameState::Serve;
  stateAt = now;
}

void updatePlaying(float dt, uint32_t now) {
  if (held(btnUp)) paddleY -= PADDLE_SPEED * dt;
  if (held(btnDown)) paddleY += PADDLE_SPEED * dt;
  paddleY = constrain(paddleY, (float)TOP, (float)(OLED_HEIGHT - PADDLE_H));

  ballX += ballVX * dt;
  ballY += ballVY * dt;

  if (ballY <= TOP) {
    ballY = TOP;
    ballVY = fabsf(ballVY);
    playTone(440, 15);
  } else if (ballY >= OLED_HEIGHT - BALL_SIZE) {
    ballY = OLED_HEIGHT - BALL_SIZE;
    ballVY = -fabsf(ballVY);
    playTone(440, 15);
  }

  if (ballX >= OLED_WIDTH - BALL_SIZE - 1) {
    ballX = OLED_WIDTH - BALL_SIZE - 1;
    ballVX = -fabsf(ballVX);
    playTone(440, 15);
  }

  const float paddleFace = PADDLE_X + PADDLE_W;
  if (ballVX < 0 && ballX <= paddleFace && ballX >= PADDLE_X - BALL_SIZE &&
      ballY + BALL_SIZE >= paddleY && ballY <= paddleY + PADDLE_H) {
    // Hit position (-1..1) steers the return angle.
    float hit = ((ballY + BALL_SIZE / 2.0f) - (paddleY + PADDLE_H / 2.0f)) / (PADDLE_H / 2.0f);
    hit = constrain(hit, -1.0f, 1.0f);
    ballSpeed = min(ballSpeed * SPEEDUP, BALL_MAX_SPEED);
    float angle = hit * radians(55);
    ballVX = ballSpeed * cosf(angle);
    ballVY = ballSpeed * sinf(angle);
    ballX = paddleFace;
    score++;
    playTone(880, 25);
  }

  if (ballX < -BALL_SIZE) {
    if (lives > 0) lives--;
    if (lives == 0) {
      if (score > best) best = score;
      gameState = GameState::GameOver;
      playTone(150, 400);
    } else {
      serveBall();
      gameState = GameState::Serve;
      playTone(220, 200);
    }
    stateAt = now;
  }
}

void drawField() {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.printf("Score %u", score);
  for (uint8_t i = 0; i < lives; i++) display.fillRect(OLED_WIDTH - 6 - i * 6, 2, 4, 4, SSD1306_WHITE);
  display.drawFastHLine(0, TOP - 1, OLED_WIDTH, SSD1306_WHITE);
  display.drawFastVLine(OLED_WIDTH - 1, TOP, OLED_HEIGHT - TOP, SSD1306_WHITE);
  display.fillRect(PADDLE_X, (int16_t)paddleY, PADDLE_W, PADDLE_H, SSD1306_WHITE);
  display.fillRect((int16_t)ballX, (int16_t)ballY, BALL_SIZE, BALL_SIZE, SSD1306_WHITE);
}

void render() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  switch (gameState) {
    case GameState::Title:
      display.setTextSize(2);
      display.setCursor(40, 8);
      display.print("PONG");
      display.setTextSize(1);
      display.setCursor(10, 32);
      display.print("G4=Up   G16=Down");
      display.setCursor(16, 48);
      display.print("Press to start");
      break;
    case GameState::Serve:
    case GameState::Playing:
      drawField();
      break;
    case GameState::GameOver:
      display.setTextSize(2);
      display.setCursor(10, 4);
      display.print("GAME OVER");
      display.setTextSize(1);
      display.setCursor(30, 28);
      display.printf("Score: %u", score);
      display.setCursor(30, 38);
      display.printf("Best:  %u", best);
      display.setCursor(10, 54);
      display.print("Press to restart");
      break;
  }
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BTN_UP, INPUT_PULLUP);
  pinMode(PIN_BTN_DOWN, INPUT_PULLUP);
  initBuzzer();
  writeTone(0);
  Wire.begin(PIN_SDA, PIN_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("SSD1306 not found");
  }
  randomSeed(esp_random());
  lastFrame = millis();
  render();
}

void loop() {
  uint32_t now = millis();
  updateButton(btnUp, now);
  updateButton(btnDown, now);
  updateTone(now);

  if (now - lastFrame < FRAME_MS) return;
  float dt = (now - lastFrame) / 1000.0f;
  lastFrame = now;

  switch (gameState) {
    case GameState::Title:
      if (takeAnyPress()) startGame(now);
      break;
    case GameState::Serve:
      takeAnyPress();
      if (held(btnUp)) paddleY -= PADDLE_SPEED * dt;
      if (held(btnDown)) paddleY += PADDLE_SPEED * dt;
      paddleY = constrain(paddleY, (float)TOP, (float)(OLED_HEIGHT - PADDLE_H));
      if (now - stateAt >= 800) gameState = GameState::Playing;
      break;
    case GameState::Playing:
      takeAnyPress();
      updatePlaying(dt, now);
      break;
    case GameState::GameOver:
      if (now - stateAt < RESTART_LOCKOUT_MS) {
        takeAnyPress();
      } else if (takeAnyPress()) {
        startGame(now);
      }
      break;
  }
  render();
}
