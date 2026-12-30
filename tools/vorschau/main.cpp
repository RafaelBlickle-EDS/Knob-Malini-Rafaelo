// Zeichnet die Bildschirme am Rechner mit demselben UI-Code wie auf dem Geraet, je Bild eine PPM-Datei.
#include "../../firmware/Knob/ui.h"
#include "../../firmware/Knob/model.h"
#include "../../firmware/Knob/net.h"
#include "../../firmware/Knob/photo.h"
#include "demo.h"
#include <fstream>
#include <iterator>
#include <lvgl.h>
#include <stdio.h>
#include <string>

static uint16_t frame[240 * 240];
static uint32_t now = 0;
static std::string out;

void boardSetBrightness(int) {}
void boardRing(const uint32_t *) {}
void netPortal(bool on) { model.net = on ? NET_SETUP : NET_OFFLINE; uiRefresh(); }
void netSetDone(const std::string &, bool) {}   // die Vorschau schreibt nie in die Datenbank
void settingsSave() {}

static std::string file(const std::string &path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

static void run(int ms) { for (int i = 0; i < ms; i += 5) { now += 5; lv_timer_handler(); } }

// L/R drehen, P druecken, B lang druecken
static void keys(const char *k) {
  for (; *k; k++) { uiInput(*k == 'L' ? IN_LEFT : *k == 'R' ? IN_RIGHT : *k == 'P' ? IN_PRESS : IN_BACK); run(400); }
}

static void shot(const char *name) {
  run(500);
  FILE *f = fopen((out + "/" + name + ".ppm").c_str(), "wb");
  if (!f) { perror(name); exit(1); }
  fprintf(f, "P6 240 240 255\n");
  for (uint16_t p : frame) { fputc((p >> 11) * 255 / 31, f); fputc((p >> 5 & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f); }
  fclose(f);
}

static void home() { demoFill(); keys("BBBB"); }

// Echte Daten: <Ordner>/entries.json und die Fotos der Reihe nach als o0, o1, ...
static int live(const std::string &dir, const char *today) {
  if (!parseEntries(file(dir + "/entries.json").c_str(), model.entries)) { fprintf(stderr, "entries.json nicht lesbar\n"); return 1; }
  settings.me = "";
  model.today = today;
  int n = 0;
  for (Entry &e : model.entries) for (auto &url : e.images) {
    std::string jpeg = file(dir + "/o" + std::to_string(n++));
    photoSet(url, photoDecode((uint8_t *)jpeg.data(), jpeg.size()));
    printf("Foto %d: %zu Bytes, %s\n", n, jpeg.size(), photo(url).state == Photo::READY ? "ok" : "FEHLER");
  }
  uiRefresh();
  shot("live_home"); keys("R"); shot("live_geplant"); keys("P");
  for (int i = 1; i <= 7; i++) { shot(("live_liste" + std::to_string(i)).c_str()); keys("R"); }
  keys("BRRP");
  for (int i = 1; i <= n; i++) { shot(("live_foto" + std::to_string(i)).c_str()); keys("R"); }
  keys("P"); shot("live_detail"); keys("RRRRRRRRRRRR"); shot("live_detail2");
  return 0;
}

int main(int argc, char **argv) {
  out = argv[1];
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return now; });
  lv_display_t *d = lv_display_create(240, 240);
  lv_display_set_buffers(d, frame, nullptr, sizeof frame, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(d, [](lv_display_t *x, const lv_area_t *, uint8_t *) { lv_display_flush_ready(x); });
  demoFill();
  uiInit();
  if (argc > 3) return live(argv[2], argv[3]);
  shot("home1");
  keys("R"); shot("home2"); keys("R"); shot("home3"); keys("R"); shot("home4"); keys("R"); shot("home5");
  home(); keys("RP"); shot("liste1"); keys("R"); shot("liste2"); keys("R"); shot("liste3"); keys("RR"); shot("liste4");
  keys("LLLLL"); shot("filter1"); keys("PP"); shot("filter2"); keys("PP");
  home(); keys("P"); shot("detail1"); keys("RRRRR"); shot("detail2"); keys("P"); shot("dialog");
  keys("P"); shot("erlebt"); run(2500);
  home(); keys("RPRPRRRRRRRR"); shot("detail3");
  home(); keys("RRP"); shot("erlebtes");
  home(); keys("RRRP"); shot("galerie1"); keys("R"); shot("galerie2"); keys("R"); shot("galerie3");
  home(); keys("RRRRP"); shot("einst1"); keys("P"); shot("benutzer1"); keys("R"); shot("benutzer2"); keys("BRP"); shot("hell");
  keys("BRP"); shot("intervall"); keys("BRP"); shot("wlan"); keys("BRP"); shot("status");
  home(); model.net = NET_LOADING; uiRefresh(); shot("laden");
  model.net = NET_OFFLINE; uiRefresh(); shot("offline"); keys("P"); shot("setup");
  home(); model.entries.clear(); keys("RP"); shot("leer");
  return 0;
}
