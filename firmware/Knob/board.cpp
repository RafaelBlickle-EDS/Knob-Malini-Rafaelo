// Treiber fuer das Elecrow CrowPanel 1.28" (DHE38128D, 240x240). Pins und Stecker: doc/hardware.md
#pragma GCC optimize("O3")
#include "board.h"
#include <Arduino.h>
#include <Wire.h>
#include <lvgl.h>
#include <Arduino_GFX_Library.h>

static const int PIN_POWER_LCD = 1, PIN_POWER_EXT = 2;   // HIGH = an: Display/Touch, 5 V an UART- und I2C-Stecker
static const int PIN_POWER_LIGHT = 40;   // gruene LED, LOW = an
static const int PIN_LCD_DC = 3, PIN_LCD_CS = 9, PIN_LCD_SCK = 10, PIN_LCD_MOSI = 11, PIN_LCD_RST = 14;
static const int PIN_BACKLIGHT = 46;
static const int PIN_SDA = 6, PIN_SCL = 7, PIN_TOUCH_RST = 13;
static const uint8_t TOUCH_ADDR = 0x15;              // CST816D
static const int PIN_ENC_A = 45, PIN_ENC_B = 42, PIN_ENC_SWITCH = 41;
static const int PIN_RING_LED = 48;
static const int PIN_EXT_BUTTON = 44;                // externer Taster: UART-Stecker Pin 1 gegen Pin 4 (GND)
static const uint32_t LONG_PRESS_MS = 400;

static Arduino_DataBus *bus = new Arduino_ESP32SPI(PIN_LCD_DC, PIN_LCD_CS, PIN_LCD_SCK, PIN_LCD_MOSI, GFX_NOT_DEFINED);
static Arduino_GFX *gfx = new Arduino_GC9A01(bus, PIN_LCD_RST, 0, true);
static bool displayStart() {
  if (!gfx->begin(80000000)) return false;
  gfx->fillScreen(0x0000);
  gfx->fillScreen(0x0000);
  return true;
}
static void displayDraw(int x, int y, int w, int h, uint16_t *px) { gfx->draw16bitRGBBitmap(x, y, px, w, h); }
static QueueHandle_t turns;

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pxMap) {
  displayDraw(area->x1, area->y1, area->x2 - area->x1 + 1, area->y2 - area->y1 + 1, (uint16_t *)pxMap);
  lv_display_flush_ready(display);
}

// Langes Beruehren fuehrt zurueck, wie langes Druecken am Knopf
static void holdBack(lv_indev_t *indev, bool touched) {
  static uint32_t since = 0;
  static bool sent = false;
  if (!touched) { since = 0; sent = false; return; }
  if (!since) since = millis();
  if (sent || millis() - since < LONG_PRESS_MS + 200) return;
  sent = true;
  InputEvent e = IN_BACK;
  xQueueSend(turns, &e, 0);
  lv_indev_wait_release(indev);   // Loslassen soll nichts antippen
}

static void readTouch(lv_indev_t *indev, lv_indev_data_t *data) {
  data->state = LV_INDEV_STATE_RELEASED;
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0x02);   // Anzahl Finger, dann X und Y
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(TOUCH_ADDR, (uint8_t)5) != 5) return;
  uint8_t d[5];
  for (uint8_t &v : d) v = Wire.read();
  holdBack(indev, d[0] != 0);
  if (!d[0]) return;
  data->point.x = constrain((d[1] & 0x0F) << 8 | d[2], 0, SCREEN_SIZE - 1);
  data->point.y = constrain((d[3] & 0x0F) << 8 | d[4], 0, SCREEN_SIZE - 1);
  data->state = LV_INDEV_STATE_PRESSED;
}

// Fuenf WS2812 am Rand, gedimmt
void boardRing(const uint32_t *rgb) {
  static rmt_data_t bits[RING_LEDS * 24];
  for (int i = 0; i < RING_LEDS * 24; i++) {
    uint32_t c = rgb[i / 24];
    uint32_t grb = ((c >> 8 & 255) / 4) << 16 | ((c >> 16 & 255) / 4) << 8 | (c & 255) / 4;
    bool one = grb >> (23 - i % 24) & 1;
    bits[i].level0 = 1; bits[i].duration0 = one ? 8 : 4;
    bits[i].level1 = 0; bits[i].duration1 = one ? 4 : 8;
  }
  rmtWrite(PIN_RING_LED, bits, RING_LEDS * 24, RMT_WAIT_FOR_EVER);
}

// Drehring: genau ein Schritt, sobald er wieder in der Raststellung steht. Vier Flanken je Rastung,
// zwei genuegen fuer die Richtung, falls beim Prellen welche verloren gehen.
static uint8_t encoderRest, encoderLast;   // Rest: Pegel in der Raststellung, beim Start gelesen
static uint8_t IRAM_ATTR encoderPins() { return digitalRead(PIN_ENC_A) << 1 | digitalRead(PIN_ENC_B); }
static void IRAM_ATTR encoderISR() {
  static const int8_t STEP[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  static int8_t count = 0;
  uint8_t now = encoderPins();
  count += STEP[encoderLast << 2 | now];
  encoderLast = now;
  if (now != encoderRest) return;
  int8_t moved = count;
  count = 0;
  if (moved > -2 && moved < 2) return;   // nur gewackelt
  InputEvent e = moved > 0 ? IN_RIGHT : IN_LEFT;
  xQueueSendFromISR(turns, &e, nullptr);
}

// Entprellter Taster: kurz beim Loslassen, lang sobald die Zeit erreicht ist
struct Button {
  bool raw = false, down = false, longSent = false;
  uint32_t changedAt = 0, downAt = 0;
  int update(bool pressed) {   // 0 nichts, 1 kurz, 2 lang
    uint32_t now = millis();
    if (pressed != raw) { raw = pressed; changedAt = now; }
    if (raw != down && now - changedAt >= 30) {
      down = raw;
      if (down) { downAt = now; longSent = false; }
      else if (!longSent) return 1;
    }
    if (down && !longSent && now - downAt >= LONG_PRESS_MS) { longSent = true; return 2; }
    return 0;
  }
};
static Button ringButton, extButton;

// Knoepfe in eigenem Task abfragen, sonst gehen kurze Klicks waehrend des Zeichnens verloren
static void buttonTask(void *) {
  for (;;) {
    int ring = ringButton.update(digitalRead(PIN_ENC_SWITCH) == LOW);
    if (ring) { InputEvent e = ring == 1 ? IN_PRESS : IN_BACK; xQueueSend(turns, &e, 0); }
    int ext = extButton.update(digitalRead(PIN_EXT_BUTTON) == LOW);
    if (ext) { InputEvent e = ext == 1 ? IN_EXT_SHORT : IN_EXT_LONG; xQueueSend(turns, &e, 0); }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void boardInit() {
  pinMode(PIN_POWER_LCD, OUTPUT); digitalWrite(PIN_POWER_LCD, HIGH);
  pinMode(PIN_POWER_EXT, OUTPUT); digitalWrite(PIN_POWER_EXT, HIGH);
  pinMode(PIN_POWER_LIGHT, OUTPUT); digitalWrite(PIN_POWER_LIGHT, LOW);
  if (rmtInit(PIN_RING_LED, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000)) {
    static const uint32_t OFF[RING_LEDS] = {};
    boardRing(OFF);
  }

  pinMode(PIN_TOUCH_RST, OUTPUT);
  digitalWrite(PIN_TOUCH_RST, LOW); delay(20);
  digitalWrite(PIN_TOUCH_RST, HIGH); delay(100);
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0xFE);   // Touch nicht schlafen legen
  Wire.write(0xFF);
  if (Wire.endTransmission() != 0) Serial.println("Touch nicht gefunden");

  if (!displayStart()) Serial.println("Display-Start fehlgeschlagen");

  pinMode(PIN_ENC_A, INPUT);
  pinMode(PIN_ENC_B, INPUT);
  pinMode(PIN_ENC_SWITCH, INPUT_PULLUP);
  pinMode(PIN_EXT_BUTTON, INPUT_PULLUP);

  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  // Zeichenpuffer im schnellen internen Speicher: 40 Zeilen am Stueck
  size_t size = SCREEN_SIZE * 40 * sizeof(uint16_t);
  void *buf = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!buf) { Serial.println("Zu wenig Speicher fuer den Zeichenpuffer"); for (;;) delay(1000); }
  lv_display_t *display = lv_display_create(SCREEN_SIZE, SCREEN_SIZE);
  lv_display_set_flush_cb(display, flush);
  lv_display_set_buffers(display, buf, nullptr, size, LV_DISPLAY_RENDER_MODE_PARTIAL);

  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, readTouch);

  ledcAttach(PIN_BACKLIGHT, 5000, 8);
  boardSetBrightness(80);

  turns = xQueueCreate(16, sizeof(InputEvent));
  encoderRest = encoderLast = encoderPins();
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), encoderISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), encoderISR, CHANGE);
  xTaskCreatePinnedToCore(buttonTask, "btn", 2048, nullptr, 3, nullptr, 0);
}

void boardSetBrightness(int percent) {
  ledcWrite(PIN_BACKLIGHT, constrain(percent, 0, 100) * 255 / 100);
}

InputEvent boardPoll() {
  InputEvent e;
  return xQueueReceive(turns, &e, 0) == pdTRUE ? e : IN_NONE;
}
