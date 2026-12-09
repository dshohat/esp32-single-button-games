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

static constexpr int16_t JIB_Y = 9;
static constexpr int16_t HANG_Y = 16;
static constexpr int16_t GROUND_Y = OLED_HEIGHT - 1;
static constexpr int16_t VISIBLE_HEIGHT = 24;
static constexpr float TROLLEY_MIN = 18.0f;
static constexpr float TROLLEY_MAX = 110.0f;
static constexpr float GRAVITY = 250.0f;
static constexpr float PERFECT_TOLERANCE = 1.5f;
static constexpr float STEADY_MARGIN = 6.0f;
static constexpr uint8_t MAX_PIECES = 12;
static constexpr uint8_t START_LIVES = 3;
static constexpr uint8_t FLOOR_POINTS = 10;
static constexpr uint16_t SWAY_PERIOD_MS = 3200;
static constexpr uint16_t COLLAPSE_MS = 900;

enum class State { Title, Swing, Drop, Collapse, GameOver };
struct Shape {
  uint8_t w;
  uint8_t h;
};
struct Piece {
  float x;
  float bottom;
  uint8_t w;
  uint8_t h;
};
static constexpr Shape SHAPES[] = {{24, 8}, {34, 6}, {14, 8}, {12, 12}, {18, 10}};
static constexpr uint8_t SHAPE_COUNT = sizeof(SHAPES) / sizeof(SHAPES[0]);

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
State state = State::Title;

bool buttonDown = false;
bool pressedEdge = false;
uint32_t buttonChangedAt = 0;

bool toneTimed = false;
uint32_t toneOffAt = 0;
uint16_t queuedHz = 0;
uint16_t queuedMs = 0;

Piece pieces[MAX_PIECES];  // newest pieces, bottom to top; older ones have set solid
uint8_t pieceCount = 0;
uint16_t floors = 0;
uint8_t lives = START_LIVES;
uint8_t streak = 0;
uint32_t score = 0;
uint32_t bestScore = 0;

float trolleyX = TROLLEY_MIN;
float trolleyDir = 1.0f;
float camera = 0.0f;  // height above the ground shown at the bottom of the screen

// Falling piece: dropHeight is its bottom edge above the ground.
Shape heldShape = SHAPES[0];
float dropX = 0, dropHeight = 0, dropVx = 0, dropVy = 0;
bool tumbling = false;

float swayAmplitude = 0.0f;
uint8_t collapseFrom = 0;
float collapseDir = 1.0f;
uint32_t collapseStartedAt = 0;

char popup[14] = "";
uint32_t popupUntil = 0;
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

float towerTop() {
  return pieceCount == 0 ? 0.0f : pieces[pieceCount - 1].bottom + pieces[pieceCount - 1].h;
}

// A badly balanced tower sways, and its upper pieces swing furthest.
float swayOf(uint8_t index, uint32_t now) {
  return swayAmplitude * sinf((now % SWAY_PERIOD_MS) * TWO_PI / SWAY_PERIOD_MS) * (index + 1) /
         pieceCount;
}

void startSwing() {
  heldShape = SHAPES[random(SHAPE_COUNT)];
  state = State::Swing;
}

// Everything above a joint tips over when its centre of mass is not over the contact area.
bool collapseIfUnsteady(uint32_t now) {
  float weight = 0.0f, moment = 0.0f, tightest = STEADY_MARGIN;
  uint8_t failing = pieceCount;
  for (uint8_t i = pieceCount; i-- > 1;) {
    const Piece& piece = pieces[i];
    const Piece& below = pieces[i - 1];
    weight += piece.w * piece.h;
    moment += piece.x * piece.w * piece.h;
    const float center = moment / weight;
    const float left = fmaxf(piece.x - piece.w / 2.0f, below.x - below.w / 2.0f);
    const float right = fminf(piece.x + piece.w / 2.0f, below.x + below.w / 2.0f);
    const float margin = fminf(center - left, right - center);
    if (margin < 0.0f) {
      failing = i;
      collapseDir = center < left ? -1.0f : 1.0f;
    } else if (margin < tightest) {
      tightest = margin;
    }
  }
  swayAmplitude = (STEADY_MARGIN - tightest) * 1.2f;
  if (failing == pieceCount) return false;

  collapseFrom = failing;
  collapseStartedAt = now;
  state = State::Collapse;
  playTone(250, 150, 120, 500);
  return true;
}

void newGame() {
  pieceCount = 0;
  floors = 0;
  lives = START_LIVES;
  streak = 0;
  score = 0;
  camera = 0.0f;
  swayAmplitude = 0.0f;
  trolleyX = TROLLEY_MIN;
  trolleyDir = 1.0f;
  popupUntil = millis();
  startSwing();
}

void releasePiece() {
  dropX = trolleyX;
  dropHeight = camera + GROUND_Y - HANG_Y - heldShape.h;
  dropVx = 0.0f;
  dropVy = 0.0f;
  tumbling = false;
  state = State::Drop;
  playTone(900, 20);
}

void placePiece(uint32_t now, float x, bool perfect) {
  const float bottom = towerTop();
  if (pieceCount == MAX_PIECES) {
    // The oldest piece has set solid and no longer takes part in the balance.
    memmove(&pieces[0], &pieces[1], (MAX_PIECES - 1) * sizeof(Piece));
    pieceCount--;
  }
  pieces[pieceCount++] = {x, bottom, heldShape.w, heldShape.h};
  floors++;
  if (collapseIfUnsteady(now)) return;

  score += FLOOR_POINTS;
  if (perfect) {
    if (streak < 255) streak++;
    // Perfect drops in a row are worth more each time.
    score += FLOOR_POINTS * streak;
    if (streak == 1) {
      strcpy(popup, "PERFECT");
    } else {
      snprintf(popup, sizeof(popup), "PERFECT x%u", streak);
    }
    popupUntil = now + 900;
    playTone(1400, 60, 1900, 90);
  } else {
    streak = 0;
    playTone(220, 40);
  }
  startSwing();
}

void loseLife(uint32_t now) {
  lives--;
  streak = 0;
  if (lives > 0) {
    startSwing();
    playTone(150, 300);
    return;
  }
  if (score > bestScore) bestScore = score;
  state = State::GameOver;
  deadline = now + 700;
  playTone(200, 200, 120, 500);
  Serial.printf("Game over: %u floors, score %lu\n", floors, static_cast<unsigned long>(score));
}

void updateDrop(uint32_t now, float dt) {
  dropVy += GRAVITY * dt;
  dropHeight -= dropVy * dt;
  dropX += dropVx * dt;

  if (tumbling) {
    if (dropHeight < camera - heldShape.h) loseLife(now);
    return;
  }
  if (dropHeight > towerTop()) return;
  dropHeight = towerTop();

  if (pieceCount == 0) {
    placePiece(now, dropX, false);
    return;
  }
  const Piece& below = pieces[pieceCount - 1];
  const float x = dropX - swayOf(pieceCount - 1, now);
  const float offset = x - below.x;
  if (fabsf(offset) > below.w / 2.0f) {
    // The piece's centre is past the edge of the piece below: it slides off.
    tumbling = true;
    dropVx = offset > 0.0f ? 45.0f : -45.0f;
    playTone(300, 60);
  } else if (fabsf(offset) <= PERFECT_TOLERANCE) {
    placePiece(now, below.x, true);
  } else {
    placePiece(now, x, false);
  }
}

void drawCentered(const char* text, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int16_t>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
}

void drawPiece(float centerX, int16_t top, Shape shape) {
  const int16_t left = lroundf(centerX - shape.w / 2.0f);
  display.drawRect(left, top, shape.w, shape.h, SSD1306_WHITE);
  const uint8_t windows = (shape.w - 3) / 7;
  const int16_t margin = (shape.w - (windows * 7 - 3)) / 2;
  for (uint8_t i = 0; i < windows; i++) {
    display.fillRect(left + margin + i * 7, top + 2, 4, shape.h - 4, SSD1306_WHITE);
  }
}

int16_t screenY(float height) { return lroundf(GROUND_Y - (height - camera)); }

void drawGame(uint32_t now) {
  const int16_t groundY = screenY(0.0f);
  if (groundY < OLED_HEIGHT) display.drawFastHLine(0, groundY, OLED_WIDTH, SSD1306_WHITE);
  if (pieceCount > 0 && pieces[0].bottom > 0.0f) {
    // Older floors that have set solid, drawn as one plain column.
    const int16_t top = screenY(pieces[0].bottom);
    display.drawRect(lroundf(pieces[0].x - pieces[0].w / 2.0f), top, pieces[0].w,
                     OLED_HEIGHT - top + 1, SSD1306_WHITE);
  }

  const float fallTime = (now - collapseStartedAt) / 1000.0f;
  for (uint8_t i = 0; i < pieceCount; i++) {
    float x = pieces[i].x + swayOf(i, now);
    float bottom = pieces[i].bottom;
    if (state == State::Collapse && i >= collapseFrom) {
      // Higher pieces are thrown further as the top tips over.
      x += collapseDir * 40.0f * fallTime * (1.0f + 0.4f * (i - collapseFrom));
      bottom -= 0.5f * GRAVITY * fallTime * fallTime;
    }
    const int16_t top = screenY(bottom) - pieces[i].h;
    if (top < OLED_HEIGHT) drawPiece(x, top, {pieces[i].w, pieces[i].h});
  }

  // Crane: jib across the top, trolley, cable and hook.
  const int16_t trolley = lroundf(trolleyX);
  display.drawFastHLine(0, JIB_Y, OLED_WIDTH, SSD1306_WHITE);
  display.drawFastHLine(0, JIB_Y + 2, OLED_WIDTH, SSD1306_WHITE);
  for (int16_t x = 1; x < OLED_WIDTH; x += 4) display.drawPixel(x, JIB_Y + 1, SSD1306_WHITE);
  display.fillRect(trolley - 3, JIB_Y + 3, 7, 2, SSD1306_WHITE);
  display.drawFastVLine(trolley, JIB_Y + 5, HANG_Y - JIB_Y - 5, SSD1306_WHITE);
  if (state == State::Swing) {
    drawPiece(trolleyX, HANG_Y, heldShape);
  } else {
    display.drawFastHLine(trolley - 1, HANG_Y, 3, SSD1306_WHITE);
    if (state == State::Drop) drawPiece(dropX, screenY(dropHeight) - heldShape.h, heldShape);
  }

  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(static_cast<unsigned long>(score));
  if (static_cast<int32_t>(now - popupUntil) < 0) drawCentered(popup, 0, 1);
  for (uint8_t i = 0; i < lives; i++) display.fillRect(123 - i * 6, 1, 4, 5, SSD1306_WHITE);
}

void render(uint32_t now) {
  display.clearDisplay();
  if (state == State::Title) {
    drawCentered("CRANE", 2, 2);
    drawCentered("Press = drop piece", 24, 1);
    drawCentered("Keep it balanced", 34, 1);
    drawCentered("Press to start", 52, 1);
  } else if (state == State::GameOver) {
    char text[20];
    drawCentered("GAME OVER", 0, 2);
    snprintf(text, sizeof(text), "Floors %u", floors);
    drawCentered(text, 20, 1);
    snprintf(text, sizeof(text), "Score %lu", static_cast<unsigned long>(score));
    drawCentered(text, 30, 1);
    snprintf(text, sizeof(text), "Best %lu", static_cast<unsigned long>(bestScore));
    drawCentered(text, 40, 1);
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
  Serial.println("Crane tower ready");
  lastFrameAt = millis();
}

void loop() {
  const uint32_t now = millis();
  float dt = (now - lastFrameAt) / 1000.0f;
  if (dt > 0.05f) dt = 0.05f;
  lastFrameAt = now;

  updateButton(now);
  updateTone(now);

  if (state == State::Swing || state == State::Drop || state == State::Collapse) {
    // The trolley speeds up as the tower grows.
    float speed = 45.0f + floors * 2.5f;
    if (speed > 110.0f) speed = 110.0f;
    trolleyX += trolleyDir * speed * dt;
    if (trolleyX >= TROLLEY_MAX) {
      trolleyX = TROLLEY_MAX;
      trolleyDir = -1.0f;
    } else if (trolleyX <= TROLLEY_MIN) {
      trolleyX = TROLLEY_MIN;
      trolleyDir = 1.0f;
    }
    const float target = fmaxf(0.0f, towerTop() - VISIBLE_HEIGHT);
    camera += (target - camera) * fminf(1.0f, 6.0f * dt);
  }

  switch (state) {
    case State::Title:
      if (pressedEdge) newGame();
      break;

    case State::Swing:
      if (pressedEdge) releasePiece();
      break;

    case State::Drop:
      updateDrop(now, dt);
      break;

    case State::Collapse:
      if (now - collapseStartedAt < COLLAPSE_MS) break;
      floors -= pieceCount - collapseFrom;
      pieceCount = collapseFrom;
      // Losing a counterweight can bring down more of the tower.
      if (!collapseIfUnsteady(now)) loseLife(now);
      break;

    case State::GameOver:
      if (pressedEdge && static_cast<int32_t>(now - deadline) >= 0) newGame();
      break;
  }

  render(now);
}
