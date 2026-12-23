#pragma once

#include <Arduino.h>

#ifdef CARDKB_UART

#ifndef CARDKB_UART_RX1
  #define CARDKB_UART_RX1 1
#endif
#ifndef CARDKB_UART_RX2
  #define CARDKB_UART_RX2 2
#endif
#ifndef CARDKB_UART_BAUD
  #define CARDKB_UART_BAUD 115200
#endif
#ifndef CARDKB_FN_LONG_PRESS_MS
  #define CARDKB_FN_LONG_PRESS_MS 1200
#endif
// Special character returned when Fn is held alone for a long time.
#define CARDKB_KEY_FN_LONG 0x01

// Receiver for M5Stack CardKB2 in UART mode (115200 8N1, 5-byte key frames).
// Listens on both candidate GPIOs, so the TX/RX orientation of the cable does
// not matter.
class CardKbUart {
public:
  CardKbUart();

  void begin();
  // Returns next character: printable ASCII, '\b', '\n' (Enter) or 0x1B (Esc).
  // Returns 0 when no key is available.
  int poll();
  // True if any key was pressed since the previous call (including modifiers/arrows).
  bool takeAnyKey();

private:
  enum Event : uint8_t {
    EV_NONE = 0,
    EV_PRESS_DOWN,
    EV_PRESS_UP,
    EV_SINGLE_CLICK,
    EV_DOUBLE_CLICK,
    EV_LONG_PRESS_START,
    EV_LONG_PRESS_UP,
  };

  // Click/long-press detector matching the CardKB2 firmware timing.
  struct Detector {
    uint8_t state = 0;   // 0 idle, 1 down, 2 wait release, 3 repeat down, 4 long hold
    uint8_t repeat = 0;
    uint32_t t0 = 0;

    uint8_t edge(bool pressed, uint32_t now);
    uint8_t poll(uint32_t now);
  };

  struct Parser {
    uint8_t buf[5];
    uint8_t len;
  };

  Parser _parsers[2];
  uint8_t _queue[32];
  uint8_t _q_head;
  uint8_t _q_tail;
  bool _down[43];
  bool _begun;
  bool _i2c_mode;
  uint32_t _last_i2c_poll;
  bool _any_key;

  Detector _sym_det;
  Detector _caps_det;
  bool _sym_held;
  bool _sym_mode;
  bool _fn;
  bool _caps_one_time;
  bool _caps_lock;
  bool _caps_hold;
  uint32_t _fn_down_ms;
  bool _fn_long_sent;
  bool _fn_combo;

  void feed(uint8_t b, Parser& p);
  void handleFrame(uint8_t key, uint8_t state, uint32_t now);
  void symEdge(bool pressed, uint32_t now);
  void capsEdge(bool pressed, uint32_t now);
  void modPoll(uint32_t now);
  bool symActive() const { return _sym_mode || _sym_held; }
  bool capsActive() const { return _caps_one_time || _caps_lock || _caps_hold; }
  void consumeCapsOneShot();
  void push(uint8_t ch);
};

#endif
