#include "photo.h"
#include <JPEGDEC.h>
#include <stdlib.h>
#ifdef ARDUINO
#include <Arduino.h>
void *photoAlloc(uint32_t bytes) { return ps_malloc(bytes); }
#else
void *photoAlloc(uint32_t bytes) { return malloc(bytes); }
#endif

struct Canvas { uint16_t *px; int w, h; };

static int draw(JPEGDRAW *d) {
  Canvas *c = (Canvas *)d->pUser;
  for (int y = 0; y < d->iHeight && d->y + y < c->h; y++)
    for (int x = 0; x < d->iWidthUsed && d->x + x < c->w; x++)
      c->px[(d->y + y) * c->w + d->x + x] = d->pPixels[y * d->iWidth + x];
#ifdef ARDUINO
  static int calls = 0;
  if (++calls % 32 == 0) delay(1);   // Watchdog: grosse Fotos dauern mehrere Sekunden
#endif
  return 1;
}

// Flaechenmittel aus dem Zwischenbild, damit nichts flimmert
static uint16_t average(const Canvas &c, float x0, float y0, float step) {
  int ax = (int)x0, ay = (int)y0, bx = (int)(x0 + step), by = (int)(y0 + step), n = 0;
  uint32_t r = 0, g = 0, b = 0;
  if (bx <= ax) bx = ax + 1;
  if (by <= ay) by = ay + 1;
  for (int y = ay; y < by && y < c.h; y++)
    for (int x = ax; x < bx && x < c.w; x++) {
      uint16_t p = c.px[y * c.w + x];
      r += p >> 11; g += p >> 5 & 63; b += p & 31; n++;
    }
  if (!n) return 0;
  return (r + n / 2) / n << 11 | (g + n / 2) / n << 5 | (b + n / 2) / n;
}

uint16_t *photoDecode(uint8_t *jpeg, int length) {
  JPEGDEC *decoder = new JPEGDEC();   // rund 18 KB, zu gross fuer den Stack
  Canvas c = {};
  uint16_t *out = nullptr;
  if (decoder->openRAM(jpeg, length, draw)) {
    int w = decoder->getWidth(), h = decoder->getHeight(), shortSide = w < h ? w : h, scale = 1, option = 0;
    if (shortSide / 8 >= PHOTO_SIZE || decoder->getJPEGType() == JPEG_MODE_PROGRESSIVE) { scale = 8; option = JPEG_SCALE_EIGHTH; }
    else if (shortSide / 4 >= PHOTO_SIZE) { scale = 4; option = JPEG_SCALE_QUARTER; }
    else if (shortSide / 2 >= PHOTO_SIZE) { scale = 2; option = JPEG_SCALE_HALF; }
    c.w = w / scale;
    c.h = h / scale;
    int turned = decoder->getOrientation();
    if (c.w > 0 && c.h > 0) c.px = (uint16_t *)photoAlloc(c.w * c.h * 2);
    if (c.px) {
      memset(c.px, 0, c.w * c.h * 2);
      decoder->setPixelType(RGB565_LITTLE_ENDIAN);
      decoder->setUserPointer(&c);
      if (decoder->decode(0, 0, option)) out = (uint16_t *)photoAlloc(PHOTO_SIZE * PHOTO_SIZE * 2);
    }
    if (out) {
      float step = (float)(c.w < c.h ? c.w : c.h) / PHOTO_SIZE;
      float left = (c.w - PHOTO_SIZE * step) / 2, top = (c.h - PHOTO_SIZE * step) / 2;
      const int last = PHOTO_SIZE - 1;
      for (int y = 0; y < PHOTO_SIZE; y++)
        for (int x = 0; x < PHOTO_SIZE; x++) {
          int sx = x, sy = y;   // EXIF-Ausrichtung
          if (turned == 3) { sx = last - x; sy = last - y; }
          else if (turned == 6) { sx = y; sy = last - x; }
          else if (turned == 8) { sx = last - y; sy = x; }
          out[y * PHOTO_SIZE + x] = average(c, left + sx * step, top + sy * step, step);
        }
    }
    decoder->close();
  }
  free(c.px);
  delete decoder;
  return out;
}
