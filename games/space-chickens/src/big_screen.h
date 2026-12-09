#pragma once

// Big screen link for ESP32 single-button kit games.
//
// Lets bigscreen/bigscreen.py on a computer show this game in colour at full
// resolution and send it controls, over the USB serial port. The game describes
// itself once ("info") and reports what is happening on every frame ("state"),
// both as JSON text, and the computer draws the picture with the game's
// bigscreen/view.js. The computer can also ask for copies of the kit's own screen.
//
// Computer to kit: COMMAND_PREFIX and one character ('P', 'Y' and 'y' are followed by one more byte).
// Kit to computer: 0xA5 0x5A, type, 16-bit length, payload, 16-bit Fletcher checksum.
// The port runs at NORMAL_BAUD until a computer starts the link, and returns to
// it when the computer has sent nothing for QUIET_MS.

#include <Arduino.h>
#include <stdarg.h>

class BigScreenLink {
 public:
  static constexpr uint32_t NORMAL_BAUD = 115200;

  // One JSON message, built with printf. A message that does not fit is not sent.
  class Message {
   public:
    __attribute__((format(printf, 2, 3))) void printf(const char *format, ...) {
      if (overflowed_) return;
      va_list arguments;
      va_start(arguments, format);
      const int written = vsnprintf(text_ + length_, sizeof(text_) - length_, format, arguments);
      va_end(arguments);
      if (written < 0 || static_cast<size_t>(written) >= sizeof(text_) - length_) {
        overflowed_ = true;
      } else {
        length_ += written;
      }
    }

   private:
    friend class BigScreenLink;
    char text_[1536];
    size_t length_ = 0;
    bool overflowed_ = false;
  };

  using DescribeFn = void (*)(Message &);
  using ByteFn = void (*)(int);

  // Call first in setup(), in place of Serial.begin(). `describe` adds the game's
  // fixed facts to the info message, each written as ,"name":value
  void begin(const char *game, unsigned version, DescribeFn describe) {
    game_ = game;
    version_ = version;
    describe_ = describe;
    // Room for a state and a copy of the screen, so that sending never holds the game up.
    Serial.setTxBufferSize(4096);
    Serial.begin(NORMAL_BAUD);
  }

  // Call on every pass of loop(). Bytes that are not link commands go to `other`.
  void poll(ByteFn other = nullptr) {
    while (Serial.available()) {
      const int value = Serial.read();
      if (awaiting_) {
        const char command = awaiting_;
        awaiting_ = 0;
        if (command == 'P') {
          pointer_ = value;
          pointed_ = true;
        } else if (command == 'Y') {
          keyDown(static_cast<char>(value));
        } else {
          keyUp(static_cast<char>(value));
        }
        heardAt_ = millis();
      } else if (commandNext_) {
        commandNext_ = false;
        handle(value);
      } else if (value == COMMAND_PREFIX) {
        commandNext_ = true;
      } else if (other) {
        other(value);
      }
    }
    if (linked_ && millis() - heardAt_ > QUIET_MS) stop();
  }

  bool linked() const { return linked_; }

  // Starts this frame's state message. Add members written as ,"name":value
  // and then call sendState().
  Message &state() {
    message_.length_ = 0;
    message_.overflowed_ = false;
    message_.printf("{\"t\":%lu", static_cast<unsigned long>(millis()));
    return message_;
  }

  void sendState() {
    if (!linked_) return;
    message_.printf("}");
    sendMessage('S');
  }

  // Sends a copy of the kit's screen if the computer asked for one. Call it after
  // sendState(): when the port cannot keep up, it is the copy that is left out.
  void sendPixels(const uint8_t *pixels, size_t size) {
    if (!linked_ || !(streamPixels_ || grabPixels_)) return;
    if (send('F', pixels, size)) grabPixels_ = false;
  }

  // Controls held on the computer. The button stands for the kit's button; the
  // steering keys are extra, for games that can use them.
  bool buttonDown() const { return button_; }
  int steer() const { return (right_ ? 1 : 0) - (left_ ? 1 : 0); }

  // True once for each time the computer pressed the button.
  bool takePress() {
    const bool pressed = pressed_;
    pressed_ = false;
    return pressed;
  }

  // -1 or 1 once after the left or right steering key went down, otherwise 0.
  int takeSteer() {
    const int steered = steered_;
    steered_ = 0;
    return steered;
  }

  // Where the computer's mouse is across the picture, from 0 at the left edge to
  // 255 at the right, or -1 while it has not been moved. Only games whose info
  // has "pointer":1 are sent it.
  int pointer() const { return pointer_; }

  // True once after the mouse moved.
  bool takePointed() {
    const bool pointed = pointed_;
    pointed_ = false;
    return pointed;
  }

  // Whether a key is held on the computer's keyboard. Only the keys that the
  // game's facts name, as in "keys":"asdw", are sent.
  bool keyHeld(char key) const {
    for (const char held : heldKeys_) {
      if (held == key) return true;
    }
    return false;
  }

  // The next key that went down, oldest first, or 0 when there is none.
  char takeKey() {
    if (keyTail_ == keyHead_) return 0;
    const char key = keyQueue_[keyTail_];
    keyTail_ = (keyTail_ + 1) % sizeof(keyQueue_);
    return key;
  }

 private:
  static constexpr uint8_t COMMAND_PREFIX = 0x02;
  static constexpr uint32_t QUIET_MS = 3000;

  void handle(int command) {
    if (command == '4' || command == '9') {
      const unsigned long baud = command == '9' ? 921600UL : 460800UL;
      Serial.printf("BIGSCREEN %lu %s %u\n", baud, game_, version_);
      Serial.flush();
      Serial.updateBaudRate(baud);
      linked_ = true;
      heardAt_ = millis();
      return;
    }
    if (!linked_) return;
    switch (command) {
      case 'K':
        break;
      case 'I':
        sendInfo();
        break;
      case 'F':
        streamPixels_ = true;
        break;
      case 'f':
        streamPixels_ = false;
        break;
      case 'G':
        grabPixels_ = true;
        break;
      case 'D':
        button_ = pressed_ = true;
        break;
      case 'U':
        button_ = false;
        break;
      case 'L':
        left_ = true;
        steered_ = -1;
        break;
      case 'l':
        left_ = false;
        break;
      case 'R':
        right_ = true;
        steered_ = 1;
        break;
      case 'r':
        right_ = false;
        break;
      case 'P':
      case 'Y':
      case 'y':
        // The next byte is the mouse position, or the key that went down or up.
        awaiting_ = static_cast<char>(command);
        break;
      case 'X':
        stop();
        return;
      default:
        return;
    }
    heardAt_ = millis();
  }

  void keyDown(char key) {
    char *slot = nullptr;
    for (char &held : heldKeys_) {
      // The keyboard repeats a key that stays down.
      if (held == key) return;
      if (!held && !slot) slot = &held;
    }
    if (slot) *slot = key;
    const uint8_t next = (keyHead_ + 1) % sizeof(keyQueue_);
    if (next == keyTail_) return;
    keyQueue_[keyHead_] = key;
    keyHead_ = next;
  }

  void keyUp(char key) {
    for (char &held : heldKeys_) {
      if (held == key) held = 0;
    }
  }

  void stop() {
    if (!linked_) return;
    linked_ = false;
    button_ = pressed_ = left_ = right_ = streamPixels_ = grabPixels_ = pointed_ = false;
    steered_ = 0;
    pointer_ = -1;
    awaiting_ = 0;
    keyHead_ = keyTail_ = 0;
    memset(heldKeys_, 0, sizeof(heldKeys_));
    Serial.flush();
    Serial.updateBaudRate(NORMAL_BAUD);
  }

  void sendInfo() {
    message_.length_ = 0;
    message_.overflowed_ = false;
    message_.printf("{\"game\":\"%s\",\"v\":%u", game_, version_);
    if (describe_) describe_(message_);
    message_.printf("}");
    sendMessage('I');
  }

  void sendMessage(char type) {
    if (message_.overflowed_) return;
    send(type, reinterpret_cast<const uint8_t *>(message_.text_), message_.length_);
  }

  // Sends one packet, unless the port is still busy with earlier ones.
  bool send(char type, const uint8_t *payload, size_t size) {
    if (Serial.availableForWrite() < static_cast<int>(size + 7)) return false;
    const uint8_t header[] = {0xA5, 0x5A, static_cast<uint8_t>(type), static_cast<uint8_t>(size & 0xFF),
                              static_cast<uint8_t>(size >> 8)};
    uint16_t first = 0;
    uint16_t second = 0;
    const auto add = [&first, &second](const uint8_t *bytes, size_t count) {
      for (size_t i = 0; i < count; ++i) {
        first = (first + bytes[i]) % 255;
        second = (second + first) % 255;
      }
    };
    add(header + 2, 3);
    add(payload, size);
    const uint8_t check[] = {static_cast<uint8_t>(first), static_cast<uint8_t>(second)};
    Serial.write(header, sizeof(header));
    Serial.write(payload, size);
    Serial.write(check, sizeof(check));
    return true;
  }

  const char *game_ = "";
  unsigned version_ = 0;
  DescribeFn describe_ = nullptr;
  Message message_;
  bool linked_ = false;
  bool commandNext_ = false;
  bool streamPixels_ = false;
  bool grabPixels_ = false;
  bool button_ = false;
  bool pressed_ = false;
  bool left_ = false;
  bool right_ = false;
  int8_t steered_ = 0;
  char awaiting_ = 0;  // the command whose value is the next byte
  char heldKeys_[8] = {};
  char keyQueue_[8] = {};
  uint8_t keyHead_ = 0;
  uint8_t keyTail_ = 0;
  bool pointed_ = false;
  int16_t pointer_ = -1;
  uint32_t heardAt_ = 0;
};
