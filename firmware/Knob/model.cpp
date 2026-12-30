#include "model.h"
#include "photo.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <map>

Model model;
Settings settings;
static std::map<std::string, Photo> store;   // Adressen bleiben gueltig

Photo &photo(const std::string &url) {
  Photo &p = store[url];
  p.url = url;
  return p;
}

void photoSet(const std::string &url, uint16_t *pixels) {
  Photo &p = photo(url);
  p.state = pixels ? Photo::READY : Photo::FAILED;
  p.image.header.magic = LV_IMAGE_HEADER_MAGIC;
  p.image.header.cf = LV_COLOR_FORMAT_RGB565;
  p.image.header.w = p.image.header.h = PHOTO_SIZE;
  p.image.header.stride = PHOTO_SIZE * 2;
  p.image.data_size = PHOTO_SIZE * PHOTO_SIZE * 2;
  p.image.data = (const uint8_t *)pixels;
}

// Erwartet die Reihenfolge der Datenbank (aelteste zuerst), sie entscheidet bei gleichem Datum
void newestFirst(std::vector<Entry *> &v) {
  std::reverse(v.begin(), v.end());
  std::stable_sort(v.begin(), v.end(), [](Entry *a, Entry *b) { return a->due > b->due; });
}

bool parseEntries(const char *json, std::vector<Entry> &out) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc.is<JsonArray>()) return false;
  out.clear();
  for (JsonObject o : doc.as<JsonArray>()) {
    auto get = [&](const char *key) { return std::string(o[key] | ""); };
    Entry e;
    e.id = get("id"); e.title = get("title"); e.emoji = get("emoji"); e.kind = get("kind");
    e.note = get("note"); e.author = get("author"); e.location = get("location");
    e.due = get("due"); e.dueEnd = get("due_end"); e.dueTime = get("due_time").substr(0, 5);
    e.secret = o["secret"] | false;
    e.revealEmoji = o["reveal_emoji"] | false;
    e.revealLoc = o["reveal_loc"] | false;
    e.done = o["done"] | false;
    for (JsonVariant v : o["images"].as<JsonArray>())
      if (v.is<const char *>()) e.images.push_back(v.as<const char *>());
    if (!e.id.empty()) out.push_back(e);
  }
  return true;
}
