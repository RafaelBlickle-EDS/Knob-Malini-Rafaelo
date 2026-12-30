#pragma once
#include <memory>
#include <stdint.h>
#include <stdlib.h>
#include <string>

// Geladene GIF-Datei oder fertiges Foto (240x240 RGB565), gibt den Speicher selbst frei
struct Gif {
  uint8_t *data = nullptr;
  int size = 0;
  bool still = false;       // Foto
  Gif(uint8_t *d, int s, bool photo = false) : data(d), size(s), still(photo) {}
  Gif(const Gif &) = delete;
  ~Gif() { free(data); }
};

// Nimmt den ersten Link auf ein GIF bei Tenor oder ein Foto im Supabase-Speicher aus dem Text und gibt ihn zurueck, sonst ""
std::string gifTakeLink(std::string &text);
bool gifIsPhoto(const std::string &link);
// Link zur GIF-Datei bei Tenor, "" wenn text keinen enthaelt. Fassung: d = volle Groesse und fluessig,
// C = Original, M = 220 px breit, 0 = wie im Text
std::string gifMedia(const std::string &text, char version);
bool gifValid(const uint8_t *data, int size);

// Spielt ein GIF bildfuellend in ein 240x240-Bild (RGB565). Immer nur eines, nur aus loop().
bool gifOpen(std::shared_ptr<Gif> gif, uint16_t background);
int gifFrame();            // naechstes Bild zeichnen: Anzeigedauer in ms, -1 bei Fehler
const uint16_t *gifPixels();   // nach jedem gifFrame() neu holen
void gifClose();
