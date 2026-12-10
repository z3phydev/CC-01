#include <Arduino.h>
#include <EEPROM.h>
#include <avr/sleep.h>
#include <string.h>

typedef uint32_t u32; typedef int32_t i32;

// hardware map
#define KEY_COLS   5
#define KEY_ROWS   7
#define KEY_COUNT  35
#define ROWA_MASK  (PIN6_bm | PIN7_bm)                                   // PA6, PA7
#define ROWB_MASK  (PIN0_bm | PIN1_bm | PIN2_bm | PIN3_bm | PIN4_bm)     // PB0..PB4
#define LCD_CS_bm   PIN0_bm      // PORTC
#define LCD_RST_bm  PIN1_bm
#define LCD_SCL_bm  PIN2_bm
#define LCD_SID_bm  PIN3_bm
#define LCD_A0_bm   PIN5_bm      // PORTB

// types (all before first function)
struct KeyEvent { uint8_t key; bool pressed; };
struct LcdConfig { uint8_t contrast; uint8_t ratio; bool adcReverse; bool shlReverse; bool bias19; uint8_t colOffset; };
struct Dec { u32 m; int16_t e; bool neg; };
struct Val { Dec d; i32 n; i32 q; bool rat; bool dec; };
struct Box { int16_t w; int8_t a; int8_t d; };
struct Cn   { char nm[4]; char lab[13]; u32 m; int8_t e; };

// LCD config (tuning required)
static LcdConfig lcdCfg = {
  /*contrast*/ 100,
  /*ratio*/ 2,
  /*adcReverse*/ true,
  /*shlReverse*/ false,
  /*bias1/9*/ true,
  /*colOffset*/ 4
};

// tokens
enum {
  T_0 = 0, T_9 = 9, T_DOT = 10, T_ADD, T_SUB, T_MUL, T_DIV, T_NEG, T_LP, T_RP, T_ANS, T_RDOT,
  T_SIN, T_COS, T_TAN, T_ASIN, T_ACOS, T_ATAN, T_FACT, T_PCT,
  O_FRAC, O_MIX, O_SQRT, O_NROOT, O_POW, O_E10, O_GCD, O_LCM,      // reserved token values
  T_SEP, T_END, T_GAP, T_TXT,
  T_CONST = 64                                                     // + constant index
};
enum { E_NONE = 0, E_SYN, E_MATH, E_OVF, E_STK };
enum { F_AUTO = 0, F_DEC, F_FRAC, F_MIX, F_SCI, F_COUNT };

#define S_MUL "\x80"
#define S_DIV "\x81"
#define S_PI  "\x82"
#define S_DEGC "\x84"
#define S_MU  "\x85"
#define S_OHM "\x86"

// font
static const uint8_t font5x7[95 * 5] = {
0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x5F,0x00,0x00, 0x00,0x07,0x00,0x07,0x00, 0x14,0x7F,0x14,0x7F,0x14,
0x24,0x2A,0x7F,0x2A,0x12, 0x23,0x13,0x08,0x64,0x62, 0x36,0x49,0x56,0x20,0x50, 0x00,0x08,0x07,0x03,0x00,
0x00,0x1C,0x22,0x41,0x00, 0x00,0x41,0x22,0x1C,0x00, 0x2A,0x1C,0x7F,0x1C,0x2A, 0x08,0x08,0x3E,0x08,0x08,
0x00,0x80,0x70,0x30,0x00, 0x08,0x08,0x08,0x08,0x08, 0x00,0x00,0x60,0x60,0x00, 0x20,0x10,0x08,0x04,0x02,
0x3E,0x51,0x49,0x45,0x3E, 0x00,0x42,0x7F,0x40,0x00, 0x72,0x49,0x49,0x49,0x46, 0x21,0x41,0x49,0x4D,0x33,
0x18,0x14,0x12,0x7F,0x10, 0x27,0x45,0x45,0x45,0x39, 0x3C,0x4A,0x49,0x49,0x31, 0x41,0x21,0x11,0x09,0x07,
0x36,0x49,0x49,0x49,0x36, 0x46,0x49,0x49,0x29,0x1E, 0x00,0x00,0x14,0x00,0x00, 0x00,0x40,0x34,0x00,0x00,
0x00,0x08,0x14,0x22,0x41, 0x14,0x14,0x14,0x14,0x14, 0x00,0x41,0x22,0x14,0x08, 0x02,0x01,0x59,0x09,0x06,
0x3E,0x41,0x5D,0x59,0x4E, 0x7C,0x12,0x11,0x12,0x7C, 0x7F,0x49,0x49,0x49,0x36, 0x3E,0x41,0x41,0x41,0x22,
0x7F,0x41,0x41,0x41,0x3E, 0x7F,0x49,0x49,0x49,0x41, 0x7F,0x09,0x09,0x09,0x01, 0x3E,0x41,0x41,0x51,0x73,
0x7F,0x08,0x08,0x08,0x7F, 0x00,0x41,0x7F,0x41,0x00, 0x20,0x40,0x41,0x3F,0x01, 0x7F,0x08,0x14,0x22,0x41,
0x7F,0x40,0x40,0x40,0x40, 0x7F,0x02,0x1C,0x02,0x7F, 0x7F,0x04,0x08,0x10,0x7F, 0x3E,0x41,0x41,0x41,0x3E,
0x7F,0x09,0x09,0x09,0x06, 0x3E,0x41,0x51,0x21,0x5E, 0x7F,0x09,0x19,0x29,0x46, 0x26,0x49,0x49,0x49,0x32,
0x03,0x01,0x7F,0x01,0x03, 0x3F,0x40,0x40,0x40,0x3F, 0x1F,0x20,0x40,0x20,0x1F, 0x3F,0x40,0x38,0x40,0x3F,
0x63,0x14,0x08,0x14,0x63, 0x03,0x04,0x78,0x04,0x03, 0x61,0x59,0x49,0x4D,0x43, 0x00,0x7F,0x41,0x41,0x41,
0x02,0x04,0x08,0x10,0x20, 0x41,0x41,0x41,0x7F,0x00, 0x04,0x02,0x01,0x02,0x04, 0x40,0x40,0x40,0x40,0x40,
0x00,0x03,0x07,0x08,0x00, 0x20,0x54,0x54,0x78,0x40, 0x7F,0x28,0x44,0x44,0x38, 0x38,0x44,0x44,0x44,0x28,
0x38,0x44,0x44,0x28,0x7F, 0x38,0x54,0x54,0x54,0x18, 0x00,0x08,0x7E,0x09,0x02, 0x18,0xA4,0xA4,0x9C,0x78,
0x7F,0x08,0x04,0x04,0x78, 0x00,0x44,0x7D,0x40,0x00, 0x20,0x40,0x40,0x3D,0x00, 0x7F,0x10,0x28,0x44,0x00,
0x00,0x41,0x7F,0x40,0x00, 0x7C,0x04,0x78,0x04,0x78, 0x7C,0x08,0x04,0x04,0x78, 0x38,0x44,0x44,0x44,0x38,
0xFC,0x18,0x24,0x24,0x18, 0x18,0x24,0x24,0x18,0xFC, 0x7C,0x08,0x04,0x04,0x08, 0x48,0x54,0x54,0x54,0x24,
0x04,0x04,0x3F,0x44,0x24, 0x3C,0x40,0x40,0x20,0x7C, 0x1C,0x20,0x40,0x20,0x1C, 0x3C,0x40,0x30,0x40,0x3C,
0x44,0x28,0x10,0x28,0x44, 0x4C,0x90,0x90,0x90,0x7C, 0x44,0x64,0x54,0x4C,0x44, 0x00,0x08,0x36,0x41,0x00,
0x00,0x00,0x77,0x00,0x00, 0x00,0x41,0x36,0x08,0x00, 0x02,0x01,0x02,0x04,0x02
};
// extra glyphs 0x80.. : x  /  pi  (unused)  deg  micro  ohm
static const uint8_t xglyph[7][5] = {
  {0x22,0x14,0x08,0x14,0x22}, {0x08,0x08,0x2A,0x08,0x08}, {0x01,0x7F,0x01,0x7F,0x01}, {0,0,0,0,0},
  {0x00,0x06,0x09,0x06,0x00}, {0xBC,0x40,0x40,0x20,0x7C}, {0x5E,0x61,0x01,0x61,0x5E}
};
// small 3x5 font (rows, 3 bits each, bit2 = left) for exponents
static const char SM_CH[] = "0123456789+-.()/x";
static const uint8_t SM_ROWS[17][5] = {
  {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
  {0,2,7,2,0},{0,0,7,0,0},{0,0,0,0,2},{2,4,4,4,2},{2,1,1,1,2},{1,1,2,4,4},{0,5,2,5,0}
};

// constants
static const Cn CN[2] = {
  {S_PI, "pi", 314159265UL, -8},
  {"e", "e  Euler", 271828183UL, -8}
};

static const u32 P10[10] = {
  1UL,10UL,100UL,1000UL,10000UL,100000UL,1000000UL,10000000UL,100000000UL,1000000000UL
};

//  GLOBAL STATE
static uint8_t  g_err = 0, g_errPos = 0;
static bool     g_rad = false;
static uint8_t  g_fmt = F_AUTO;
static uint8_t  g_fix = 0xFF;
static bool     g_group = false;
static uint8_t  g_autoOff = 2;
static const uint16_t AO_SEC[5] = {30, 60, 120, 300, 0};
static Val      g_ans;
static uint32_t g_idle = 0;
static uint16_t g_vdd = 3000;

//  KEYPAD (matrixing)
#define SCAN_MS 2
#define DEBOUNCE_SCANS 5
static uint8_t  kLast[KEY_ROWS], kStable[KEY_ROWS], kPress[KEY_ROWS], kRel[KEY_ROWS];
static uint8_t  kSame = 0;
static uint32_t kLastScan = 0;

static inline void rowsRelease() { PORTA.DIRCLR = ROWA_MASK; PORTB.DIRCLR = ROWB_MASK; }

static void keypad_init() {
  for (uint8_t pin = 1; pin <= 5; pin++) (&PORTA.PIN0CTRL)[pin] = PORT_PULLUPEN_bm;
  PORTA.OUTCLR = ROWA_MASK; PORTB.OUTCLR = ROWB_MASK;
  rowsRelease();
}
static void scanOnce(uint8_t *out) {
  for (uint8_t r = 0; r < KEY_ROWS; r++) {
    rowsRelease();
    if (r < 2) PORTA.DIRSET = (uint8_t)(PIN6_bm << r); else PORTB.DIRSET = (uint8_t)(1 << (r - 2));
    delayMicroseconds(10);
    uint8_t in = (uint8_t)~PORTA.IN, bits = 0;
    for (uint8_t c = 0; c < KEY_COLS; c++) if (in & (uint8_t)(PIN5_bm >> c)) bits |= (uint8_t)(1 << c);
    out[r] = bits;
  }
  rowsRelease();
}
static void keypad_update() {
  uint32_t now = millis();
  if ((uint32_t)(now - kLastScan) < SCAN_MS) return;
  kLastScan = now;
  uint8_t cur[KEY_ROWS]; scanOnce(cur);
  bool same = true;
  for (uint8_t r = 0; r < KEY_ROWS; r++) if (cur[r] != kLast[r]) same = false;
  if (same) { if (kSame < 255) kSame++; } else { kSame = 0; for (uint8_t r = 0; r < KEY_ROWS; r++) kLast[r] = cur[r]; }
  if (kSame == DEBOUNCE_SCANS) {
    for (uint8_t r = 0; r < KEY_ROWS; r++) {
      kPress[r] |= cur[r] & (uint8_t)~kStable[r];
      kRel[r]   |= kStable[r] & (uint8_t)~cur[r];
      kStable[r] = cur[r];
    }
  }
}
static bool keypad_poll(KeyEvent &ev) {
  for (uint8_t pass = 0; pass < 2; pass++) {
    uint8_t *arr = pass ? kRel : kPress;
    for (uint8_t r = 0; r < KEY_ROWS; r++) if (arr[r])
      for (uint8_t c = 0; c < KEY_COLS; c++) if (arr[r] & (1 << c)) {
        arr[r] &= (uint8_t)~(1 << c);
        ev.key = r * KEY_COLS + c + 1; ev.pressed = (pass == 0);
        return true;
      }
  }
  return false;
}
static bool keypad_isDown(uint8_t key) {
  if (key < 1 || key > KEY_COUNT) return false;
  uint8_t k = key - 1;
  return kStable[k / KEY_COLS] & (1 << (k % KEY_COLS));
}
static bool anyKeyDown() { for (uint8_t r = 0; r < KEY_ROWS; r++) if (kStable[r]) return true; return false; }
static void keypad_flush() { KeyEvent e; while (keypad_poll(e)) { } }

//  LCD driver
static inline void spiByte(uint8_t b) {
  for (uint8_t i = 0; i < 8; i++) {
    PORTC.OUTCLR = LCD_SCL_bm;
    if (b & 0x80) PORTC.OUTSET = LCD_SID_bm; else PORTC.OUTCLR = LCD_SID_bm;
    PORTC.OUTSET = LCD_SCL_bm;
    b <<= 1;
  }
}
static void lcdCmd(uint8_t c) { PORTB.OUTCLR = LCD_A0_bm; PORTC.OUTCLR = LCD_CS_bm; spiByte(c); PORTC.OUTSET = LCD_CS_bm; }
static void lcdSetPos(uint8_t page, uint8_t rawCol) {
  lcdCmd(0xB0 | (page & 0x0F)); lcdCmd(0x10 | (rawCol >> 4)); lcdCmd(rawCol & 0x0F);
}
static void lcd_applyConfig() {
  lcdCmd(lcdCfg.bias19 ? 0xA2 : 0xA3);
  lcdCmd(0xA0 | (lcdCfg.adcReverse ? 1 : 0));
  lcdCmd(lcdCfg.shlReverse ? 0xC8 : 0xC0);
  lcdCmd(0x20 | (lcdCfg.ratio & 7));
  lcdCmd(0x81); lcdCmd(lcdCfg.contrast & 0x3F);
}
static void lcd_fill(uint8_t pattern) {
  for (uint8_t p = 0; p < 8; p++) {
    lcdSetPos(p, 0);
    PORTB.OUTSET = LCD_A0_bm; PORTC.OUTCLR = LCD_CS_bm;
    for (uint8_t i = 0; i < 132; i++) spiByte(pattern);
    PORTC.OUTSET = LCD_CS_bm;
  }
}
static void lcd_init() {
  PORTC.OUTSET = LCD_CS_bm | LCD_SCL_bm | LCD_RST_bm;
  PORTC.DIRSET = LCD_CS_bm | LCD_SCL_bm | LCD_RST_bm | LCD_SID_bm;
  PORTB.OUTCLR = LCD_A0_bm; PORTB.DIRSET = LCD_A0_bm;
  delay(50);
  PORTC.OUTCLR = LCD_RST_bm; delay(20);
  PORTC.OUTSET = LCD_RST_bm; delay(20);
  lcdCmd(0xE2); delay(5);
  lcd_applyConfig();
  lcdCmd(0x40);
  lcdCmd(0x2C); delay(50); lcdCmd(0x2E); delay(50); lcdCmd(0x2F); delay(10);
  lcd_applyConfig();
  lcdCmd(0xA4); lcdCmd(0xA6); lcdCmd(0xAF);
  lcd_fill(0x00);
}
static void lcd_sleep() { lcdCmd(0xAE); lcdCmd(0x28); }
static void lcd_writePage(uint8_t page, const uint8_t *buf) {
  lcdSetPos(page, lcdCfg.colOffset);
  PORTB.OUTSET = LCD_A0_bm; PORTC.OUTCLR = LCD_CS_bm;
  for (uint8_t i = 0; i < 128; i++) spiByte(buf[i]);
  PORTC.OUTSET = LCD_CS_bm;
}

//  SUPPLY VOLTAGE (internal 1.1 V reference against VDD)
static uint16_t readVddMv() {
  VREF.CTRLA = VREF_ADC0REFSEL_1V1_gc;
  VREF.CTRLB |= VREF_ADC0REFEN_bm;
  ADC0.CTRLC = ADC_PRESC_DIV64_gc | ADC_REFSEL_VDDREF_gc | ADC_SAMPCAP_bm;
  ADC0.SAMPCTRL = 31;
  ADC0.MUXPOS = ADC_MUXPOS_INTREF_gc;
  ADC0.CTRLA = ADC_ENABLE_bm | ADC_RESSEL_10BIT_gc;
  delayMicroseconds(200);
  ADC0.COMMAND = ADC_STCONV_bm;
  while (!(ADC0.INTFLAGS & ADC_RESRDY_bm)) { }
  uint16_t res = ADC0.RES; ADC0.INTFLAGS = ADC_RESRDY_bm;
  if (!res) return 3000;
  return (uint16_t)((uint32_t)1100UL * 1024UL / res);
}

//  SLEEP (wake on any key via low-level pin interrupt)
static void wakeISR() { }
static const uint8_t COL_PINS[5] = {PIN_PA1, PIN_PA2, PIN_PA3, PIN_PA4, PIN_PA5};

static void hwSleep() {
  while (anyKeyDown() || true) {
    keypad_update();
    if (!anyKeyDown() && kSame > DEBOUNCE_SCANS + 5) break;
    delay(1);
  }
  lcd_sleep();
  PORTA.OUTCLR = ROWA_MASK; PORTB.OUTCLR = ROWB_MASK;
  PORTA.DIRSET = ROWA_MASK; PORTB.DIRSET = ROWB_MASK;
  for (uint8_t i = 0; i < 5; i++) attachInterrupt(digitalPinToInterrupt(COL_PINS[i]), wakeISR, LOW);
  set_sleep_mode(SLEEP_MODE_PWR_DOWN);
  sleep_enable(); sleep_cpu(); sleep_disable();
  for (uint8_t i = 0; i < 5; i++) detachInterrupt(digitalPinToInterrupt(COL_PINS[i]));
  keypad_init();
  lcd_init();
  keypad_flush();
  while (true) {
    keypad_update();
    if (!anyKeyDown() && kSame > DEBOUNCE_SCANS + 5) break;
    delay(1);
  }
  keypad_flush();
  g_idle = millis();
}

//  DRAWING ENGINE
static uint8_t g_buf[128];
static uint8_t g_page;
static uint8_t g_mask = 0xFF;

static void putCol(int16_t x, int16_t y, uint8_t bits) {
  if (x < 0 || x > 127) return;
  int16_t sh = y - (int16_t)g_page * 8;
  if (sh <= -8 || sh >= 8) return;
  uint8_t v = (sh >= 0) ? (uint8_t)(bits << sh) : (uint8_t)(bits >> (-sh));
  g_buf[x] |= (uint8_t)(v & g_mask);
}
static void plot(int16_t x, int16_t y) { putCol(x, y, 1); }
static void hline(int16_t x0, int16_t x1, int16_t y) { for (int16_t x = x0; x <= x1; x++) plot(x, y); }
static void vline(int16_t x, int16_t y0, int16_t y1) { for (int16_t y = y0; y <= y1; y++) plot(x, y); }
static void lineDraw(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
  int16_t dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
  int16_t sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
  for (;;) {
    plot(x0, y0);
    if (x0 == x1 && y0 == y1) break;
    int16_t e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}
static uint8_t areaMask(int16_t y0, int16_t y1, uint8_t page) {
  uint8_t m = 0;
  for (uint8_t r = 0; r < 8; r++) { int16_t y = (int16_t)page * 8 + r; if (y >= y0 && y <= y1) m |= (uint8_t)(1 << r); }
  return m;
}
static const uint8_t *gl5(char c) {
  uint8_t u = (uint8_t)c;
  if (u >= 0x20 && u <= 0x7E) return &font5x7[(u - 0x20) * 5];
  if (u >= 0x80 && u <= 0x86) return xglyph[u - 0x80];
  return &font5x7[('?' - 0x20) * 5];
}
static int8_t smIdx(char c) { if (!c) return -1; const char *p = strchr(SM_CH, c); return p ? (int8_t)(p - SM_CH) : -1; }

// draws one glyph with baseline row b; returns advance. sz: 0 normal, 1 small
static int16_t drawCh(int16_t x, int16_t b, uint8_t sz, char c, bool draw) {
  if (sz) {
    int8_t k = smIdx(c);
    if (k >= 0) {
      if (draw) for (uint8_t cc = 0; cc < 3; cc++) {
        uint8_t col = 0;
        for (uint8_t rw = 0; rw < 5; rw++) if (SM_ROWS[k][rw] & (4 >> cc)) col |= (uint8_t)(1 << rw);
        putCol(x + cc, b - 4, col);
      }
      return 4;
    }
  }
  if (draw) { const uint8_t *g = gl5(c); for (uint8_t i = 0; i < 5; i++) putCol(x + i, b - 6, g[i]); }
  return 6;
}
static void growBox(Box &B, int8_t a, int8_t d) { if (a > B.a) B.a = a; if (d > B.d) B.d = d; }
static int16_t drawStr(const char *s, int16_t x, int16_t b, uint8_t sz, bool draw, Box *B) {
  int16_t x0 = x;
  while (*s) {
    if (B) { if (sz && smIdx(*s) >= 0) growBox(*B, 5, 0); else growBox(*B, 7, 1); }
    x += drawCh(x, b, sz, *s++, draw);
  }
  return x - x0;
}

//  Decimal float
#define MLO 100000000UL
#define MHI 1000000000UL
static const Dec D0    = {0, 0, false};
static const Dec DONE  = {100000000UL, -8, false};
static const Dec DTWO  = {200000000UL, -8, false};
static const Dec DHALF = {500000000UL, -9, false};
static const Dec D1P5  = {150000000UL, -8, false};
static const Dec D_PI  = {314159265UL, -8, false};
static const Dec D_2PI = {628318531UL, -8, false};
static const Dec D_HPI = {157079633UL, -8, false};
static const Dec D_D2R = {174532925UL, -10, false};
static const Dec D_R2D = {572957795UL, -7, false};

static void fail(uint8_t e) { if (!g_err) g_err = e; }

static void dnorm(Dec &a) {
  if (!a.m) { a.e = 0; a.neg = false; return; }
  while (a.m >= MHI) { a.m = (a.m + 5) / 10; a.e++; }
  while (a.m < MLO) { a.m *= 10; a.e--; }
  if (a.e > 100) { fail(E_OVF); a = D0; }
  else if (a.e < -112) a = D0;
}
static Dec dfromu(u32 v, bool neg) {
  if (!v) return D0;
  int16_t e = 0;
  while (v >= MHI) { v = (v + 5) / 10; e++; }
  while (v < MLO) { v *= 10; e--; }
  Dec a = {(u32)v, e, neg}; dnorm(a); return a;
}
static Dec dfromi(i32 v) { return v < 0 ? dfromu((u32)(-(v + 1)) + 1UL, true) : dfromu((u32)v, false); }
static Dec di(int32_t v) { return dfromi(v); }
static Dec dneg(Dec a) { if (a.m) a.neg = !a.neg; return a; }
static int dcmpAbs(const Dec &a, const Dec &b) {
  if (!a.m || !b.m) return (a.m ? 1 : 0) - (b.m ? 1 : 0);
  if (a.e != b.e) return a.e > b.e ? 1 : -1;
  return a.m > b.m ? 1 : (a.m < b.m ? -1 : 0);
}
static int dcmp(const Dec &a, const Dec &b) {
  if (!a.m) return b.m ? (b.neg ? 1 : -1) : 0;
  if (!b.m) return a.neg ? -1 : 1;
  if (a.neg != b.neg) return a.neg ? -1 : 1;
  int c = dcmpAbs(a, b);
  return a.neg ? -c : c;
}
static Dec dadd(Dec a, Dec b) {
  if (!a.m) return b;
  if (!b.m) return a;
  if (a.e < b.e || (a.e == b.e && a.m < b.m)) { Dec t = a; a = b; b = t; }
  int16_t diff = a.e - b.e;
  if (diff >= 10) return a;
  u32 bm = b.m;
  if (diff) bm = (bm + (u32)(P10[diff] / 2)) / (u32)P10[diff];
  Dec r; r.e = a.e; r.neg = a.neg;
  if (a.neg == b.neg) {
    r.m = a.m + bm;
  } else {
    if (bm > a.m) { r.m = bm - a.m; r.neg = b.neg; }
    else r.m = a.m - bm;
  }
  dnorm(r);
  return r;
}
static Dec dmul(const Dec &a, const Dec &b) {
  if (!a.m || !b.m) return D0;

  // Multiply two 9-digit mantissas in base 10000. This avoids
  // 64-bit division on AVR while keeping all intermediate sums in uint32_t.
  uint16_t av[5], bv[5], pv[10];
  u32 am = a.m, bm = b.m;
  for (uint8_t i = 0; i < 5; ++i) {
    av[i] = (uint16_t)(am % 10000UL); am /= 10000UL;
    bv[i] = (uint16_t)(bm % 10000UL); bm /= 10000UL;
  }

  u32 carry = 0;
  for (uint8_t k = 0; k < 9; ++k) {
    u32 sum = carry;
    uint8_t lo = (k > 4) ? (uint8_t)(k - 4) : 0;
    uint8_t hi = (k < 4) ? k : 4;
    for (uint8_t i = lo; i <= hi; ++i)
      sum += (u32)av[i] * (u32)bv[k - i];
    pv[k] = (uint16_t)(sum % 10000UL);
    carry = sum / 10000UL;
  }
  pv[9] = (uint16_t)carry;

  // Product / 1e8 is represented by three base-10000 digits.
  // If it is >= 1e9, divide those digits by ten before rounding.
  u32 q;
  int16_t e;
  if (pv[4] >= 10) {
    u32 rem = 0;
    u32 v = rem * 10000UL + pv[4];
    u32 d4 = v / 10UL; rem = v % 10UL;
    v = rem * 10000UL + pv[3];
    u32 d3 = v / 10UL; rem = v % 10UL;
    v = rem * 10000UL + pv[2];
    u32 d2 = v / 10UL; rem = v % 10UL;
    q = d4 * 100000000UL + d3 * 10000UL + d2;
    if (rem >= 5) ++q;
    e = a.e + b.e + 9;
  } else {
    q = (u32)pv[4] * 100000000UL +
        (u32)pv[3] * 10000UL + pv[2];
    if (pv[1] >= 5000) ++q;
    e = a.e + b.e + 8;
  }

  Dec r = {q, e, (bool)(a.neg != b.neg)};
  dnorm(r);
  return r;
}
// Nine-digit division without the AVR's very expensive 64-bit divide helper.
// Dec mantissas are normalised to [100000000, 999999999].
static uint8_t divDigit10(u32 &rem, u32 den) {
  uint8_t digit = 0;
  u32 acc = 0;
  const u32 gap = den - rem;
  for (uint8_t i = 0; i < 10; ++i) {
    if (acc >= gap) { acc -= gap; ++digit; }
    else acc += rem;
  }
  rem = acc;
  return digit;
}
static Dec ddiv(const Dec &a, const Dec &b) {
  if (!b.m) { fail(E_MATH); return D0; }
  if (!a.m) return D0;
  u32 rem = a.m, q = 0;
  bool belowOne = rem < b.m;
  uint8_t digits;
  if (!belowOne) { q = rem / b.m; rem %= b.m; digits = 8; }
  else digits = 9;
  for (uint8_t i = 0; i < digits; ++i) q = q * 10UL + divDigit10(rem, b.m);
  uint8_t guard = divDigit10(rem, b.m);
  if (guard >= 5) ++q;
  // q contains 9 significant digits.  It is built with 9 fractional
  // digits when |a.m| < |b.m|, otherwise 8 after the integer digit.
  // The exponent must compensate for that scaling.
  int16_t e = (int16_t)(a.e - b.e - (belowOne ? 9 : 8));
  if (q >= MHI) { q = (q + 5) / 10; ++e; }
  Dec x = {q, e, (bool)(a.neg != b.neg)};
  dnorm(x); return x;
}
static Dec dround(Dec a, uint8_t sig) {
  if (!a.m || sig >= 9) return a;
  u32 p = (u32)P10[9 - sig];
  a.m = (a.m + p / 2) / p * p;
  dnorm(a);
  return a;
}
static bool dtoi(const Dec &a, i32 &out) {
  if (!a.m) { out = 0; return true; }
  u32 u;
  if (a.e >= 0) {
    if (a.e > 1 || a.m > 0x7FFFFFFFUL / P10[a.e]) return false;
    u = a.m * P10[a.e];
  } else {
    int sh = -a.e;
    if (sh > 9 || (a.m % P10[sh])) return false;
    u = a.m / P10[sh];
  }
  out = a.neg ? -(i32)u : (i32)u;
  return true;
}
static i32 dnear(const Dec &a) {
  if (!a.m) return 0;
  u32 u;
  if (a.e >= 0) {
    if (a.e > 1 || a.m > 0x7FFFFFFFUL / P10[a.e]) u = 0x7FFFFFFFUL;
    else u = a.m * P10[a.e];
  } else {
    int sh = -a.e;
    u = (sh > 9) ? 0 : (a.m + P10[sh] / 2) / P10[sh];
  }
  return a.neg ? -(i32)u : (i32)u;
}
static Dec dsqrt(Dec a) {
  if (!a.m) return D0;
  if (a.neg) { fail(E_MATH); return D0; }

  // Seed Newton iteration from the decimal exponent. Keeping the seed
  // normalised avoids the 64-bit integer-square-root implementation.
  int16_t e = a.e;
  Dec x;
  if (e & 1) {
    // sqrt(m * 10^e) = sqrt(m) * sqrt(10) * 10^((e-1)/2)
    x.m = 632455532UL;
    x.e = (int16_t)((e - 1) / 2 - 4);
  } else {
    x.m = 200000000UL;
    x.e = (int16_t)(e / 2 - 4);
  }
  x.neg = false;

  // Five iterations are sufficient for a 9-digit result from either seed.
  for (uint8_t i = 0; i < 5; ++i)
    x = dmul(dadd(x, ddiv(a, x)), DHALF);
  return x;
}
static Dec dsinT(const Dec &r) {
  Dec r2 = dmul(r, r), t = r, sum = r;
  for (uint8_t k = 1; k < 20; k++) {
    t = dneg(ddiv(dmul(t, r2), di((int32_t)(2 * k) * (2 * k + 1))));
    if (!t.m) break;
    sum = dadd(sum, t);
    if (t.e < sum.e - 10) break;
  }
  return sum;
}
static Val vSin(const Val &a, bool cosine) {
  Dec x = a.d;
  if (!g_rad) x = dmul(x, D_D2R);
  if (cosine) x = dadd(x, D_HPI);
  // Reduce to [-pi, pi] before the Taylor series.
  for (uint8_t i = 0; i < 128 && dcmpAbs(x, D_PI) > 0; ++i)
    x = x.neg ? dadd(x, D_2PI) : dadd(x, dneg(D_2PI));
  if (dcmpAbs(x, D_PI) > 0) { fail(E_MATH); return vClean(D0); }
  return vClean(dsinT(x));
}
//  VALUE = exact rational (when possible) + decimal float
#define VZERO(v) ((v).d.m == 0)
static u32 gcd32(u32 a, u32 b) { while (b) { u32 t = a % b; a = b; b = t; } return a; }
static u32 abs32(i32 v) { return v < 0 ? (u32)(-(v + 1)) + 1UL : (u32)v; }
static bool mulRat32(i32 a, i32 b, i32 &out) {
  bool neg = (a < 0) != (b < 0);
  u32 x = abs32(a), y = abs32(b);
  if (x && y > 0x7FFFFFFFUL / x) return false;
  u32 z = x * y;
  out = neg ? -(i32)z : (i32)z;
  return true;
}
static bool addRat32(i32 a, i32 b, i32 &out) {
  if (b > 0 && a > 0x7FFFFFFF - b) return false;
  if (b < 0 && a < (-0x7FFFFFFF - 1 - b)) return false;
  out = a + b; return true;
}
static bool ratNorm(i32 &n, i32 &q) {
  if (!q || n == (i32)0x80000000UL || q == (i32)0x80000000UL) return false;
  if (q < 0) { n = -n; q = -q; }
  u32 g = gcd32(abs32(n), (u32)q);
  if (g > 1) { n /= (i32)g; q /= (i32)g; }
  return q > 0;
}
static Dec dfromRat(i32 n, i32 q) { Dec a = dfromi(n); return q == 1 ? a : ddiv(a, dfromi(q)); }
static Val vInt(i32 v) {
  Val r; r.dec = false; r.d = dfromi(v);
  if (v >= -0x7FFFFFFF && v <= 0x7FFFFFFF) { r.rat = true; r.n = (i32)v; r.q = 1; } else { r.rat = false; r.n = 0; r.q = 1; }
  return r;
}
static Val vDec(const Dec &d) { Val r; r.d = d; r.rat = false; r.dec = true; r.n = 0; r.q = 1; return r; }
static bool vTryRat(Val &r, i32 n, i32 q) {
  if (q == 0 || !ratNorm(n, q)) return false;
  r.rat = true; r.n = (i32)n; r.q = (i32)q; r.d = dfromRat(r.n, r.q); return true;
}
static bool vTryRat32(Val &r, i32 n, i32 q) {
  if (!q || q == (i32)0x80000000UL || n == (i32)0x80000000UL) return false;
  if (q < 0) { q = -q; n = -n; }
  u32 g = gcd32(abs32(n), (u32)q);
  if (g > 1) { n /= (i32)g; q /= (i32)g; }
  if (q <= 0) return false;
  r.rat = true; r.n = n; r.q = q; r.d = dfromRat(n, q); return true;
}
// round to 9 significant digits; integer results become exact
static Val vClean(const Dec &x) {
  Dec d = dround(x, 9); Val r = vDec(d); i32 k;
  if (dtoi(d, k) && k >= -0x7FFFFFFF && k <= 0x7FFFFFFF) { r.rat = true; r.n = (i32)k; r.q = 1; r.dec = false; }
  return r;
}
static Val vNeg(Val a) { a.n = -a.n; a.d = dneg(a.d); return a; }
static Val vAdd(const Val &a, const Val &b, bool sub) {
  Val r; r.dec = a.dec || b.dec;
  if (a.rat && b.rat) {
    u32 g = gcd32((u32)a.q, (u32)b.q);
    i32 am, bm, n, q;
    if (mulRat32(a.n, b.q / (i32)g, am) &&
        mulRat32(sub ? -b.n : b.n, a.q / (i32)g, bm) &&
        addRat32(am, bm, n) && mulRat32(a.q / (i32)g, b.q, q)) {
      if (vTryRat32(r, n, q)) return r;
    }
  }
  Dec bd = sub ? dneg(b.d) : b.d;
  r.rat = false; r.n = 0; r.q = 1; r.d = dadd(a.d, bd); return r;
}
static Val vMul(const Val &a, const Val &b) {
  Val r; r.dec = a.dec || b.dec;
  if (a.rat && b.rat) {
    u32 g1 = gcd32(abs32(a.n), (u32)b.q);
    u32 g2 = gcd32(abs32(b.n), (u32)a.q);
    i32 n, q;
    if (mulRat32(a.n / (i32)g1, b.n / (i32)g2, n) &&
        mulRat32(a.q / (i32)g2, b.q / (i32)g1, q)) {
      if (vTryRat32(r, n, q)) return r;
    }
  }
  r.rat = false; r.n = 0; r.q = 1; r.d = dmul(a.d, b.d); return r;
}
static Val vDiv(const Val &a, const Val &b) {
  Val r; r.dec = a.dec || b.dec;
  if (VZERO(b)) { fail(E_MATH); return a; }
  if (a.rat && b.rat && b.n) {
    u32 g1 = gcd32(abs32(a.n), abs32(b.n));
    u32 g2 = gcd32((u32)a.q, (u32)b.q);
    i32 n, q;
    if (mulRat32(a.n / (i32)g1, b.q / (i32)g2, n) &&
        mulRat32(a.q / (i32)g2, b.n / (i32)g1, q)) {
      if (q < 0) { if (n == (i32)0x80000000UL || q == (i32)0x80000000UL) q = 0; else { n = -n; q = -q; } }
      if (q > 0) { if (vTryRat32(r, n, q)) return r; }
    }
  }
  r.rat = false; r.n = 0; r.q = 1; r.d = ddiv(a.d, b.d); return r;
}
static bool vToInt(const Val &v, i32 &out) {
  if (v.rat) { if (v.q != 1) return false; out = v.n; return true; }
  return dtoi(v.d, out);
}
static Val vParts(u32 m, int e) {                 // m * 10^e (decimal flag set)
  Val r = vDec(dfromu(m, false)); r.d.e += e; dnorm(r.d);
  if (m <= 0x7FFFFFFFUL) {
    if (e <= 0 && e >= -9) { Val t; if (vTryRat(t, (i32)m, (i32)P10[-e])) { t.dec = true; return t; } }
    else if (e > 0 && e <= 9 && m <= 0x7FFFFFFFUL / P10[e]) { Val t = vInt((i32)(m * P10[e])); t.dec = true; return t; }
  }
  return r;
}
static Val vPowInt(const Val &a, i32 k) {
  bool inv = k < 0; u32 e = inv ? (u32)(-k) : (u32)k;
  Val r = vInt(1), base = a;
  while (e) {
    if (e & 1) r = vMul(r, base);
    e >>= 1; if (e) base = vMul(base, base);
    if (g_err) return r;
  }
  if (inv) { if (VZERO(r)) { fail(E_MATH); return r; } r = vDiv(vInt(1), r); }
  return r;
}
static Val vPow(const Val &a, const Val &b) {
  i32 k;
  if (!vToInt(b, k) || k <= -10000 || k >= 10000) { fail(E_MATH); return a; }
  if (k == 0 && VZERO(a)) { fail(E_MATH); return a; }
  return vPowInt(a, k);
}

// Integer powers used by Newton root and exact-root checks.
static bool ipowLimit(u32 base, uint8_t exp, u32 limit, u32 &out) {
  u32 r=1; while(exp--) { if(base && r > limit/base) return false; r*=base; }
  out=r; return true;
}
static bool exactRootU32(u32 x, uint8_t n, u32 &root) {
  if (!x) { root=0; return true; } if(n==1){root=x;return true;}
  u32 lo=1, hi=x<65536UL?x:65536UL;
  while(lo<=hi){u32 mid=lo+(hi-lo)/2, v; if(!ipowLimit(mid,n,x,v) || v>x) hi=mid-1; else if(v<x) lo=mid+1; else {root=mid;return true;}}
  return false;
}
static Val vRoot(const Val &idx, const Val &a) {
  i32 ni; if(!vToInt(idx,ni) || ni<2 || ni>99 || (VZERO(a) && a.d.neg)){fail(E_MATH);return a;}
  bool neg=a.d.neg; if(neg && !(ni&1)){fail(E_MATH);return a;}
  if(a.rat && a.q>0){
    u32 rn=0,rq=0, an=abs32(a.n); if(exactRootU32(an,(uint8_t)ni,rn) && exactRootU32((u32)a.q,(uint8_t)ni,rq) && rq && rn<=0x7FFFFFFFUL){Val z; if(vTryRat32(z,neg?-(i32)rn:(i32)rn,(i32)rq)) return z;}
  }
  Dec x=a.d; x.neg=false;
  if(!x.m) return vInt(0);
  // Seed from decimal exponent, then Newton iteration x=((n-1)x+a/x^(n-1))/n.
  int16_t order=(int16_t)(x.e+8);
  int16_t se = order >= 0 ? order/(int16_t)ni : (int16_t)(-(((-order)+(int16_t)ni-1)/(int16_t)ni));
  Dec y={200000000UL,(int16_t)(se-8),false};
  if(y.e < -100) y.e=-100;
  Dec nd=di(ni), nm1=di(ni-1);
  for(uint16_t j=0;j<160;j++){
    Dec yp=dfromu(1,false);
    for(uint8_t k=1;k<ni;k++){yp=dmul(yp,y); if(!yp.m)break;}
    Dec term=ddiv(x,yp);
    Dec ny=ddiv(dadd(dmul(nm1,y),term),nd);
    if(dcmpAbs(ny,y)==0 || (ny.m && y.m && ny.e==y.e && (ny.m>y.m?ny.m-y.m:y.m-ny.m)<3)){y=ny;break;}
    y=ny;
  }
  y.neg=neg; return vClean(y);
}
static Val vFact(const Val &a) {
  i32 n; if(!vToInt(a,n) || n<0 || n>67){fail(E_MATH);return a;}
  Val r=vInt(1); for(i32 i=2;i<=n;i++) r=vMul(r,vInt(i));
  return r;
}
static Dec datanSmall(Dec z) {
  Dec z2=dmul(z,z), term=z, sum=z;
  for(uint8_t k=1;k<36;k++){
    term=dmul(term,z2); Dec add=ddiv(term,di(2*k+1)); if(k&1)add=dneg(add);
    sum=dadd(sum,add); if(add.m && sum.m && add.e<sum.e-10)break;
  }
  return sum;
}
static Dec datan(Dec x) {
  bool neg=x.neg; x.neg=false; Dec r;
  if(dcmp(x,di(1))>0) r=dadd(D_HPI,dneg(datanSmall(ddiv(di(1),x))));
  else if(dcmp(x,{414213562UL,-9,false})>0) {
    Dec z=ddiv(dadd(x,di(-1)),dadd(x,di(1)));
    r=dadd({785398163UL,-9,false},datanSmall(z));
  } else r=datanSmall(x);
  r.neg=neg && r.m; return r;
}
static Val vTan(const Val &a) {
  Val sn=vSin(a,false), cs=vSin(a,true); if(g_err)return sn;
  // A normalised Dec with exponent -15 is about 1e-7.
  // Do not reject ordinary cosine values below one (e.g. cos(45)).
  if (!cs.d.m || cs.d.e < -15) { fail(E_MATH); return sn; }
  return vDiv(sn, cs);
}
static Val vATan(const Val &a) {
  Dec x=datan(a.d); if(!g_rad)x=dmul(x,D_R2D); return vClean(x);
}
static Val vASin(const Val &a) {
  if(dcmpAbs(a.d,di(1))>0){fail(E_MATH);return a;}
  if(dcmpAbs(a.d,di(1))==0){ Dec h=g_rad?D_HPI:dmul(D_HPI,D_R2D); if(a.d.neg)h=dneg(h); return vClean(h); }
  Dec one=di(1), q=dadd(one,dneg(dmul(a.d,a.d)));
  Dec angle=datan(ddiv(a.d,dsqrt(q)));
  if(!g_rad)angle=dmul(angle,D_R2D); return vClean(angle);
}
static Val vACos(const Val &a) {
  Val s=vASin(a); if(g_err)return s;
  Dec h=g_rad?D_HPI:dmul(D_HPI,D_R2D);
  return vClean(dadd(h,dneg(s.d)));
}

static Val vSqrt(const Val &a) {
  if (a.d.neg && a.d.m) { fail(E_MATH); return a; }
  if (a.rat && a.n >= 0 && a.q > 0) {
    u32 rn=0,rq=0;
    if (exactRootU32((u32)a.n,2,rn) && exactRootU32((u32)a.q,2,rq) && rq) {
      Val z; if (vTryRat32(z,(i32)rn,(i32)rq)) return z;
    }
  }
  return vClean(dsqrt(a.d));
}

//  EVALUATOR
enum { OP_ADD = 1, OP_SUB, OP_MUL, OP_DIV, OP_IMP, OP_NEG, OP_POW, OP_LP,
       OP_FSIN, OP_FCOS, OP_FSQRT, OP_FTAN, OP_FASIN, OP_FACOS, OP_FATAN, OP_FROOT };
#define VS_MAX 8
#define OS_MAX 16
static Val     vs[VS_MAX];  static uint8_t vsp;
static uint8_t os[OS_MAX], osb[OS_MAX];  static uint8_t osp;
static bool    prevAtom;
static uint8_t curTokPos;

static void failAt(uint8_t e) { if (!g_err) { g_err = e; g_errPos = curTokPos; } }
static bool isFn(uint8_t op) { return op >= OP_FSIN; }
static bool twoArg(uint8_t op) { return op == OP_FROOT; }
static uint8_t precOf(uint8_t op) {
  switch (op) { case OP_ADD: case OP_SUB: return 1; case OP_MUL: case OP_DIV: return 2;
                case OP_IMP: case OP_NEG: return 3; case OP_POW: return 5; }
  return 0;
}
static void pushV(const Val &v) { if (vsp >= VS_MAX) { failAt(E_STK); return; } vs[vsp++] = v; }

static void applyOp(uint8_t op) {
  if (g_err) return;
  uint8_t need = (op == OP_NEG || isFn(op)) ? (twoArg(op) ? 2 : 1) : 2;
  if (vsp < need) { failAt(E_SYN); return; }
  if (op == OP_NEG) { vs[vsp - 1] = vNeg(vs[vsp - 1]); return; }
  if (isFn(op) && !twoArg(op)) {
    Val a = vs[vsp - 1];
    switch (op) {
      case OP_FSIN:  a = vSin(a, false); break;
      case OP_FCOS:  a = vSin(a, true);  break;
      case OP_FSQRT: a = vSqrt(a);       break;
      case OP_FTAN:  a = vTan(a);        break;
      case OP_FASIN: a = vASin(a);       break;
      case OP_FACOS: a = vACos(a);       break;
      case OP_FATAN: a = vATan(a);       break;
    }
    vs[vsp - 1] = a; return;
  }
  Val b = vs[--vsp], a = vs[vsp - 1], r;
  switch (op) {
    case OP_ADD: r = vAdd(a, b, false); break;
    case OP_SUB: r = vAdd(a, b, true);  break;
    case OP_MUL: case OP_IMP: r = vMul(a, b); break;
    case OP_DIV: r = vDiv(a, b); break;
    case OP_POW: r = vPow(a, b); break;
    case OP_FROOT: r = vRoot(a, b); break;
    default: r = a;
  }
  vs[vsp - 1] = r;
}
static void doBin(uint8_t op) {
  if (!prevAtom) { failAt(E_SYN); return; }
  uint8_t p = precOf(op);
  while (osp) {
    uint8_t t = os[osp - 1];
    if (t == OP_LP || isFn(t)) break;
    uint8_t pt = precOf(t);
    if (pt > p || (pt == p && op != OP_POW)) { osp--; applyOp(t); if (g_err) return; } else break;
  }
  if (osp >= OS_MAX) { failAt(E_STK); return; }
  os[osp++] = op; prevAtom = false;
}
static void implicitMul() { if (prevAtom) doBin(OP_IMP); }
static void doValue(const Val &v) { implicitMul(); if (g_err) return; pushV(v); prevAtom = true; }
static void doNeg() { implicitMul(); if (g_err) return; if (osp >= OS_MAX) { failAt(E_STK); return; } os[osp++] = OP_NEG; prevAtom = false; }
static void doLP() {
  implicitMul(); if (g_err) return;
  if (osp >= OS_MAX) { failAt(E_STK); return; }
  osb[osp] = vsp; os[osp++] = OP_LP; prevAtom = false;
}
static void doFn(uint8_t op) {
  implicitMul(); if (g_err) return;
  if (osp + 1 >= OS_MAX) { failAt(E_STK); return; }
  os[osp++] = op;
  osb[osp] = vsp; os[osp++] = OP_LP; prevAtom = false;
}
static void closeGroup() {
  uint8_t base = osb[osp - 1]; osp--;
  uint8_t need = 1;
  if (osp && isFn(os[osp - 1])) {
    uint8_t f = os[osp - 1]; if (twoArg(f)) need = 2;
    if ((uint8_t)(vsp - base) != need) { failAt(E_SYN); return; }
    osp--; applyOp(f);
  } else if ((uint8_t)(vsp - base) != 1) failAt(E_SYN);
}
static void doRP() {
  if (!prevAtom) { failAt(E_SYN); return; }
  while (osp && os[osp - 1] != OP_LP) { applyOp(os[--osp]); if (g_err) return; }
  if (!osp) { failAt(E_SYN); return; }
  closeGroup(); prevAtom = true;
}
static void doSep() {
  if (!prevAtom) { failAt(E_SYN); return; }
  while (osp && os[osp - 1] != OP_LP) { applyOp(os[--osp]); if (g_err) return; }
  if (!osp) { failAt(E_SYN); return; }
  prevAtom = false;
}
static uint8_t parseNum(const uint8_t *t, uint8_t n, uint8_t i, Val &v) {
  uint8_t dg[24]; uint8_t nd = 0; int8_t dp = -1, m1 = -1, m2 = -1; bool dot = false, extraInt = false;
  while (i < n) {
    uint8_t k = t[i];
    if (k <= T_9) { if (nd < 22) dg[nd++] = k; else if (!dot) extraInt = true; }
    else if (k == T_DOT) { if (dot) { failAt(E_SYN); return i + 1; } dot = true; dp = nd; }
    else if (k == T_RDOT) { if (m1 < 0) m1 = nd; else if (m2 < 0) m2 = nd; else { failAt(E_SYN); return i + 1; } }
    else break;
    i++;
  }
  if (!nd || extraInt) { failAt(extraInt ? E_OVF : E_SYN); return i; }
  uint8_t ip = dp < 0 ? nd : (uint8_t)dp;
  if (m1 >= 0) {                                          // repeating decimal
    int8_t s = (m2 < 0) ? m1 - 1 : m1, e = (m2 < 0) ? m1 : m2;
    if (s < (int8_t)ip || e <= s || e != (int8_t)nd || nd > 9 || dp < 0) { failAt(E_SYN); return i; }
    i32 A = 0, AR = 0;
    for (uint8_t k = 0; k < e; k++) { AR = AR * 10 + dg[k]; if (k < s) A = A * 10 + dg[k]; }
    i32 den = (i32)P10[s - ip] * (i32)(P10[e - s] - 1);
    v = vDiv(vInt(AR - A), vInt(den)); v.dec = false;
    return i;
  }
  uint8_t first = 0;
  while (first < nd && dg[first] == 0) ++first;
  if (first == nd) { v = vInt(0); if (dot) v.dec = true; return i; }
  uint8_t sig = nd - first;
  uint8_t use = sig > 9 ? 9 : sig;
  i32 N = 0;
  for (uint8_t k = 0; k < use; ++k) N = N * 10 + dg[first + k];
  int16_t exp10 = (int16_t)ip - (int16_t)(first + use);
  if (sig > 9 && dg[first + 9] >= 5) {
    ++N;
    if (N >= 1000000000L) { N /= 10; ++exp10; }
  }
  if (!dot && exp10 >= 0 && exp10 <= 9 && N <= 0x7FFFFFFF / (i32)P10[exp10])
    v = vInt(N * (i32)P10[exp10]);
  else
    v = vParts((u32)N, exp10);
  if (dot) v.dec = true;
  return i;
}
static Val constVal(uint8_t idx) { return vParts(CN[idx].m, CN[idx].e); }

static bool evalTokens(const uint8_t *t, uint8_t n, Val &out) {
  g_err = 0; vsp = 0; osp = 0; prevAtom = false;
  uint8_t ssT[8], ssC[8], ssp = 0, i = 0;
  while (i < n && !g_err) {
    curTokPos = i; uint8_t k = t[i];
    if (k <= T_9 || k == T_DOT || k == T_RDOT) {
      Val v; i = parseNum(t, n, i, v); if (!g_err) doValue(v); continue;
    }
    i++;
    if (k >= T_CONST) { doValue(constVal(k - T_CONST)); continue; }
    switch (k) {
      case T_ADD: doBin(OP_ADD); break;
      case T_SUB: doBin(OP_SUB); break;
      case T_MUL: doBin(OP_MUL); break;
      case T_DIV: doBin(OP_DIV); break;
      case T_NEG: doNeg(); break;
      case T_LP:  doLP(); break;
      case T_RP:  doRP(); break;
      case T_ANS: doValue(g_ans); break;
      case T_SIN: doFn(OP_FSIN); break;
      case T_COS: doFn(OP_FCOS); break;
      case T_TAN: doFn(OP_FTAN); break;
      case T_ASIN: doFn(OP_FASIN); break;
      case T_ACOS: doFn(OP_FACOS); break;
      case T_ATAN: doFn(OP_FATAN); break;
      case T_FACT: if (!prevAtom || !vsp) { failAt(E_SYN); break; } vs[vsp-1]=vFact(vs[vsp-1]); break;
      case O_FRAC: case O_MIX: case O_SQRT: case O_NROOT: case O_POW: case O_E10:
        if (ssp >= 8) { failAt(E_STK); break; }
        ssT[ssp] = k; ssC[ssp++] = 0;
        switch (k) {
          case O_FRAC: case O_MIX: doLP(); doLP(); break;
          case O_SQRT: doFn(OP_FSQRT); break;
          case O_NROOT: doFn(OP_FROOT); break;
          case O_POW: doBin(OP_POW); doLP(); break;
          case O_E10: if (!prevAtom) doValue(vInt(1)); doBin(OP_MUL); doValue(vInt(10)); doBin(OP_POW); doLP(); break;
        }
        break;
      case T_SEP:
        if (!ssp) { failAt(E_SYN); break; }
        switch (ssT[ssp - 1]) {
          case O_FRAC: doRP(); doBin(OP_DIV); doLP(); break;
          case O_NROOT: doSep(); break;
          case O_MIX:
            if (ssC[ssp - 1] == 0) { doRP(); doBin(OP_ADD); doLP(); doLP(); } else { doRP(); doBin(OP_DIV); doLP(); }
            ssC[ssp - 1]++; break;
          default: failAt(E_SYN);
        }
        break;
      case T_END:
        if (!ssp) { failAt(E_SYN); break; }
        switch (ssT[--ssp]) {
          case O_FRAC: doRP(); doRP(); break;
          case O_NROOT: doRP(); break;
          case O_MIX:  doRP(); doRP(); doRP(); break;
          default: doRP();
        }
        break;
      default: failAt(E_SYN);
    }
  }
  curTokPos = n;
  if (!g_err && (ssp || !prevAtom)) failAt(E_SYN);
  while (osp && !g_err) {
    uint8_t op = os[--osp];
    if (op == OP_LP) { osp++; closeGroup(); } else applyOp(op);
  }
  if (!g_err && vsp != 1) failAt(E_SYN);
  if (g_err) return false;
  out = vs[0]; return true;
}

//  EXPRESSION EDITOR
#define EXPR_MAX 64
#define HN 10
#define HL 40
static uint8_t ed[EXPR_MAX];  static uint8_t edLen = 0, cur = 0;
static uint8_t hist[HN][HL + 1];  static uint8_t hCount = 0, hHead = 0;
static int8_t  hIdx = -1;
static uint8_t stash[EXPR_MAX], stashLen = 0, stashCur = 0;

static bool isOpener(uint8_t t) { return t == O_FRAC || t == O_MIX || t == O_SQRT || t == O_NROOT || t == O_POW || t == O_E10; }
static bool edIns(const uint8_t *s, uint8_t n) {
  if (edLen + n > EXPR_MAX) return false;
  memmove(&ed[cur + n], &ed[cur], edLen - cur);
  memcpy(&ed[cur], s, n);
  edLen += n; cur += n;
  return true;
}
static bool edIns1(uint8_t t) { return edIns(&t, 1); }
static void edDelRange(uint8_t a, uint8_t b) {
  memmove(&ed[a], &ed[b], edLen - b); edLen -= (b - a);
  if (cur > b) cur -= (b - a); else if (cur > a) cur = a;
}
static bool prevIsOperand() {
  if (!cur) return false;
  uint8_t t = ed[cur - 1];
  return t <= T_9 || t == T_DOT || t == T_RP || t == T_ANS || t == T_RDOT || t == T_FACT || t == T_PCT || t == T_END || t >= T_CONST;
}
// innermost structure containing the cursor: returns opener index or -1; field = index of field
static int16_t encloser(uint8_t pos, uint8_t &field) {
  int16_t depth = 0; field = 0;
  for (int16_t i = (int16_t)pos - 1; i >= 0; i--) {
    uint8_t t = ed[i];
    if (t == T_END) depth++;
    else if (isOpener(t)) { if (depth == 0) return i; depth--; }
    else if (t == T_SEP && depth == 0) field++;
  }
  return -1;
}
static uint8_t structEnd(uint8_t open) {
  int16_t depth = 0;
  for (uint8_t i = open + 1; i < edLen; i++) {
    if (isOpener(ed[i])) depth++;
    else if (ed[i] == T_END) { if (depth == 0) return i; depth--; }
  }
  return edLen;
}
static bool structEmpty(uint8_t open) {
  uint8_t e = structEnd(open);
  for (uint8_t i = open + 1; i < e; i++) if (ed[i] != T_SEP) return false;
  return true;
}
static void edMoveField(int8_t dir) {
  uint8_t f; int16_t o = encloser(cur, f);
  if (o < 0) return;
  uint8_t ty = ed[o];
  if (ty == O_SQRT || ty == O_POW || ty == O_E10) return;
  uint8_t e = structEnd((uint8_t)o), nf = 0;
  int8_t target = (int8_t)f + dir;
  uint8_t maxF = 0; int16_t depth = 0;
  for (uint8_t i = o + 1; i < e; i++) { if (isOpener(ed[i])) depth++; else if (ed[i] == T_END) depth--; else if (ed[i] == T_SEP && depth == 0) maxF++; }
  if (target < 0 || target > (int8_t)maxF) return;
  depth = 0; nf = 0; uint8_t pos = o + 1;
  for (uint8_t i = o + 1; i < e && nf < target; i++) {
    if (isOpener(ed[i])) depth++; else if (ed[i] == T_END) depth--;
    else if (ed[i] == T_SEP && depth == 0) { nf++; pos = i + 1; }
  }
  cur = pos;
}
static void edBackspace() {
  if (!cur) return;
  uint8_t t = ed[cur - 1];
  if (t == T_SEP || t == T_END) { cur--; return; }
  if (isOpener(t)) {
    if (structEmpty(cur - 1)) edDelRange(cur - 1, structEnd(cur - 1) + 1);
    else cur--;
    return;
  }
  edDelRange(cur - 1, cur);
}
static void edClear() { edLen = 0; cur = 0; }

// templates
static void insFrac() {
  uint8_t k = 0;
  while (k < cur && k < 20 && (ed[cur - 1 - k] <= T_9 || ed[cur - 1 - k] == T_DOT)) k++;
  uint8_t start = cur - k;
  if (edLen + 3 > EXPR_MAX) return;
  uint8_t tmp[24]; uint8_t n = 0;
  tmp[n++] = O_FRAC; memcpy(&tmp[n], &ed[start], k); n += k; tmp[n++] = T_SEP; tmp[n++] = T_END;
  edDelRange(start, cur); cur = start;
  edIns(tmp, n);
  cur = start + 1 + k + 1;
}
static void insTemplate(uint8_t op, uint8_t seps, uint8_t inside) {
  uint8_t tmp[6]; uint8_t n = 0; tmp[n++] = op;
  for (uint8_t i = 0; i < seps; i++) tmp[n++] = T_SEP;
  tmp[n++] = T_END;
  uint8_t start = cur;
  if (edIns(tmp, n)) cur = start + inside;
}
static void insSquare() {
  uint8_t tmp[3] = {O_POW, 2, T_END};
  edIns(tmp, 3);
}

// history
static void histLoad(uint8_t idx) {
  uint8_t slot = (hHead + HN - 1 - idx) % HN;
  edLen = hist[slot][0]; memcpy(ed, &hist[slot][1], edLen); cur = edLen;
}
static void histPush() {
  if (edLen == 0 || edLen > HL) return;
  if (hCount) {
    uint8_t last = (hHead + HN - 1) % HN;
    if (hist[last][0] == edLen && !memcmp(&hist[last][1], ed, edLen)) return;
  }
  hist[hHead][0] = edLen; memcpy(&hist[hHead][1], ed, edLen);
  hHead = (hHead + 1) % HN; if (hCount < HN) hCount++;
}

//  2-D LAYOUT + RENDER  (natural display: fractions, roots, powers)
static const uint8_t *g_t; static uint8_t g_len, g_cur;
static int16_t g_cx; static int8_t g_cb; static uint8_t g_csz;

static const char *tokText(uint8_t t, char *tmp) {
  if (t <= T_9) { tmp[0] = (char)('0' + t); tmp[1] = 0; return tmp; }
  if (t >= T_CONST) return CN[t - T_CONST].nm;
  switch (t) {
    case T_DOT: return "."; case T_ADD: return "+"; case T_SUB: case T_NEG: return "-";
    case T_MUL: return S_MUL; case T_DIV: return S_DIV; case T_LP: return "("; case T_RP: return ")";
    case T_ANS: return "Ans";
    case T_SIN: return "sin("; case T_COS: return "cos(";
    case T_TAN: return "tan("; case T_ASIN: return "sin(";
    case T_ACOS: return "cos("; case T_ATAN: return "tan("; case T_FACT: return "!";
    case T_PCT: return "%";
  }
  return "";
}
static void drawPlaceholder(int16_t x, int16_t b, uint8_t sz) {
  int16_t w = sz ? 3 : 5, h = sz ? 4 : 6;
  hline(x, x + w - 1, b - h); hline(x, x + w - 1, b);
  vline(x, b - h, b); vline(x + w - 1, b - h, b);
}
static Box lay(uint8_t i, int16_t x, int16_t b, uint8_t sz, bool draw, bool rec, uint8_t *endp, bool field);

static Box layFrac(uint8_t i, int16_t x, int16_t b, uint8_t sz, bool draw, bool rec, uint8_t *endp, bool mix) {
  uint8_t e1 = 0, e2 = 0, e3 = 0; Box wh = {0, 0, 0}, n, d;
  uint8_t p = i + 1;
  if (mix) { wh = lay(p, 0, 0, sz, false, false, &e1, true); p = e1 + 1; }
  n = lay(p, 0, 0, sz, false, false, &e2, true);
  d = lay(e2 + 1, 0, 0, sz, false, false, &e3, true);
  int16_t fw = (n.w > d.w ? n.w : d.w) + 4;
  int16_t yb = b - 3, bn = yb - 2 - n.d, bd = yb + 1 + d.a;
  int16_t xf = x + (mix ? wh.w + 1 : 0);
  if (draw || rec) {
    if (mix) lay(i + 1, x, b, sz, draw, rec, 0, true);
    lay(p, xf + (fw - n.w) / 2, bn, sz, draw, rec, 0, true);
    lay(e2 + 1, xf + (fw - d.w) / 2, bd, sz, draw, rec, 0, true);
    if (draw) hline(xf + 1, xf + fw - 2, yb);
  }
  Box B; B.w = (mix ? wh.w + 1 : 0) + fw;
  int16_t a = n.a + n.d + 5, dd = d.a + d.d - 2;
  B.a = (int8_t)a; B.d = (int8_t)(dd > 0 ? dd : 0);
  if (mix) growBox(B, wh.a, wh.d);
  if (endp) *endp = e3;
  return B;
}
static Box lay(uint8_t i, int16_t x, int16_t b, uint8_t sz, bool draw, bool rec, uint8_t *endp, bool field) {
  Box B; B.w = 0; B.a = sz ? 5 : 7; B.d = sz ? 0 : 1;
  int16_t x0 = x; uint8_t inl = 0; bool dotNext = false; char tmp[2];
  for (;;) {
    if (rec && i == g_cur) { g_cx = x; g_cb = (int8_t)b; g_csz = sz; }
    if (i >= g_len) break;
    uint8_t t = g_t[i];
    if (t == T_SEP || t == T_END) {
      if (!inl) break;
      x += drawCh(x, b, sz, t == T_SEP ? ',' : ')', draw);
      if (t == T_END) inl--;
      i++; continue;
    }
    if (t == T_GAP) { x += 3; i++; continue; }
    if (t == T_TXT) { if (i + 1 < g_len) { growBox(B, 7, 1); x += drawCh(x, b, sz, (char)g_t[i + 1], draw); } i += 2; continue; }
    if (t == T_RDOT) {
      bool start = false;
      for (uint8_t j = i + 1; j < g_len && g_t[j] <= T_9; j++) { if (j + 1 < g_len && g_t[j + 1] == T_RDOT) { start = true; break; } }
      if (start) dotNext = true;
      else if (draw) { plot(x - 4, b - 8); plot(x - 3, b - 8); }
      growBox(B, 9, 0); i++; continue;
    }
    if (t == O_FRAC || t == O_MIX) {
      uint8_t e = 0; Box f = layFrac(i, x, b, sz, draw, rec, &e, t == O_MIX);
      growBox(B, f.a, f.d); x += f.w; i = e + 1; continue;
    }
    // Inverse trigonometric functions use conventional superscript -1 notation.
    if (t == T_ASIN || t == T_ACOS || t == T_ATAN) {
      const char *name = (t == T_ASIN) ? "sin" : (t == T_ACOS) ? "cos" : "tan";
      x += drawStr(name, x, b, sz, draw, &B);
      x += drawCh(x, b - 3, 1, '-', draw);
      x += drawCh(x, b - 3, 1, '1', draw);
      x += drawCh(x, b, sz, '(', draw);
      growBox(B, 9, 1);
      i++; continue;
    }
    if (t == O_NROOT || t == O_SQRT) {
      uint8_t ei = 0, er = 0;
      Box ix = {0, 0, 0}, r;
      uint8_t p = i + 1;
      int16_t signX = x;
      if (t == O_NROOT) {
        ix = lay(p, 0, 0, 1, false, false, &ei, true);
        p = ei + 1;
      }
      r = lay(p, 0, 0, sz, false, false, &er, true);
      int16_t signW = (t == O_NROOT ? ix.w + 1 : 0);
      int16_t xr = x + signW;
      int16_t barY = b - r.a - 1, botY = b + r.d;
      if (draw || rec) {
        if (t == O_NROOT) lay(i + 1, signX, b - 5, 1, draw, rec, 0, true);
        lay(p, xr + 4, b, sz, draw, rec, 0, true);
        if (draw) {
          lineDraw(xr, barY + (botY - barY) * 2 / 3, xr + 1, botY);
          lineDraw(xr + 1, botY, xr + 3, barY);
          hline(xr + 3, xr + 4 + r.w, barY);
        }
      }
      growBox(B, r.a + 2, r.d);
      if (t == O_NROOT) growBox(B, 9, 0);
      x += signW + 5 + r.w;
      i = (t == O_NROOT ? er + 1 : er + 1);
      continue;
    }
    if (t == O_POW || t == O_E10) {
      if (t == O_E10) x += drawStr(S_MUL "10", x, b, sz, draw, &B);
      uint8_t e = 0; Box ex = lay(i + 1, 0, 0, 1, false, false, &e, true);
      int16_t be = b - 3;
      if (draw || rec) lay(i + 1, x + 1, be, 1, draw, rec, 0, true);
      growBox(B, ex.a + 3, ex.d > 3 ? ex.d - 3 : 0);
      x += ex.w + 1; i = e + 1; continue;
    }
    if (t == T_DOT) {
      if (draw) { plot(x + 2, b - 1); plot(x + 3, b - 1); }
      growBox(B, 7, 0);
      x += 6; i++; continue;
    }
    const char *s = tokText(t, tmp);
    for (; *s; s++) {
      if (t <= T_9 && dotNext && draw) { plot(x + 2, b - 8); plot(x + 3, b - 8); }
      if (t <= T_9) dotNext = false;
      if (sz && smIdx(*s) >= 0) growBox(B, 5, 0); else growBox(B, 7, 1);
      x += drawCh(x, b, sz, *s, draw);
    }
    i++;
  }
  if (field && x == x0) { if (draw) drawPlaceholder(x, b, sz); x += sz ? 4 : 6; }
  B.w = x - x0;
  if (endp) *endp = i;
  return B;
}

// result tokens
static uint8_t rb[44], rl = 0;
static uint8_t g_resErr = 0;
static bool    g_showRes = false;
static Val     g_res;
static const char *ERR_TXT[] = {"", "Syntax ERROR", "Math ERROR", "Overflow ERROR", "Stack ERROR"};

// status line + full redraw
static const char *FMT_NAME[F_COUNT] = {"AUTO", "DEC", "FRAC", "MIX", "SCI"};
static bool g_shift = false, g_blink = true;

static void drawStatus() {
  char s[24]; char *q = s;
  *q++ = g_shift ? 'S' : ' '; *q++ = ' ';
  const char *a = g_rad ? "RAD" : "DEG"; while (*a) *q++ = *a++;
  *q++ = ' ';
  const char *f = FMT_NAME[g_fmt]; while (*f) *q++ = *f++;
  if (hIdx >= 0) { *q++ = ' '; *q++ = 'H'; *q++ = (char)('1' + hIdx); }
  *q = 0;
  drawStr(s, 0, 6, 0, true, 0);
  if (g_shift) for (uint8_t x = 0; x < 7; x++) g_buf[x] ^= 0xFF;
  char v[8]; q = v;
  if (g_vdd < 2400 && g_blink) { const char *l = "LOW!"; while (*l) *q++ = *l++; }
  else if (g_vdd >= 2400) { *q++ = (char)('0' + g_vdd / 1000); *q++ = '.'; *q++ = (char)('0' + (g_vdd / 100) % 10); *q++ = 'V'; }
  *q = 0;
  drawStr(v, 128 - 6 * (int16_t)strlen(v), 6, 0, true, 0);
}

static void renderAll() {
  g_t = ed; g_len = edLen; g_cur = cur;
  Box B = lay(0, 0, 0, 0, false, true, 0, false);
  int16_t scrollX = g_cx > 116 ? g_cx - 116 : 0;
  int16_t bY = 8 + B.a;
  if (B.a + B.d > 32) { int16_t cc = bY + g_cb; if (cc + 4 > 39) bY -= cc + 4 - 39; }
  Box R = {0, 0, 0};
  if (g_resErr) { R.w = 6 * (int16_t)strlen(ERR_TXT[g_resErr]); R.a = 7; R.d = 1; }
  else if (g_showRes) { g_t = rb; g_len = rl; g_cur = 255; R = lay(0, 0, 0, 0, false, false, 0, false); }
  int16_t rTop = 41 + (23 - (R.a + R.d)) / 2; if (rTop < 41) rTop = 41;
  int16_t bR = rTop + R.a - 1;
  int16_t rx = 127 - R.w; if (rx < 0) rx = 0;
  for (uint8_t p = 0; p < 8; p++) {
    memset(g_buf, 0, 128); g_page = p; g_mask = 0xFF;
    if (p == 0) drawStatus();
    g_mask = areaMask(8, 39, p);
    if (g_mask) {
      g_t = ed; g_len = edLen; g_cur = 255;
      lay(0, 2 - scrollX, bY, 0, true, false, 0, false);
      if (g_blink) {
        int16_t cx = 2 + g_cx - scrollX - 1; if (cx < 1) cx = 1;
        if (g_csz) vline(cx, bY + g_cb - 5, bY + g_cb); else vline(cx, bY + g_cb - 7, bY + g_cb + 1);
      }
    }
    g_mask = areaMask(41, 63, p);
    if (g_mask && g_resErr) drawStr(ERR_TXT[g_resErr], rx, bR, 0, true, 0);
    else if (g_mask && g_showRes) { g_t = rb; g_len = rl; g_cur = 255; lay(0, rx, bR, 0, true, false, 0, false); }
    g_mask = 0xFF;
    lcd_writePage(p, g_buf);
  }
}

//  ANSWER FORMATTING
static void rput(uint8_t t) { if (rl < sizeof(rb)) rb[rl++] = t; }
static void rdigits(u32 v, bool group) {
  uint8_t s[21], n = 0;
  do { s[n++] = (uint8_t)(v % 10); v /= 10; } while (v);
  for (uint8_t i = n; i > 0; i--) { rput(s[i - 1]); if (group && i > 1 && ((i - 1) % 3) == 0) rput(T_GAP); }
}
static void dsig(const Dec &a, uint8_t sig, uint8_t *dg, int16_t &ex) {
  u32 m = a.m; ex = a.e + 8;
  u32 p = (u32)P10[9 - sig]; m = (m + p / 2) / p;
  if (m >= (u32)P10[sig]) { m /= 10; ex++; }
  for (int8_t i = sig - 1; i >= 0; i--) { dg[i] = (uint8_t)(m % 10); m /= 10; }
}
static void emitSci(const Dec &a) {
  if (!a.m) { rput(0); return; }
  uint8_t dg[10]; int16_t ex; dsig(a, 9, dg, ex);
  uint8_t nd = 9; while (nd > 1 && dg[nd - 1] == 0) nd--;
  if (a.neg) rput(T_NEG);
  rput(dg[0]);
  if (nd > 1) { rput(T_DOT); for (uint8_t i = 1; i < nd; i++) rput(dg[i]); }
  rput(O_E10);
  if (ex < 0) { rput(T_NEG); ex = -ex; }
  rdigits((u32)ex, false); rput(T_END);
}
static bool emitDecimal(const Dec &a) {
  if (!a.m) { rput(0); return true; }
  if (g_fix == 0xFF) {
    uint8_t dg[9]; int16_t ex; dsig(a, 9, dg, ex);
    uint8_t nd = 9; while (nd > 1 && dg[nd - 1] == 0) nd--;
    if (ex >= 10) return false;
    if (ex < 0 && (-ex - 1) + nd > 12) return false;
    if (a.neg) rput(T_NEG);
    if (ex >= 0) {
      for (int16_t i = 0; i <= ex; i++) { rput(i < nd ? dg[i] : 0); if (g_group && i < ex && ((ex - i) % 3) == 0) rput(T_GAP); }
      if (nd > ex + 1) { rput(T_DOT); for (uint8_t i = ex + 1; i < nd; i++) rput(dg[i]); }
    } else {
      rput(0); rput(T_DOT);
      for (int16_t i = 0; i < -ex - 1; i++) rput(0);
      for (uint8_t i = 0; i < nd; i++) rput(dg[i]);
    }
    return true;
  }
  Dec ab = a; ab.neg = false;
  if (ab.e + 8 >= 10) return false;
  u32 iv = (u32)dnear(dmul(ab, dfromu(P10[g_fix], false)));
  uint8_t s[22], n = 0; u32 t = iv;
  do { s[n++] = (uint8_t)(t % 10); t /= 10; } while (t);
  while (n < g_fix + 1) s[n++] = 0;
  if (a.neg && iv) rput(T_NEG);
  for (uint8_t i = n; i > g_fix; i--) { rput(s[i - 1]); if (g_group && i - 1 > g_fix && ((i - 1 - g_fix) % 3) == 0) rput(T_GAP); }
  if (g_fix) { rput(T_DOT); for (uint8_t i = g_fix; i > 0; i--) rput(s[i - 1]); }
  return true;
}
static void buildResult(const Val &v, const char *unit) {
  rl = 0; uint8_t mode = g_fmt;
  if (mode == F_AUTO) mode = (v.rat && v.q != 1 && !v.dec) ? F_FRAC : F_DEC;
  bool ok = false;
  if ((mode == F_FRAC || mode == F_MIX) && v.rat && v.q != 1) {
    u32 an = (u32)(v.n < 0 ? -(i32)v.n : (i32)v.n), q = (u32)v.q;
    if (v.n < 0) rput(T_NEG);
    if (mode == F_MIX && an > q) {
      rput(O_MIX); rdigits(an / q, false); rput(T_SEP); rdigits(an % q, false); rput(T_SEP); rdigits(q, false); rput(T_END);
    } else { rput(O_FRAC); rdigits(an, false); rput(T_SEP); rdigits(q, false); rput(T_END); }
    ok = true;
  } else if (mode == F_SCI) { emitSci(v.d); ok = true; }
  if (!ok) { rl = 0; if (!emitDecimal(v.d)) { rl = 0; emitSci(v.d); } }
  if (unit && *unit) { rput(T_GAP); rput(T_GAP); for (; *unit; unit++) { rput(T_TXT); rput((uint8_t)*unit); } }
}

//  PERSISTENCE (EEPROM)
#define EE_MAGIC 0xC4
#define EE_ANS   16
#define ANS_SLOTS 15
static uint8_t ansSlot = 0, ansSeq = 0;
static uint8_t nextSeq(uint8_t s) { return s >= 254 ? 1 : s + 1; }

static void saveSettings() {
  EEPROM.update(0, EE_MAGIC);
  EEPROM.update(1, (g_rad ? 1 : 0) | (g_group ? 2 : 0));
  EEPROM.update(2, g_fix); EEPROM.update(3, g_autoOff);
  EEPROM.update(4, lcdCfg.contrast); EEPROM.update(5, g_fmt);
}
static void saveAns() {
  uint8_t s = (ansSlot + 1) % ANS_SLOTS, a = nextSeq(ansSeq), base = EE_ANS + s * 16;
  EEPROM.update(base + 1, 0);
  u32 m = g_ans.d.m; for (uint8_t i = 0; i < 4; i++) { EEPROM.update(base + 2 + i, (uint8_t)(m & 0xFF)); m >>= 8; }
  EEPROM.update(base + 10, (uint8_t)(g_ans.d.e & 0xFF)); EEPROM.update(base + 11, (uint8_t)((g_ans.d.e >> 8) & 0xFF));
  EEPROM.update(base + 12, g_ans.d.neg ? 1 : 0);
  EEPROM.update(base + 1, 1);
  EEPROM.update(base, a);
  ansSlot = s; ansSeq = a;
}
static void loadAll() {
  g_ans = vInt(0);
  if (EEPROM.read(0) == EE_MAGIC) {
    uint8_t f = EEPROM.read(1); g_rad = f & 1; g_group = (f & 2) != 0;
    g_fix = EEPROM.read(2); if (g_fix > 9) g_fix = 0xFF;
    g_autoOff = EEPROM.read(3); if (g_autoOff > 4) g_autoOff = 2;
    uint8_t c = EEPROM.read(4); if (c < 64) lcdCfg.contrast = c;
    g_fmt = EEPROM.read(5); if (g_fmt >= F_COUNT) g_fmt = F_AUTO;
  }
  int8_t best = -1;
  for (uint8_t s = 0; s < ANS_SLOTS; s++) {
    uint8_t a = EEPROM.read(EE_ANS + s * 16);
    if (a < 1 || a > 254) continue;
    uint8_t nx = EEPROM.read(EE_ANS + ((s + 1) % ANS_SLOTS) * 16);
    if (nx != nextSeq(a)) { best = s; ansSeq = a; }
  }
  if (best >= 0) {
    uint8_t base = EE_ANS + best * 16; ansSlot = best;
    if (EEPROM.read(base + 1) == 1) {
      u32 m = 0; for (int8_t i = 3; i >= 0; i--) m = (m << 8) | EEPROM.read(base + 2 + i);
      Dec d; d.m = m; d.e = (int16_t)(EEPROM.read(base + 10) | (EEPROM.read(base + 11) << 8)); d.neg = EEPROM.read(base + 12) != 0;
      if (m == 0 || (m >= MLO && m < MHI)) g_ans = vDec(d);
    }
  }
}

//  INPUT WAITING and generic menus
static bool g_dirty = true;
static uint32_t g_blinkT = 0, g_vddT = 0;

static void idleCheck() {
  uint16_t sec = AO_SEC[g_autoOff];
  if (sec && (uint32_t)(millis() - g_idle) > (uint32_t)sec * 1000UL) { hwSleep(); g_dirty = true; }
}
static uint8_t waitKey() {
  for (;;) {
    keypad_update();
    KeyEvent ev;
    if (keypad_poll(ev) && ev.pressed) { g_idle = millis(); return ev.key; }
    uint16_t sec = AO_SEC[g_autoOff];
    if (sec && (uint32_t)(millis() - g_idle) > (uint32_t)sec * 1000UL) { hwSleep(); return 0; }
  }
}
static void menuDrawLine(uint8_t p, const char *s, bool sel) {
  memset(g_buf, 0, 128); g_page = p; g_mask = 0xFF;
  drawStr(s, 2, 8 * p + 6, 0, true, 0);
  if (sel) for (uint8_t x = 0; x < 128; x++) g_buf[x] ^= 0xFF;
  lcd_writePage(p, g_buf);
}
static uint8_t menuPick(const char *title, uint8_t n, void (*get)(uint8_t, char *), uint8_t sel) {
  uint8_t top = 0;
  for (;;) {
    if (sel < top) top = sel;
    if (sel >= top + 7) top = sel - 6;
    menuDrawLine(0, title, false);
    for (uint8_t p = 1; p < 8; p++) {
      uint8_t idx = top + p - 1; char s[24];
      if (idx < n) { get(idx, s); menuDrawLine(p, s, idx == sel); } else menuDrawLine(p, "", false);
    }
    uint8_t k = waitKey();
    if (!k) continue;
    if (k == 4) sel = sel ? sel - 1 : n - 1;
    else if (k == 9) sel = (sel + 1 < n) ? sel + 1 : 0;
    else if (k == 5 || k == 35) return sel;
    else if (k == 3 || k == 2 || k == 20) return 255;
  }
}
// menu item providers
static void getConst(uint8_t i, char *s) { strcpy(s, CN[i].lab); if (i == 0) { s[0] = '\x82'; s[1] = ' '; strcpy(s + 2, "pi"); }  }

// settings
static void settingsMenu() {
  uint8_t sel = 0;
  for (;;) {
    char s[24];
    for (uint8_t p = 0; p < 8; p++) {
      s[0] = 0;
      switch (p) {
        case 0: strcpy(s, "SETTINGS"); break;
        case 1: strcpy(s, "Angle      "); strcat(s, g_rad ? "RAD" : "DEG"); break;
        case 2: strcpy(s, "Decimals   "); if (g_fix == 0xFF) strcat(s, "Norm"); else { char d[3] = {(char)('0' + g_fix), 0, 0}; strcat(s, "Fix "); strcat(s, d); } break;
        case 3: strcpy(s, "Grouping   "); strcat(s, g_group ? "On" : "Off"); break;
        case 4: { strcpy(s, "Auto-off   "); static const char *const n[5] = {"30 s", "1 min", "2 min", "5 min", "Never"}; strcat(s, n[g_autoOff]); } break;
        case 5: { strcpy(s, "Contrast   "); char d[4] = {(char)('0' + lcdCfg.contrast / 10), (char)('0' + lcdCfg.contrast % 10), 0, 0}; strcat(s, d); } break;
        case 6: strcpy(s, "<  > change   = exit"); break;
      }
      menuDrawLine(p, s, p == sel + 1);
    }
    uint8_t k = waitKey();
    if (!k) continue;
    if (k == 4 && sel) sel--; else if (k == 9 && sel < 4) sel++;
    else if (k == 3 || k == 5) {
      int8_t d = (k == 5) ? 1 : -1;
      switch (sel) {
        case 0: g_rad = !g_rad; break;
        case 1: { int8_t v = (g_fix == 0xFF) ? -1 : (int8_t)g_fix; v += d; if (v < -1) v = 9; if (v > 9) v = -1; g_fix = (v < 0) ? 0xFF : (uint8_t)v; } break;
        case 2: g_group = !g_group; break;
        case 3: g_autoOff = (uint8_t)((g_autoOff + 5 + d) % 5); break;
        case 4: { int8_t v = (int8_t)lcdCfg.contrast + d * 2; if (v < 0) v = 0; if (v > 63) v = 63; lcdCfg.contrast = (uint8_t)v; lcd_applyConfig(); } break;
      }
    } else if (k == 35 || k == 2 || k == 20) { saveSettings(); return; }
  }
}

//  CALCULATOR LOGIC (key handling, evaluate, history)
static void clearResult() { g_showRes = false; g_resErr = 0; }
static void prepEdit(bool opLike) {
  g_resErr = 0;
  if (g_showRes) {
    edClear(); g_showRes = false; hIdx = -1;
    if (opLike) edIns1(T_ANS);
  } else if (hIdx >= 0) hIdx = -1;
}
static void evalForView() {
  Val v;
  if (edLen && evalTokens(ed, edLen, v)) { g_res = v; buildResult(v, 0); g_resErr = 0; g_showRes = true; }
  else { g_resErr = edLen ? g_err : 0; g_showRes = false; }
}
static void doEquals() {
  Val v;
  if (g_showRes) return;
  if (edLen == 0) return;
  if (!evalTokens(ed, edLen, v)) {
    g_resErr = g_err; g_showRes = false;
    if (g_err == E_SYN && g_errPos <= edLen) cur = g_errPos;
    return;
  }
  g_res = v; g_ans = v;
  buildResult(v, 0);
  saveAns(); if (edLen) histPush();
  hIdx = -1; g_resErr = 0; g_showRes = true; cur = edLen;
}
static void histNav(int8_t dir) {
  if (dir > 0) {
    if (hIdx + 1 >= hCount) return;
    if (hIdx < 0) { stashLen = edLen; stashCur = cur; memcpy(stash, ed, edLen); }
    hIdx++; histLoad(hIdx); evalForView();
  } else {
    if (hIdx < 0) return;
    hIdx--;
    if (hIdx < 0) { edLen = stashLen; cur = stashCur; memcpy(ed, stash, edLen); clearResult(); }
    else { histLoad(hIdx); evalForView(); }
  }
}
static void startEditing() { if (g_showRes) { g_showRes = false; cur = edLen; if (hIdx >= 0) hIdx = -1; } g_resErr = 0; }

static void insertDigit(uint8_t d) { prepEdit(false); edIns1(d); }
static void insertOp(uint8_t t) { prepEdit(true); edIns1(t); }

static void homeMenu() { settingsMenu(); }
static void constMenu() {
  uint8_t i = menuPick("CONSTANTS", 2, getConst, 0);
  if (i != 255) { prepEdit(false); edIns1((uint8_t)(T_CONST + i)); }
}

static void handleKey(uint8_t k) {
  bool sh = g_shift; g_shift = false; g_dirty = true;
  switch (k) {
    case 1:  g_shift = !sh; return;
    case 2:  homeMenu(); return;
    case 3:  if (g_showRes) startEditing(); else if (cur) cur--; return;
    case 5:  if (g_showRes) startEditing(); else if (cur < edLen) cur++; return;
    case 4:  { uint8_t f; if (!g_showRes && encloser(cur, f) >= 0) edMoveField(-1); else histNav(+1); } return;
    case 9:  { uint8_t f; if (!g_showRes && encloser(cur, f) >= 0) edMoveField(+1); else histNav(-1); } return;
    case 6:  if (sh) constMenu(); else { prepEdit(false); edIns1(T_ANS); } return;
    case 7:  prepEdit(false); if (sh) insTemplate(O_MIX, 2, 1); else insFrac(); return;
    case 8:  if (sh) { prepEdit(false); insTemplate(O_NROOT, 1, 1); } else { prepEdit(false); insTemplate(O_SQRT, 0, 1); } return;
    case 10: prepEdit(true);  if (sh) insTemplate(O_POW, 0, 1); else insSquare(); return;
    case 11: prepEdit(false); edIns1(sh ? T_ASIN : T_SIN); return;
    case 12: prepEdit(false); edIns1(sh ? T_ACOS : T_COS); return;
    case 13: prepEdit(false); edIns1(sh ? T_ATAN : T_TAN); return;
    case 14: prepEdit(false); edIns1(sh ? T_RDOT : T_LP); return;
    case 15: prepEdit(false); edIns1(sh ? T_FACT : T_RP); return;
    case 16: if (!sh) insertDigit(7); return;
    case 17: if (!sh) insertDigit(8); return;
    case 18: if (!sh) insertDigit(9); return;
    case 21: if (!sh) insertDigit(4); return;
    case 22: if (!sh) insertDigit(5); return;
    case 23: if (!sh) insertDigit(6); return;
    case 26: if (!sh) insertDigit(1); return;
    case 27: if (!sh) insertDigit(2); return;
    case 28: if (!sh) insertDigit(3); return;
    case 31: if (!sh) insertDigit(0); return;
    case 32: if (!sh) { prepEdit(false); edIns1(T_DOT); } return;
    case 19: startEditing(); edBackspace(); return;
    case 20: if (sh) { hwSleep(); } else { edClear(); clearResult(); hIdx = -1; } return;
    case 24: if (!sh) insertOp(T_MUL); return;
    case 25: if (!sh) insertOp(T_DIV); return;
    case 29: if (!sh) insertOp(T_ADD); return;
    case 30: if (!sh) { if (g_showRes) insertOp(T_SUB); else { prepEdit(false); edIns1(prevIsOperand() ? T_SUB : T_NEG); } } return;
    case 33: if (!sh) { prepEdit(true); insTemplate(O_E10, 0, 1); } return;
    case 34:
      if (sh) { if (!g_showRes) { g_rad = !g_rad; saveSettings(); } }
      else { g_fmt = (uint8_t)((g_fmt + 1) % F_COUNT); if (g_showRes) { buildResult(g_res, 0); } saveSettings(); }
      return;
    case 35: doEquals(); return;
  }
}

//  ARDUINO ENTRY POINTS
void setup() {
  keypad_init();
  loadAll();
  lcd_init();
  g_vdd = readVddMv();
  g_idle = millis();
  keypad_flush();
}

void loop() {
  static uint32_t holdT = 0, repT = 0; static uint8_t holdK = 0;
  keypad_update();
  KeyEvent ev;
  while (keypad_poll(ev)) {
    if (ev.pressed) { g_idle = millis(); handleKey(ev.key); holdK = ev.key; holdT = repT = millis(); g_blink = true; g_blinkT = millis(); }
    else if (ev.key == holdK) holdK = 0;
  }
  uint32_t now = millis();
  if (holdK && (holdK == 3 || holdK == 4 || holdK == 5 || holdK == 9 || holdK == 19) && keypad_isDown(holdK)
      && now - holdT > 400 && now - repT > 80) { repT = now; handleKey(holdK); }
  if (now - g_blinkT > 500) { g_blinkT = now; g_blink = !g_blink; g_dirty = true; }
  if (now - g_vddT > 5000) { g_vddT = now; g_vdd = readVddMv(); g_dirty = true; }
  idleCheck();
  if (g_dirty) { g_dirty = false; renderAll(); }
}