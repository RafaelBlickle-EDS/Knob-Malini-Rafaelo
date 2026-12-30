#pragma once
#include <lvgl.h>

// Liquid Glass wie in der Vorschau: weichgezeichneter Hintergrund, Toenung, feine Kante.
// Alle Koordinaten sind Bildschirmkoordinaten (480x480, Ursprung oben links).

struct GlassStyle {
  uint32_t tint = 0xFFFFFF;
  float opacity = 0.12f;
  bool frosted = true;               // false: klarer statt weichgezeichneter Hintergrund
  bool shadow = false;
  const uint8_t *icon = nullptr;     // Deckkraft-Maske ICON_CELL x ICON_CELL, mittig
  float iconScale = 1.0f;
  uint32_t iconColor = 0xFFFFFF;
};

void glassInit();                              // einmal nach lv_init()
void glassBackground(lv_obj_t *screen);        // Hintergrundbild auf den Bildschirm legen

// Abgerundetes Rechteck mit Mittelpunkt (cx, cy)
lv_obj_t *glassCreate(lv_obj_t *parent, float cx, float cy, float w, float h, float radius, const GlassStyle &style);
void glassPaint(lv_obj_t *obj, float cx, float cy, float w, float h, float radius, const GlassStyle &style);
