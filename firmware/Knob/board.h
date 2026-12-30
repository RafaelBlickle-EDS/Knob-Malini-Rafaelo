#pragma once
#include <stdint.h>

// Hardware des CrowPanel 1.28". Die Oberflaeche spricht nur mit dieser Schnittstelle.

#define SCREEN_SIZE 240

enum InputEvent {
  IN_NONE,
  IN_LEFT, IN_RIGHT,          // eine Rastung am Drehring
  IN_PRESS,                   // Knopf kurz gedrueckt (kommt beim Loslassen)
  IN_BACK,                    // Knopf 600 ms gehalten oder Display 800 ms beruehrt
  IN_EXT_SHORT, IN_EXT_LONG   // externer Taster an GPIO 44 (optional)
};

void boardInit();                       // Display, Touch, LVGL, Drehring, Knoepfe
InputEvent boardPoll();                 // naechstes Eingabe-Ereignis oder IN_NONE
void boardSetBrightness(int percent);   // Hintergrundbeleuchtung 0..100
void boardRing(uint32_t rgb);           // die fuenf LEDs am Rand, 0xRRGGBB, 0 = aus
