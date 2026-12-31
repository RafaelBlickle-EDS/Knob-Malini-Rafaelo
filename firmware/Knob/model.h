#pragma once
#include "gif.h"
#include <lvgl.h>
#include <string>
#include <time.h>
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

struct Message {
  std::string id, text, author;
  std::string link;             // Tenor-Link, steht nicht mehr in text
  std::shared_ptr<Gif> gif;     // fehlt bei link, wenn das Laden scheiterte
  time_t at = 0;
};

struct GifView { std::string id; std::shared_ptr<Gif> gif; bool loaded; };   // loaded ohne gif = gescheitert
static const int VIEW_PRELOAD = 1536 * 1024, VIEW_LIMIT = 3 * 1024 * 1024;   // so viel laedt der Knob voraus, so viel behaelt er hoechstens

// OK bleibt, sobald einmal Daten da sind. NO_WIFI: WLAN nicht erreichbar, OFFLINE: WLAN geht, Supabase nicht
enum NetState { NET_LOADING, NET_OK, NET_NO_WIFI, NET_OFFLINE, NET_SETUP };

struct Model {
  std::vector<Entry> entries;
  std::vector<Message> messages;   // ungelesene des anderen, aelteste zuerst
  std::vector<Message> history;    // gelesene und eigene, neueste zuerst
  bool historyLoaded = false;
  std::vector<GifView> views;      // GIFs des Verlaufs, zuletzt benutztes am Ende, siehe netLoadGif()
  std::string today, updated;   // JJJJ-MM-TT, HH:MM
  NetState net = NET_LOADING;
  bool online = false, wifi = false;   // Daten aktuell, WLAN verbunden
  std::string ssid;                    // gespeichertes WLAN, leer = noch keins
};
extern Model model;

struct Settings {
  std::string me;               // "Rafael", "Malin" oder "" (Neutral)
  int brightness = 80, interval = 30;
};
extern Settings settings;

const Message *gifPreload();                      // naechstes GIF, das sich im Voraus zu laden lohnt, sonst nullptr
GifView *gifView(const std::string &id);          // nullptr = noch nicht angefordert
void gifKeep(const std::string &id, std::shared_ptr<Gif> gif, bool loaded);
void newestFirst(std::vector<Entry *> &v);        // nach Datum, ohne Datum ans Ende
bool parseMessages(const char *json, std::vector<Message> &out);
bool parseEntries(const char *json, std::vector<Entry> &out);
Photo &photo(const std::string &url);             // legt den Eintrag bei Bedarf an
void photoSet(const std::string &url, uint16_t *pixels);   // nullptr = nicht lesbar
