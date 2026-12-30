#pragma once
#include <stdint.h>

static const int PHOTO_SIZE = 240;

// Verkleinert ein JPEG auf 240x240 (Mitte, richtig gedreht). Ergebnis mit photoAlloc angelegt, nullptr bei Fehler.
uint16_t *photoDecode(uint8_t *jpeg, int length);
void *photoAlloc(uint32_t bytes);   // am Geraet im PSRAM, freigeben mit free()
