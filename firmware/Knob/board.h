#pragma once
#include <stdint.h>

// Hardware des CrowPanel 1.28". Die Oberflaeche spricht nur mit dieser Schnittstelle.

#define SCREEN_SIZE 240
#define RING_LEDS 5

enum InputEvent {
  IN_NONE,
  IN_LEFT, IN_RIGHT,          // eine Rastung am Drehring
  IN_PRESS,                   // Knopf kurz gedrueckt (kommt beim Loslassen)
  IN_BACK,                    // Knopf 400 ms gehalten oder Display 600 ms beruehrt
  IN_EXT_SHORT, IN_EXT_LONG   // externer Taster an GPIO 44 (optional)
};

void boardInit();                       // Display, Touch, LVGL, Drehring, Knoepfe
InputEvent boardPoll();                 // naechstes Eingabe-Ereignis oder IN_NONE
void boardSetBrightness(int percent);   // Hintergrundbeleuchtung 0..100
void boardRing(const uint32_t *rgb);    // RING_LEDS Farben 0xRRGGBB fuer den Rand, 0 = aus
