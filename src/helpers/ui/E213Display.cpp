#include "E213Display.h"
#include "E213DisplayFont.h"

#include "../../MeshCore.h"

// Color scheme
ColorVal UIColor::window_bkg = WHITE;
ColorVal UIColor::title_bkg = WHITE;
ColorVal UIColor::title_txt = BLACK;
ColorVal UIColor::primary_txt = BLACK;
ColorVal UIColor::secondary_txt = BLACK;
ColorVal UIColor::warning_txt = BLACK;
ColorVal UIColor::popup_bkg = WHITE;
ColorVal UIColor::popup_txt = BLACK;
ColorVal UIColor::corp_blue = BLACK;

static const E213Glyph* findGlyph(uint32_t cp) {
  size_t lo = 0;
  size_t hi = sizeof(E213_GLYPHS) / sizeof(E213_GLYPHS[0]);
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    uint32_t mid_cp = E213_GLYPHS[mid].cp;
    if (mid_cp == cp) return &E213_GLYPHS[mid];
    if (mid_cp < cp) lo = mid + 1;
    else hi = mid;
  }
  return nullptr;
}

static uint8_t decodeUtf8(const char *s, uint32_t &cp) {
  const uint8_t *p = (const uint8_t *)s;
  uint8_t c = p[0];
  if (c < 0x80) {
    cp = c;
    return 1;
  }
  if ((c & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
    cp = ((uint32_t)(c & 0x1F) << 6) | (p[1] & 0x3F);
    if (cp >= 0x80) return 2;
  } else if ((c & 0xF0) == 0xE0 &&
             (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
    cp = ((uint32_t)(c & 0x0F) << 12) |
         ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    if (cp >= 0x800) return 3;
  } else if ((c & 0xF8) == 0xF0 &&
             (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 &&
             (p[3] & 0xC0) == 0x80) {
    cp = ((uint32_t)(c & 0x07) << 18) |
         ((uint32_t)(p[1] & 0x3F) << 12) |
         ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
    if (cp >= 0x10000 && cp <= 0x10FFFF) return 4;
  }
  cp = c;  // Invalid UTF-8: treat as a single legacy byte.
  return 1;
}

static void drawGlyph(BaseDisplay *display, int x, int y, const uint8_t cols[5], int sz, ColorVal color) {
  for (int col = 0; col < 5; col++) {
    uint8_t bits = cols[col];
    for (int row = 0; row < 8; row++) {
      if (bits & (1u << row)) {
        if (sz == 1) {
          display->drawPixel(x + col, y + row, color);
        } else {
          display->fillRect(x + col * sz, y + row * sz, sz, sz, color);
        }
      }
    }
  }
}

BaseDisplay* E213Display::detectEInk()
{
    // Test 1: Logic of BUSY pin

    // Determines controller IC manufacturer
    // Fitipower: busy when LOW
    // Solomon Systech: busy when HIGH

    // Force display BUSY by holding reset pin active
    pinMode(DISP_RST, OUTPUT);
    digitalWrite(DISP_RST, LOW);

    delay(10);

    // Read whether pin is HIGH or LOW while busy
    pinMode(DISP_BUSY, INPUT);
    bool busyLogic = digitalRead(DISP_BUSY);

    // Test complete. Release pin
    pinMode(DISP_RST, INPUT);

    if (busyLogic == LOW) {
#ifdef VISION_MASTER_E213
      return new EInkDisplay_VisionMasterE213 ;
#else
      return new EInkDisplay_WirelessPaperV1_1 ;
#endif
    } else {// busy HIGH
#ifdef VISION_MASTER_E213
      return new EInkDisplay_VisionMasterE213V1_1 ;
#else
      return new EInkDisplay_WirelessPaperV1_1_1 ;
#endif
    }
}

bool E213Display::begin() {
  if (_init) return true;

  powerOn();
  if(display==NULL) {
    display = detectEInk();
  }
  display->begin();
  // Set to landscape mode rotated 180 degrees
  display->setRotation(3);

  _init = true;
  _isOn = true;

  clear();
  display->fastmodeOn(); // Enable fast mode for quicker (partial) updates

  return true;
}

void E213Display::powerOn() {
  if (_periph_power) {
    _periph_power->claim();
  } else {
#ifdef PIN_VEXT_EN
    pinMode(PIN_VEXT_EN, OUTPUT);
#ifdef PIN_VEXT_EN_ACTIVE
    digitalWrite(PIN_VEXT_EN, PIN_VEXT_EN_ACTIVE);
#else
    digitalWrite(PIN_VEXT_EN, LOW); // Active low
#endif
#endif
  }
  delay(50);                      // Allow power to stabilize
}

void E213Display::powerOff() {
  if (_periph_power) {
    _periph_power->release();
  } else {
#ifdef PIN_VEXT_EN
#ifdef PIN_VEXT_EN_ACTIVE
    digitalWrite(PIN_VEXT_EN, !PIN_VEXT_EN_ACTIVE);
#else
    digitalWrite(PIN_VEXT_EN, HIGH); // Turn off power
#endif
#endif
  }
}

void E213Display::turnOn() {
  if (!_init) begin();
  else if (!_isOn) {
    powerOn();
    display->fastmodeOn();  // Reinitialize display controller after power was cut
  }
  _isOn = true;
}

void E213Display::turnOff() {
  if (_isOn) {
    powerOff();
    _isOn = false;
  }
}

void E213Display::clear() {
  display->clear();
}

void E213Display::startFrame(ColorVal bkg) {
  display_crc.reset();

  // Fill screen with white first to ensure clean background
  display->fillRect(0, 0, width(), height(), WHITE);

  if (bkg == 0) {
    // Fill with black if light background requested (inverted for e-ink)
    display->fillRect(0, 0, width(), height(), BLACK);
  }
  _color = UIColor::primary_txt;
  display->setTextColor(_color);
}

void E213Display::setTextSize(int sz) {
  display_crc.update<int>(sz);
  if (sz < 1) sz = 1;
  _textSize = sz;
  // The library handles text size internally
  display->setTextSize(sz);
}

void E213Display::setColor(ColorVal c) {
  _color = c;
  display_crc.update<ColorVal>(c);
  display->setTextColor(_color);
}

void E213Display::setCursor(int x, int y) {
  display_crc.update<int>(x);
  display_crc.update<int>(y);
  _cursorX = x;
  _cursorY = y;
  _lineStartX = x;
  display->setCursor(x, y);
}

void E213Display::print(const char *str) {
  display_crc.update<char>(str, strlen(str));

  int sz = _textSize;
  int charW = 6 * sz;
  int charH = 8 * sz;
  int lineStart = _lineStartX < 0 ? 0 : _lineStartX;

  for (size_t i = 0; str[i] != 0; ) {
    unsigned char c = (unsigned char)str[i];
    if (c < 0x80) {
      if (c == '\n') {
        _cursorX = lineStart;
        _cursorY += charH;
      } else if (c != '\r') {
        if (_cursorX + charW > width() - 1) {
          _cursorX = lineStart;
          _cursorY += charH;
        }
        display->drawChar(_cursorX, _cursorY, c, _color, _color, sz, sz);
        _cursorX += charW;
      }
      i++;
      continue;
    }

    uint32_t cp = 0;
    uint8_t n = decodeUtf8(str + i, cp);
    if (n == 1) {
      // Legacy single-byte character (e.g. CP437 block from translateUTF8ToBlocks)
      if (_cursorX + charW > width() - 1) {
        _cursorX = lineStart;
        _cursorY += charH;
      }
      display->drawChar(_cursorX, _cursorY, c, _color, _color, sz, sz);
      _cursorX += charW;
      i++;
      continue;
    }

    if (_cursorX + charW > width() - 1) {
      _cursorX = lineStart;
      _cursorY += charH;
    }
    const E213Glyph *glyph = findGlyph(cp);
    if (glyph) {
      drawGlyph(display, _cursorX, _cursorY, glyph->cols, sz, _color);
    } else {
      display->drawChar(_cursorX, _cursorY, 0xDB, _color, _color, sz, sz);
    }
    _cursorX += charW;
    i += n;
  }
  display->setCursor(_cursorX, _cursorY);
}

void E213Display::translateUTF8ToBlocks(char *dest, const char *src, size_t dest_size) {
  if (dest == nullptr || dest_size == 0) return;
  size_t j = 0;
  for (size_t i = 0; src[i] != 0; ) {
    unsigned char c = (unsigned char)src[i];
    if (c >= 32 && c <= 126) {
      if (j + 1 >= dest_size) break;
      dest[j++] = (char)c;
      i++;
    } else if (c >= 0x80) {
      uint32_t cp = 0;
      uint8_t n = decodeUtf8(src + i, cp);
      if (n > 1 && findGlyph(cp) != nullptr) {
        if (j + n >= dest_size) break;
        memcpy(dest + j, src + i, n);
        j += n;
      } else {
        if (j + 1 >= dest_size) break;
        dest[j++] = '\xDB';
      }
      i += n;
    } else {
      i++;
    }
  }
  dest[j] = 0;
}

void E213Display::fillRect(int x, int y, int w, int h) {
  display_crc.update<int>(x);
  display_crc.update<int>(y);
  display_crc.update<int>(w);
  display_crc.update<int>(h);
    display->fillRect(x, y, w, h, _color);
}

void E213Display::drawRect(int x, int y, int w, int h) {
  display_crc.update<int>(x);
  display_crc.update<int>(y);
  display_crc.update<int>(w);
  display_crc.update<int>(h);
    display->drawRect(x, y, w, h, _color);
}

void E213Display::drawXbm(int x, int y, const uint8_t *bits, int w, int h) {
  display_crc.update<int>(x);
  display_crc.update<int>(y);
  display_crc.update<int>(w);
  display_crc.update<int>(h);
  display_crc.update<uint8_t>(bits, w * h / 8);

  // Width in bytes for bitmap processing
  uint16_t widthInBytes = (w + 7) / 8;

  // Process the bitmap row by row
  for (int by = 0; by < h; by++) {
    // Scan across the row bit by bit
    for (int bx = 0; bx < w; bx++) {
      // Get the current bit using MSB ordering (like GxEPDDisplay)
      uint16_t byteOffset = (by * widthInBytes) + (bx / 8);
      uint8_t bitMask = 0x80 >> (bx & 7);
      bool bitSet = bits[byteOffset] & bitMask;

      // If the bit is set, draw the pixel
      if (bitSet) {
          display->drawPixel(x + bx, y + by, _color);
      }
    }
  }
}

void E213Display::drawTextEllipsized(int x, int y, int max_width, const char *str) {
  if (str == nullptr) return;

  if (getTextWidth(str) <= max_width) {
    setCursor(x, y);
    print(str);
    return;
  }

  char temp_str[256];
  const char *ellipsis = "...";
  int char_w = 6 * _textSize;
  int limit = max_width - getTextWidth(ellipsis);
  size_t len = strlen(str);
  size_t pos = 0;
  size_t cut = 0;
  int chars = 0;
  int max_chars = 0;

  while (pos < len) {
    unsigned char c = (unsigned char)str[pos];
    uint8_t n;
    if (c < 0x80) {
      n = 1;
      if (c == '\n') {
        if (chars > max_chars) max_chars = chars;
        chars = 0;
      } else if (c != '\r') {
        chars++;
      }
    } else {
      uint32_t cp = 0;
      n = decodeUtf8(str + pos, cp);
      chars++;
    }
    if (chars > max_chars) max_chars = chars;

    size_t next = pos + n;
    if (max_chars * char_w > limit) break;
    if (next > sizeof(temp_str) - 4) break;
    cut = next;
    pos = next;
  }

  memcpy(temp_str, str, cut);
  temp_str[cut] = 0;
  strcat(temp_str, ellipsis);

  setCursor(x, y);
  print(temp_str);
}

uint16_t E213Display::getTextWidth(const char *str) {
  if (str == nullptr) return 0;

  int chars = 0;
  int max_chars = 0;
  for (size_t i = 0; str[i] != 0; ) {
    unsigned char c = (unsigned char)str[i];
    if (c < 0x80) {
      if (c == '\n') {
        if (chars > max_chars) max_chars = chars;
        chars = 0;
      } else if (c != '\r') {
        chars++;
      }
      i++;
    } else {
      uint32_t cp = 0;
      uint8_t n = decodeUtf8(str + i, cp);
      chars++;
      i += n;
    }
  }
  if (chars > max_chars) max_chars = chars;
  return max_chars * 6 * _textSize;
}

void E213Display::endFrame() {
  uint32_t crc = display_crc.finalize();
  if (crc != last_display_crc_value) {
    display->update();
    last_display_crc_value = crc;
  }
}
