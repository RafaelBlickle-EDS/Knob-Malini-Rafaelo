// AnimatedGIF ueber seine C-Schnittstelle. Die Bibliothek erlaubt auf Mikrocontrollern nur 480 px Breite,
// Tenor liefert aber 498. Mit __LINUX__ sind es 2048, sonst aendert sich am Decoder nichts.
#ifndef __LINUX__
#define __LINUX__
#endif
#include <AnimatedGIF.h>
#include <gif.inl>
#include "gif_decoder.h"

static GifLine *onLine;

static void draw(GIFDRAW *d) {
  onLine(d->iX, d->iY, d->iWidth, d->iHeight, d->y, d->ucDisposalMethod, d->ucHasTransparency ? d->ucTransparent : -1, d->pPixels, d->pPalette);
}

int gifDecoderSize(void) { return sizeof(GIFIMAGE); }

int gifDecoderOpen(void *decoder, uint8_t *data, int size, GifLine *line) {
  onLine = line;
  GIF_begin((GIFIMAGE *)decoder, GIF_PALETTE_RGB565_LE);
  return GIF_openRAM((GIFIMAGE *)decoder, data, size, draw);
}

int gifDecoderFrame(void *decoder, int *ms) { return GIF_playFrame((GIFIMAGE *)decoder, ms, NULL); }
void gifDecoderRewind(void *decoder) { GIF_reset((GIFIMAGE *)decoder); }
