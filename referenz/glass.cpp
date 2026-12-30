#pragma GCC optimize("O3")
#include "glass.h"
#include "board_config.h"
#include "assets.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef ARDUINO
#include <esp_heap_caps.h>
static void *bigAlloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }
#else
static void *bigAlloc(size_t n) { return malloc(n); }
#endif

static const int SIZE = SCREEN_SIZE;
static const int SHADOW_PAD = 16;

struct Canvas {
  lv_image_dsc_t dsc;
  uint8_t *px;
  size_t capacity;
};

// Ordered Dithering gegen Farbstufen im 16-Bit-Bild
static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

// Bilineare Abtastung eines BG_SMALL-Bildes an Bildschirmposition (x, y)
static void sample(const uint8_t *src, int x, int y, float out[3]) {
  float fx = (x + 0.5f) * BG_SMALL / SIZE - 0.5f, fy = (y + 0.5f) * BG_SMALL / SIZE - 0.5f;
  fx = fx < 0 ? 0 : fx > BG_SMALL - 1 ? BG_SMALL - 1 : fx;
  fy = fy < 0 ? 0 : fy > BG_SMALL - 1 ? BG_SMALL - 1 : fy;
  int x0 = (int)fx, y0 = (int)fy;
  int x1 = x0 < BG_SMALL - 1 ? x0 + 1 : x0, y1 = y0 < BG_SMALL - 1 ? y0 + 1 : y0;
  float ax = fx - x0, ay = fy - y0;
  for (int c = 0; c < 3; c++) {
    float top = src[(y0 * BG_SMALL + x0) * 3 + c] * (1 - ax) + src[(y0 * BG_SMALL + x1) * 3 + c] * ax;
    float bottom = src[(y1 * BG_SMALL + x0) * 3 + c] * (1 - ax) + src[(y1 * BG_SMALL + x1) * 3 + c] * ax;
    out[c] = top * (1 - ay) + bottom * ay;
  }
}

static uint8_t clamp8(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)v; }
static float clamp1(float v) { return v <= 0 ? 0 : v >= 1 ? 1 : v; }

static lv_image_dsc_t background;

void glassInit() {
  uint16_t *px = (uint16_t *)bigAlloc(SIZE * SIZE * 2);
  if (!px) return;
  for (int y = 0; y < SIZE; y++) {
    for (int x = 0; x < SIZE; x++) {
      float c[3];
      sample(asset_wall, x, y, c);
      float d = (BAYER[y & 3][x & 3] + 0.5f) / 16.0f;
      px[y * SIZE + x] = (clamp8(c[0] + d * 8) >> 3) << 11 | (clamp8(c[1] + d * 4) >> 2) << 5 | (clamp8(c[2] + d * 8) >> 3);
    }
  }
  background.header.magic = LV_IMAGE_HEADER_MAGIC;
  background.header.cf = LV_COLOR_FORMAT_RGB565;
  background.header.w = SIZE;
  background.header.h = SIZE;
  background.header.stride = SIZE * 2;
  background.data_size = SIZE * SIZE * 2;
  background.data = (const uint8_t *)px;
}

void glassBackground(lv_obj_t *screen) {
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x0D1F3B), 0);
  if (!background.data) return;
  lv_obj_t *image = lv_image_create(screen);
  lv_image_set_src(image, &background);
  lv_obj_set_pos(image, 0, 0);
}

// Abstand zur Kante eines abgerundeten Rechtecks (negativ = innen)
static float distance(float px, float py, float halfW, float halfH, float r) {
  float qx = fabsf(px) - (halfW - r), qy = fabsf(py) - (halfH - r);
  float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
  float inside = qx > qy ? qx : qy;
  return (inside < 0 ? inside : 0) + sqrtf(ox * ox + oy * oy) - r;
}

void glassPaint(lv_obj_t *obj, float cx, float cy, float w, float h, float radius, const GlassStyle &s) {
  Canvas *canvas = (Canvas *)lv_obj_get_user_data(obj);
  if (!canvas) return;
  int pad = s.shadow ? SHADOW_PAD : 1;
  int left = (int)floorf(cx - w / 2) - pad, top = (int)floorf(cy - h / 2) - pad;
  int bw = (int)ceilf(w) + 2 * pad + 1, bh = (int)ceilf(h) + 2 * pad + 1;
  size_t bytes = (size_t)bw * bh * 4;
  if (bytes > canvas->capacity) {
    free(canvas->px);
    canvas->px = (uint8_t *)bigAlloc(bytes);
    canvas->capacity = canvas->px ? bytes : 0;
    if (!canvas->px) return;
  }

  const uint8_t *backdrop = s.frosted ? asset_frost : asset_wall;
  float tint[3] = {float(s.tint >> 16 & 255), float(s.tint >> 8 & 255), float(s.tint & 255)};
  float ink[3] = {float(s.iconColor >> 16 & 255), float(s.iconColor >> 8 & 255), float(s.iconColor & 255)};

  for (int j = 0; j < bh; j++) {
    for (int i = 0; i < bw; i++) {
      int sx = left + i, sy = top + j;
      float x = sx + 0.5f - cx, y = sy + 0.5f - cy;
      float d = distance(x, y, w / 2, h / 2, radius);
      float cover = clamp1(0.5f - d);
      float shade = 0;
      if (s.shadow && cover < 1) shade = 0.4f * clamp1(0.5f - distance(x, y - 6, w / 2, h / 2, radius) / 16.0f);
      uint8_t *p = canvas->px + (j * bw + i) * 4;
      float alpha = cover + shade * (1 - cover);
      if (alpha <= 0) { memset(p, 0, 4); continue; }

      float c[3] = {0, 0, 0};
      if (cover > 0) {
        sample(backdrop, sx, sy, c);
        // Kante: oben hell, in der Mitte schwach, unten wieder etwas heller
        float v = clamp1((y + h / 2) / h);
        float rim = v < 0.5f ? 0.42f - 0.56f * v : 0.14f + 0.2f * (v - 0.5f);
        rim *= clamp1(1.25f - fabsf(d + 0.75f));
        float ic = 0;
        if (s.icon) {
          float u = x / s.iconScale + ICON_CELL / 2 - 0.5f, t = y / s.iconScale + ICON_CELL / 2 - 0.5f;
          if (u >= 0 && t >= 0 && u < ICON_CELL - 1 && t < ICON_CELL - 1) {
            int u0 = (int)u, t0 = (int)t;
            float au = u - u0, at = t - t0;
            const uint8_t *m = s.icon + t0 * ICON_CELL + u0;
            ic = ((m[0] * (1 - au) + m[1] * au) * (1 - at) + (m[ICON_CELL] * (1 - au) + m[ICON_CELL + 1] * au) * at) / 255.0f;
          }
        }
        float dither = (BAYER[sy & 3][sx & 3] + 0.5f) / 16.0f;
        for (int k = 0; k < 3; k++) {
          c[k] = c[k] * (1 - s.opacity) + tint[k] * s.opacity;
          c[k] = c[k] * (1 - rim) + 255 * rim;
          c[k] = c[k] * (1 - ic) + ink[k] * ic;
          c[k] += dither * (k == 1 ? 4 : 8);
        }
      }
      // Schatten ist schwarz, daher zaehlt fuer die Farbe nur der Anteil der Flaeche
      float mix = cover / alpha;
      p[0] = clamp8(c[2] * mix);
      p[1] = clamp8(c[1] * mix);
      p[2] = clamp8(c[0] * mix);
      p[3] = clamp8(alpha * 255 + 0.5f);
    }
  }

  canvas->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  canvas->dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
  canvas->dsc.header.w = bw;
  canvas->dsc.header.h = bh;
  canvas->dsc.header.stride = bw * 4;
  canvas->dsc.data_size = bytes;
  canvas->dsc.data = canvas->px;
  lv_obj_invalidate(obj);
  lv_image_set_src(obj, &canvas->dsc);
  lv_obj_set_pos(obj, left, top);
  lv_obj_invalidate(obj);
}

static void freeCanvas(lv_event_t *e) {
  Canvas *canvas = (Canvas *)lv_event_get_user_data(e);
  free(canvas->px);
  free(canvas);
}

lv_obj_t *glassCreate(lv_obj_t *parent, float cx, float cy, float w, float h, float radius, const GlassStyle &style) {
  lv_obj_t *obj = lv_image_create(parent);
  Canvas *canvas = (Canvas *)calloc(1, sizeof(Canvas));
  if (!canvas) return obj;
  lv_obj_set_user_data(obj, canvas);
  lv_obj_add_event_cb(obj, freeCanvas, LV_EVENT_DELETE, canvas);
  glassPaint(obj, cx, cy, w, h, radius, style);
  return obj;
}
