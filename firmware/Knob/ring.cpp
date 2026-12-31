#include "ring.h"
#include "board.h"
#include <lvgl.h>
#include <math.h>
#include <string.h>

static const uint32_t FIREWORK_MS = 2200, FLASH_MS = 2400, SUCCESS_MS = 1500;
static const uint32_t SPARKS[] = {0xff2060, 0xffa000, 0xffe060, 0x30ff60, 0x20a0ff, 0xc040ff, 0xffffff};

static uint32_t fireworkAt, flashAt, successAt, flashColor;
static bool firework, flash, success, wasSetup;
static float glow[RING_LEDS];
static uint32_t spark[RING_LEDS];

static uint32_t scale(uint32_t rgb, float level) {
  level = LV_CLAMP(0.0f, level, 1.0f);
  uint32_t r = (rgb >> 16 & 255) * level, g = (rgb >> 8 & 255) * level, b = (rgb & 255) * level;
  return r << 16 | g << 8 | b;
}

// Weiches Auf und Ab von 0 bis 1
static float breathe(uint32_t t, uint32_t period) {
  return 0.5f - 0.5f * cosf(t % period * 2 * (float)M_PI / period);
}

// Zwei Schlaege kurz nacheinander, dann Pause
static float heartbeat(uint32_t t) {
  float x = t % 1000;
  auto beat = [x](float at, float width) { float d = (x - at) / width; return expf(-d * d); };
  return beat(150, 60) + 0.6f * beat(400, 80);
}

// Licht laeuft im Kreis: vorn weich an, dahinter ein Schweif. Eine Runde wie der Ring auf dem Display
static float orbit(uint32_t t, int led) {
  float behind = fmodf(t % 1200 * RING_LEDS / 1200.0f - led + RING_LEDS, RING_LEDS);
  float level = behind > RING_LEDS - 1 ? behind - (RING_LEDS - 1) : LV_MAX(0.0f, 1 - behind / 3);
  return 0.03f + 0.8f * level * level;
}

void ringFirework() {
  firework = true;
  fireworkAt = lv_tick_get();
  memset(glow, 0, sizeof glow);
}

void ringFlash(uint32_t rgb) {
  flash = true;
  flashAt = lv_tick_get();
  flashColor = rgb;
}

void ringTick(const RingScene &s) {
  uint32_t now = lv_tick_get(), color = 0;
  if (s.setup) wasSetup = true;
  else if (wasSetup && s.online) { wasSetup = false; success = true; successAt = now; }
  if (firework && now - fireworkAt >= FIREWORK_MS) firework = false;
  if (flash && now - flashAt >= FLASH_MS) flash = false;
  if (success && now - successAt >= SUCCESS_MS) success = false;

  uint32_t leds[RING_LEDS];
  if (firework) {
    uint32_t t = now - fireworkAt;
    for (int i = 0; i < RING_LEDS; i++) {
      glow[i] *= 0.88f;
      // Funken nur bis kurz vor Schluss, damit das Feuerwerk ausglimmt
      if (t < FIREWORK_MS - 500 && glow[i] < 0.3f && lv_rand(0, 9) == 0) {
        glow[i] = 1;
        spark[i] = SPARKS[lv_rand(0, sizeof SPARKS / sizeof *SPARKS - 1)];
      }
      leds[i] = scale(spark[i], glow[i]);
    }
  } else if (s.loading && !success) {
    for (int i = 0; i < RING_LEDS; i++) leds[i] = scale(0xff2080, orbit(now, i));
  } else {
    if (s.setup) color = scale(0x0050ff, 0.08f + 0.6f * breathe(now, 3000));
    else if (success) color = scale(0x00ff40, 1 - (float)(now - successAt) / SUCCESS_MS);
    else if (s.mail) color = scale(0x00ff40, 0.05f + 0.7f * breathe(now, 1800));
    else if (flash) color = scale(flashColor, breathe(now - flashAt, FLASH_MS / 3));

    else if (s.dueToday && !s.gallery) color = scale(0xff3080, 0.4f * breathe(now, 4000));
    else if (s.gallery) color = scale(0xff0000, 0.6f + 0.4f * heartbeat(now));
    for (uint32_t &led : leds) led = color;
  }

  static uint32_t shown[RING_LEDS];   // boardInit() schaltet die LEDs aus
  if (!memcmp(shown, leds, sizeof leds)) return;
  memcpy(shown, leds, sizeof leds);
  boardRing(leds);
}
