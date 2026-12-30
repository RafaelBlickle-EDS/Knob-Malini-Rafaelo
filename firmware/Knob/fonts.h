#pragma once
#include <lvgl.h>

// Montserrat mit Umlauten (die in LVGL eingebauten Schriften haben keine).
// Nicht benutzte Schriften landen nicht in der Firmware.
LV_FONT_DECLARE(font_ui_18)
LV_FONT_DECLARE(font_ui_20)
LV_FONT_DECLARE(font_ui_24)
LV_FONT_DECLARE(font_ui_28)
LV_FONT_DECLARE(font_ui_32)
LV_FONT_DECLARE(font_ui_44)
LV_FONT_DECLARE(font_ui_66)   // nur Ziffern, Leerzeichen, % und :
