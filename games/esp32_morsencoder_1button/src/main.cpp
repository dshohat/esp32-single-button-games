#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>

// Press to reveal a random word, then key it in Morse: short press = dot, long press = dash.
static constexpr uint8_t PIN_BUTTON = 4;
static constexpr uint8_t PIN_BUZZER = 23;
static constexpr uint8_t PIN_SDA = 21;
static constexpr uint8_t PIN_SCL = 22;
static constexpr uint8_t OLED_WIDTH = 128;
static constexpr uint8_t OLED_HEIGHT = 64;
static constexpr uint16_t TONE_HZ = 700;
static constexpr uint32_t DASH_THRESHOLD_MS = 250;
static constexpr uint32_t LETTER_GAP_MS = 800;
static constexpr uint32_t RESULT_MS = 3000;

static const char* WORDS[] = {"SOS", "HI",  "CAT", "DOG", "SUN", "TEA",  "MAP",  "RED", "SKY",
                              "BOX", "FUN", "YES", "NO",  "ESP", "CODE", "BEEP", "KEY", "HAM"};
static constexpr size_t WORD_COUNT = sizeof(WORDS) / sizeof(WORDS[0]);

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

const char* morseFor(char c) {
  static const char* LETTERS[] = {".-",   "-...", "-.-.", "-..",  ".",   "..-.", "--.",
                                  "....", "..",   ".---", "-.-",  ".-..", "--",  "-.",
                                  "---",  ".--.", "--.-", ".-.",  "...", "-",    "..-",
                                  "...-", ".--",  "-..-", "-.--", "--.."};
  static const char* DIGITS[] = {"-----", ".----", "..---", "...--", "....-",
                                 ".....", "-....", "--...", "---..", "----."};
  if (c >= 'A' && c <= 'Z') return LETTERS[c - 'A'];
  if (c >= '0' && c <= '9') return DIGITS[c - '0'];
  switch (c) {
    case '.': return ".-.-.-";
    case ',': return "--..--";
    case '?': return "..--..";
    case '!': return "-.-.--";
    case '/': return "-..-.";
    default: return nullptr;
  }
}

enum class State { Ready, Keying, Result };
enum class ButtonEvent { None, Pressed, Released };

State state = State::Ready;
const char* target = "";
size_t letterIndex = 0;
String keyed;
bool keyDown = false;
uint32_t keyDownAt = 0;
uint32_t lastReleaseAt = 0;
uint32_t roundStartedAt = 0;
uint32_t resultUntil = 0;

bool rawButtonState = HIGH;
bool stableButtonState = HIGH;
uint32_t buttonChangedAt = 0;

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

void beep(uint16_t frequency, uint16_t durationMs) {
  setTone(frequency);
  delay(durationMs);
  setTone(0);
}

ButtonEvent readButton() {
  const bool reading = digitalRead(PIN_BUTTON);
  const uint32_t now = millis();
  if (reading != rawButtonState) {
    rawButtonState = reading;
    buttonChangedAt = now;
  }
  if (now - buttonChangedAt >= 30 && stableButtonState != rawButtonState) {
    stableButtonState = rawButtonState;
    return stableButtonState == LOW ? ButtonEvent::Pressed : ButtonEvent::Released;
  }
  return ButtonEvent::None;
}

void drawReady() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(0, 8);
  display.println("MORSE");
  display.setTextSize(1);
  display.setCursor(0, 34);
  display.println("Press for a word");
  display.setCursor(0, 46);
  display.println("short=dot long=dash");
  display.display();
}

void drawKeying() {
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(0, 0);
  for (size_t i = 0; target[i] != '\0'; i++) {
    // Completed letters are drawn inverted.
    const bool done = i < letterIndex;
    display.setTextColor(done ? SSD1306_BLACK : SSD1306_WHITE, done ? SSD1306_WHITE : SSD1306_BLACK);
    display.print(target[i]);
  }
  display.setTextColor(SSD1306_WHITE, SSD1306_BLACK);
  display.setTextSize(1);
  display.setCursor(0, 24);
  display.printf("Hint %c: %s", target[letterIndex], morseFor(target[letterIndex]));
  display.setTextSize(3);
  display.setCursor(0, 38);
  display.print(keyed);
  display.display();
}

void drawResult(const char* title, const char* detail) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(0, 8);
  display.println(title);
  display.setTextSize(1);
  display.setCursor(0, 36);
  display.println(detail);
  display.display();
}

void startRound(uint32_t now) {
  target = WORDS[random(WORD_COUNT)];
  letterIndex = 0;
  keyed = "";
  keyDown = false;
  roundStartedAt = now;
  state = State::Keying;
  Serial.printf("New word: %s\n", target);
  drawKeying();
}

void finishRound(bool success, uint32_t now) {
  setTone(0);
  keyDown = false;
  state = State::Result;
  char detail[48];
  if (success) {
    snprintf(detail, sizeof(detail), "%s in %.1f s", target, (now - roundStartedAt) / 1000.0f);
    drawResult("CORRECT!", detail);
    beep(880, 100);
    beep(1320, 150);
  } else {
    snprintf(detail, sizeof(detail), "%c is %s\nyou sent %s", target[letterIndex],
             morseFor(target[letterIndex]), keyed.c_str());
    drawResult("WRONG", detail);
    beep(200, 400);
  }
  Serial.printf("%s: %s\n", success ? "Correct" : "Wrong", detail);
  resultUntil = millis() + RESULT_MS;
}

void checkLetter(uint32_t now) {
  if (keyed != morseFor(target[letterIndex])) {
    finishRound(false, now);
    return;
  }
  letterIndex++;
  keyed = "";
  if (target[letterIndex] == '\0') finishRound(true, now);
  else drawKeying();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  initBuzzer();
  setTone(0);
  Wire.begin(PIN_SDA, PIN_SCL);
  randomSeed(esp_random());

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C) &&
      !display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED not found at 0x3C or 0x3D");
  }
  Serial.println("Morse game ready");
  drawReady();
}

void loop() {
  const uint32_t now = millis();
  const ButtonEvent event = readButton();

  switch (state) {
    case State::Ready:
      if (event == ButtonEvent::Pressed) startRound(now);
      break;

    case State::Keying:
      if (event == ButtonEvent::Pressed) {
        keyDown = true;
        keyDownAt = now;
        setTone(TONE_HZ);
      } else if (event == ButtonEvent::Released && keyDown) {
        keyDown = false;
        setTone(0);
        keyed += (now - keyDownAt) < DASH_THRESHOLD_MS ? '.' : '-';
        lastReleaseAt = now;
        if (keyed.length() > strlen(morseFor(target[letterIndex]))) finishRound(false, now);
        else drawKeying();
      } else if (!keyDown && keyed.length() > 0 && now - lastReleaseAt >= LETTER_GAP_MS) {
        checkLetter(now);
      }
      break;

    case State::Result:
      if (event == ButtonEvent::Pressed || static_cast<int32_t>(now - resultUntil) >= 0) {
        state = State::Ready;
        drawReady();
      }
      break;
  }

  delay(2);
}
