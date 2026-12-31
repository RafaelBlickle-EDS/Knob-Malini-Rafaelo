// Oberflaeche "Unsere Liste": drehen blaettert, druecken waehlt, lang druecken fuehrt zurueck.
// Jede Eingabe aendert den Zustand und zeichnet den Bildschirm neu. Masse fuer 240x240.
#include "ui.h"
#include "model.h"
#include "net.h"
#include "ring.h"
#include "assets.h"
#include "theme.h"
#include <algorithm>
#include <math.h>
#include <set>
#include <stdio.h>
#include <string.h>

enum Screen { HOME, LIST, DETAIL, CONFIRM, DONE, GALLERY, SETTINGS, USER, BRIGHT, INTERVAL, WIFI, STATUS, LEAVE, CHAT, PIN };
struct Row { const char *emoji, *name; Screen screen; };
static const Row SECTIONS[] = {{"", "", HOME}, {"📋", "Ideen", LIST}, {"✨", "Erlebtes", LIST}, {"📸", "Galerie", GALLERY}, {"💌", "Nachrichten", CHAT}, {"⚙", "Einstellungen", SETTINGS}};
static const int LAST_SECTION = 5;
static const Row ROWS[] = {{"👤", "Benutzer", USER}, {"💡", "Helligkeit", BRIGHT}, {"🔄", "Aktualisierung", INTERVAL}, {"📶", "WLAN", WIFI}, {"ℹ", "Status", STATUS}};
static const char *USERS[] = {"Rafael", "Malin", ""};
static const int INTERVALS[] = {15, 30, 60};
static const char *FILTERS[] = {"Alle", "Aktivitäten", "Orte", "Kleinkram"};
static const char *KINDS[] = {"", "activity", "place", "fun"};
static const char *VERSION = "0.2";
static const bool CAN_MOVE = false;   // Verschieben zwischen Ideen und Erlebtes: abgeschaltet, zu riskant

static Screen screen = HOME, detailFrom = LIST, leaveFrom = LIST;
static int section = 0, filter = 0, listPos = 0, photoPos = 0, rowPos = 0, userPos = 0, intervalPos = 0, chatPos = 0;   // listPos -1 = Filter
static int choice = 0, direction = 0;
static uint32_t waitSince = 0;     // „Weiter warten“ gewaehlt, 0 = Dialog zeigen
static bool opening = false;       // Einrichtungsnetz angefordert, Suche nach Netzen dauert einige Sekunden
static const uint32_t WAIT_MS = 60000;
static int leftTurns = 0;       // im Detail: Rastungen nach links, obwohl schon ganz oben
static int mailPos = 0;
static std::string pin;          // bisher eingegebene Ziffern
static int pinDigit = 0;
static bool pinWrong = false;
static std::string mailId;       // angezeigte Nachricht
static uint32_t mailSince = 0;   // seit wann sie zu sehen ist
static int mailCount = 0;
static bool mailRead = false;    // Umschlag geoeffnet
static lv_timer_t *gifTimer;
static lv_image_dsc_t gifImage;
static std::string current;      // id des Eintrags im Detail
static lv_obj_t *scroller;
static lv_timer_t *doneTimer;

static void render();

// ---------- Daten ----------

static bool hidden(const Entry &e) { return e.secret && !e.author.empty() && e.author != settings.me; }
// Titel eines verdeckten Eintrags, mit Ort nur wenn in der App freigegeben
static std::string teaser(const Entry &e) { return e.revealLoc && !e.location.empty() ? "Geheim\n" + e.location : "Geheim"; }

// Naechster Termin zuerst, dann verstrichene, dann ohne Datum (zuletzt Eingetragenes zuerst)
static void soonestFirst(std::vector<Entry *> &v) {
  auto group = [](Entry *e) { return e->due.empty() ? 2 : (e->dueEnd.empty() ? e->due : e->dueEnd) < model.today ? 1 : 0; };
  std::reverse(v.begin(), v.end());   // geladen wird aelteste zuerst
  std::stable_sort(v.begin(), v.end(), [&](Entry *a, Entry *b) {
    int x = group(a), y = group(b);
    if (x != y) return x < y;
    return a->due != b->due ? a->due < b->due : a->dueTime < b->dueTime;
  });
}

// Ideen oder Erlebtes, je nach gewaehltem Bereich
static bool past() { return section == 2; }
static std::vector<Entry *> listed() {
  std::vector<Entry *> v;
  for (Entry &e : model.entries)
    // Kategorie verdeckter Eintraege nicht verraten: nur unter "Alle"
    if (e.done == past() && (!filter || (!hidden(e) && e.kind == KINDS[filter]))) v.push_back(&e);
  if (past()) newestFirst(v);              // nach dem Datum des Erlebnisses
  else soonestFirst(v);
  return v;
}

struct Shot { Entry *entry; Photo *photo; };
static std::vector<Shot> photos() {
  std::vector<Entry *> entries;
  for (Entry &e : model.entries) if (!hidden(e)) entries.push_back(&e);
  newestFirst(entries);
  std::vector<Shot> v;
  for (Entry *e : entries) for (auto &url : e->images) v.push_back({e, &photo(url)});
  return v;
}

static Entry *find(const std::string &id) {
  for (Entry &e : model.entries) if (e.id == id) return &e;
  return nullptr;
}

static Entry *nextDue() {
  Entry *best = nullptr;
  for (Entry &e : model.entries)
    if (!e.done && !e.due.empty() && e.due >= model.today && (!best || e.due < best->due)) best = &e;
  return best;
}

// Tage seit 1.1.1970
static bool dayNumber(const std::string &iso, int &day, int &d, int &m) {
  int y;
  if (sscanf(iso.c_str(), "%d-%d-%d", &y, &m, &d) != 3 || m < 1 || m > 12) return false;
  int yy = m <= 2 ? y - 1 : y, era = yy / 400, yoe = yy - era * 400;
  int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  day = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  return true;
}

static int daysUntil(const std::string &iso) {
  int a = 0, b = 0, d, m;
  return dayNumber(iso, a, d, m) && dayNumber(model.today, b, d, m) ? a - b : 0;
}

static std::string dateText(const std::string &iso) {
  static const char *DAYS[] = {"So.", "Mo.", "Di.", "Mi.", "Do.", "Fr.", "Sa."};
  static const char *MONTHS[] = {"Jan.", "Feb.", "März", "Apr.", "Mai", "Juni", "Juli", "Aug.", "Sept.", "Okt.", "Nov.", "Dez."};
  int n, d, m;
  if (!dayNumber(iso, n, d, m)) return "";
  return std::string(DAYS[(n + 4) % 7]) + ", " + std::to_string(d) + ". " + MONTHS[m - 1];
}

// Zeitraum, im selben Monat verkuerzt: "Fr., 22. – So., 24. Jan."
static std::string rangeText(const Entry &e) {
  std::string from = dateText(e.due);
  if (e.dueEnd.empty() || e.dueEnd == e.due) return from;
  if (!e.due.compare(0, 7, e.dueEnd, 0, 7)) from.resize(from.rfind(' '));
  return from + " – " + dateText(e.dueEnd);
}

static const char *kindEmoji(const std::string &kind) { return kind == "activity" ? "🎯" : kind == "place" ? "✈" : "🎀"; }
static lv_color_t kindColor(const Entry &e) {
  return hidden(e) ? C_MUTED : e.kind == "activity" ? C_KIND_ACTIVITY : e.kind == "place" ? C_KIND_PLACE : C_KIND_FUN;
}

static const Icon *findIcon(const std::string &emoji) {
  for (int i = 0; i < ICON_COUNT; i++)   // Anfang vergleichen: der Eintrag kann U+FE0F angehaengt haben
    if (!emoji.compare(0, strlen(ICONS[i].emoji), ICONS[i].emoji)) return &ICONS[i];
  return nullptr;
}
static const Icon *icon(const std::string &emoji, const char *fallback = "🎀") {
  const Icon *i = findIcon(emoji);
  return i ? i : findIcon(fallback);
}
static const Icon *entryIcon(const Entry &e) { return hidden(e) && !e.revealEmoji ? icon("🎁") : icon(e.emoji, hidden(e) ? "🎁" : kindEmoji(e.kind)); }

// ---------- Bausteine ----------

static lv_obj_t *root() { return lv_screen_active(); }

static lv_obj_t *box(lv_obj_t *parent, int w, int h) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

static lv_obj_t *flex(lv_obj_t *parent, int w, int h, lv_flex_flow_t flow, int gap) {
  lv_obj_t *o = box(parent, w, h);
  lv_obj_set_flex_flow(o, flow);
  lv_obj_set_flex_align(o, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(o, gap, 0);
  lv_obj_set_style_pad_column(o, gap, 0);
  return o;
}

// Passt das laengste Wort (oder bei einer Zeile der ganze Text) nicht, dann die kleinere Schrift
static const lv_font_t *fit(const std::string &s, const lv_font_t *font, int width, int lines) {
  if (font != &font_b20) return font;
  for (size_t i = 0; i < s.size();) {
    size_t end = lines == 1 ? s.size() : LV_MIN(s.find(' ', i), s.size());
    lv_point_t size;
    lv_text_get_size(&size, s.substr(i, end - i).c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x > width) return &font_m16;
    i = end + 1;
  }
  return font;
}

// Mittiger Text; mit width umbrechend auf hoechstens lines Zeilen, Rest endet mit "..."
static lv_obj_t *text(lv_obj_t *parent, const std::string &s, const lv_font_t *font, lv_color_t color, int width = 0, int lines = 1) {
  if (width) font = fit(s, font, width, lines);
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  if (width) {
    lv_point_t size;
    lv_text_get_size(&size, s.c_str(), font, 0, 0, width, LV_TEXT_FLAG_NONE);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, width, LV_MIN(size.y, lines * lv_font_get_line_height(font)));
  }
  lv_label_set_text(l, s.c_str());
  return l;
}

static lv_obj_t *image(lv_obj_t *parent, const lv_image_dsc_t *src) {
  lv_obj_t *i = lv_image_create(parent);
  lv_image_set_src(i, src);
  return i;
}

// Foto, oder ein Hinweis solange es laedt
static void picture(lv_obj_t *parent, const Photo &p) {
  if (p.state == Photo::READY) { lv_obj_center(image(parent, &p.image)); return; }
  lv_obj_t *c = flex(parent, 160, 80, LV_FLEX_FLOW_COLUMN, 6);
  lv_obj_center(c);
  image(c, icon("📸")->mid);
  text(c, p.state == Photo::FAILED ? "Foto nicht lesbar" : "Foto lädt …", &font_m16, C_MUTED);
}

static void at(lv_obj_t *o, int y) { lv_obj_align(o, LV_ALIGN_TOP_MID, 0, y); }

// Pille mit optionalem Icon
static lv_obj_t *pill(lv_obj_t *parent, const char *emoji, const std::string &s, bool active, lv_color_t ink, int maxWidth = 0) {
  lv_obj_t *p = flex(parent, LV_SIZE_CONTENT, 30, LV_FLEX_FLOW_ROW, 6);
  lv_obj_set_style_pad_hor(p, 13, 0);
  lv_obj_set_style_radius(p, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(p, active ? C_ACCENT : C_CHIP, 0);
  if (emoji) image(p, icon(emoji)->small);
  lv_obj_t *l = text(p, s, &font_m16, active ? C_ACCENT_INK : ink);
  if (maxWidth) {
    lv_obj_update_layout(l);
    if (lv_obj_get_width(l) > maxWidth) { lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_size(l, maxWidth, lv_font_get_line_height(&font_m16)); }
  }
  return p;
}

static lv_obj_t *avatar(lv_obj_t *parent, const std::string &name, int size) {
  lv_obj_t *a = flex(parent, size, size, LV_FLEX_FLOW_ROW, 0);
  lv_obj_set_style_radius(a, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(a, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(a, name == "Malin" ? C_AV_MALIN : name == "Rafael" ? C_AV_RAFAEL : C_AV_OTHER, 0);
  text(a, name.empty() ? "N" : name.substr(0, 1), size >= 60 ? &font_b26 : size >= 40 ? &font_b20 : &font_m16, lv_color_white());
  return a;
}

// Bogen am Rand, Winkel im Uhrzeigersinn ab rechts
static void rim(int from, int to, lv_color_t color, int width = 5) {
  if (from == to) return;
  lv_obj_t *a = lv_arc_create(root());
  lv_obj_remove_style_all(a);
  lv_obj_set_size(a, 234, 234);
  lv_obj_center(a);
  lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_arc_set_bg_angles(a, (from + 360) % 360, to - from >= 360 ? (from + 360) % 360 + 360 : (to + 360) % 360);
  lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
  lv_obj_set_style_arc_color(a, color, LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(a, true, LV_PART_MAIN);
}

// Stelle in einer Liste, rechts am Rand
static void position(int index, int count) {
  if (count < 2) return;
  int thumb = LV_MAX(12, 60 / count), start = -30 + (60 - thumb) * LV_MAX(index, 0) / (count - 1);
  rim(-30, 30, C_LINE);
  rim(start, start + thumb, C_ACCENT);
}

static void dots(int index, int count, int radius = 104) {
  for (int i = 0; i < count; i++) {
    float a = (90 - (i - (count - 1) / 2.f) * 7) * (float)M_PI / 180;
    lv_obj_t *d = box(root(), i == index ? 9 : 6, i == index ? 9 : 6);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(d, i == index ? C_ACCENT : C_DONE, 0);
    lv_obj_align(d, LV_ALIGN_CENTER, lroundf(cosf(a) * radius), lroundf(sinf(a) * radius));
  }
}

static void slide(void *o, int32_t v) { lv_obj_set_style_translate_x((lv_obj_t *)o, v, 0); }
static void rise(void *o, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t *)o, v, 0); }

static void animate(lv_obj_t *o, lv_anim_exec_xcb_t cb, int from, int to, int ms) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, cb);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, ms);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

// Inhalt gleitet aus der Drehrichtung herein
static void enter(lv_obj_t *o) { if (direction) animate(o, slide, direction * 24, 0, 180); }

// Icons laufen auf einem Bogen am oberen Rand, das mittlere ist gewaehlt
static void placeWheel(void *wheel, int32_t offset) {
  lv_obj_t *w = (lv_obj_t *)wheel;
  for (uint32_t i = 0; i < lv_obj_get_child_count(w); i++) {
    lv_obj_t *o = lv_obj_get_child(w, i);
    float slot = (int)(intptr_t)lv_obj_get_user_data(o) + offset / 100.f;
    float a = (slot * 46 - 90) * (float)M_PI / 180;
    lv_obj_align(o, LV_ALIGN_CENTER, lroundf(cosf(a) * 84), lroundf(sinf(a) * 84) + (fabsf(slot) < 1 ? lroundf((1 - fabsf(slot)) * 14) : 0));
  }
}
static void wheel(int index, int count, const Icon *(*get)(int)) {
  lv_obj_t *w = box(root(), 240, 240);
  for (int s = -1; s <= 1; s++) {
    if (index + s < 0 || index + s >= count) continue;
    const Icon *ic = get(index + s);
    lv_obj_t *o = image(w, s ? ic->mid : ic->big);
    lv_obj_set_user_data(o, (void *)(intptr_t)s);
    if (s) lv_obj_set_style_image_opa(o, 130, 0);
  }
  placeWheel(w, 0);
  if (direction) animate(w, placeWheel, direction * 100, 0, 200);
}

static lv_obj_t *column(int gap) {
  lv_obj_t *c = flex(root(), 240, 240, LV_FLEX_FLOW_COLUMN, gap);
  enter(c);
  return c;
}

static void onChoice(lv_event_t *e) {
  choice = (int)(intptr_t)lv_event_get_user_data(e);
  uiInput(IN_PRESS);
}

static void dialog(const char *emoji, const char *title, const char *body, const char *yes, const char *no = "Abbrechen", int width = 132) {
  lv_obj_t *c = column(8);
  if (!body) image(c, icon(emoji)->mid);
  text(c, title, &font_b20, C_STRONG, 190, 2);
  if (body) text(c, body, &font_m16, C_MUTED, 200, 2);
  const char *labels[] = {yes, no};
  for (int i = 0; i < 2; i++) {
    lv_obj_t *p = pill(c, nullptr, labels[i], choice == i, C_MUTED);
    lv_obj_set_width(p, width);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(p, onChoice, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
}

// ---------- Bildschirme ----------

static void drawEmpty(const char *emoji, const char *title, const char *body) {
  lv_obj_t *c = column(10);
  image(c, icon(emoji)->big);
  text(c, title, &font_b20, C_STRONG, 200, 2);
  text(c, body, &font_m16, C_MUTED, 180, 3);
}

static void drawNext() {
  Entry *e = nextDue();
  if (!e) { drawEmpty("📅", "Kein Termin", "Gebt einem Eintrag in der App ein Datum."); return; }
  int days = daysUntil(e->due);
  // Rand schliesst sich in den letzten 30 Tagen
  rim(0, 360, C_LINE);
  int angle = 360 * (30 - LV_MIN(days, 29)) / 30;
  rim(-90, -90 + angle, C_ACCENT);

  lv_obj_t *c = column(3);
  lv_obj_set_height(c, 214);
  image(c, entryIcon(*e)->mid);
  text(c, hidden(*e) ? teaser(*e) : e->title, &font_b20, C_STRONG, 186, 2);
  if (days == 0) {
    text(c, "Heute!", &font_b26, C_ACCENT);
  } else {
    lv_obj_t *r = flex(c, LV_SIZE_CONTENT, 60, LV_FLEX_FLOW_ROW, 8);
    text(r, std::to_string(days), &font_b64, C_ACCENT);
    text(r, days == 1 ? "Tag" : "Tage", &font_b20, C_ACCENT);
  }
  std::string when = rangeText(*e);
  if (!e->dueTime.empty() && !hidden(*e)) when += (when == dateText(e->due) ? " · " : "\n") + e->dueTime;   // Zeitraum fuellt die Zeile
  text(c, when, &font_m16, C_INK, 204, 2);
}

// Nachrichten des anderen liegen ueber dem Startbildschirm, bis sie bestaetigt sind
static bool mailOpen() { return model.net == NET_OK && screen == HOME && !model.messages.empty(); }

static const void *emojiImage(const lv_font_t *, uint32_t code, uint32_t, int32_t *y, void *) {
  *y = -3;
  for (int i = 0; i < EMOJI_COUNT; i++) if (EMOJIS[i].code == code) return EMOJIS[i].image;
  return nullptr;
}

// font_b20, dazu Emojis als Bilder
static const lv_font_t *mailFont() {
  static lv_font_t font;
  if (!font.line_height) {
    font = font_b20;
    lv_font_t *images = lv_imgfont_create(20, emojiImage, nullptr);
    images->fallback = font_b20.fallback;
    font.fallback = images;
  }
  return &font;
}

// Zeichen ohne Bild weglassen (Hautfarben, seltene Emojis), sonst stuenden Kaestchen da
static std::string printable(const std::string &s) {
  std::string out;
  for (uint32_t i = 0; i < s.size();) {
    uint32_t from = i, code = _lv_text_encoded_next(s.c_str(), &i);
    lv_font_glyph_dsc_t g;
    if (i <= from) break;
    if (code == '\n' || (code >= ' ' && lv_font_get_glyph_dsc(mailFont(), &g, code, 0) && !g.is_placeholder)) out.append(s, from, i - from);
  }
  return out.find_first_not_of(" \n") == std::string::npos ? "(Emoji)" : out;
}

// Buntes fliegt aus der Mitte an den Rand
static void confetti() {
  static const char *CONFETTI[] = {"❤", "🎀", "✨", "❤", "🎈", "✨", "❤", "🎀"};
  for (int i = 0; i < 8; i++) {
    float a = (i * 45 + 22) * (float)M_PI / 180;
    int x = lroundf(cosf(a) * 86), y = lroundf(sinf(a) * 86);
    lv_obj_t *o = image(root(), icon(CONFETTI[i])->mid);
    lv_obj_center(o);
    animate(o, slide, x / 5, x, 700);
    animate(o, rise, y / 5, y, 700);
    if (screen != DONE) lv_obj_delete_delayed(o, 1800);
  }
}

static void nextFrame(lv_timer_t *t) {
  uint32_t start = lv_tick_get();
  int ms = gifFrame();
  if (ms < 0) { lv_timer_pause(t); return; }   // beschaedigt: letztes Bild bleibt stehen
  gifImage.data = (const uint8_t *)gifPixels();
  lv_obj_invalidate((lv_obj_t *)lv_timer_get_user_data(t));
  int spent = (int)lv_tick_elaps(start);
  lv_timer_set_period(t, LV_MAX(ms - spent, 5));
}

// Geschlossen, bis jemand drueckt
static void drawEnvelope(Message &m, int count) {
  lv_obj_t *c = column(10);
  lv_obj_t *letter = image(c, icon("💌")->big);
  text(c, "Nachricht von " + (m.author.empty() ? std::string("euch") : m.author), &font_b20, C_STRONG, 196, 2);
  text(c, count == 1 ? std::string("Drücken zum Öffnen") : std::to_string(mailPos + 1) + " von " + std::to_string(count) + " neuen", &font_m16, C_ACCENT);
  // Alle paar Sekunden kurz wackeln
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, letter);
  lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { slide(o, v < 600 ? lroundf(sinf(v / 600.f * 6 * (float)M_PI) * 8) : 0); });
  lv_anim_set_values(&a, 0, 3000);
  lv_anim_set_duration(&a, 3000);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_start(&a);
  position(mailPos, count);
}

// GIF im ganzen Kreis, in Schleife
static bool drawGif(Message &m, int count, const std::string &foot = "") {
  if (!gifOpen(m.gif, lv_color_to_u16(C_BG)) || gifFrame() < 0) { gifClose(); return false; }
  gifImage.header.magic = LV_IMAGE_HEADER_MAGIC;
  gifImage.header.cf = LV_COLOR_FORMAT_RGB565;
  gifImage.header.w = gifImage.header.h = 240;
  gifImage.header.stride = 480;
  gifImage.data_size = 240 * 240 * 2;
  gifImage.data = (const uint8_t *)gifPixels();
  lv_obj_t *o = image(root(), &gifImage);
  lv_obj_center(o);
  gifTimer = lv_timer_create(nextFrame, 50, o);
  if (!m.text.empty()) {
    lv_obj_t *band = box(root(), 240, 28);
    at(band, foot.empty() ? 156 : 160);
    lv_obj_set_style_bg_opa(band, 190, 0);
    lv_obj_set_style_bg_color(band, C_BG, 0);
    lv_obj_center(text(band, printable(m.text), mailFont(), C_STRONG, 196, 1));
  }
  if (foot.empty()) {
    at(pill(root(), nullptr, "Schließen", true, C_MUTED), 194);
    position(mailPos, count);
  } else {                         // im Verlauf: von wem und wann
    lv_obj_t *band = box(root(), 240, 24);
    at(band, 188);
    lv_obj_set_style_bg_opa(band, 190, 0);
    lv_obj_set_style_bg_color(band, C_BG, 0);
    lv_obj_center(text(band, foot, &font_m16, C_ACCENT, 176));
    position(chatPos, count);
  }
  return true;
}

// Text mit Emojis, mittig oder bei Ueberlaenge scrollbar
static void textArea(const std::string &s, int y, int height) {
  scroller = flex(root(), 240, height, LV_FLEX_FLOW_COLUMN, 0);
  at(scroller, y);
  lv_obj_add_flag(scroller, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scroller, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(scroller, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_set_scroll_dir(scroller, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(scroller, LV_SCROLLBAR_MODE_OFF);
  lv_obj_t *t = text(scroller, s, mailFont(), C_STRONG, 188, 1000);
  lv_obj_update_layout(scroller);
  if (lv_obj_get_height(t) > height) lv_obj_set_flex_align(scroller, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
}

static void drawText(Message &m, int count) {
  at(image(root(), icon("💌")->mid), 14);
  at(text(root(), "Nachricht von " + (m.author.empty() ? std::string("euch") : m.author), &font_m16, C_ACCENT, 190), 50);
  textArea(m.link.empty() ? printable(m.text) : m.text.empty() ? (gifIsPhoto(m.link) ? "Ein Foto, das sich nicht laden ließ" : "Ein GIF, das sich nicht laden ließ") : printable(m.text), 78, 104);
  at(pill(root(), nullptr, "Schließen", true, C_MUTED), 192);
  position(count > 1 ? mailPos : 0, count);
}

static void drawMail() {
  int count = (int)model.messages.size();
  mailPos = LV_CLAMP(0, mailPos, count - 1);
  Message &m = model.messages[mailPos];
  mailCount = count;
  if (m.id != mailId) { mailId = m.id; mailSince = lv_tick_get(); mailRead = false; }
  if (!mailRead) { drawEnvelope(m, count); return; }
  if (m.gif && drawGif(m, count)) return;
  drawText(m, count);
}

// ---------- Verlauf ----------

static std::string timeText(time_t t, bool brief = false) {
  char day[16], clock[8];
  struct tm local = *localtime(&t);
  strftime(day, sizeof day, "%Y-%m-%d", &local);
  strftime(clock, sizeof clock, "%H:%M", &local);
  std::string date = day == model.today ? "Heute" : dateText(day);
  if (brief && day != model.today) return date.substr(date.find(' ') + 1);   // ohne Wochentag und Uhrzeit
  return date + ", " + clock;
}

static void loadGif(lv_timer_t *) {
  gifTimer = nullptr;              // einmaliger Timer, LVGL loescht ihn selbst
  if (screen != CHAT || chatPos >= (int)model.history.size()) return;
  netLoadGif(model.history[chatPos].id, model.history[chatPos].link);
}

// Eine Nachricht je Seite: Text ganz, GIFs spielen von selbst
static void drawChat() {
  int count = (int)model.history.size();
  if (settings.me.empty()) { drawEmpty("💌", "Wer bist du?", "Wähle unter Einstellungen deinen Namen."); return; }
  if (!count && !model.historyLoaded) { drawEmpty("💌", "Nachrichten", "Werden geladen ..."); return; }
  if (!count) { drawEmpty("💌", "Noch keine Nachrichten", "Schreibt euch in der App."); return; }
  chatPos = LV_CLAMP(0, chatPos, count - 1);
  Message m = model.history[chatPos];
  current = m.id;
  bool failed = false;
  if (!m.link.empty()) {
    GifView *v = gifView(m.id);
    if (v && v->gif) {
      m.gif = v->gif;
      gifKeep(m.id, m.gif, true);  // zuletzt benutzt
      if (drawGif(m, count, m.author + " · " + timeText(m.at, true))) return;
      failed = true;
    } else if (v && v->loaded) failed = true;
    else if (!v) {                 // erst beim Verweilen laden, nicht beim schnellen Durchdrehen
      gifTimer = lv_timer_create(loadGif, 500, nullptr);
      lv_timer_set_repeat_count(gifTimer, 1);
    }
  }
  at(avatar(root(), m.author, 36), 14);
  at(text(root(), timeText(m.at), &font_m16, C_ACCENT, 200), 54);
  std::string body = printable(m.text);
  if (!m.link.empty()) body = std::string(gifIsPhoto(m.link) ? "Foto" : "GIF") + (failed ? " ließ sich nicht laden" : " lädt ...") + (m.text.empty() ? "" : "\n" + body);
  textArea(body, 80, 118);
  enter(scroller);
  position(chatPos, count);
}

static void drawHome() {
  if (mailOpen()) { drawMail(); return; }

  if (section == 0) {
    drawNext();
  } else {
    char sub[48];
    int n = section == 3 ? (int)photos().size() : 0;
    if (section <= 2) for (Entry &e : model.entries) n += e.done == past();
    if (section == 1) snprintf(sub, sizeof sub, "%d offen", n);
    else if (section == 2) snprintf(sub, sizeof sub, n == 1 ? "%d Erlebnis" : "%d Erlebnisse", n);
    else if (section == 3) snprintf(sub, sizeof sub, n == 1 ? "%d Foto" : "%d Fotos", n);
    else if (section == 4 && settings.me.empty()) snprintf(sub, sizeof sub, "Erst Benutzer wählen");
    else if (section == 4 && model.history.empty()) snprintf(sub, sizeof sub, "Noch keine");
    else if (section == 4) snprintf(sub, sizeof sub, "Zuletzt von %s", model.history[0].author == settings.me ? "dir" : model.history[0].author.c_str());
    else snprintf(sub, sizeof sub, "Eingeloggt als %s", settings.me.empty() ? "Neutral" : settings.me.c_str());
    lv_obj_t *c = column(8);
    image(c, icon(SECTIONS[section].emoji)->big);
    text(c, SECTIONS[section].name, &font_b26, C_STRONG);
    text(c, sub, &font_m16, C_MUTED);
  }
  dots(section, LAST_SECTION + 1, section ? 104 : 102);
}

static const Icon *listIcon(int i) { return entryIcon(*listed()[i]); }

static void drawList() {
  std::vector<Entry *> v = listed();
  int count = (int)v.size(), pos = LV_CLAMP(0, listPos, LV_MAX(count - 1, 0));
  if (listPos > pos) listPos = pos;
  if (count && listPos < 0) {   // Filter-Stelle: eigener Text, sonst steht der erste Eintrag scheinbar doppelt da
    wheel(-1, count, listIcon);
    lv_obj_t *c = flex(root(), 240, 92, LV_FLEX_FLOW_COLUMN, 6);
    at(c, 90);
    enter(c);
    text(c, "Filter", &font_b26, C_STRONG);
    text(c, "Drücken zum Wechseln", &font_m16, C_MUTED);
  } else if (count) {
    Entry &e = *v[pos];
    wheel(pos, count, listIcon);
    rim(150, 210, kindColor(e));   // Kategorie-Kante links, wie an den Karten der App
    lv_obj_t *c = flex(root(), 240, 92, LV_FLEX_FLOW_COLUMN, 6);
    at(c, 90);
    enter(c);
    text(c, hidden(e) ? teaser(e) : e.title, &font_b20, C_STRONG, 192, 2);
    bool dated = !e.due.empty();
    text(c, dated ? rangeText(e) : hidden(e) ? "Termin folgt" : "ohne Datum", &font_m16, dated ? C_ACCENT : C_MUTED, 196, 2);
  } else {
    lv_obj_t *c = flex(root(), 240, 150, LV_FLEX_FLOW_COLUMN, 8);
    at(c, 30);
    image(c, icon("🌱")->big);
    text(c, past() ? "Noch nichts erlebt" : "Noch keine Ideen", &font_b20, C_STRONG);
  }
  lv_obj_t *f = pill(root(), nullptr, std::string(FILTERS[filter]) + "  " + std::to_string(count), listPos < 0 || !count, C_MUTED);
  at(f, 190);
  position(pos, count);
}

static void drawDetail() {
  Entry *e = find(current);
  if (!e) { screen = detailFrom; render(); return; }
  scroller = flex(root(), 240, 240, LV_FLEX_FLOW_COLUMN, 8);
  lv_obj_set_flex_align(scroller, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(scroller, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scroller, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(scroller, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_set_scroll_dir(scroller, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(scroller, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_style_pad_top(scroller, 16, 0);
  lv_obj_set_style_pad_bottom(scroller, 74, 0);
  image(scroller, entryIcon(*e)->big);
  text(scroller, e->title, &font_b20, C_STRONG, 190, 3);
  if (!e->due.empty()) {
    pill(scroller, "📅", rangeText(*e), false, C_ACCENT, 172);
    if (!e->dueTime.empty()) pill(scroller, "⏰", e->dueTime + " Uhr", false, C_ACCENT);
  }
  if (!e->location.empty()) pill(scroller, "📍", e->location, false, C_INK, 140);
  if (e->secret) pill(scroller, "🎁", "geheim", true, C_INK);
  if (!e->note.empty()) text(scroller, e->note, &font_m16, C_INK, 188, 40);
  lv_obj_t *by = flex(scroller, LV_SIZE_CONTENT, 28, LV_FLEX_FLOW_ROW, 8);
  avatar(by, e->author, 26);
  text(by, "von " + (e->author.empty() ? std::string("euch") : e->author), &font_m16, C_MUTED);
  for (auto &url : e->images) {
    lv_obj_t *frame = box(scroller, 176, 132);
    lv_obj_set_style_radius(frame, 16, 0);
    lv_obj_set_style_clip_corner(frame, true, 0);
    lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(frame, C_CHIP, 0);
    picture(frame, photo(url));
  }

  rim(150, 210, kindColor(*e));
  if (!CAN_MOVE) return;
  // Aktion bleibt unten stehen, der Text laeuft dahinter aus
  lv_obj_t *fade = box(root(), 240, 92);
  lv_obj_align(fade, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(fade, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(fade, C_BG, 0);
  lv_obj_set_style_bg_grad_color(fade, C_BG, 0);
  lv_obj_set_style_bg_grad_dir(fade, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_main_opa(fade, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_grad_opa(fade, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_grad_stop(fade, 95, 0);
  lv_obj_align(pill(root(), nullptr, e->done ? "Zu Ideen" : LV_SYMBOL_OK "  Erlebt", true, C_INK), LV_ALIGN_BOTTOM_MID, 0, -16);
}

static void removeDone(lv_timer_t *) {
  doneTimer = nullptr;             // einmaliger Timer, LVGL loescht ihn selbst
  if (screen != DONE) return;
  screen = detailFrom;
  direction = 0;
  render();
}

static void drawDone() {
  confetti();
  Entry *e = find(current);
  lv_obj_t *c = flex(root(), 240, 240, LV_FLEX_FLOW_COLUMN, 4);
  text(c, e && !e->done ? "Geplant!" : "Erlebt!", &font_b26, C_ACCENT);
  if (e) text(c, e->title, &font_m16, C_INK, 126, 2);
  doneTimer = lv_timer_create(removeDone, 2200, nullptr);
  lv_timer_set_repeat_count(doneTimer, 1);
}

static void drawGallery() {
  std::vector<Shot> v = photos();
  if (v.empty()) { drawEmpty("📸", "Noch keine Bilder", "Fügt in der App einem Eintrag ein Foto hinzu."); return; }
  photoPos = LV_CLAMP(0, photoPos, (int)v.size() - 1);
  Shot &p = v[photoPos];
  picture(root(), *p.photo);
  lv_obj_t *shade = box(root(), 240, 120);
  lv_obj_align(shade, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(shade, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(shade, C_BG, 0);
  lv_obj_set_style_bg_grad_color(shade, C_BG, 0);
  lv_obj_set_style_bg_grad_dir(shade, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_main_opa(shade, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_grad_opa(shade, 235, 0);
  lv_obj_set_style_bg_grad_stop(shade, 170, 0);
  at(text(root(), p.entry->title, &font_b20, C_STRONG, 176, 1), 162);
  at(text(root(), p.entry->due.empty() ? "ohne Datum" : rangeText(*p.entry), &font_m16, C_ACCENT, 170), 188);
  if (v.size() <= 9) dots(photoPos, (int)v.size(), 106);
  else position(photoPos, (int)v.size());
}

static const Icon *rowIcon(int i) { return icon(ROWS[i].emoji); }

static void drawSettings() {
  std::string values[] = {settings.me.empty() ? "Neutral" : settings.me, std::to_string(settings.brightness) + " %",
                          "alle " + std::to_string(settings.interval) + " Sekunden", model.online ? "Verbunden" : "Getrennt", "Version " + std::string(VERSION)};
  wheel(rowPos, 5, rowIcon);
  lv_obj_t *c = flex(root(), 240, 70, LV_FLEX_FLOW_COLUMN, 6);
  at(c, 102);
  enter(c);
  text(c, ROWS[rowPos].name, &font_b26, C_STRONG);
  text(c, values[rowPos], &font_m16, C_ACCENT);
  position(rowPos, 5);
}

static void drawPin() {
  at(text(root(), pinWrong ? "Falscher Code" : "Code eingeben", &font_b20, pinWrong ? C_ACCENT : C_STRONG), 46);
  lv_obj_t *r = flex(root(), 240, 60, LV_FLEX_FLOW_ROW, 8);
  at(r, 88);
  for (int i = 0; i < 4; i++) {
    bool now = i == (int)pin.size();
    lv_obj_t *b = flex(r, 40, 56, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, now ? C_ACCENT : C_CHIP, 0);
    text(b, now ? std::to_string(pinDigit) : i < (int)pin.size() ? "•" : "", &font_b26, now ? C_ACCENT_INK : C_INK);
  }
  at(text(root(), "Drehen, dann drücken", &font_m16, C_MUTED), 168);
}

static void drawUser() {
  at(text(root(), "Wer bist du?", &font_m16, C_MUTED), 26);
  lv_obj_t *r = box(root(), 240, 240);
  enter(r);
  for (int i = 0; i < 3; i++) {
    int s = i - userPos;
    if (s < -1 || s > 1) continue;
    lv_obj_t *a = avatar(r, USERS[i], s ? 44 : 80);
    lv_obj_align(a, LV_ALIGN_CENTER, s * 78, -14);
    if (!s) {
      lv_obj_set_style_outline_width(a, 3, 0);
      lv_obj_set_style_outline_pad(a, 4, 0);
      lv_obj_set_style_outline_color(a, C_ACCENT, 0);
    }
  }
  const char *name = USERS[userPos];
  at(text(root(), *name ? name : "Neutral", &font_b26, C_STRONG), 156);
  at(text(root(), *name ? "eigene Geheimnisse" : "Geheimes verdeckt", &font_m16, C_MUTED), 186);
}

static void drawBright() {
  rim(135, 405, C_LINE, 10);
  if (settings.brightness) rim(135, 135 + 270 * settings.brightness / 100, C_ACCENT, 10);
  lv_obj_t *c = flex(root(), 240, 240, LV_FLEX_FLOW_COLUMN, 10);
  image(c, icon("💡")->mid);
  text(c, std::to_string(settings.brightness) + "%", &font_b64, C_STRONG);
  text(c, "Helligkeit", &font_m16, C_MUTED);
}

static void drawInterval() {
  lv_obj_t *c = column(8);
  text(c, "Aktualisieren alle", &font_m16, C_MUTED);
  text(c, std::to_string(INTERVALS[intervalPos]), &font_b64, C_ACCENT);
  text(c, "Sekunden", &font_b20, C_STRONG);
  dots(intervalPos, 3);
}

static void drawStatus() {
  lv_obj_t *c = column(4);
  const std::string rows[][2] = {{"WLAN", model.online ? "Verbunden" : "Getrennt"}, {"Aktualisiert", model.updated + " Uhr"}, {"Version", VERSION}};
  for (auto &r : rows) {
    text(c, r[0], &font_m16, C_MUTED);
    lv_obj_set_style_margin_bottom(text(c, r[1], &font_b20, C_STRONG), 8, 0);
  }
}

// ---------- Netz-Zustaende ----------

static void drawLoading() {
  lv_obj_t *s = lv_spinner_create(root());
  lv_spinner_set_anim_params(s, 1200, 80);
  lv_obj_set_size(s, 234, 234);
  lv_obj_center(s);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(s, 5, LV_PART_MAIN);
  lv_obj_set_style_arc_width(s, 5, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(s, C_LINE, LV_PART_MAIN);
  lv_obj_set_style_arc_color(s, C_ACCENT, LV_PART_INDICATOR);
  lv_obj_t *c = column(8);
  image(c, icon("🎀")->big);
  text(c, "Unsere Liste", &font_b26, C_STRONG);
  text(c, opening ? "Öffne Einrichtung …" : model.wifi || model.ssid.empty() ? "Lade eure Liste …" : "Suche WLAN …", &font_m16, C_MUTED);
  if (!opening && !model.wifi && !model.ssid.empty()) text(c, model.ssid, &font_m16, C_ACCENT, 170);
}

static void drawNoWifi() {
  if (waitSince || opening) drawLoading();
  else dialog("📶", "WLAN nicht erreichbar", model.ssid.c_str(), "Weiter warten", "Neues WLAN", 146);
}

static void drawOffline() {
  if (opening) { drawLoading(); return; }
  lv_obj_t *c = column(8);
  image(c, icon("📶")->big);
  text(c, "Liste nicht erreichbar", &font_b20, C_STRONG, 200, 2);
  text(c, "Das WLAN geht. Ich versuche es weiter.", &font_m16, C_MUTED, 190, 2);
  pill(c, nullptr, "Anderes WLAN", false, C_MUTED);   // etwa im Hotel-WLAN ohne Internet
}

static void drawSetup() {
  lv_obj_t *c = column(4);
  text(c, "Handy verbinden", &font_m16, C_MUTED);
  lv_obj_t *q = lv_qrcode_create(c);
  lv_qrcode_set_size(q, 100);
  lv_qrcode_set_dark_color(q, C_BG);
  lv_qrcode_set_light_color(q, lv_color_white());
  static const char join[] = "WIFI:T:nopass;S:MalinRafael-Knob;;";
  lv_qrcode_update(q, join, sizeof join - 1);
  lv_obj_set_style_border_width(q, 8, 0);
  lv_obj_set_style_border_color(q, lv_color_white(), 0);
  lv_obj_set_style_radius(q, 8, 0);
  text(c, "MalinRafael-Knob", &font_m16, C_ACCENT);
}

// ---------- Ablauf ----------

static void render() {
  if (doneTimer) { lv_timer_delete(doneTimer); doneTimer = nullptr; }
  if (gifTimer) { lv_timer_delete(gifTimer); gifTimer = nullptr; }
  scroller = nullptr;
  lv_obj_clean(root());
  gifClose();
  if (!mailOpen()) mailId.clear();
  if (model.net == NET_LOADING) { drawLoading(); return; }
  if (model.net == NET_NO_WIFI) { drawNoWifi(); return; }
  if (model.net == NET_OFFLINE) { drawOffline(); return; }
  if (model.net == NET_SETUP)   { drawSetup(); return; }
  switch (screen) {
    case HOME:     drawHome(); break;
    case LIST:     drawList(); break;
    case DETAIL:   drawDetail(); break;
    case CONFIRM: {
      Entry *e = find(current);
      bool back = e && e->done;
      dialog(back ? "📋" : "✨", back ? "Zurück zu Ideen?" : "Nach Erlebtes verschieben?", nullptr, "Verschieben");
      break;
    }
    case DONE:     drawDone(); break;
    case GALLERY:  drawGallery(); break;
    case SETTINGS: drawSettings(); break;
    case USER:     drawUser(); break;
    case BRIGHT:   drawBright(); break;
    case INTERVAL: drawInterval(); break;
    case WIFI:     dialog("📶", "WLAN neu einrichten?", "Danach per Handy verbinden.", "Einrichten"); break;
    case STATUS:   drawStatus(); break;
    case CHAT:     drawChat(); break;
    case PIN:      drawPin(); break;
    case LEAVE:    dialog("❤", leaveFrom == DETAIL ? "Eintrag schließen?" : "Zurück zur Übersicht?", nullptr, "Ja"); break;
  }
}

static bool move(int &value, int step, int low, int high) {
  int next = LV_CLAMP(low, value + step, high);
  if (next == value) return false;
  value = next;
  return true;
}

static void go(Screen next) {
  if (next == HOME)                        // Gescheiterte spaeter noch einmal versuchen
    model.views.erase(std::remove_if(model.views.begin(), model.views.end(), [](const GifView &v) { return v.loaded && !v.gif; }), model.views.end());
  screen = next;
  choice = 0;
  render();
}

// Wohin es aus einem Bildschirm zurueckgeht
static Screen parent(Screen s) { return s == DETAIL ? detailFrom : HOME; }

static void askLeave() {
  leaveFrom = screen;
  direction = leftTurns = 0;
  go(LEAVE);
}

static void turn(int step) {
  static uint32_t leftAt = 0;
  if (leftAt && lv_tick_elaps(leftAt) < 400) { leftAt = lv_tick_get(); return; }   // Schwung vom Zurueckdrehen nicht weitergeben
  leftAt = 0;
  direction = step;
  bool changed = false;
  switch (screen) {
    case HOME:     changed = move(section, step, 0, LAST_SECTION); break;
    case LIST:     changed = move(listPos, step, -1, LV_MAX((int)listed().size() - 1, 0)); break;
    case DETAIL:
      leftTurns = step < 0 && (!scroller || lv_obj_get_scroll_top(scroller) <= 0) ? leftTurns + 1 : 0;
      if (leftTurns >= 3) { askLeave(); return; }
      if (scroller) {
        int room = step > 0 ? lv_obj_get_scroll_bottom(scroller) : lv_obj_get_scroll_top(scroller);
        lv_obj_scroll_by(scroller, 0, -step * LV_CLAMP(0, room, 48), LV_ANIM_ON);
      }
      return;
    case LEAVE:
      if (step > 0 && choice) { direction = 0; go(leaveFrom); return; }   // über „Abbrechen“ hinaus gedreht: ohne Tippen zurück
      if (step < 0 && !choice) {             // weiter nach links: gilt als „Ja“, zwei Rastungen gegen Versehen
        if (++leftTurns < 2) return;
        leftTurns = 0;
        direction = 0;
        leftAt = lv_tick_get();
        go(parent(leaveFrom));
        return;
      }
      leftTurns = 0;
      [[fallthrough]];
    case CONFIRM:
    case WIFI:     changed = move(choice, step, 0, 1); direction = 0; break;
    case GALLERY:  changed = move(photoPos, step, 0, LV_MAX((int)photos().size() - 1, 0)); break;
    case CHAT:                               // langen Text erst scrollen, dann weiterblaettern
      if (scroller) {
        int room = step > 0 ? lv_obj_get_scroll_bottom(scroller) : lv_obj_get_scroll_top(scroller);
        if (room > 0) { lv_obj_scroll_by(scroller, 0, -step * LV_MIN(room, 48), LV_ANIM_ON); return; }
      }
      changed = move(chatPos, step, 0, LV_MAX((int)model.history.size() - 1, 0)); break;
    case SETTINGS: changed = move(rowPos, step, 0, 4); break;
    case PIN:      pinDigit = (pinDigit + step + 10) % 10; pinWrong = false; changed = true; break;
    case USER:     changed = move(userPos, step, 0, 2); break;
    case BRIGHT:   changed = move(settings.brightness, step * 5, 5, 100); boardSetBrightness(settings.brightness); break;
    case INTERVAL: changed = move(intervalPos, step, 0, 2); break;
    default: break;
  }
  if (changed) render();
  else if (step < 0 && (screen == LIST || screen == GALLERY || screen == SETTINGS || screen == CHAT)) askLeave();   // am Anfang weiter nach links gedreht
}

// Offen: langen Text scrollen. Geschlossen: zum naechsten Umschlag
static void turnMail(int step) {
  direction = step;
  int room = !scroller ? 0 : step > 0 ? lv_obj_get_scroll_bottom(scroller) : lv_obj_get_scroll_top(scroller);
  if (room > 0) lv_obj_scroll_by(scroller, 0, -step * LV_MIN(room, 48), LV_ANIM_ON);
  else if (!mailRead && move(mailPos, step, 0, (int)model.messages.size() - 1)) render();
}

// Erster Druck oeffnet, der zweite bestaetigt nur diese Nachricht
static void pressMail() {
  if (lv_tick_elaps(mailSince) < 600) return;   // eben erst erschienen, der Druck galt noch dem Bild davor
  direction = 0;
  if (!mailRead) {
    mailRead = true;
    mailSince = lv_tick_get();
    render();
    if (model.messages[mailPos].gif) { confetti(); ringFirework(); }
    return;
  }
  if (model.messages[mailPos].gif) gifKeep(model.messages[mailPos].id, model.messages[mailPos].gif, true);   // gleich fuer den Verlauf
  netSeen(model.messages[mailPos].id);
  model.messages.erase(model.messages.begin() + mailPos);
  render();
}

static void openDetail(Entry *e, Screen from) {
  if (hidden(*e)) return;
  current = e->id;
  detailFrom = from;
  leftTurns = 0;
  go(DETAIL);
}

static void press() {
  direction = 0;
  switch (screen) {
    case HOME:
      if (section) { listPos = photoPos = rowPos = chatPos = 0; current.clear(); go(SECTIONS[section].screen); }
      else if (Entry *e = nextDue()) openDetail(e, HOME);
      break;
    case LIST: {
      std::vector<Entry *> v = listed();
      if (listPos < 0 || v.empty()) { filter = (filter + 1) % 4; listPos = -1; render(); }
      else openDetail(v[listPos], LIST);
      break;
    }
    case CHAT:
      go(HOME);
      break;
    case DETAIL:   go(CAN_MOVE ? CONFIRM : detailFrom); break;
    case CONFIRM:
      if (choice) { go(DETAIL); break; }
      if (Entry *e = find(current)) { e->done = !e->done; netSetDone(e->id, e->done); }
      listPos = LV_CLAMP(0, listPos, LV_MAX((int)listed().size() - 1, 0));
      go(DONE);
      if (Entry *e = find(current)) if (e->done) ringFirework();
      break;
    case DONE:     go(detailFrom); break;
    case GALLERY: {
      std::vector<Shot> v = photos();
      if (!v.empty()) openDetail(v[photoPos].entry, GALLERY);
      break;
    }
    case SETTINGS:
      for (int i = 0; i < 3; i++) {
        if (settings.me == USERS[i]) userPos = i;
        if (settings.interval == INTERVALS[i]) intervalPos = i;
      }
      pin.clear();
      pinDigit = 0;
      pinWrong = false;
      go(ROWS[rowPos].screen == USER && pinNeeded() ? PIN : ROWS[rowPos].screen);
      break;
    case PIN:
      pin += (char)('0' + pinDigit);
      pinDigit = 0;
      if (pin.size() == 4) {
        pinWrong = !pinCorrect(pin);
        pin.clear();
        if (!pinWrong) { go(USER); break; }
      }
      render();
      break;
    case USER:     settings.me = USERS[userPos]; settingsSave(); go(SETTINGS); break;
    case INTERVAL: settings.interval = INTERVALS[intervalPos]; settingsSave(); go(SETTINGS); break;
    case WIFI:
      if (!choice) netPortal(true);
      go(SETTINGS);
      break;
    case BRIGHT:   settingsSave(); go(SETTINGS); break;
    case STATUS:   go(SETTINGS); break;
    case LEAVE:    go(choice ? leaveFrom : parent(leaveFrom)); break;
  }
}

static void back() {
  direction = 0;
  switch (screen) {
    case HOME:     section = 0; render(); break;
    case LIST: case GALLERY: case SETTINGS: case CHAT: go(HOME); break;
    case LEAVE:    go(parent(leaveFrom)); break;
    case DETAIL:   case DONE: go(detailFrom); break;
    case CONFIRM:  go(DETAIL); break;
    case BRIGHT:   settingsSave(); go(SETTINGS); break;
    default:       go(SETTINGS); break;
  }
}

static void openSetup() {
  opening = true;
  netPortal(true);
  if (model.net != NET_SETUP) render();
}

void uiInput(InputEvent e) {
  if (e == IN_EXT_SHORT && model.net != NET_OK) e = IN_PRESS;
  if (model.net != NET_OK) {
    if (opening) return;
    direction = 0;
    if (model.net == NET_NO_WIFI && waitSince) {
      if (e == IN_PRESS) { waitSince = choice = 0; render(); }   // doch wieder waehlen
    } else if (model.net == NET_NO_WIFI) {
      if (e == IN_LEFT || e == IN_RIGHT) { if (move(choice, e == IN_LEFT ? -1 : 1, 0, 1)) render(); }
      else if (e == IN_PRESS && choice) openSetup();
      else if (e == IN_PRESS) { waitSince = LV_MAX(lv_tick_get(), 1); render(); }
    }
    else if (model.net == NET_OFFLINE && e == IN_PRESS) openSetup();
    else if (model.net == NET_SETUP && e == IN_BACK) netPortal(false);
    return;
  }
  if (mailOpen()) {   // bleibt stehen, bis bestaetigt
    if (e == IN_LEFT || e == IN_RIGHT) turnMail(e == IN_LEFT ? -1 : 1);
    else if (e == IN_PRESS || e == IN_EXT_SHORT) pressMail();
    return;
  }
  switch (e) {
    case IN_LEFT:  turn(-1); break;
    case IN_RIGHT: turn(1); break;
    case IN_PRESS: case IN_EXT_SHORT: press(); break;
    case IN_BACK:  case IN_EXT_LONG:  back(); break;
    default: break;
  }
}

// ---------- LEDs am Rand ----------

static bool dueToday() {
  if (model.today.empty()) return false;
  for (Entry &e : model.entries)
    if (!e.done && !e.due.empty() && e.due <= model.today && model.today <= (e.dueEnd.empty() ? e.due : e.dueEnd)) return true;
  return false;
}

static void updateRing(lv_timer_t *) {
  if (waitSince && lv_tick_elaps(waitSince) > WAIT_MS) {   // immer noch kein WLAN: erneut fragen
    waitSince = choice = direction = 0;
    if (model.net == NET_NO_WIFI) render();
  }
  RingScene s;
  s.setup = model.net == NET_SETUP;
  s.online = model.online;
  s.loading = model.net == NET_LOADING || (model.net == NET_NO_WIFI && waitSince) || (opening && model.net != NET_SETUP && model.net != NET_OK);
  s.gallery = model.net == NET_OK && screen == GALLERY;
  s.mail = model.net == NET_OK && !model.messages.empty();
  s.dueToday = model.net == NET_OK && dueToday();
  ringTick(s);
}

// Neue Eintraege des anderen aufleuchten lassen. Der erste Stand nach dem Start gilt als bekannt.
static void checkNew() {
  static std::set<std::string> known;
  static bool first = true;
  if (model.net != NET_OK) return;
  for (Entry &e : model.entries) {
    if (!known.insert(e.id).second || first || e.author == settings.me) continue;
    ringFlash(e.author == "Malin" ? 0xff2080 : e.author == "Rafael" ? 0x00c0ff : 0xffffff);
  }
  first = false;
}

void uiRefresh() {
  static NetState lastNet = NET_LOADING;
  if (model.net != lastNet) {
    if (model.net == NET_NO_WIFI) choice = 0;
    if (model.net == NET_SETUP || model.net == NET_OK) opening = false;
    waitSince = 0;
    lastNet = model.net;
  }
  checkNew();
  if (screen == DONE && model.net == NET_OK) return;   // Animation nicht stoeren, danach wird ohnehin gezeichnet
  // Nachricht unveraendert: stehen lassen, sonst finge das GIF bei jedem geladenen Foto von vorn an
  if (mailOpen() && !mailId.empty() && mailCount == (int)model.messages.size() && mailPos < mailCount && model.messages[mailPos].id == mailId) return;
  if (model.net == NET_OK && screen == CHAT && !current.empty()) {
    for (size_t i = 0; i < model.history.size(); i++) if (model.history[i].id == current) {
      bool playing = gifPixels() && chatPos == (int)i;
      chatPos = (int)i;            // neue Nachrichten schieben die gezeigte nach hinten
      if (playing) return;
      break;
    }
  }
  int y = scroller ? lv_obj_get_scroll_y(scroller) : 0;
  std::string mail = mailId;
  direction = 0;
  render();
  if (scroller && y && mail == mailId) { lv_obj_update_layout(scroller); lv_obj_scroll_to_y(scroller, y, LV_ANIM_OFF); }
}

static void onTap(lv_event_t *) { uiInput(IN_PRESS); }

// Quer wischen fuehrt zurueck, senkrecht bleibt zum Scrollen
static void onSwipe(lv_event_t *) {
  lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
  if (model.net != NET_OK || !(dir & LV_DIR_HOR)) return;
  lv_indev_wait_release(lv_indev_active());   // Loslassen soll nichts antippen
  uiInput(IN_BACK);
}

void uiInit() {
  lv_obj_t *r = root();
  lv_obj_set_style_bg_color(r, C_BG, 0);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(r, onTap, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(r, onSwipe, LV_EVENT_GESTURE, nullptr);
  lv_timer_create(updateRing, 20, nullptr);
  render();
}
