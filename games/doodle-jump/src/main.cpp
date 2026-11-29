#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_LEFT = 4;
static constexpr uint8_t PIN_RIGHT = 16;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;
static constexpr uint8_t PLAYER_WIDTH = 8;
static constexpr uint8_t PLAYER_HEIGHT = 8;
static constexpr uint8_t PLATFORM_COUNT = 7;
static constexpr float GRAVITY = 420.0f;
static constexpr float JUMP_SPEED = -190.0f;
static constexpr float MOVE_SPEED = 92.0f;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

enum class GameState { Title, Playing, GameOver };

struct ButtonInput {
  uint8_t pin;
  bool rawState;
  bool stableState;
  bool pressed;
  uint32_t changedAt;
};

struct Platform {
  float x;
  float y;
  uint8_t width;
};

ButtonInput leftButton = {PIN_LEFT, HIGH, HIGH, false, 0};
ButtonInput rightButton = {PIN_RIGHT, HIGH, HIGH, false, 0};
Platform platforms[PLATFORM_COUNT];
GameState gameState = GameState::Title;
float playerX = 0;
float playerY = 0;
float playerVelocityY = 0;
float cameraY = 0;
float nextPlatformY = 0;
uint16_t heightScore = 0;
uint32_t lastUpdateAt = 0;
uint32_t lastFrameAt = 0;

void drawPlayer(int16_t x, int16_t y) {
  display.fillRoundRect(x, y, PLAYER_WIDTH, PLAYER_HEIGHT, 2, SSD1306_WHITE);
  display.drawPixel(x + 2, y + 2, SSD1306_BLACK);
  display.drawPixel(x + 5, y + 2, SSD1306_BLACK);
  display.drawFastHLine(x + 1, y + PLAYER_HEIGHT - 1, 2, SSD1306_WHITE);
  display.drawFastHLine(x + 5, y + PLAYER_HEIGHT - 1, 2, SSD1306_WHITE);
}

void drawTitle() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(28, 4);
  display.println("DOODLE JUMP");
  display.setCursor(14, 34);
  display.println("GPIO4: LEFT");
  display.setCursor(14, 44);
  display.println("GPIO16: RIGHT");
  display.setCursor(22, 56);
  display.println("Press to start");
  display.fillRoundRect(58, 26, 12, 4, 1, SSD1306_WHITE);
  drawPlayer(60, 16);
  display.display();
}

void drawGameOver() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(5, 6);
  display.println("GAME OVER");
  display.setTextSize(1);
  display.setCursor(24, 34);
  display.printf("HEIGHT: %u", heightScore);
  display.setCursor(5, 52);
  display.println("Press either to retry");
  display.display();
}

void drawGame() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  for (uint8_t index = 0; index < PLATFORM_COUNT; ++index) {
    const int16_t screenY = static_cast<int16_t>(platforms[index].y - cameraY);
    if (screenY >= -3 && screenY <= OLED_HEIGHT) {
      display.fillRoundRect(static_cast<int16_t>(platforms[index].x), screenY,
                            platforms[index].width, 3, 1, SSD1306_WHITE);
    }
  }

  drawPlayer(static_cast<int16_t>(playerX),
             static_cast<int16_t>(playerY - cameraY));
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.printf("HEIGHT %u", heightScore);
  display.display();
}

bool updateButton(ButtonInput &button, uint32_t now) {
  const bool reading = digitalRead(button.pin);
  button.pressed = false;

  if (reading != button.rawState) {
    button.rawState = reading;
    button.changedAt = now;
  }

  if (now - button.changedAt >= 30 &&
      button.stableState != button.rawState) {
    button.stableState = button.rawState;
    button.pressed = button.stableState == LOW;
  }

  return button.stableState == LOW;
}

Platform makePlatform(float y) {
  const uint8_t width = static_cast<uint8_t>(random(20, 35));
  const uint8_t x = static_cast<uint8_t>(
      random(0, static_cast<long>(OLED_WIDTH - width + 1)));
  return {static_cast<float>(x), y, width};
}

void resetPlatforms() {
  platforms[0] = {44.0f, 58.0f, 40};
  for (uint8_t index = 1; index < PLATFORM_COUNT; ++index) {
    platforms[index] = makePlatform(58.0f - index * 15.0f);
  }
  nextPlatformY = platforms[PLATFORM_COUNT - 1].y;
}

void startGame() {
  resetPlatforms();
  playerX = (OLED_WIDTH - PLAYER_WIDTH) / 2.0f;
  playerY = 48.0f;
  playerVelocityY = JUMP_SPEED;
  cameraY = 0;
  heightScore = 0;
  gameState = GameState::Playing;
  drawGame();
  lastFrameAt = millis();
}

void updateGame(float deltaSeconds, bool leftDown, bool rightDown) {
  float direction = 0;
  if (leftDown != rightDown) direction = leftDown ? -1.0f : 1.0f;
  playerX += direction * MOVE_SPEED * deltaSeconds;

  if (playerX + PLAYER_WIDTH < 0) playerX = OLED_WIDTH;
  if (playerX > OLED_WIDTH) playerX = -PLAYER_WIDTH;

  const float previousY = playerY;
  playerVelocityY += GRAVITY * deltaSeconds;
  playerY += playerVelocityY * deltaSeconds;

  if (playerVelocityY > 0) {
    for (uint8_t index = 0; index < PLATFORM_COUNT; ++index) {
      const Platform &platform = platforms[index];
      const bool crossedPlatform = previousY + PLAYER_HEIGHT <= platform.y &&
                                   playerY + PLAYER_HEIGHT >= platform.y;
      const bool overlapsPlatform = playerX + PLAYER_WIDTH > platform.x &&
                                    playerX < platform.x + platform.width;
      if (crossedPlatform && overlapsPlatform) {
        playerY = platform.y - PLAYER_HEIGHT;
        playerVelocityY = JUMP_SPEED;
        break;
      }
    }
  }

  const float screenY = playerY - cameraY;
  if (screenY < 22.0f) cameraY = playerY - 22.0f;

  if (playerY < 48.0f) {
    const uint16_t climbed = static_cast<uint16_t>(48.0f - playerY);
    if (climbed > heightScore) heightScore = climbed;
  }

  for (uint8_t index = 0; index < PLATFORM_COUNT; ++index) {
    if (platforms[index].y - cameraY > OLED_HEIGHT + 4) {
      nextPlatformY -= random(14, 23);
      platforms[index] = makePlatform(nextPlatformY);
    }
  }

  if (playerY - cameraY > OLED_HEIGHT) {
    gameState = GameState::GameOver;
    drawGameOver();
  }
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

  lastUpdateAt = millis();
  lastFrameAt = lastUpdateAt;
  Serial.println("Doodle Jump ready: GPIO4 left, GPIO16 right");
  drawTitle();
}

void loop() {
  const uint32_t now = millis();
  float deltaSeconds = (now - lastUpdateAt) / 1000.0f;
  lastUpdateAt = now;
  if (deltaSeconds > 0.10f) deltaSeconds = 0.10f;

  const bool leftDown = updateButton(leftButton, now);
  const bool rightDown = updateButton(rightButton, now);

  if (gameState == GameState::Title) {
    if (leftButton.pressed || rightButton.pressed) startGame();
  } else if (gameState == GameState::Playing) {
    updateGame(deltaSeconds, leftDown, rightDown);
    if (gameState == GameState::Playing && now - lastFrameAt >= 40) {
      drawGame();
      lastFrameAt = now;
    }
  } else if (leftButton.pressed || rightButton.pressed) {
    startGame();
  }

  delay(1);
}