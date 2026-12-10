#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

#include "world.h"  // level and physics, copied unchanged from games/mario-run

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

static constexpr uint16_t LONG_PRESS_MS = 600;
static constexpr uint16_t CRASH_MS = 900;

enum Game : uint8_t { GAME_FLAPPY_ORIGINAL, GAME_CAR, GAME_JUMP, GAME_RUN, GAME_COUNT };
static const char* const GAME_NAMES[GAME_COUNT] = {"Flappy Original", "Car", "Ball Jump",
                                                   "Robo Run"};
enum class Stage : uint8_t { Ready, Play, Crashed };

static constexpr int16_t LANE_X[2] = {54, 74};
static constexpr int16_t ROAD_LEFT = 43;
static constexpr int16_t ROAD_RIGHT = 85;
static constexpr int16_t PLAYER_Y = 48;
static constexpr int16_t PLAYER_H = 14;
static constexpr int16_t PLAYER_HALF_W = 5;
static constexpr float LANE_SLIDE_SPEED = 200.0f;
static constexpr float TRAFFIC_START_SPEED = 35.0f;
static constexpr float TRAFFIC_MAX_SPEED = 70.0f;
static constexpr uint8_t MAX_TRAFFIC = 4;
enum class Vehicle : uint8_t { Car, Truck, Motorcycle };
static constexpr uint8_t VEHICLE_H[] = {14, 24, 10};
static constexpr uint8_t VEHICLE_HALF_W[] = {5, 6, 2};
struct Traffic {
  bool active;
  Vehicle kind;
  uint8_t lane;
  float y;  // top edge
};

// Flappy Original follows the kit's first game: no gravity, the bird rises at a steady
// speed for a moment after each press and otherwise sinks at a steady speed.
static constexpr int16_t ORIG_BIRD_X = 30;
static constexpr int16_t ORIG_BIRD_H = 9;
static constexpr float ORIG_SPEED = 30.0f;  // walls and the sinking bird; estimated
static constexpr float ORIG_RISE_SPEED = 3.0f * ORIG_SPEED;
static constexpr uint16_t ORIG_FLAP_MS = 185;
static constexpr int16_t WALL_W = 6;
static constexpr int16_t WALL_GAP = 30;
static constexpr int16_t WALL_SPACING = 32;
static constexpr uint8_t WALL_COUNT = 4;
static const char* const ORIG_BIRD[ORIG_BIRD_H] = {
    "....#####.....", "...#######....", "..######.###..", "#.###########.", "#############.",
    "####...#####..", "#.#########...", "...#######....", "....#####.....",
};

static constexpr int16_t JUMP_GROUND_Y = 56;
static constexpr int16_t KID_X = 20;
static constexpr float KID_GRAVITY = 480.0f;
static constexpr float KID_JUMP_VELOCITY = 170.0f;
static constexpr uint16_t JUMP_BUFFER_MS = 100;
static constexpr int16_t BALL_R = 3;
static constexpr float BALL_START_SPEED = 50.0f;
static constexpr float BALL_SPEED_GAIN = 3.0f;
static constexpr float BALL_MAX_SPEED = 110.0f;
static constexpr uint8_t MAX_BALLS = 6;
struct Ball {
  bool active;
  bool fast;
  bool counted;
  float x;
  float speed;
};

static constexpr float RUN_STEP_S = 0.03f;  // world.h advances one step per 30 ms
static constexpr uint8_t RUN_FINISH_BONUS = 5;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

bool buttonDown = false;
bool pressedEdge = false;
bool clickEvent = false;
bool holdEvent = false;
bool holdHandled = false;
uint32_t buttonChangedAt = 0;
uint32_t pressStartedAt = 0;

bool toneTimed = false;
uint32_t toneOffAt = 0;
uint16_t queuedHz = 0;
uint16_t queuedMs = 0;

bool inMenu = true;
uint8_t game = GAME_FLAPPY_ORIGINAL;  // menu cursor, then the game being played
Stage stage = Stage::Ready;
uint32_t score = 0;
uint32_t lastScore[GAME_COUNT] = {};
uint32_t bestScore[GAME_COUNT] = {};
bool played[GAME_COUNT] = {};
uint32_t deadline = 0;
uint32_t lastFrameAt = 0;

uint8_t carLane = 0;
float carX = 0.0f;
float roadOffset = 0.0f;
float spawnGap = 0.0f;
Traffic traffic[MAX_TRAFFIC];

float wallX[WALL_COUNT];
uint8_t wallGapTop[WALL_COUNT];
float origBirdY = 0.0f;
bool origRising = false;
uint32_t origFlapAt = 0;

float kidLift = 0.0f;  // height above the ground
float kidVy = 0.0f;
bool kidGrounded = true;
uint32_t jumpPressedAt = 0;
Ball balls[MAX_BALLS];
float ballBaseSpeed = BALL_START_SPEED;
// The next ball is planned by the moment it reaches the child, not by when it appears.
uint32_t nextArrivalAt = 0;
float nextBallSpeed = 0.0f;
bool nextBallFast = false;

MarioRun::World runWorld;
bool runJumpPending = false;
float runStepDebt = 0.0f;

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
  queuedHz = nextHz;
  queuedMs = nextMs;
}

void updateTone(uint32_t now) {
  if (!toneTimed || static_cast<int32_t>(now - toneOffAt) < 0) return;
  if (queuedMs > 0) {
    playTone(queuedHz, queuedMs);
  } else {
    setTone(0);
    toneTimed = false;
  }
}

// A click is a press released before LONG_PRESS_MS; a hold fires once while still pressed.
void updateButton(uint32_t now) {
  pressedEdge = false;
  clickEvent = false;
  holdEvent = false;
  const bool down = digitalRead(PIN_BUTTON) == LOW;
  // React on the first edge, then ignore bounce for 30 ms.
  if (down != buttonDown && now - buttonChangedAt >= 30) {
    buttonDown = down;
    buttonChangedAt = now;
    if (down) {
      pressedEdge = true;
      pressStartedAt = now;
      holdHandled = false;
    } else if (!holdHandled) {
      clickEvent = true;
    }
  }
  if (buttonDown && !holdHandled && now - pressStartedAt >= LONG_PRESS_MS) {
    holdHandled = true;
    holdEvent = true;
  }
}

void endRun(uint32_t now, bool won) {
  lastScore[game] = score;
  if (score > bestScore[game]) bestScore[game] = score;
  played[game] = true;
  stage = Stage::Crashed;
  deadline = now + CRASH_MS;
  if (won) {
    playTone(1200, 150, 1800, 300);
  } else {
    display.invertDisplay(true);
    playTone(200, 150, 110, 400);
  }
  Serial.printf("%s %s, score %lu\n", GAME_NAMES[game], won ? "won" : "crash",
                static_cast<unsigned long>(score));
}

void crash(uint32_t now) { endRun(now, false); }

void startCar() {
  memset(traffic, 0, sizeof(traffic));
  carLane = 0;
  carX = LANE_X[0];
  roadOffset = 0.0f;
  spawnGap = 30.0f;
}

void spawnTraffic(float speed) {
  for (Traffic& t : traffic) {
    if (t.active) continue;
    const uint8_t roll = random(100);
    t.active = true;
    t.kind = roll < 50 ? Vehicle::Car : roll < 75 ? Vehicle::Truck : Vehicle::Motorcycle;
    t.lane = random(2);
    const uint8_t height = VEHICLE_H[static_cast<uint8_t>(t.kind)];
    t.y = -static_cast<float>(height);
    // Leaves room behind this vehicle for the car to change lanes before the next one.
    spawnGap = height + PLAYER_H + 14.0f + speed * 0.3f + random(0, 20);
    return;
  }
}

void updateCar(uint32_t now, float dt) {
  if (pressedEdge) {
    carLane ^= 1;
    playTone(600, 15);
  }
  const float step = LANE_SLIDE_SPEED * dt;
  carX += constrain(LANE_X[carLane] - carX, -step, step);

  const float speed = fminf(TRAFFIC_MAX_SPEED, TRAFFIC_START_SPEED + score * 1.5f);
  // The road markings pass faster than the traffic, so the traffic looks like it is driving.
  roadOffset += speed * 1.5f * dt;
  spawnGap -= speed * dt;
  if (spawnGap <= 0.0f) spawnTraffic(speed);

  for (Traffic& t : traffic) {
    if (!t.active) continue;
    t.y += speed * dt;
    if (t.y >= OLED_HEIGHT) {
      t.active = false;
      score++;
      continue;
    }
    const uint8_t kind = static_cast<uint8_t>(t.kind);
    const float reach = PLAYER_HALF_W + VEHICLE_HALF_W[kind] - 1.0f;
    if (fabsf(carX - LANE_X[t.lane]) < reach && t.y + VEHICLE_H[kind] - 1.0f > PLAYER_Y + 1 &&
        t.y + 1.0f < PLAYER_Y + PLAYER_H - 1) {
      crash(now);
      return;
    }
  }
}

void startOriginal() {
  origBirdY = 22.0f;
  origRising = false;
  for (uint8_t i = 0; i < WALL_COUNT; i++) {
    wallX[i] = OLED_WIDTH + (i + 1) * WALL_SPACING;
    wallGapTop[i] = random(8, 32);
  }
}

void updateOriginal(uint32_t now, float dt) {
  if (pressedEdge) {
    origRising = true;
    origFlapAt = now;
    playTone(1000, 40);
  }
  if (origRising && now - origFlapAt > ORIG_FLAP_MS) origRising = false;
  origBirdY += (origRising ? -ORIG_RISE_SPEED : ORIG_SPEED) * dt;

  for (uint8_t i = 0; i < WALL_COUNT; i++) {
    wallX[i] -= ORIG_SPEED * dt;
    // A point is scored when a wall leaves the screen, and the wall comes back on the right.
    if (wallX[i] < -7.0f) {
      score++;
      wallGapTop[i] = random(8, 32);
      wallX[i] = OLED_WIDTH;
    }
  }

  if (origBirdY > 63.0f || origBirdY < 0.0f) {
    crash(now);
    return;
  }
  // Only the bird's middle column is tested against a wall.
  const float middle = ORIG_BIRD_X + 7;
  for (uint8_t i = 0; i < WALL_COUNT; i++) {
    if (wallX[i] <= middle && middle <= wallX[i] + WALL_W &&
        (origBirdY < wallGapTop[i] || origBirdY + 8.0f > wallGapTop[i] + WALL_GAP)) {
      crash(now);
      return;
    }
  }
}

uint32_t ballTravelMs(float speed) {
  return static_cast<uint32_t>((OLED_WIDTH + BALL_R - KID_X) / speed * 1000.0f);
}

void planBall(uint32_t now, uint32_t earliestArrival) {
  nextBallFast = random(2) == 0;
  nextBallSpeed = ballBaseSpeed * (nextBallFast ? random(130, 161) : random(70, 91)) / 100.0f;
  nextArrivalAt = earliestArrival;
  // A slow ball that cannot get there in time simply arrives later.
  const uint32_t soonest = now + ballTravelMs(nextBallSpeed);
  if (static_cast<int32_t>(nextArrivalAt - soonest) < 0) nextArrivalAt = soonest;
}

void startJump(uint32_t now) {
  memset(balls, 0, sizeof(balls));
  kidLift = 0.0f;
  kidVy = 0.0f;
  kidGrounded = true;
  jumpPressedAt = now - 1000;
  ballBaseSpeed = BALL_START_SPEED;
  planBall(now, now + 1500);
}

void updateJump(uint32_t now, float dt) {
  // A press just before landing still counts.
  if (pressedEdge) jumpPressedAt = now;
  if (kidGrounded && now - jumpPressedAt < JUMP_BUFFER_MS) {
    kidGrounded = false;
    kidVy = KID_JUMP_VELOCITY;
    jumpPressedAt = now - 1000;
    playTone(880, 30);
  }
  if (!kidGrounded) {
    kidVy -= KID_GRAVITY * dt;
    kidLift += kidVy * dt;
    if (kidLift <= 0.0f) {
      kidLift = 0.0f;
      kidVy = 0.0f;
      kidGrounded = true;
    }
  }

  if (static_cast<int32_t>(now + ballTravelMs(nextBallSpeed) - nextArrivalAt) >= 0) {
    for (Ball& ball : balls) {
      if (ball.active) continue;
      ball = {true, nextBallFast, false, static_cast<float>(OLED_WIDTH + BALL_R), nextBallSpeed};
      break;
    }
    // Balls reach the child at least a second apart, so there is always time to land.
    const uint32_t cleared = score > 20 ? 20 : score;
    planBall(now, nextArrivalAt + random(1000, 1701 - 20 * cleared));
  }

  for (Ball& ball : balls) {
    if (!ball.active) continue;
    ball.x -= ball.speed * dt;
    if (ball.x < -BALL_R) {
      ball.active = false;
    } else if (!ball.counted && ball.x + BALL_R < KID_X - 2) {
      ball.counted = true;
      score++;
      ballBaseSpeed = fminf(BALL_MAX_SPEED, ballBaseSpeed + BALL_SPEED_GAIN);
      playTone(1400, 40);
    } else if (!ball.counted && fabsf(ball.x - KID_X) < BALL_R + 1.5f &&
               kidLift < 2 * BALL_R - 1) {
      crash(now);
      return;
    }
  }
}

void startRun() {
  runWorld = MarioRun::World();
  runJumpPending = false;
  runStepDebt = 0.0f;
}

void updateRun(uint32_t now, float dt) {
  if (pressedEdge) runJumpPending = true;
  runStepDebt += dt;
  while (runStepDebt >= RUN_STEP_S) {
    runStepDebt -= RUN_STEP_S;
    const bool jumped = runJumpPending && runWorld.grounded;
    const uint16_t coins = runWorld.coins;
    const uint16_t stomps = runWorld.stomps;
    runWorld.step(runJumpPending, buttonDown);
    runJumpPending = false;

    if (runWorld.coins != coins) {
      playTone(1800, 100);
    } else if (runWorld.stomps != stomps) {
      playTone(650, 90);
    } else if (jumped) {
      playTone(950, 80);
    }
    score = runWorld.coins + runWorld.stomps;
    if (runWorld.status == MarioRun::Status::Lost) {
      crash(now);
      return;
    }
    if (runWorld.status == MarioRun::Status::Won) {
      score += RUN_FINISH_BONUS;
      endRun(now, true);
      return;
    }
  }
}

void startGame(uint32_t now) {
  score = 0;
  if (game == GAME_CAR) {
    startCar();
  } else if (game == GAME_JUMP) {
    startJump(now);
  } else if (game == GAME_RUN) {
    startRun();
  } else {
    startOriginal();
  }
  stage = Stage::Play;
}

void drawCentered(const char* text, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int16_t>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
}

void drawMenu() {
  drawCentered("CHOOSE A GAME", 0, 1);
  // Four rows are all that fit between the title and the hint.
  for (uint8_t i = 0; i < GAME_COUNT; i++) {
    const int16_t y = 10 + i * 11;
    if (i == game) {
      display.fillRect(0, y, OLED_WIDTH, 11, SSD1306_WHITE);
      display.setTextColor(SSD1306_BLACK);
    }
    display.setCursor(6, y + 2);
    display.print(GAME_NAMES[i]);
    display.setTextColor(SSD1306_WHITE);
  }
  drawCentered("Click=next Hold=play", 56, 1);
}

void drawReady() {
  char text[24];
  // Long names do not fit across the screen in large text.
  const bool longName = strlen(GAME_NAMES[game]) > 10;
  drawCentered(GAME_NAMES[game], longName ? 6 : 2, longName ? 1 : 2);
  if (played[game]) {
    snprintf(text, sizeof(text), "Score %lu  Best %lu", static_cast<unsigned long>(lastScore[game]),
             static_cast<unsigned long>(bestScore[game]));
    drawCentered(text, 24, 1);
  }
  drawCentered("Click = play", 40, 1);
  drawCentered("Hold = menu", 52, 1);
}

void drawVehicle(Vehicle kind, int16_t x, int16_t y, bool player) {
  switch (kind) {
    case Vehicle::Car:
      if (player) {
        display.fillRoundRect(x - 5, y, 11, 14, 2, SSD1306_WHITE);
      } else {
        display.drawRoundRect(x - 5, y, 11, 14, 2, SSD1306_WHITE);
      }
      display.fillRect(x - 3, y + 3, 7, 2, player ? SSD1306_BLACK : SSD1306_WHITE);
      display.drawFastHLine(x - 3, y + 10, 7, player ? SSD1306_BLACK : SSD1306_WHITE);
      break;

    case Vehicle::Truck:
      display.drawRect(x - 5, y, 11, 6, SSD1306_WHITE);
      display.drawFastHLine(x - 3, y + 2, 7, SSD1306_WHITE);
      display.drawRect(x - 6, y + 7, 13, 17, SSD1306_WHITE);
      display.drawFastVLine(x, y + 9, 13, SSD1306_WHITE);
      break;

    case Vehicle::Motorcycle:
      display.drawFastVLine(x, y, 10, SSD1306_WHITE);
      display.drawFastHLine(x - 2, y + 2, 5, SSD1306_WHITE);
      display.fillCircle(x, y + 5, 1, SSD1306_WHITE);
      break;
  }
}

void drawCar() {
  display.drawFastVLine(ROAD_LEFT, 0, OLED_HEIGHT, SSD1306_WHITE);
  display.drawFastVLine(ROAD_RIGHT, 0, OLED_HEIGHT, SSD1306_WHITE);
  const int16_t shift = static_cast<int32_t>(roadOffset) % 16;
  for (int16_t y = shift - 16; y < OLED_HEIGHT; y += 16) {
    display.drawFastVLine(OLED_WIDTH / 2, y, 6, SSD1306_WHITE);
  }

  for (const Traffic& t : traffic) {
    if (t.active) drawVehicle(t.kind, LANE_X[t.lane], lroundf(t.y), false);
  }
  drawVehicle(Vehicle::Car, lroundf(carX), PLAYER_Y, true);

  char text[12];
  display.setTextSize(1);
  display.setCursor(0, 2);
  display.print("SCORE");
  display.setCursor(OLED_WIDTH - 24, 2);
  display.print("BEST");
  display.setTextSize(2);
  display.setCursor(0, 14);
  display.print(static_cast<unsigned long>(score));
  snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(bestScore[game]));
  display.setCursor(OLED_WIDTH - strlen(text) * 12, 14);
  display.print(text);
}

void drawOriginal() {
  // The score is drawn first, so walls pass in front of it.
  display.setTextSize(1);
  display.setCursor(3, 2);
  display.print(static_cast<unsigned long>(score));
  for (uint8_t i = 0; i < WALL_COUNT; i++) {
    const int16_t x = lroundf(wallX[i]);
    display.fillRect(x, 0, WALL_W, OLED_HEIGHT, SSD1306_WHITE);
    display.fillRect(x, wallGapTop[i], WALL_W, WALL_GAP, SSD1306_BLACK);
  }

  const int16_t birdTop = lroundf(origBirdY);
  for (uint8_t r = 0; r < ORIG_BIRD_H; r++) {
    for (uint8_t c = 0; ORIG_BIRD[r][c] != '\0'; c++) {
      if (ORIG_BIRD[r][c] == '#') {
        display.drawPixel(ORIG_BIRD_X + c, birdTop + r, SSD1306_WHITE);
      }
    }
  }
  display.drawRect(0, 0, OLED_WIDTH, OLED_HEIGHT, SSD1306_WHITE);
}

void drawJump() {
  char text[16];
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(static_cast<unsigned long>(score));
  snprintf(text, sizeof(text), "BEST %lu", static_cast<unsigned long>(bestScore[game]));
  display.setCursor(OLED_WIDTH - strlen(text) * 6, 0);
  display.print(text);
  display.drawFastHLine(0, JUMP_GROUND_Y, OLED_WIDTH, SSD1306_WHITE);

  // Fast balls are solid and slow ones hollow; the dot shows them rolling.
  const int16_t ballY = JUMP_GROUND_Y - 1 - BALL_R;
  for (const Ball& ball : balls) {
    if (!ball.active) continue;
    const int16_t x = lroundf(ball.x);
    const float turn = -ball.x / BALL_R;
    const int16_t dotX = lroundf(ball.x + cosf(turn) * 1.5f);
    const int16_t dotY = lroundf(ballY + sinf(turn) * 1.5f);
    if (ball.fast) {
      display.fillCircle(x, ballY, BALL_R, SSD1306_WHITE);
      display.drawPixel(dotX, dotY, SSD1306_BLACK);
    } else {
      display.drawCircle(x, ballY, BALL_R, SSD1306_WHITE);
      display.drawPixel(dotX, dotY, SSD1306_WHITE);
    }
  }

  // The child: arms go up and legs tuck in while in the air.
  const int16_t feet = JUMP_GROUND_Y - 1 - lroundf(kidLift);
  const int16_t armY = kidGrounded ? feet - 5 : feet - 11;
  const int16_t footY = kidGrounded ? feet : feet - 2;
  display.fillCircle(KID_X, feet - 12, 2, SSD1306_WHITE);
  display.drawFastVLine(KID_X, feet - 9, 6, SSD1306_WHITE);
  display.drawLine(KID_X, feet - 8, KID_X - 3, armY, SSD1306_WHITE);
  display.drawLine(KID_X, feet - 8, KID_X + 3, armY, SSD1306_WHITE);
  display.drawLine(KID_X, feet - 4, KID_X - 2, footY, SSD1306_WHITE);
  display.drawLine(KID_X, feet - 4, KID_X + 2, footY, SSD1306_WHITE);
}

void drawRun() {
  const int16_t groundY = MarioRun::GROUND_Y;
  const int16_t camera = runWorld.x > 25.0f ? static_cast<int16_t>(runWorld.x) - 25 : 0;
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(static_cast<unsigned long>(score));
  if (runWorld.status == MarioRun::Status::Won) drawCentered("YOU WIN!", 14, 1);

  for (unsigned i = 0; i < MarioRun::BLOCK_COUNT; i++) {
    const MarioRun::Block& block = MarioRun::BLOCKS[i];
    const int16_t x = block.x - camera;
    if (x + block.width < 0 || x >= OLED_WIDTH) continue;
    switch (block.type) {
      case MarioRun::BlockType::Ground:
        display.drawFastHLine(x, block.y, block.width, SSD1306_WHITE);
        for (int16_t sx = 0; sx < OLED_WIDTH; sx++) {
          const int16_t wx = sx + camera;
          if (wx % 6 == 0 && wx >= block.x && wx < block.x + block.width) {
            display.drawPixel(sx, block.y + 3, SSD1306_WHITE);
          }
        }
        break;

      case MarioRun::BlockType::Pipe:
        display.fillRect(x, block.y, block.width, 2, SSD1306_WHITE);
        display.drawRect(x + 1, block.y + 2, block.width - 2, block.height - 2, SSD1306_WHITE);
        break;

      case MarioRun::BlockType::Brick:
        display.drawRect(x, block.y, block.width, block.height, SSD1306_WHITE);
        for (int16_t row = block.y + 4; row < block.y + block.height - 1; row += 4) {
          display.drawFastHLine(x + 1, row, block.width - 2, SSD1306_WHITE);
        }
        break;

      case MarioRun::BlockType::Question:
        // A bonus block shows its coin until it has been hit from below.
        display.drawRect(x, block.y, block.width, block.height, SSD1306_WHITE);
        if (!(runWorld.usedBlocks & (1UL << i))) {
          display.fillRect(x + 3, block.y + 3, 2, 2, SSD1306_WHITE);
        }
        break;
    }
  }

  for (const MarioRun::Enemy& enemy : runWorld.enemies) {
    if (!enemy.alive) continue;
    const int16_t x = static_cast<int16_t>(enemy.x) - camera;
    if (x < -9 || x >= OLED_WIDTH) continue;
    display.fillTriangle(x, groundY - 1, x + 4, groundY - 8, x + 8, groundY - 1, SSD1306_WHITE);
    display.drawPixel(x + 3, groundY - 3, SSD1306_BLACK);
    display.drawPixel(x + 5, groundY - 3, SSD1306_BLACK);
  }

  const int16_t flagX = MarioRun::FLAG_X - camera;
  if (flagX >= 0 && flagX < OLED_WIDTH) {
    display.drawFastVLine(flagX, 15, groundY - 15, SSD1306_WHITE);
    display.fillRect(flagX + 1, 16, 7, 5, SSD1306_WHITE);
  }

  // The hero is a small robot: antenna, head with a visor, body and two legs.
  const int16_t x = static_cast<int16_t>(runWorld.x) - camera;
  const int16_t y = static_cast<int16_t>(runWorld.y);
  const bool stride = runWorld.grounded && static_cast<int>(runWorld.x / 5) % 2;
  display.drawPixel(x + 4, y, SSD1306_WHITE);
  display.fillRect(x + 1, y + 1, 7, 5, SSD1306_WHITE);
  display.drawFastHLine(x + 4, y + 3, 3, SSD1306_BLACK);
  display.fillRect(x + 2, y + 6, 5, 3, SSD1306_WHITE);
  display.fillRect(x + (stride ? 1 : 2), y + 9, 2, 3, SSD1306_WHITE);
  display.fillRect(x + (stride ? 6 : 5), y + 9, 2, 3, SSD1306_WHITE);
}

void render() {
  display.clearDisplay();
  if (inMenu) {
    drawMenu();
  } else if (stage == Stage::Ready) {
    drawReady();
  } else if (game == GAME_CAR) {
    drawCar();
  } else if (game == GAME_JUMP) {
    drawJump();
  } else if (game == GAME_RUN) {
    drawRun();
  } else {
    drawOriginal();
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
  Serial.println("Mini arcade ready");
  lastFrameAt = millis();
}

void loop() {
  const uint32_t now = millis();
  float dt = (now - lastFrameAt) / 1000.0f;
  if (dt > 0.05f) dt = 0.05f;
  lastFrameAt = now;

  updateButton(now);
  updateTone(now);

  if (inMenu) {
    if (clickEvent) {
      game = (game + 1) % GAME_COUNT;
      playTone(900, 20);
    } else if (holdEvent) {
      inMenu = false;
      stage = Stage::Ready;
      playTone(900, 40, 1400, 80);
    }
  } else {
    switch (stage) {
      case Stage::Ready:
        if (holdEvent) {
          inMenu = true;
          playTone(1400, 40, 900, 80);
        } else if (clickEvent) {
          startGame(now);
        }
        break;

      case Stage::Play:
        if (game == GAME_CAR) {
          updateCar(now, dt);
        } else if (game == GAME_JUMP) {
          updateJump(now, dt);
        } else if (game == GAME_RUN) {
          updateRun(now, dt);
        } else {
          updateOriginal(now, dt);
        }
        break;

      case Stage::Crashed:
        if (static_cast<int32_t>(now - deadline) < 0) break;
        display.invertDisplay(false);
        // A press still held from the crash must not count as a click or a hold.
        holdHandled = true;
        stage = Stage::Ready;
        break;
    }
  }

  render();
}
