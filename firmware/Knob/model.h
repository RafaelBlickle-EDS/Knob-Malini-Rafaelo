#pragma once
#include <lvgl.h>
#include <string>
#include <vector>

// Daten, die die Oberflaeche anzeigt. Nur aus loop() anfassen, net.cpp uebergibt Neues in netPoll().

struct Photo {
  std::string url;
  lv_image_dsc_t image = {};              // 240x240 RGB565, gueltig bei READY
  enum { WAITING, READY, FAILED } state = WAITING;
};

struct Entry {
  std::string id, title, emoji, kind, note, author, location;   // kind: activity, place, fun
  std::string due, dueEnd, dueTime;                             // JJJJ-MM-TT, HH:MM, leer = nicht gesetzt
  std::vector<std::string> images;                              // URLs
  bool secret = false, revealEmoji = false, revealLoc = false, done = false;   // reveal: trotz Geheimnis zeigen
};

enum NetState { NET_LOADING, NET_OK, NET_OFFLINE, NET_SETUP };   // OK bleibt, sobald einmal Daten da sind

struct Model {
  std::vector<Entry> entries;
  std::string today, updated;   // JJJJ-MM-TT, HH:MM
  NetState net = NET_LOADING;
  bool online = false;
};
extern Model model;

struct Settings {
  std::string me;               // "Rafael", "Malin" oder "" (Neutral)
  int brightness = 80, interval = 30;
};
extern Settings settings;

void newestFirst(std::vector<Entry *> &v);        // nach Datum, ohne Datum ans Ende
bool parseEntries(const char *json, std::vector<Entry> &out);
Photo &photo(const std::string &url);             // legt den Eintrag bei Bedarf an
void photoSet(const std::string &url, uint16_t *pixels);   // nullptr = nicht lesbar
