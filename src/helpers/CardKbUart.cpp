#include "CardKbUart.h"

#ifdef CARDKB_UART

#include <Wire.h>

namespace {

// key_id = row * 11 + column; columns: normal, shift, sym, fn
const uint8_t KEY_MAP[43][4] = {
    {'1', '1', '!', 27},   // 0: 1 (Fn+1 = Esc)
    {'2', '2', '@', 128},  // 1: 2
    {'3', '3', '#', 129},  // 2: 3
    {'4', '4', '$', 130},  // 3: 4
    {'5', '5', '%', 131},  // 4: 5
    {'6', '6', '^', 132},  // 5: 6
    {'7', '7', '&', 133},  // 6: 7
    {'8', '8', '*', 134},  // 7: 8
    {'9', '9', '(', 135},  // 8: 9
    {'0', '0', ')', 136},  // 9: 0
    {0, 0, 0, 0},          // 10: no key
    {'q', 'Q', '~', 137},  // 11: q
    {'w', 'W', '`', 138},  // 12: w
    {'e', 'E', '?', 139},  // 13: e
    {'r', 'R', '\\', 140}, // 14: r
    {'t', 'T', '/', 141},  // 15: t
    {'y', 'Y', '|', 142},  // 16: y
    {'u', 'U', '_', 143},  // 17: u
    {'i', 'I', '-', 144},  // 18: i
    {'o', 'O', '+', 145},  // 19: o
    {'p', 'P', '=', 146},  // 20: p
    {0x08, 0x08, 0x08, 0x08}, // 21: delete
    {0, 0, 0, 0},          // 22: Aa
    {'a', 'A', '{', 148},  // 23: a
    {'s', 'S', '}', 149},  // 24: s
    {'d', 'D', '^', 181},  // 25: d (Fn+D = up)
    {'f', 'F', '[', 150},  // 26: f
    {'g', 'G', ']', 151},  // 27: g
    {'h', 'H', '"', 152},  // 28: h
    {'j', 'J', '\'', 153}, // 29: j
    {'k', 'K', ';', 154},  // 30: k
    {'l', 'L', ':', 155},  // 31: l
    {0x0A, 0x0A, 0x0A, 0x0A}, // 32: enter
    {0, 0, 0, 0},          // 33: fn
    {0, 0, 0, 0},          // 34: sym
    {'z', 'Z', 'z', 180},  // 35: z (Fn+Z = left)
    {'x', 'X', 'x', 182},  // 36: x (Fn+X = down)
    {'c', 'C', 'c', 183},  // 37: c (Fn+C = right)
    {'v', 'V', '<', 157},  // 38: v
    {'b', 'B', '>', 158},  // 39: b
    {'n', 'N', ',', 159},  // 40: n
    {'m', 'M', '.', 160},  // 41: m
    {' ', ' ', ' ', 161},  // 42: space
};

constexpr uint8_t KEY_AA = 22;
constexpr uint8_t KEY_ENTER = 32;
constexpr uint8_t KEY_FN = 33;
constexpr uint8_t KEY_SYM = 34;
constexpr uint8_t KEY_COUNT = 43;

constexpr uint8_t FRAME_HEADER = 0xAA;
constexpr uint8_t FRAME_LEN = 0x03;
constexpr uint8_t STATE_PRESS = 0x01;
constexpr uint8_t STATE_RELEASE = 0x02;

} // namespace

uint8_t CardKbUart::Detector::edge(bool pressed, uint32_t now) {
  switch (state) {
    case 0: // idle
      if (pressed) {
        repeat = 1;
        t0 = now;
        state = 1;
        return EV_PRESS_DOWN;
      }
      return EV_NONE;
    case 1: // down
      if (!pressed) {
        t0 = now;
        state = 2;
        return EV_PRESS_UP;
      }
      return EV_NONE;
    case 2: // waiting for release/repeat timeout
      if (pressed) {
        repeat++;
        t0 = now;
        state = 3;
        return EV_PRESS_DOWN;
      }
      return EV_NONE;
    case 3: // repeat down
      if (!pressed) {
        t0 = now;
        state = 2;
        return EV_PRESS_UP;
      }
      return EV_NONE;
    case 4: // long hold
      if (!pressed) {
        state = 0;
        return EV_LONG_PRESS_UP;
      }
      return EV_NONE;
  }
  return EV_NONE;
}

uint8_t CardKbUart::Detector::poll(uint32_t now) {
  switch (state) {
    case 1:
      if (now - t0 >= 400) {
        state = 4;
        return EV_LONG_PRESS_START;
      }
      return EV_NONE;
    case 2:
      if (now - t0 > 200) {
        uint8_t r = repeat;
        repeat = 0;
        state = 0;
        if (r == 1) return EV_SINGLE_CLICK;
        if (r == 2) return EV_DOUBLE_CLICK;
        return EV_NONE;
      }
      return EV_NONE;
    default:
      return EV_NONE;
  }
}

CardKbUart::CardKbUart()
    : _q_head(0), _q_tail(0), _begun(false), _i2c_mode(false), _last_i2c_poll(0), _any_key(false),
      _sym_held(false), _sym_mode(false), _fn(false),
      _caps_one_time(false), _caps_lock(false), _caps_hold(false),
      _fn_down_ms(0), _fn_long_sent(false), _fn_combo(false) {
  for (uint8_t i = 0; i < 2; i++) {
    _parsers[i].len = 0;
  }
  memset(_down, 0, sizeof(_down));
}

void CardKbUart::begin() {
  _q_head = _q_tail = 0;
  memset(_down, 0, sizeof(_down));
  _parsers[0].len = _parsers[1].len = 0;
  _sym_det = Detector();
  _caps_det = Detector();
  _sym_held = _sym_mode = _fn = false;
  _caps_one_time = _caps_lock = _caps_hold = false;
  _fn_down_ms = 0;
  _fn_long_sent = false;
  _fn_combo = false;
  _i2c_mode = false;
  _last_i2c_poll = 0;
  _any_key = false;

  // Pins GPIO1/GPIO2 are the board's I2C connector. An original CardKB (I2C,
  // address 0x5F) may be attached there; detect it first. If it is not present,
  // release I2C and use the same pins as UART RX for CardKB2 UART frames.
  Wire.beginTransmission(0x5F);
  if (Wire.endTransmission() == 0) {
    _i2c_mode = true;
    _begun = true;
    return;
  }
  Wire.end();

  Serial1.setRxBufferSize(256);
  Serial1.begin(CARDKB_UART_BAUD, SERIAL_8N1, CARDKB_UART_RX1, -1);
  Serial2.setRxBufferSize(256);
  Serial2.begin(CARDKB_UART_BAUD, SERIAL_8N1, CARDKB_UART_RX2, -1);

  _begun = true;
}

void CardKbUart::push(uint8_t ch) {
  uint8_t next = (_q_head + 1) % sizeof(_queue);
  if (next == _q_tail) return; // queue full
  _queue[_q_head] = ch;
  _q_head = next;
}

void CardKbUart::consumeCapsOneShot() {
  if (_caps_one_time && !_caps_lock && !_caps_hold) _caps_one_time = false;
}

void CardKbUart::symEdge(bool pressed, uint32_t now) {
  _sym_held = pressed;
  _sym_det.edge(pressed, now);
}

void CardKbUart::capsEdge(bool pressed, uint32_t now) {
  uint8_t ev = _caps_det.edge(pressed, now);
  if (pressed) {
    if (ev == EV_PRESS_DOWN && !_caps_lock) _caps_hold = true;
  } else {
    if ((ev == EV_PRESS_UP || ev == EV_LONG_PRESS_UP) && !_caps_lock) _caps_hold = false;
  }
}

void CardKbUart::modPoll(uint32_t now) {
  uint8_t sev = _sym_det.poll(now);
  if (sev == EV_SINGLE_CLICK) _sym_mode = !_sym_mode;

  uint8_t cev = _caps_det.poll(now);
  if (cev == EV_SINGLE_CLICK) {
    if (_caps_lock) {
      _caps_lock = false;
      _caps_one_time = false;
    } else {
      _caps_one_time = true;
    }
  } else if (cev == EV_DOUBLE_CLICK) {
    _caps_lock = !_caps_lock;
    _caps_one_time = false;
  }
}

void CardKbUart::handleFrame(uint8_t key, uint8_t state, uint32_t now) {
  if (key >= KEY_COUNT) return;
  bool pressed = (state == STATE_PRESS);

  if (pressed) {
    if (_down[key]) return; // ignore firmware auto-repeat frames
    _down[key] = true;
    _any_key = true;

    if (key == KEY_AA) {
      capsEdge(true, now);
    } else if (key == KEY_SYM) {
      symEdge(true, now);
    } else if (key == KEY_FN) {
      _fn = true;
      _fn_down_ms = now;
      _fn_long_sent = false;
      _fn_combo = false;
    } else {
      if (_fn) _fn_combo = true;
      uint8_t ch;
      if (_fn) {
        ch = KEY_MAP[key][3];
      } else if (symActive()) {
        ch = KEY_MAP[key][2];
      } else {
        ch = KEY_MAP[key][capsActive() ? 1 : 0];
      }
      if (ch) {
        push(ch);
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')) {
          consumeCapsOneShot();
        }
      }
    }
  } else {
    _down[key] = false;
    if (key == KEY_AA) {
      capsEdge(false, now);
    } else if (key == KEY_SYM) {
      symEdge(false, now);
    } else if (key == KEY_FN) {
      _fn = false;
      _fn_long_sent = false;
      _fn_combo = false;
    }
  }
}

void CardKbUart::feed(uint8_t b, Parser& p) {
  if (p.len == 0) {
    if (b == FRAME_HEADER) {
      p.buf[0] = b;
      p.len = 1;
    }
    return;
  }

  p.buf[p.len++] = b;
  if (p.len < 5) return;

  uint8_t sum = (uint8_t)(p.buf[1] + p.buf[2] + p.buf[3]);
  bool valid = p.buf[0] == FRAME_HEADER && p.buf[1] == FRAME_LEN &&
               (p.buf[3] == STATE_PRESS || p.buf[3] == STATE_RELEASE) &&
               p.buf[4] == sum;
  if (valid) {
    handleFrame(p.buf[2], p.buf[3], millis());
    p.len = 0;
    return;
  }

  // Invalid frame: resync to the next possible header byte.
  uint8_t idx = 1;
  while (idx < 5 && p.buf[idx] != FRAME_HEADER) idx++;
  if (idx < 5) {
    uint8_t n = 0;
    for (uint8_t i = idx; i < 5; i++) p.buf[n++] = p.buf[i];
    p.len = n;
  } else {
    p.len = 0;
  }
}

int CardKbUart::poll() {
  if (!_begun) return 0;

  uint32_t now = millis();
  if (_i2c_mode) {
    // Original CardKB (I2C, address 0x5F): returns one ASCII key code per press.
    if (now - _last_i2c_poll >= 10) {
      _last_i2c_poll = now;
      Wire.requestFrom((uint8_t)0x5F, (uint8_t)1);
      while (Wire.available() > 0) {
        uint8_t ch = (uint8_t)Wire.read();
        if (ch != 0 && ch != 0xFF) {
          _any_key = true;
          push(ch);
        }
      }
    }
  } else {
    while (Serial1.available() > 0) {
      feed((uint8_t)Serial1.read(), _parsers[0]);
    }
    while (Serial2.available() > 0) {
      feed((uint8_t)Serial2.read(), _parsers[1]);
    }
    if (_fn && !_fn_long_sent && !_fn_combo &&
        (uint32_t)(now - _fn_down_ms) >= CARDKB_FN_LONG_PRESS_MS) {
      _fn_long_sent = true;
      push(CARDKB_KEY_FN_LONG);
    }
    modPoll(now);
  }

  if (_q_head == _q_tail) return 0;
  uint8_t ch = _queue[_q_tail];
  _q_tail = (_q_tail + 1) % sizeof(_queue);
  return ch;
}

bool CardKbUart::takeAnyKey() {
  bool v = _any_key;
  _any_key = false;
  return v;
}

#endif // CARDKB_UART
