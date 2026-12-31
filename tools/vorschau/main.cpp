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
#include <string.h>
#include <string>

alignas(64) static uint16_t frame[240 * 240];   // LVGL haelt sonst wegen der Ausrichtung an
static uint32_t now = 0;
static std::string out;

void boardSetBrightness(int) {}
void boardRing(const uint32_t *) {}
static bool portal = false;
void netPortal(bool on) { portal = on; }
void netSetDone(const std::string &, bool) {}   // die Vorschau schreibt nie in die Datenbank
void netLoadGif(const std::string &id, const std::string &) { gifKeep(id, nullptr, false); }
void netSeen(const std::string &) {}
bool pinNeeded() { return true; }
bool pinCorrect(const std::string &pin) { return pin == "1290"; }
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

// GIF- oder JPEG-Datei wie aus dem Netz
static std::shared_ptr<Gif> media(const std::string &path) {
  std::string data = file(path);
  if (data.size() > 2 && (uint8_t)data[0] == 0xff) return std::make_shared<Gif>((uint8_t *)photoDecode((uint8_t *)data.data(), data.size()), 115200, true);
  uint8_t *copy = (uint8_t *)malloc(data.size());
  memcpy(copy, data.data(), data.size());
  return std::make_shared<Gif>(copy, (int)data.size());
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
  if (argc > 3 && argv[2][0] != '-') return live(argv[2], argv[3]);
  shot("home1");
  keys("R"); shot("home2"); keys("R"); shot("home3"); keys("R"); shot("home4"); keys("R"); shot("home5"); keys("R"); shot("home6");
  home(); keys("RP"); shot("liste1"); keys("R"); shot("liste2"); keys("R"); shot("liste3"); keys("RR"); shot("liste4");
  keys("LLLLL"); shot("filter1"); keys("PP"); shot("filter2"); keys("PP");
  home(); keys("P"); shot("detail1"); keys("RRRRR"); shot("detail2"); keys("P"); shot("dialog");
  keys("P"); shot("erlebt"); run(2500);
  home(); keys("RPRPRRRRRRRR"); shot("detail3");
  home(); keys("RRP"); shot("erlebtes");
  home(); keys("RRRP"); shot("galerie1"); keys("R"); shot("galerie2"); keys("R"); shot("galerie3");
  home(); keys("RRRRP"); shot("chat1"); keys("R"); shot("chat2"); keys("RR"); shot("chat3"); keys("RR"); shot("chat4");
  for (int i = 1; i < argc - 1; i++) if (argv[i] == std::string("--gif")) {
    gifKeep("h3", media(argv[i + 1]), true);
    uiRefresh(); shot("chat5");
    model.history.insert(model.history.begin(), model.history[0]); model.history[0].id = "neu"; uiRefresh(); shot("chat6");
  }
  home(); keys("RRRRPLLL"); run(500); shot("zurueck1");          // Liste, Rueckfrage, weiter links = Uebersicht
  home(); keys("RRRRPLRR"); shot("zurueck2");                    // nach rechts = wieder in der Liste
  home(); model.history.clear(); model.historyLoaded = true; keys("RRRRP"); shot("chat_leer");
  home(); keys("RRRRRP"); shot("einst1"); keys("P"); keys("RPRR"); shot("pin1"); keys("PPP"); shot("pin2");
  keys("RPRRPLPP"); shot("benutzer1"); keys("R"); shot("benutzer2"); keys("BRP"); shot("hell");
  keys("BRP"); shot("intervall"); keys("BRP"); shot("wlan"); keys("BRP"); shot("status");
  home(); model.messages = {{"m1", "Ich denk an dich ❤️ Bis gleich! 😘", "Rafael"}}; uiRefresh(); shot("mail1"); run(600); keys("P"); run(600); shot("mail2");
  model.messages.push_back({"m2", "Bringst du auf dem Heimweg bitte noch Brot, Käse und etwas Süßes mit? Ich koche heute Abend, um sieben ist alles fertig 🍕🍷 Freu mich schon sehr auf dich 👍🏽", "Rafael"});
  model.messages.push_back({"m3", "❤️", "Rafael"});
  uiRefresh(); run(600); keys("P"); run(600); keys("RL"); shot("mail3"); run(600); keys("P"); run(600); shot("mail4"); keys("RRRR"); shot("mail5");
  for (int i = 0; i < 3; i++) { run(700); keys("P"); }
  shot("mail6"); if (!model.messages.empty()) { printf("FEHLER: Nachrichten nicht bestaetigt\n"); return 1; }
  for (int i = 1; i < argc - 1; i++) if (argv[i] == std::string("--gif")) {   // eigene GIF-Datei ansehen
    Message m; m.id = "g"; m.author = "Rafael"; m.text = "Für dich 😘"; m.link = "x"; m.gif = media(argv[i + 1]);
    home(); model.messages = {m}; uiRefresh(); shot("gif1"); run(600); keys("P"); shot("gif2"); run(1000); shot("gif3");
    run(20000); shot("gif4");
    keys("P"); if (!model.messages.empty()) { printf("FEHLER: GIF nicht bestaetigt\n"); return 1; }
  }
  home(); model.entries[0].dueEnd = "2027-01-06"; uiRefresh(); shot("home_zeitraum");
  model.entries[0].dueEnd = "2027-02-02"; uiRefresh(); shot("home_zeitraum2"); keys("RRRP"); shot("galerie_zeitraum");
  home(); model.net = NET_LOADING; model.wifi = true; uiRefresh(); shot("laden");
  model.ssid = "Heimnetz"; model.wifi = false; uiRefresh(); shot("suche");
  model.net = NET_NO_WIFI; uiRefresh(); shot("wlan_weg"); keys("P"); shot("wlan_warten");
  if (portal) { printf("FEHLER: Warten oeffnet die Einrichtung\n"); return 1; }
  run(61000); shot("wlan_erneut"); keys("R"); shot("wlan_neu"); keys("P"); shot("wlan_oeffnet");
  if (!portal) { printf("FEHLER: Einrichtung nicht geoeffnet\n"); return 1; }
  model.net = NET_SETUP; uiRefresh(); shot("setup"); keys("B");
  if (portal) { printf("FEHLER: Einrichtung nicht geschlossen\n"); return 1; }
  model.ssid = "Ein sehr langer WLAN-Name 5GHz-2"; model.net = NET_NO_WIFI; uiRefresh(); shot("wlan_lang");
  model.net = NET_OFFLINE; model.wifi = true; uiRefresh(); shot("offline");
  model.net = NET_OK; uiRefresh(); run(100);
  home(); model.entries.clear(); keys("RP"); shot("leer");
  return 0;
}
