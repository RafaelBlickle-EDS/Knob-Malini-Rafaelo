// Oberflaeche fuer die kleinen Drehknoepfe (1.28" und 1.46"): ein Inhalt je Bildschirm, grosse Schrift.
// Drehen blaettert, kurz druecken waehlt, lang druecken fuehrt zurueck.
// Entworfen in 240x240, U() rechnet auf den Bildschirm um. y bei Texten ist die Grundlinie.
#include "board_config.h"
#ifdef BOARD_ROTARY_SMALL
#include "ui.h"
#include "assets.h"
#include "glass.h"
#include "net.h"
#include <stdio.h>
#include <string.h>

static const uint32_t BLUE = 0x94C7F9, GREEN = 0x30D158, YELLOW = 0xFF9230, RED = 0xFF4245, GREY = 0xB8BECB, WHITE = 0xFFFFFF;

static inline int U(int v) { return v * SCREEN_SIZE / 240; }

// Schriften je Bildschirmgroesse (beim 1.46" rund 1,5-fach)
#if SCREEN_SIZE == 360
#define F_SMALL (&font_ui_28)
#define F_TEXT  (&font_ui_32)
#define F_HEAD  (&font_ui_32)
#define F_BIG   (&font_ui_44)
#define F_TITLE (&font_ui_44)
#define F_TIME  (&font_ui_66)
#define F_HUGE  (&font_ui_110)
#else
#define F_SMALL (&font_ui_18)
#define F_TEXT  (&font_ui_20)
#define F_HEAD  (&font_ui_24)
#define F_BIG   (&font_ui_28)
#define F_TITLE (&font_ui_32)
#define F_TIME  (&font_ui_44)
#define F_HUGE  (&font_ui_66)
#endif

enum Screen { BOOT, HOME, ZEIT, STATUS, NEWS, TEAMS, TODOS, SETUP, WLAN, KOPPELN, PAIRING, DONE, LEDMODE, HELL };
enum Work { OUT, IN, PAUSE };

struct App { const char *name; const uint8_t *icon; Screen screen; };
static const App APPS[] = {
  {"Zeit", icon_zeit_big, ZEIT},       {"Status", icon_status_big, STATUS}, {"News", icon_news_big, NEWS},
  {"Teams", icon_teams_big, TEAMS},    {"Todos", icon_todos_big, TODOS},    {"Setup", icon_setup_big, SETUP},
};
static const int APP_COUNT = 6;
static const char *SETUP_ROWS[] = {"WLAN", "Koppeln", "LED-Streifen", "Helligkeit"};
static const char *LED_ROWS[] = {"Tagessoll", "Ticket-Ampel", "Todo-Stand"};

static NetStatus net;          // letzter Stand aus dem Netz-Task
static uint32_t netSeen = 0;
static Screen screen = BOOT;
static int sel = 0, codePos = 0, code[6], brightness = 80, ledMode = 1;
static Work work = OUT;
static uint32_t worked = 3 * 3600 + 12 * 60, paused = 0;
static lv_obj_t *timeLabel = nullptr, *subLabel = nullptr, *clockLabel = nullptr, *ringArc = nullptr;
static lv_timer_t *ledTimer = nullptr;

static void render();
static void press();

static lv_obj_t *root() { return lv_screen_active(); }

// Text mittig um x, Grundlinie bei y
static lv_obj_t *text(int x, int y, const char *s, const lv_font_t *font, uint32_t color) {
  lv_obj_t *l = lv_label_create(root());
  lv_label_set_text(l, s);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(l, LV_ALIGN_TOP_MID, U(x) - SCREEN_SIZE / 2, U(y) - (font->line_height - font->base_line));
  return l;
}

// Begrenzte Breite und Zeilenzahl, Rest endet mit "..."
static void block(int y, const char *s, const lv_font_t *font, uint32_t color, int width, int lines) {
  lv_obj_t *l = text(120, y, s, font, color);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_point_t size;
  lv_text_get_size(&size, s, font, 0, 0, U(width), LV_TEXT_FLAG_NONE);
  int height = size.y < lines * font->line_height ? size.y : lines * font->line_height;
  lv_obj_set_size(l, U(width), height);
}

static lv_obj_t *glass(int cx, int cy, int w, int h, int r, uint32_t tint = WHITE, float opacity = 0.12f) {
  GlassStyle s;
  s.tint = tint;
  s.opacity = opacity;
  return glassCreate(root(), U(cx), U(cy), U(w), U(h), U(r), s);
}

static void iconDisc(int cy, int d, const uint8_t *icon, float scale, uint32_t tint, float opacity, uint32_t ink, bool clickable) {
  GlassStyle s;
  s.tint = tint;
  s.opacity = opacity;
  s.icon = icon;
  s.iconScale = scale * SCREEN_SIZE / 240;
  s.iconColor = ink;
  lv_obj_t *o = glassCreate(root(), U(120), U(cy), U(d), U(d), U(d / 2), s);
  if (clickable) {
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, [](lv_event_t *) { lv_async_call([](void *) { press(); }, nullptr); }, LV_EVENT_CLICKED, nullptr);
  }
}

static void touchable(lv_obj_t *o) {
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(o, [](lv_event_t *) { lv_async_call([](void *) { press(); }, nullptr); }, LV_EVENT_CLICKED, nullptr);
}

// Punkte zeigen, an welcher Stelle man ist
static void dots(int count, int active, int y) {
  for (int i = 0; i < count; i++) {
    lv_obj_t *d = lv_obj_create(root());
    lv_obj_remove_style_all(d);
    int size = U(i == active ? 9 : 7);
    lv_obj_set_size(d, size, size);
    lv_obj_set_pos(d, U(120 + (2 * i - count + 1) * 7) - size / 2, U(y) - size / 2);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, lv_color_hex(WHITE), 0);
    lv_obj_set_style_bg_opa(d, i == active ? LV_OPA_COVER : 90, 0);
  }
}

// 300-Grad-Ring, unten offen
static lv_obj_t *ring(int permille, uint32_t color) {
  lv_obj_t *a = lv_arc_create(root());
  lv_obj_remove_style_all(a);          // zuerst, sonst geht auch die Groesse verloren
  lv_obj_set_size(a, U(232), U(232));
  lv_obj_set_pos(a, U(4), U(4));
  lv_arc_set_rotation(a, 120);
  lv_arc_set_bg_angles(a, 0, 300);
  lv_arc_set_range(a, 0, 1000);
  lv_arc_set_value(a, permille);
  lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
  static const lv_part_t PARTS[] = {LV_PART_MAIN, LV_PART_INDICATOR};
  for (lv_part_t part : PARTS) {
    lv_obj_set_style_arc_width(a, U(9), part);
    lv_obj_set_style_arc_rounded(a, true, part);
  }
  lv_obj_set_style_arc_color(a, lv_color_hex(WHITE), LV_PART_MAIN);
  lv_obj_set_style_arc_opa(a, 31, LV_PART_MAIN);
  lv_obj_set_style_arc_color(a, lv_color_hex(color), LV_PART_INDICATOR);
  return a;
}

// Uhrzeit aus der letzten Antwort von Simplex Web, davor "--:--"
static void clockText(char *buf, size_t n) {
  if (!net.data.serverTime) { snprintf(buf, n, "--:--"); return; }
  int64_t local = net.data.serverTime + net.data.utcOffsetMin * 60 + (lv_tick_get() - net.data.receivedMs) / 1000;
  int minutes = (int)(local / 60 % (24 * 60));
  snprintf(buf, n, "%02d:%02d", minutes / 60, minutes % 60);
}

// "Hallo <Vorname>" mit dem Namen, den Simplex Web beim Koppeln mitschickt
static bool greeting(char *buf, size_t n) {
  if (!net.paired || !net.name[0]) return false;
  snprintf(buf, n, "Hallo %.*s", (int)strcspn(net.name, " "), net.name);
  return true;
}

// Die fuenf LEDs am Rand kurz aufleuchten lassen
static void flash(uint32_t color) {
  boardRing(color);
  if (ledTimer) lv_timer_delete(ledTimer);
  ledTimer = lv_timer_create([](lv_timer_t *t) { boardRing(0); lv_timer_delete(t); ledTimer = nullptr; }, 1500, nullptr);
}

// ---------- Bildschirme ----------

static void drawHome() {
  char now[8];
  clockText(now, sizeof now);
  clockLabel = text(120, 28, now, F_TEXT, GREY);
  iconDisc(104, 128, APPS[sel].icon, 1.3f, WHITE, 0.2f, WHITE, true);
  text(120, 200, APPS[sel].name, F_TITLE, WHITE);
  dots(APP_COUNT, sel, 218);
}

static void timeText(char *buf, size_t n, uint32_t s) {
  snprintf(buf, n, "%u:%02u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60));
}

static void updateTime() {
  char t[16], sub[32], now[8];
  clockText(now, sizeof now);
  lv_label_set_text(clockLabel, now);
  timeText(t, sizeof t, work == PAUSE ? paused : worked);
  lv_label_set_text(timeLabel, t);
  if (work == PAUSE) { timeText(t, sizeof t, worked); snprintf(sub, sizeof sub, "Arbeit %s", t); }
  else snprintf(sub, sizeof sub, "von 8:00:00");
  lv_label_set_text(subLabel, sub);
  lv_arc_set_value(ringArc, worked >= 28800 ? 1000 : worked / 29);
}

static void drawZeit() {
  static const char *STATE[] = {"Ausgestempelt", "Eingestempelt", "Pause"};
  static const char *ACTION[] = {"Kommen", "Gehen", "Weiter"};
  uint32_t color = work == IN ? GREEN : work == PAUSE ? YELLOW : GREY;
  ringArc = ring(0, color);
  clockLabel = text(120, 40, "", F_SMALL, GREY);
  text(120, 70, STATE[work], F_TEXT, color);
  timeLabel = text(120, 120, "", F_TIME, WHITE);
  subLabel = text(120, 146, "", F_SMALL, GREY);
  touchable(glass(120, 186, 144, 48, 24, work == IN ? RED : GREEN, 0.6f));
  text(120, 195, ACTION[work], F_HEAD, WHITE);
  updateTime();
}

static void notice(const char *title, const char *head, const char *sub) {
  text(120, 56, title, F_TEXT, GREY);
  block(112, head, F_HEAD, WHITE, 210, 2);
  if (*sub) block(174, sub, F_SMALL, GREY, 200, 2);
}

static bool ready(const char *title) {
  if (!net.paired)          notice(title, "Nicht gekoppelt", "Setup: Koppeln");
  else if (!net.data.valid) notice(title, "Lade Daten …", net.wifi == NET_ONLINE ? "" : "Kein WLAN");
  else return true;
  return false;
}

static bool offline() { return net.wifi != NET_ONLINE || net.syncFailed; }

static void drawStatus() {
  if (!ready("eTickets")) return;
  if (!net.data.hasTickets) { notice("eTickets", "Nicht freigeschaltet", ""); return; }
  int open = net.data.open, ok = open - net.data.red - net.data.yellow;
  if (ok < 0) ok = 0;
  const uint32_t color[] = {RED, YELLOW, GREEN};
  const int num[] = {net.data.red, net.data.yellow, ok};
  ring(open > 0 ? ok * 1000 / open : 1000, GREEN);
  text(120, 56, offline() ? "Offline" : "Tickets offen", F_SMALL, offline() ? YELLOW : GREY);
  char value[12];
  snprintf(value, sizeof value, "%d", open);
  text(120, 124, value, F_HUGE, WHITE);
  for (int i = 0; i < 3; i++) {
    int x = 62 + i * 58;
    glass(x, 162, 52, 52, 26, color[i], 0.7f);
    snprintf(value, sizeof value, "%d", num[i]);
    text(x, 169, value, F_TEXT, WHITE);
  }
}

static void drawNews() {
  if (!ready("News")) return;
  if (!net.data.newsCount) { notice("News", "Keine Meldungen", ""); return; }
  if (sel >= net.data.newsCount) sel = net.data.newsCount - 1;
  const KnobNews &n = net.data.news[sel];
  text(120, 30, offline() ? "Offline" : "News", F_SMALL, offline() ? YELLOW : GREY);
  block(64, n.from, F_HEAD, BLUE, 176, 1);
  block(98, n.text, F_TEXT, WHITE, 204, 4);
  dots(net.data.newsCount, sel, 214);
}

// Auswahl: immer nur ein Eintrag, gross
static void drawChoice(const char *title, const char *const *rows, int count) {
  text(120, 56, title, F_TEXT, GREY);
  touchable(glass(120, 120, 212, 72, 36, WHITE, 0.2f));
  text(120, 130, rows[sel], F_BIG, WHITE);
  dots(count, sel, 196);
}

static void drawWlan() {
  if (net.wifi == NET_ONLINE) {
    text(120, 62, "WLAN verbunden", F_TEXT, GREEN);
    block(124, net.ssid, F_BIG, WHITE, 210, 1);
    text(120, 178, "Drücken: neu", F_SMALL, GREY);
  } else if (net.wifi == NET_CONNECTING) {
    notice("WLAN", "Verbinde …", "Drücken: neu einrichten");
  } else {
    text(120, 56, "Am Handy wählen:", F_SMALL, GREY);
    text(120, 92, "Simplex-Gadget", F_HEAD, WHITE);
    text(120, 132, "dann dort dein", F_SMALL, GREY);
    text(120, 154, "WLAN wählen", F_SMALL, GREY);
    text(120, 196, net.portalFailed ? "Hat nicht geklappt" : "Nur 2,4 GHz", F_SMALL, net.portalFailed ? RED : YELLOW);
  }
}

static void drawKoppeln() {
  text(120, 52, "Code eingeben", F_TEXT, GREY);
  for (int i = 0; i < 6; i++) {
    int x = 35 + i * 34;
    bool on = i == codePos;
    touchable(glass(x, 118, 31, 52, 10, on ? BLUE : WHITE, on ? 0.75f : 0.08f));
    char c[2] = {char('0' + code[i]), 0};
    text(x, 129, c, F_TITLE, WHITE);
  }
  text(120, 176, "drehen, dann", F_SMALL, GREY);
  text(120, 198, "drücken", F_SMALL, GREY);
}

static void drawPairing() {
  const char *head = net.pair == PAIR_INVALID  ? "Nummer ungültig"
                   : net.pair == PAIR_TOO_MANY ? "Bitte später nochmal"
                   : net.pair == PAIR_NO_WIFI  ? "Kein WLAN"
                   : net.pair == PAIR_ERROR    ? "Server nicht erreichbar"
                                               : "Prüfe Nummer …";
  notice("Koppeln", head, net.pair == PAIR_BUSY ? "" : "Drücken: nochmal");
}

static void render() {
  lv_obj_clean(root());
  timeLabel = subLabel = clockLabel = ringArc = nullptr;
  glassBackground(root());
  char hello[72];
  switch (screen) {
    case BOOT: {
      lv_obj_t *logo = lv_image_create(root());
#if SCREEN_SIZE == 360   // grosses Logo auf 230 Pixel verkleinert
      lv_image_set_src(logo, &logo340);
      lv_image_set_scale(logo, 256 * 230 / 340);
      lv_obj_set_pos(logo, (SCREEN_SIZE - 340) / 2, U(92) - 10);
#else
      lv_image_set_src(logo, &logo150);
      lv_obj_set_pos(logo, (SCREEN_SIZE - 150) / 2, U(92));
#endif
      if (greeting(hello, sizeof hello)) block(166, hello, F_HEAD, WHITE, 200, 1);
      break;
    }
    case HOME:    drawHome(); break;
    case ZEIT:    drawZeit(); break;
    case STATUS:  drawStatus(); break;
    case NEWS:    drawNews(); break;
    case TEAMS:   notice("Teams", "Noch keine Daten", ""); break;
    case TODOS:   notice("Todos", "Noch keine Daten", ""); break;
    case SETUP:   drawChoice("Setup", SETUP_ROWS, 4); break;
    case LEDMODE: drawChoice("LED-Streifen", LED_ROWS, 3); break;
    case WLAN:    drawWlan(); break;
    case KOPPELN: drawKoppeln(); break;
    case PAIRING: drawPairing(); break;
    case HELL: {
      char value[8];
      snprintf(value, sizeof value, "%d %%", brightness);
      ring(brightness * 10, WHITE);
      text(120, 86, "Helligkeit", F_TEXT, GREY);
      text(120, 144, value, F_TIME, WHITE);
      break;
    }
    case DONE:
      iconDisc(86, 90, icon_todos_big, 0.95f, GREEN, 1, 0x142B4C, true);
      if (greeting(hello, sizeof hello)) {
        block(170, hello, F_BIG, WHITE, 204, 1);
        text(120, 196, "Verbunden", F_SMALL, GREY);
      } else text(120, 176, "Verbunden", F_BIG, WHITE);
      break;
  }
}

// ---------- Bedienung ----------

static void go(Screen next, int index = 0) {
  screen = next;
  sel = index;
  render();
}

// Mehrere Drehschritte hintereinander nur einmal zeichnen
static bool renderPending = false;
static void renderSoon() {
  if (renderPending) return;
  renderPending = true;
  lv_async_call([](void *) { renderPending = false; render(); }, nullptr);
}

static void book(bool longPress) {
  if (longPress) {
    if (work == IN) { work = PAUSE; paused = 0; }
    else if (work == PAUSE) work = IN;
  } else {
    work = work == OUT ? IN : work == IN ? OUT : IN;
  }
  flash(work == IN ? GREEN : work == PAUSE ? YELLOW : RED);
  go(ZEIT);
}

static void press() {
  switch (screen) {
    case BOOT:    go(ZEIT); break;
    case HOME:    go(APPS[sel].screen); break;
    case ZEIT:    book(false); break;
    case SETUP:
      if (sel == 0) { if (net.wifi != NET_ONLINE) netPortal(true); go(WLAN); }
      else if (sel == 1) { codePos = 0; memset(code, 0, sizeof code); go(KOPPELN); }
      else if (sel == 2) go(LEDMODE, ledMode);
      else go(HELL);
      break;
    case WLAN:    if (net.wifi != NET_PORTAL) netPortal(true); break;
    case LEDMODE: ledMode = sel; netSetLedMode(ledMode); go(SETUP, 2); break;
    case KOPPELN:
      if (++codePos > 5) {
        char digits[7] = {0};
        for (int i = 0; i < 6; i++) digits[i] = '0' + code[i];
        netPair(digits);
        netStatus(net);
        go(PAIRING);
      } else render();
      break;
    case PAIRING:
      if (net.pair != PAIR_BUSY) { codePos = 0; memset(code, 0, sizeof code); go(KOPPELN); }
      break;
    case DONE:    go(HOME); break;
    default:      break;
  }
}

static void back() {
  if (screen == HOME) return;
  if (screen == WLAN) netPortal(false);
  if (screen == WLAN || screen == KOPPELN || screen == PAIRING || screen == LEDMODE || screen == HELL) {
    go(SETUP, screen == WLAN ? 0 : screen == LEDMODE ? 2 : screen == HELL ? 3 : 1);
    return;
  }
  int index = 0;
  for (int i = 0; i < APP_COUNT; i++) if (APPS[i].screen == screen) index = i;
  go(HOME, index);
}

static int choices() {
  switch (screen) {
    case HOME:    return APP_COUNT;
    case NEWS:    return net.paired ? net.data.newsCount : 0;
    case LEDMODE: return 3;
    case SETUP:   return 4;
    default:      return 0;
  }
}

static void turn(int d) {
  if (screen == KOPPELN) code[codePos] = (code[codePos] + d + 10) % 10;
  else if (screen == HELL) {
    brightness += d * 10;
    brightness = brightness < 10 ? 10 : brightness > 100 ? 100 : brightness;
    boardSetBrightness(brightness);
    netSetBrightness(brightness);
  }
  else if (choices()) sel = (sel + d + choices()) % choices();
  else {   // reine Anzeigen: Drehen fuehrt ins Hauptmenue
    if (screen == ZEIT || screen == STATUS || screen == TEAMS || screen == TODOS) back();
    return;
  }
  renderSoon();
}

void uiHandle(InputEvent e) {
  switch (e) {
    case IN_LEFT:      turn(-1); break;
    case IN_RIGHT:     turn(1); break;
    case IN_PRESS:     press(); break;
    case IN_BACK:      back(); break;
    case IN_EXT_SHORT: book(false); break;
    case IN_EXT_LONG:  book(true); break;
    default:           break;
  }
}

// Neuen Stand aus dem Netz-Task uebernehmen
static void refresh(lv_timer_t *) {
  if (netVersion() == netSeen) return;
  netSeen = netVersion();
  netStatus(net);
  if (net.data.brightness && net.data.brightness != brightness) {
    brightness = net.data.brightness;
    boardSetBrightness(brightness);
    if (screen == HELL) render();
  }
  if (net.data.ledMode >= 0) ledMode = net.data.ledMode;
  if (screen == PAIRING && net.pair == PAIR_OK) { go(DONE); return; }
  if (screen == BOOT || screen == HOME || screen == STATUS || screen == NEWS || screen == WLAN || screen == PAIRING) render();
}

void uiTick() {
  if (work == IN) worked++;
  if (work == PAUSE) paused++;
  if (screen == ZEIT && timeLabel) updateTime();
  if (screen == HOME && clockLabel) {
    char now[8];
    clockText(now, sizeof now);
    if (strcmp(now, lv_label_get_text(clockLabel))) lv_label_set_text(clockLabel, now);
  }
}

void uiInit() {
  glassInit();
  lv_obj_remove_flag(root(), LV_OBJ_FLAG_SCROLLABLE);
  render();
  lv_timer_create(refresh, 250, nullptr);
  lv_timer_t *t = lv_timer_create([](lv_timer_t *) { if (screen == BOOT) go(ZEIT); }, 2000, nullptr);
  lv_timer_set_repeat_count(t, 1);
}
#endif
