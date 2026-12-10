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
static constexpr int16_t UNICORN_X = 10;
static constexpr int16_t UNICORN_H = 13;
static constexpr float GRAVITY = 520.0f;
static constexpr float JUMP_VELOCITY = 165.0f;
static constexpr float HOP_VELOCITY = 90.0f;
static constexpr float MIN_HOP_HEIGHT = 9.0f;
static constexpr float START_SPEED = 60.0f;
static constexpr float MAX_SPEED = 150.0f;
static constexpr float SPEED_GAIN = 1.5f;
static constexpr uint16_t JUMP_BUFFER_MS = 100;
static constexpr uint8_t MAX_OBSTACLES = 3;

static const char* const UNICORN_BODY[] = {
    "...............#..",
    "..............#...",
    "...........###....",
    "..........#####...",
    "........#.##.###..",
    ".......#.########.",
    "........#####.....",
    "#..##########.....",
    "##.##########.....",
    ".############.....",
    "...##########.....",
};
static const char* const LEGS_STAND[] = {"...#.#....#.#.....", "...#.#....#.#....."};
static const char* const LEGS_A[] = {"..#...#..#...#....", ".#.....##.....#..."};
static const char* const LEGS_B[] = {"....#.#...#.#.....", ".....##...##......"};

static const char* const CROISSANT_SMALL[] = {
    "...#####...", ".#########.", "###.###.###", "##.##.##.##", "##.......##", "#.........#",
};
static const char* const CROISSANT_LARGE[] = {
    ".....#####.....", "...#########...", "..###.###.###..", ".###.##.##.###.", "###.##...##.###",
    "###.#.....#.###", "###.........###", "##...........##", "#.............#",
};

enum class State { Title, Play, Crashed, GameOver };
// Small and Large sit side by side; Stack is small croissants piled on each other.
enum class Kind : uint8_t { Small, Large, Stack };
struct Obstacle {
  bool active;
  Kind kind;
  uint8_t count;
  float x;
  int16_t w, h;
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

float lift = 0.0f;  // unicorn height above the ground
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

// Wider rows and taller stacks appear only once the run is fast enough to clear them.
void spawnObstacle() {
  for (Obstacle& o : obstacles) {
    if (o.active) continue;
    const uint8_t roll = random(100);
    const bool fast = speed > 100.0f;
    o.active = true;
    o.x = OLED_WIDTH;
    if (roll < 50) {
      o.kind = Kind::Small;
      o.count = fast ? random(1, 4) : speed > 80.0f ? random(1, 3) : 1;
      o.w = o.count * 12 - 1;
      o.h = 6;
    } else if (roll < 80) {
      o.kind = Kind::Large;
      o.count = fast ? random(1, 3) : 1;
      o.w = o.count * 16 - 1;
      o.h = 9;
    } else {
      o.kind = Kind::Stack;
      o.count = fast ? random(2, 4) : 2;
      o.w = 11;
      o.h = o.count * 6;
    }
    gapLeft = o.w + speed * random(70, 131) / 100.0f;
    return;
  }
}

bool hitsUnicorn(const Obstacle& o) {
  // Boxes are a little smaller than the sprites, so near misses count as misses.
  if (o.x + o.w - 1 <= UNICORN_X + 3 || o.x + 1 >= UNICORN_X + 15) return false;
  return lift < o.h - 1;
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
    o.x -= speed * dt;
    if (o.x + o.w < 0.0f) {
      o.active = false;
    } else if (hitsUnicorn(o)) {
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
    for (uint8_t i = 0; i < o.count; i++) {
      if (o.kind == Kind::Small) {
        drawSprite(CROISSANT_SMALL, 6, x + i * 12, GROUND_Y - 6);
      } else if (o.kind == Kind::Large) {
        drawSprite(CROISSANT_LARGE, 9, x + i * 16, GROUND_Y - 9);
      } else {
        drawSprite(CROISSANT_SMALL, 6, x, GROUND_Y - (i + 1) * 6);
      }
    }
  }

  const int16_t top = GROUND_Y - UNICORN_H - lroundf(lift);
  const char* const* legs = LEGS_STAND;
  if (state == State::Play && grounded) legs = (now / 90) % 2 == 0 ? LEGS_A : LEGS_B;
  drawSprite(UNICORN_BODY, 11, UNICORN_X, top);
  drawSprite(legs, 2, UNICORN_X, top + 11);
}

void render(uint32_t now) {
  display.clearDisplay();
  if (state == State::Title) {
    drawCentered("UNICORN", 0, 2);
    drawCentered("Jump the croissants", 20, 1);
    drawCentered("Tap = low hop", 30, 1);
    drawCentered("Hold = high jump", 40, 1);
    drawCentered("Press to start", 54, 1);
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
  Serial.println("Unicorn run ready");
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
