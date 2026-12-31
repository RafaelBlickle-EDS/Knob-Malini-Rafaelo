#pragma once
#include <stdint.h>

// Lichteffekte der fuenf LEDs am Rand. Nur aus loop() aufrufen.
struct RingScene {
  bool setup = false;       // WLAN-Einrichtung: blau atmend, danach bei Erfolg kurz gruen
  bool online = false;
  bool loading = false;     // Laden oder WLAN-Suche: Licht laeuft in Pink im Kreis
  bool gallery = false;     // rot, Herzschlag von 60 auf 100 %
  bool mail = false;        // ungelesene Nachricht: sanft gruen, in jedem Bildschirm
  bool dueToday = false;    // sanftes Pulsieren in Pink
};
void ringTick(const RingScene &scene);   // etwa alle 20 ms
void ringFirework();                     // nach dem Abhaken und wenn ein GIF ausgepackt wird
void ringFlash(uint32_t rgb);            // neuer Eintrag: dreimal aufleuchten
