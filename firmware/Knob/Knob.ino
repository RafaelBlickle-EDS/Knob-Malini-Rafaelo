// Startprogramm fuer das Elecrow CrowPanel 1.28": prueft Display, Touch, Drehring, Knopf und LEDs.
// Board-Einstellungen und Flashen: siehe CLAUDE.md
#include "board.h"
#include "fonts.h"
#include <lvgl.h>

static const uint32_t COLORS[] = {0x000000, 0xFF4245, 0x30D158, 0x94C7F9};
static lv_obj_t *arc, *valueLabel, *eventLabel;
static int value = 50, color = 0;

static lv_obj_t *label(int y, const lv_font_t *font, const char *text) {
  lv_obj_t *l = lv_label_create(lv_screen_active());
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_white(), 0);
  lv_label_set_text(l, text);
  lv_obj_align(l, LV_ALIGN_CENTER, 0, y);
  return l;
}

static void show(const char *event) {
  lv_arc_set_value(arc, value);
  lv_label_set_text_fmt(valueLabel, "%d", value);
  lv_label_set_text(eventLabel, event);
  Serial.printf("%s, Wert %d\n", event, value);
}

static void onTouch(lv_event_t *) {
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  char text[32];
  snprintf(text, sizeof text, "Touch %d, %d", (int)p.x, (int)p.y);
  show(text);
}

static void handle(InputEvent e) {
  switch (e) {
    case IN_LEFT:      value = max(0, value - 5);   show("links"); break;
    case IN_RIGHT:     value = min(100, value + 5); show("rechts"); break;
    case IN_PRESS:     color = (color + 1) % 4; boardRing(COLORS[color]); show("gedrückt"); break;
    case IN_BACK:      value = 50; color = 0; boardRing(0); show("zurück"); break;
    case IN_EXT_SHORT: show("extern kurz"); break;
    case IN_EXT_LONG:  show("extern lang"); break;
    default: break;
  }
}

void setup() {
  Serial.begin(115200);
  boardInit();

  lv_obj_t *screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
  lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(screen, onTouch, LV_EVENT_CLICKED, nullptr);

  arc = lv_arc_create(screen);
  lv_obj_set_size(arc, 228, 228);
  lv_obj_center(arc);
  lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
  lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  label(-58, &font_ui_20, "Knob");
  valueLabel = label(0, &font_ui_66, "");
  eventLabel = label(56, &font_ui_20, "");
  show("bereit");
}

void loop() {
  for (InputEvent e = boardPoll(); e != IN_NONE; e = boardPoll()) handle(e);
  lv_timer_handler();
  delay(5);
}
