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

static constexpr int16_t GROUND_Y = 56;
static constexpr int16_t DINO_X = 12;
static constexpr int16_t DINO_H = 13;
static constexpr float GRAVITY = 520.0f;
static constexpr float JUMP_VELOCITY = 165.0f;
static constexpr float HOP_VELOCITY = 90.0f;
static constexpr float MIN_HOP_HEIGHT = 9.0f;
static constexpr float START_SPEED = 60.0f;
static constexpr float MAX_SPEED = 150.0f;
static constexpr float SPEED_GAIN = 1.5f;
static constexpr float BIRD_EXTRA_SPEED = 20.0f;
static constexpr uint16_t JUMP_BUFFER_MS = 100;
static constexpr uint16_t BIRD_SCORE = 150;
static constexpr uint8_t MAX_OBSTACLES = 3;

static const char* const DINO_BODY[] = {
    "..........#####.",
    ".........#######",
    ".........##.####",
    ".........#######",
    ".........####...",
    "...#.#.#.#####..",
    "#.##########....",
    "############.#..",
    ".###########....",
    "..#########.....",
    "...#######......",
};
static const char* const LEGS_STAND[] = {"....##..##......", "....###.###....."};
static const char* const LEGS_A[] = {"....##...##.....", "....###........."};
static const char* const LEGS_B[] = {".....##.##......", "........###....."};

static const char* const CACTUS_SMALL[] = {
    "..#..", "..#.#", "#.#.#", "#.###", "###..", "..#..", "..#..", "..#..", "..#..",
};
static const char* const CACTUS_LARGE[] = {
    "...#...", "..###..", "..###..", "#.###..", "#.###.#", "#.###.#", "#####.#",
    "..#####", "..###..", "..###..", "..###..", "..###..", "..###..", "..###..",
};
static const char* const BIRD_UP[] = {
    "....#......", "....##.....", "..#.###....", ".##########",
    "###.#####..", "....####...", "...........",
};
static const char* const BIRD_DOWN[] = {
    "...........", "...........", "..#........", ".##########",
    "###.#####..", "....####...", "....##.....",
};

enum class State { Title, Play, Crashed, GameOver };
enum class Kind : uint8_t { SmallCactus, LargeCactus, Bird };
struct Obstacle {
  bool active;
  Kind kind;
  uint8_t count;
  float x;
  int16_t w, h, bottom;  // bottom: height of the lower edge above the ground
};

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
State state = State::Title;
Obstacle obstacles[MAX_OBSTACLES];

bool buttonDown = false;
bool pressedEdge = false;
uint32_t buttonChangedAt = 0;

bool toneTimed = false;
uint32_t toneOffAt = 0;
uint16_t queuedHz = 0;
uint16_t queuedMs = 0;

float lift = 0.0f;  // dino height above the ground
float vy = 0.0f;
bool grounded = true;
float speed = START_SPEED;
float distance = 0.0f;
float gapLeft = 0.0f;
uint32_t jumpPressedAt = 0;
uint32_t nextMilestone = 100;
uint32_t bestScore = 0;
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

uint32_t currentScore() { return static_cast<uint32_t>(distance / 10.0f); }

void newGame(uint32_t now) {
  memset(obstacles, 0, sizeof(obstacles));
  lift = 0.0f;
  vy = 0.0f;
  grounded = true;
  speed = START_SPEED;
  distance = 0.0f;
  gapLeft = 90.0f;
  nextMilestone = 100;
  jumpPressedAt = now - 1000;
  state = State::Play;
  playTone(880, 40, 1320, 80);
}

void crash(uint32_t now) {
  if (currentScore() > bestScore) bestScore = currentScore();
  state = State::Crashed;
  deadline = now + 900;
  playTone(200, 150, 110, 400);
  Serial.printf("Crash, score %lu\n", static_cast<unsigned long>(currentScore()));
}

void spawnObstacle() {
  for (Obstacle& o : obstacles) {
    if (o.active) continue;
    const uint8_t roll = random(100);
    o.active = true;
    o.x = OLED_WIDTH;
    o.count = 1;
    o.bottom = 0;
    if (currentScore() >= BIRD_SCORE && roll < 25) {
      o.kind = Kind::Bird;
      o.w = 11;
      o.h = 7;
      // A low bird must be jumped; a high one passes over a dino that stays down.
      o.bottom = random(2) == 0 ? 3 : 18;
    } else if (roll < 65) {
      o.kind = Kind::SmallCactus;
      o.count = random(1, speed > 90.0f ? 4 : 3);
      o.w = o.count * 6 - 1;
      o.h = 9;
    } else {
      o.kind = Kind::LargeCactus;
      o.count = random(1, speed > 80.0f ? 3 : 2);
      o.w = o.count * 8 - 1;
      o.h = 14;
    }
    gapLeft = o.w + speed * random(70, 131) / 100.0f;
    return;
  }
}

bool hitsDino(const Obstacle& o) {
  // Boxes are a little smaller than the sprites, so near misses count as misses.
  if (o.x + o.w - 1 <= DINO_X + 3 || o.x + 1 >= DINO_X + 13) return false;
  return lift < o.bottom + o.h - 1 && lift + DINO_H - 1 > o.bottom + 1;
}

void updatePlay(uint32_t now, float dt) {
  // A press just before landing still counts.
  if (pressedEdge) jumpPressedAt = now;
  if (grounded && now - jumpPressedAt < JUMP_BUFFER_MS) {
    grounded = false;
    vy = JUMP_VELOCITY;
    jumpPressedAt = now - 1000;
    playTone(880, 30);
  }
  if (!grounded) {
    // Letting go early turns the jump into a low hop.
    if (!buttonDown && lift >= MIN_HOP_HEIGHT && vy > HOP_VELOCITY) vy = HOP_VELOCITY;
    vy -= GRAVITY * dt;
    lift += vy * dt;
    if (lift <= 0.0f) {
      lift = 0.0f;
      vy = 0.0f;
      grounded = true;
    }
  }

  speed = fminf(MAX_SPEED, speed + SPEED_GAIN * dt);
  distance += speed * dt;
  gapLeft -= speed * dt;
  if (gapLeft <= 0.0f) spawnObstacle();

  for (Obstacle& o : obstacles) {
    if (!o.active) continue;
    o.x -= (speed + (o.kind == Kind::Bird ? BIRD_EXTRA_SPEED : 0.0f)) * dt;
    if (o.x + o.w < 0.0f) {
      o.active = false;
    } else if (hitsDino(o)) {
      crash(now);
      return;
    }
  }

  if (currentScore() >= nextMilestone) {
    nextMilestone += 100;
    playTone(1200, 60, 1600, 100);
  }
}

void drawCentered(const char* text, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int16_t>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
}

void drawSprite(const char* const* rows, uint8_t rowCount, int16_t x, int16_t y) {
  for (uint8_t r = 0; r < rowCount; r++) {
    for (uint8_t c = 0; rows[r][c] != '\0'; c++) {
      if (rows[r][c] == '#') display.drawPixel(x + c, y + r, SSD1306_WHITE);
    }
  }
}

void drawGame(uint32_t now) {
  char text[12];
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.printf("HI %lu", static_cast<unsigned long>(bestScore));
  if (state == State::Crashed) drawCentered("CRASH!", 0, 1);
  snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(currentScore()));
  display.setCursor(OLED_WIDTH - strlen(text) * 6, 0);
  display.print(text);

  display.drawFastHLine(0, GROUND_Y, OLED_WIDTH, SSD1306_WHITE);
  const int16_t shift = static_cast<int32_t>(distance) % 32;
  for (int16_t x = -shift; x < OLED_WIDTH; x += 32) {
    display.drawFastHLine(x + 4, GROUND_Y + 3, 4, SSD1306_WHITE);
    display.drawFastHLine(x + 19, GROUND_Y + 5, 2, SSD1306_WHITE);
    display.drawPixel(x + 27, GROUND_Y + 2, SSD1306_WHITE);
  }

  for (const Obstacle& o : obstacles) {
    if (!o.active) continue;
    const int16_t x = lroundf(o.x);
    const int16_t top = GROUND_Y - o.bottom - o.h;
    for (uint8_t i = 0; i < o.count; i++) {
      if (o.kind == Kind::SmallCactus) {
        drawSprite(CACTUS_SMALL, 9, x + i * 6, top);
      } else if (o.kind == Kind::LargeCactus) {
        drawSprite(CACTUS_LARGE, 14, x + i * 8, top);
      } else {
        drawSprite((now / 150) % 2 == 0 ? BIRD_UP : BIRD_DOWN, 7, x, top);
      }
    }
  }

  const int16_t dinoTop = GROUND_Y - DINO_H - lroundf(lift);
  const char* const* legs = LEGS_STAND;
  if (state == State::Play && grounded) legs = (now / 90) % 2 == 0 ? LEGS_A : LEGS_B;
  drawSprite(DINO_BODY, 11, DINO_X, dinoTop);
  drawSprite(legs, 2, DINO_X, dinoTop + 11);
}

void render(uint32_t now) {
  display.clearDisplay();
  if (state == State::Title) {
    drawCentered("DINO DASH", 0, 2);
    drawCentered("Tap = low hop", 22, 1);
    drawCentered("Hold = high jump", 32, 1);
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
  Serial.println("Dino dash ready");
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
      updatePlay(now, dt);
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
