#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Eine Zeile eines Teilbilds: Lage und Groesse im GIF, transparent = Index oder -1
typedef void GifLine(int x, int y, int w, int h, int line, int disposal, int transparent, const uint8_t *px, const uint16_t *palette);
int gifDecoderSize(void);
int gifDecoderOpen(void *decoder, uint8_t *data, int size, GifLine *line);   // 0 = kein GIF
int gifDecoderFrame(void *decoder, int *ms);                                 // 1 = weitere Bilder, 0 = war das letzte, -1 = Fehler
void gifDecoderRewind(void *decoder);
#ifdef __cplusplus
}
#endif
