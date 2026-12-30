// Erfundene Beispieldaten fuer die Vorschau
#include "demo.h"
#include "../../firmware/Knob/model.h"

LV_IMAGE_DECLARE(demo_photo_1);
LV_IMAGE_DECLARE(demo_photo_2);
LV_IMAGE_DECLARE(demo_photo_3);

static void addPhoto(const char *name, const lv_image_dsc_t &image) {
  model.entries.back().images = {name};
  photoSet(name, (uint16_t *)image.data);
}

static void add(const char *emoji, const char *title, const char *kind, const char *author, const char *due = "",
                const char *time = "", const char *location = "", const char *note = "") {
  Entry e;
  e.id = std::to_string(model.entries.size() + 1);
  e.emoji = emoji; e.title = title; e.kind = kind; e.author = author;
  e.due = due; e.dueTime = time; e.location = location; e.note = note;
  model.entries.push_back(e);
}

void demoFill() {
  model = Model();
  settings = Settings();
  settings.me = "Rafael";
  model.today = "2026-12-30";
  model.updated = "14:32";
  model.net = NET_OK;
  model.online = true;
  model.setupCode = "12345678";
  add("🍕", "Pizza selber machen", "fun", "Malin", "2027-01-04", "19:30", "Zuhause", "Teig schon am Vorabend ansetzen. Büffelmozzarella nicht vergessen!");
  add("⛷", "Skiwochenende", "activity", "Rafael", "2027-01-22", "", "Allgäu", "Hütte ist angefragt.");
  model.entries.back().dueEnd = "2027-01-24";
  addPhoto("demo1", demo_photo_1);
  add("🎁", "Überraschung", "fun", "Malin", "2027-02-14");
  model.entries.back().secret = true;
  add("🏰", "Schloss besichtigen", "place", "Malin", "", "", "Füssen");
  add("🌊", "Ans Meer fahren", "place", "Rafael", "2027-06-12", "", "Ostsee", "Einfach mal raus.");
  addPhoto("demo2", demo_photo_2);
  add("🎬", "Filmabend", "fun", "Malin");
  add("🎪", "Lichterfest", "activity", "Rafael", "2027-03-06", "18:00", "Altstadt");
  addPhoto("demo3", demo_photo_3);
}
