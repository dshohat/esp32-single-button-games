#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
bool rawButtonState = HIGH;
bool stableButtonState = HIGH;
uint32_t buttonChangedAt = 0;

void drawSun() {
  display.drawCircle(64, 25, 10, SSD1306_WHITE);
  display.drawLine(64, 5, 64, 11, SSD1306_WHITE);
  display.drawLine(64, 39, 64, 45, SSD1306_WHITE);
  display.drawLine(44, 25, 50, 25, SSD1306_WHITE);
  display.drawLine(78, 25, 84, 25, SSD1306_WHITE);
  display.drawLine(50, 11, 54, 15, SSD1306_WHITE);
  display.drawLine(74, 35, 78, 39, SSD1306_WHITE);
  display.drawLine(50, 39, 54, 35, SSD1306_WHITE);
  display.drawLine(74, 15, 78, 11, SSD1306_WHITE);
}

void drawHouse() {
  display.drawLine(39, 24, 64, 5, SSD1306_WHITE);
  display.drawLine(64, 5, 89, 24, SSD1306_WHITE);
  display.drawRect(45, 23, 38, 24, SSD1306_WHITE);
  display.drawRect(59, 33, 11, 14, SSD1306_WHITE);
  display.drawRect(49, 28, 7, 7, SSD1306_WHITE);
  display.drawRect(73, 28, 7, 7, SSD1306_WHITE);
}

void drawFlower() {
  display.drawLine(64, 25, 64, 47, SSD1306_WHITE);
  display.drawLine(64, 38, 53, 32, SSD1306_WHITE);
  display.drawLine(53, 32, 57, 39, SSD1306_WHITE);
  display.drawLine(57, 39, 64, 40, SSD1306_WHITE);
  display.drawLine(64, 38, 75, 32, SSD1306_WHITE);
  display.drawLine(75, 32, 71, 39, SSD1306_WHITE);
  display.drawLine(71, 39, 64, 40, SSD1306_WHITE);
  display.drawCircle(64, 16, 6, SSD1306_WHITE);
  display.drawCircle(54, 20, 6, SSD1306_WHITE);
  display.drawCircle(74, 20, 6, SSD1306_WHITE);
  display.drawCircle(58, 9, 6, SSD1306_WHITE);
  display.drawCircle(70, 9, 6, SSD1306_WHITE);
  display.fillCircle(64, 16, 3, SSD1306_WHITE);
}

void drawFrog() {
  display.drawRoundRect(43, 17, 42, 27, 10, SSD1306_WHITE);
  display.drawCircle(53, 17, 7, SSD1306_WHITE);
  display.drawCircle(75, 17, 7, SSD1306_WHITE);
  display.fillCircle(53, 17, 2, SSD1306_WHITE);
  display.fillCircle(75, 17, 2, SSD1306_WHITE);
  display.drawLine(54, 34, 64, 38, SSD1306_WHITE);
  display.drawLine(64, 38, 74, 34, SSD1306_WHITE);
  display.drawLine(47, 42, 40, 47, SSD1306_WHITE);
  display.drawLine(81, 42, 88, 47, SSD1306_WHITE);
}

void drawDog() {
  display.drawRoundRect(45, 16, 38, 31, 8, SSD1306_WHITE);
  display.drawRoundRect(37, 17, 12, 21, 5, SSD1306_WHITE);
  display.drawRoundRect(79, 17, 12, 21, 5, SSD1306_WHITE);
  display.fillCircle(55, 27, 2, SSD1306_WHITE);
  display.fillCircle(73, 27, 2, SSD1306_WHITE);
  display.drawCircle(64, 35, 7, SSD1306_WHITE);
  display.fillCircle(64, 33, 2, SSD1306_WHITE);
  display.drawLine(64, 35, 64, 39, SSD1306_WHITE);
  display.drawLine(64, 39, 60, 41, SSD1306_WHITE);
  display.drawLine(64, 39, 68, 41, SSD1306_WHITE);
}

void drawCow() {
  display.drawLine(49, 15, 45, 7, SSD1306_WHITE);
  display.drawLine(45, 7, 56, 12, SSD1306_WHITE);
  display.drawLine(79, 15, 83, 7, SSD1306_WHITE);
  display.drawLine(83, 7, 72, 12, SSD1306_WHITE);
  display.drawRoundRect(44, 14, 40, 33, 8, SSD1306_WHITE);
  display.fillCircle(53, 25, 4, SSD1306_WHITE);
  display.fillCircle(75, 23, 3, SSD1306_WHITE);
  display.drawCircle(55, 29, 2, SSD1306_WHITE);
  display.drawCircle(73, 29, 2, SSD1306_WHITE);
  display.drawRoundRect(53, 34, 22, 10, 4, SSD1306_WHITE);
  display.fillCircle(59, 39, 1, SSD1306_WHITE);
  display.fillCircle(69, 39, 1, SSD1306_WHITE);
}

void drawHeart() {
  display.fillCircle(54, 19, 10, SSD1306_WHITE);
  display.fillCircle(74, 19, 10, SSD1306_WHITE);
  display.fillTriangle(44, 23, 84, 23, 64, 48, SSD1306_WHITE);
}

void drawBirds() {
  display.drawLine(39, 23, 46, 16, SSD1306_WHITE);
  display.drawLine(46, 16, 53, 23, SSD1306_WHITE);
  display.drawLine(57, 16, 64, 9, SSD1306_WHITE);
  display.drawLine(64, 9, 71, 16, SSD1306_WHITE);
  display.drawLine(76, 24, 83, 17, SSD1306_WHITE);
  display.drawLine(83, 17, 90, 24, SSD1306_WHITE);
  display.drawLine(34, 44, 94, 44, SSD1306_WHITE);
  display.drawLine(40, 44, 40, 39, SSD1306_WHITE);
  display.drawLine(88, 44, 88, 39, SSD1306_WHITE);
}

void drawCar() {
  display.drawLine(42, 31, 51, 20, SSD1306_WHITE);
  display.drawLine(51, 20, 75, 20, SSD1306_WHITE);
  display.drawLine(75, 20, 85, 31, SSD1306_WHITE);
  display.drawRoundRect(36, 29, 56, 16, 4, SSD1306_WHITE);
  display.drawLine(53, 21, 49, 30, SSD1306_WHITE);
  display.drawLine(73, 21, 78, 30, SSD1306_WHITE);
  display.drawCircle(49, 45, 6, SSD1306_WHITE);
  display.drawCircle(79, 45, 6, SSD1306_WHITE);
}

void drawGirl() {
  display.drawCircle(64, 18, 11, SSD1306_WHITE);
  display.drawCircle(64, 20, 7, SSD1306_WHITE);
  display.fillCircle(61, 20, 1, SSD1306_WHITE);
  display.fillCircle(67, 20, 1, SSD1306_WHITE);
  display.drawLine(61, 25, 64, 27, SSD1306_WHITE);
  display.drawLine(64, 27, 67, 25, SSD1306_WHITE);
  display.drawLine(64, 29, 64, 33, SSD1306_WHITE);
  display.drawLine(54, 47, 60, 33, SSD1306_WHITE);
  display.drawLine(60, 33, 68, 33, SSD1306_WHITE);
  display.drawLine(68, 33, 74, 47, SSD1306_WHITE);
  display.drawLine(54, 47, 74, 47, SSD1306_WHITE);
  display.drawLine(58, 35, 48, 42, SSD1306_WHITE);
  display.drawLine(70, 35, 80, 42, SSD1306_WHITE);
}

void drawFamily() {
  display.drawCircle(48, 19, 8, SSD1306_WHITE);
  display.drawCircle(80, 19, 8, SSD1306_WHITE);
  display.drawCircle(64, 25, 7, SSD1306_WHITE);
  display.drawLine(36, 46, 39, 33, SSD1306_WHITE);
  display.drawLine(39, 33, 57, 33, SSD1306_WHITE);
  display.drawLine(57, 33, 60, 46, SSD1306_WHITE);
  display.drawLine(68, 46, 71, 33, SSD1306_WHITE);
  display.drawLine(71, 33, 89, 33, SSD1306_WHITE);
  display.drawLine(89, 33, 92, 46, SSD1306_WHITE);
  display.drawLine(57, 47, 60, 36, SSD1306_WHITE);
  display.drawLine(60, 36, 68, 36, SSD1306_WHITE);
  display.drawLine(68, 36, 71, 47, SSD1306_WHITE);
}

void drawFootball() {
  display.drawRoundRect(38, 13, 52, 30, 14, SSD1306_WHITE);
  display.drawLine(52, 16, 52, 40, SSD1306_WHITE);
  display.drawLine(76, 16, 76, 40, SSD1306_WHITE);
  display.drawLine(52, 28, 76, 28, SSD1306_WHITE);
  display.drawLine(60, 24, 60, 32, SSD1306_WHITE);
  display.drawLine(64, 24, 64, 32, SSD1306_WHITE);
  display.drawLine(68, 24, 68, 32, SSD1306_WHITE);
}

void drawGlass() {
  display.drawLine(48, 9, 80, 9, SSD1306_WHITE);
  display.drawLine(51, 10, 56, 44, SSD1306_WHITE);
  display.drawLine(77, 10, 72, 44, SSD1306_WHITE);
  display.drawLine(56, 44, 72, 44, SSD1306_WHITE);
  display.drawLine(54, 30, 74, 30, SSD1306_WHITE);
  display.drawLine(58, 48, 70, 48, SSD1306_WHITE);
  display.drawLine(64, 44, 64, 48, SSD1306_WHITE);
}

void drawFish() {
  display.drawRoundRect(42, 17, 43, 26, 12, SSD1306_WHITE);
  display.fillTriangle(43, 30, 31, 20, 31, 40, SSD1306_WHITE);
  display.drawTriangle(60, 18, 67, 8, 74, 18, SSD1306_WHITE);
  display.drawTriangle(60, 42, 67, 50, 74, 42, SSD1306_WHITE);
  display.fillCircle(75, 26, 2, SSD1306_WHITE);
  display.drawLine(68, 22, 68, 38, SSD1306_WHITE);
  display.drawLine(63, 23, 63, 37, SSD1306_WHITE);
}

struct Picture {
  const char* name;
  void (*draw)();
};

const Picture pictures[] = {
    {"SUN", drawSun},       {"HOUSE", drawHouse},   {"FLOWER", drawFlower},
    {"FROG", drawFrog},     {"DOG", drawDog},       {"COW", drawCow},
    {"HEART", drawHeart},   {"BIRDS", drawBirds},   {"CAR", drawCar},
    {"GIRL", drawGirl},     {"FAMILY", drawFamily}, {"FOOTBALL", drawFootball},
    {"GLASS", drawGlass},   {"FISH", drawFish},
};

bool wasPressed() {
  const bool reading = digitalRead(PIN_BUTTON);
  const uint32_t now = millis();
  bool pressed = false;

  if (reading != rawButtonState) {
    rawButtonState = reading;
    buttonChangedAt = now;
  }
  if (now - buttonChangedAt >= 30 && stableButtonState != rawButtonState) {
    stableButtonState = rawButtonState;
    pressed = stableButtonState == LOW;
  }
  return pressed;
}

void showPicture() {
  const size_t index = random(sizeof(pictures) / sizeof(pictures[0]));
  display.clearDisplay();
  pictures[index].draw();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 55);
  display.print(pictures[index].name);
  display.display();
  Serial.printf("Picture: %s\n", pictures[index].name);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Wire.begin(PIN_SDA, PIN_SCL);
  randomSeed(esp_random());

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
    while (true) delay(1000);
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(25, 24);
  display.println("PICTURE PICKER");
  display.setCursor(25, 40);
  display.println("Press the button");
  display.display();
  Serial.println("Picture picker ready");
}

void loop() {
  if (wasPressed()) showPicture();
  delay(5);
}