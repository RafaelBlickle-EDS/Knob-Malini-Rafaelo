// Erzeugt von tools/assets.py, nicht von Hand aendern
#pragma once
#include <lvgl.h>
#ifdef __cplusplus
extern "C" {
#endif
LV_FONT_DECLARE(font_m16)
LV_FONT_DECLARE(font_b20)
LV_FONT_DECLARE(font_b26)
LV_FONT_DECLARE(font_b64)
typedef struct { const char *emoji; const lv_image_dsc_t *big, *mid, *small; } Icon;
extern const Icon ICONS[];
extern const int ICON_COUNT;
typedef struct { uint32_t code; const lv_image_dsc_t *image; } Emoji;   // in Nachrichten, 20 px
extern const Emoji EMOJIS[];
extern const int EMOJI_COUNT;
#ifdef __cplusplus
}
#endif
