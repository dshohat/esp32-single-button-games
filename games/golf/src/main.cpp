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

static constexpr int16_t GROUND_Y = 54;
static constexpr int16_t TEE_X = 8;
static constexpr int16_t HOLE_HALF_W = 3;
static constexpr int16_t HOLE_DEPTH = 5;
static constexpr int16_t WATER_DEPTH = 2;
static constexpr float BALL_OFFSET = 2.0f;  // ball centre above the surface it rests on
static constexpr float GRAVITY = 120.0f;
static constexpr float MIN_SPEED = 25.0f;
static constexpr float MAX_SPEED = 125.0f;
static constexpr float FRICTION = 40.0f;
static constexpr float BOUNCE = 0.4f;
static constexpr float BOUNCE_DRAG = 0.7f;
static constexpr float BOUNCE_MIN_SPEED = 25.0f;
static constexpr float MIN_ANGLE = 15.0f;
static constexpr float MAX_ANGLE = 75.0f;
static constexpr float PHYSICS_STEP = 0.005f;
static constexpr uint16_t SWEEP_MS = 1300;
static constexpr uint16_t CHARGE_MS = 1200;
static constexpr uint16_t MAX_FLIGHT_MS = 10000;
static constexpr uint8_t HOLES = 9;
static constexpr uint8_t MAX_STROKES = 8;

enum class State { Title, Aim, Charge, Flight, HoleDone, RoundOver };
enum class Outcome { Flying, Stopped, Holed, Splash };

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
State state = State::Title;

bool buttonDown = false;
bool pressedEdge = false;
bool releasedEdge = false;
uint32_t buttonChangedAt = 0;

bool toneTimed = false;
uint32_t toneOffAt = 0;
uint16_t queuedHz = 0;
uint16_t queuedMs = 0;

uint8_t surface[OLED_WIDTH];  // screen row of the ground in each column
bool water[OLED_WIDTH];
int16_t holeX = 0;

float ballX = 0, ballY = 0, ballVx = 0, ballVy = 0;
float shotX = 0;
float physicsDebt = 0;
float angleDeg = MIN_ANGLE;
float power = 0;
int8_t aimDir = 1;
uint32_t aimStartedAt = 0;
uint32_t chargeStartedAt = 0;
uint32_t flightStartedAt = 0;

uint8_t hole = 1;
uint8_t strokes = 0;
uint16_t total = 0;
uint16_t bestTotal = 0;  // 0 until a round is finished

const char* doneText = "";
const char* popup = "";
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
  releasedEdge = false;
  const bool down = digitalRead(PIN_BUTTON) == LOW;
  // React on the first edge, then ignore bounce for 30 ms.
  if (down != buttonDown && now - buttonChangedAt >= 30) {
    buttonDown = down;
    buttonChangedAt = now;
    pressedEdge = down;
    releasedEdge = !down;
  }
}

// Puts a wall, a pond or a hill somewhere inside the given stretch of fairway.
void addFeature(int16_t start, int16_t room) {
  const uint8_t kind = random(3);
  if (kind == 0) {
    const int16_t x = start + random(0, room - 3);
    const uint8_t height = random(8, 19);
    for (int16_t i = 0; i < 4; i++) surface[x + i] = GROUND_Y - height;
  } else if (kind == 1) {
    int16_t width = random(10, 21);
    if (width > room) width = room;
    const int16_t x = start + random(0, room - width + 1);
    for (int16_t i = 0; i < width; i++) {
      surface[x + i] = GROUND_Y + WATER_DEPTH;
      water[x + i] = true;
    }
  } else {
    int16_t width = random(14, 25);
    if (width > room) width = room;
    const int16_t x = start + random(0, room - width + 1);
    const int16_t height = random(3, 7);
    for (int16_t i = 0; i < width; i++) {
      // One-pixel steps every two columns, which the ball can roll up.
      int16_t rise = (i < width - 1 - i ? i : width - 1 - i) / 2 + 1;
      if (rise > height) rise = height;
      surface[x + i] = GROUND_Y - rise;
    }
  }
}

void buildCourse() {
  for (int16_t x = 0; x < OLED_WIDTH; x++) {
    surface[x] = GROUND_Y;
    water[x] = false;
  }
  holeX = random(74, 119);
  for (int16_t dx = -HOLE_HALF_W; dx <= HOLE_HALF_W; dx++) {
    surface[holeX + dx] = GROUND_Y + HOLE_DEPTH;
  }

  // Hole 1 is clear, holes 2-3 have one feature and the rest have two.
  const int16_t start = 26;
  const int16_t room = holeX - 12 - start;
  if (hole >= 4) {
    addFeature(start, room / 2 - 2);
    addFeature(start + room / 2 + 2, room / 2 - 2);
  } else if (hole >= 2) {
    addFeature(start, room);
  }
}

void placeBall(float x) {
  ballX = x;
  ballY = surface[lroundf(x)] - BALL_OFFSET;
  ballVx = 0;
  ballVy = 0;
}

void startAim(uint32_t now) {
  aimDir = holeX > ballX ? 1 : -1;
  aimStartedAt = now;
  power = 0;
  state = State::Aim;
}

void startHole(uint32_t now) {
  buildCourse();
  strokes = 0;
  placeBall(TEE_X);
  popupUntil = now;
  startAim(now);
}

void newRound(uint32_t now) {
  hole = 1;
  total = 0;
  startHole(now);
}

void shoot(uint32_t now) {
  const float rad = angleDeg * DEG_TO_RAD;
  const float speed = MIN_SPEED + power * (MAX_SPEED - MIN_SPEED);
  strokes++;
  shotX = ballX;
  ballVx = aimDir * cosf(rad) * speed;
  ballVy = -sinf(rad) * speed;
  physicsDebt = 0;
  flightStartedAt = now;
  state = State::Flight;
  playTone(1500, 40);
}

void finishHole(uint32_t now, const char* text) {
  total += strokes;
  doneText = text;
  state = State::HoleDone;
  deadline = now + 2000;
  Serial.printf("Hole %u: %u strokes, total %u\n", hole, strokes, total);
}

void endShot(uint32_t now, Outcome outcome) {
  if (outcome == Outcome::Holed) {
    finishHole(now, strokes == 1 ? "HOLE IN ONE!" : "IN THE HOLE!");
    playTone(1200, 80, 1800, 200);
    return;
  }
  if (outcome == Outcome::Splash) {
    // Water costs a penalty stroke and the ball goes back to where it was hit from.
    strokes++;
    placeBall(shotX);
    popup = "SPLASH! +1";
    popupUntil = now + 1200;
    playTone(500, 80, 250, 150);
  }
  if (strokes >= MAX_STROKES) {
    finishHole(now, "MAX STROKES");
    return;
  }
  startAim(now);
}

Outcome stepBall(float dt) {
  const float prevX = ballX;
  const float prevY = ballY;
  ballVy += GRAVITY * dt;
  ballX += ballVx * dt;
  ballY += ballVy * dt;
  if (ballX < 2.0f) {
    ballX = 2.0f;
    ballVx = -ballVx * 0.5f;
  } else if (ballX > OLED_WIDTH - 3.0f) {
    ballX = OLED_WIDTH - 3.0f;
    ballVx = -ballVx * 0.5f;
  }

  int16_t col = lroundf(ballX);
  if (prevY > surface[col] - BALL_OFFSET + 1.0f) {
    // The ball ran into the side of a wall, a step or the far edge of the hole.
    ballX = prevX;
    ballVx = -ballVx * 0.5f;
    col = lroundf(ballX);
  }
  if (abs(col - holeX) <= HOLE_HALF_W && ballY >= GROUND_Y) return Outcome::Holed;

  const float rest = surface[col] - BALL_OFFSET;
  if (ballY < rest) return Outcome::Flying;
  ballY = rest;
  if (water[col]) return Outcome::Splash;
  if (ballVy > BOUNCE_MIN_SPEED) {
    ballVy = -ballVy * BOUNCE;
    ballVx *= BOUNCE_DRAG;
    playTone(300, 15);
    return Outcome::Flying;
  }
  ballVy = 0;
  const float slow = FRICTION * dt;
  if (fabsf(ballVx) <= slow) {
    ballVx = 0;
    return Outcome::Stopped;
  }
  ballVx -= ballVx > 0 ? slow : -slow;
  return Outcome::Flying;
}

void updateFlight(uint32_t now, float dt) {
  // Small fixed steps keep a fast ball from passing through a thin wall.
  physicsDebt += dt;
  while (physicsDebt >= PHYSICS_STEP) {
    physicsDebt -= PHYSICS_STEP;
    const Outcome outcome = stepBall(PHYSICS_STEP);
    if (outcome != Outcome::Flying) {
      endShot(now, outcome);
      return;
    }
  }
  if (now - flightStartedAt > MAX_FLIGHT_MS) {
    placeBall(ballX);
    endShot(now, Outcome::Stopped);
  }
}

void drawCentered(const char* text, int16_t y, uint8_t size) {
  display.setTextSize(size);
  display.setCursor((OLED_WIDTH - static_cast<int16_t>(strlen(text)) * 6 * size) / 2, y);
  display.print(text);
}

void drawCourse(uint32_t now) {
  for (int16_t x = 0; x < OLED_WIDTH; x++) {
    if (water[x]) {
      display.drawPixel(x, GROUND_Y + ((x + now / 250) % 3 == 0 ? 0 : 1), SSD1306_WHITE);
    } else {
      display.drawPixel(x, surface[x], SSD1306_WHITE);
    }
    if (x == 0 || surface[x] == surface[x - 1]) continue;
    // Vertical face between two columns, drawn on the higher one.
    if (surface[x] < surface[x - 1]) {
      display.drawFastVLine(x, surface[x], surface[x - 1] - surface[x] + 1, SSD1306_WHITE);
    } else {
      display.drawFastVLine(x - 1, surface[x - 1], surface[x] - surface[x - 1] + 1, SSD1306_WHITE);
    }
  }

  const int16_t flagTop = GROUND_Y - 14;
  display.drawFastVLine(holeX, flagTop, 14 + HOLE_DEPTH, SSD1306_WHITE);
  display.fillTriangle(holeX + 1, flagTop, holeX + 1, flagTop + 4, holeX + 6, flagTop + 2,
                       SSD1306_WHITE);
}

void drawGame(uint32_t now) {
  char text[24];
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.printf("H%u S%u", hole, strokes);
  snprintf(text, sizeof(text), "T%u", total + (state == State::HoleDone ? 0 : strokes));
  display.setCursor(OLED_WIDTH - strlen(text) * 6, 0);
  display.print(text);

  drawCourse(now);
  if (state != State::HoleDone || doneText[0] == 'M') {
    display.fillCircle(lroundf(ballX), lroundf(ballY), 1, SSD1306_WHITE);
  }

  if (state == State::Aim || state == State::Charge) {
    const float rad = angleDeg * DEG_TO_RAD;
    const float length = 10.0f + power * 14.0f;
    for (float d = 4.0f; d <= length; d += 3.0f) {
      display.drawPixel(lroundf(ballX + aimDir * cosf(rad) * d), lroundf(ballY - sinf(rad) * d),
                        SSD1306_WHITE);
    }
    display.drawRect(40, 9, 48, 5, SSD1306_WHITE);
    display.fillRect(41, 10, lroundf(power * 46.0f), 3, SSD1306_WHITE);
    if (static_cast<int32_t>(now - popupUntil) < 0) drawCentered(popup, 18, 1);
  } else if (state == State::HoleDone) {
    drawCentered(doneText, 12, 1);
    snprintf(text, sizeof(text), "%u stroke%s", strokes, strokes == 1 ? "" : "s");
    drawCentered(text, 22, 1);
  }
}

void render(uint32_t now) {
  display.clearDisplay();
  if (state == State::Title) {
    drawCentered("GOLF", 2, 2);
    drawCentered("Angle moves by itself", 24, 1);
    drawCentered("Hold = power", 34, 1);
    drawCentered("Release = hit", 44, 1);
    drawCentered("Press to start", 54, 1);
  } else if (state == State::RoundOver) {
    char text[20];
    drawCentered("ROUND OVER", 0, 2);
    snprintf(text, sizeof(text), "Strokes %u", total);
    drawCentered(text, 24, 1);
    snprintf(text, sizeof(text), "Best %u", bestTotal);
    drawCentered(text, 36, 1);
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
  Serial.println("Golf ready");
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
      if (pressedEdge) newRound(now);
      break;

    case State::Aim: {
      const uint32_t phase = (now - aimStartedAt) % (2 * SWEEP_MS);
      const float t = phase < SWEEP_MS ? phase / static_cast<float>(SWEEP_MS)
                                       : 2.0f - phase / static_cast<float>(SWEEP_MS);
      angleDeg = MIN_ANGLE + t * (MAX_ANGLE - MIN_ANGLE);
      // The angle freezes the moment the button goes down.
      if (pressedEdge) {
        state = State::Charge;
        chargeStartedAt = now;
      }
      break;
    }

    case State::Charge:
      power = (now - chargeStartedAt) / static_cast<float>(CHARGE_MS);
      if (power > 1.0f) power = 1.0f;
      if (releasedEdge) {
        shoot(now);
      } else {
        toneTimed = false;
        setTone(300 + static_cast<uint16_t>(power * 900.0f));
      }
      break;

    case State::Flight:
      updateFlight(now, dt);
      break;

    case State::HoleDone:
      if (!timeUp) break;
      if (hole < HOLES) {
        hole++;
        startHole(now);
      } else {
        if (bestTotal == 0 || total < bestTotal) bestTotal = total;
        state = State::RoundOver;
        deadline = now + 500;
      }
      break;

    case State::RoundOver:
      if (pressedEdge && timeUp) newRound(now);
      break;
  }

  render(now);
}
