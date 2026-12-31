#include "net.h"
#include "model.h"
#include "photo.h"
#include "secrets.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <time.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <mbedtls/platform.h>
#include <algorithm>
#include <map>
#include <set>

static const char *AP_NAME = "MalinRafael-Knob";
static const uint32_t CONNECT_MS = 15000, RETRY_MS = 10000, CHAT_MS = 5000, HISTORY_MS = 30000,
                      REJOIN_MS = 60000, PORTAL_MS = 5 * 60000;
static const int MAX_PHOTO = 5 * 1024 * 1024, MAX_PHOTOS = 24;   // je 115 KB im PSRAM
static const int MAX_GIF = 1536 * 1024, MAX_GIFS = 3;             // so viele werden im Voraus geladen
// Alle Felder: eine umbenannte Spalte in der Liste wuerde sonst die ganze Abfrage scheitern lassen
static const char *QUERY = "/rest/v1/entries?select=*&order=created_at.asc";

struct Change { std::string id; bool done; };
struct Loaded { std::string url; uint16_t *pixels; };

// Gemeinsam mit loop(), nur unter lock anfassen
static SemaphoreHandle_t lock;
static struct {
  std::vector<Entry> entries;
  bool fresh = false, everLoaded = false, online = false, portal = false;
  bool wifi = false, noWifi = false, noData = false;
  std::string ssid;
  std::vector<Loaded> photos;
  std::vector<Change> changes;   // noch nicht an Supabase gemeldet
  int wantPortal = -1;           // -1 nichts, 0 schliessen, 1 oeffnen
  uint32_t interval = 30000;
  time_t updated = 0;
  std::string me;                // Benutzer des Knobs, leer = keine Nachrichten
  std::vector<Message> messages;
  bool messagesFresh = false;
  std::vector<Message> history;
  bool historyFresh = false;
  std::string wantId, wantLink;  // im Verlauf geoeffnetes GIF
  std::string gifId;             // fertig geladen (gif leer = gescheitert)
  std::shared_ptr<Gif> gif;
  std::vector<std::string> seen; // bestaetigt, noch nicht an Supabase gemeldet
} shared;

struct Guard {
  Guard() { xSemaphoreTake(lock, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(lock); }
};

// Nur im Netz-Task
static Preferences wifiPrefs;
static WebServer server(80);
static DNSServer dns;
static String ssid, password, portalSsid, portalPassword, networkOptions, lastReply;
static bool portalOpen = false, portalSubmitted = false;
static uint32_t portalUsed = 0;   // zuletzt geoeffnet oder Formular aufgerufen
static std::vector<std::string> wantedPhotos;
static std::set<std::string> triedPhotos;
static std::map<std::string, int> photoTries;   // nur Verbindungsfehler

// ---------- Einrichtungsportal ----------

static String html(const String &text) {
  String out;
  for (char c : text) {
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else if (c == '\'') out += "&#39;";
    else out += c;
  }
  return out;
}

static void page(const String &body) {
  server.send(200, "text/html; charset=utf-8",
              "<!DOCTYPE html><html lang=de><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
              "<title>Unsere Liste</title><style>body{font-family:system-ui;margin:24px;background:#0f0a0d;color:#fbe7f1}"
              "select,input,button{display:block;width:100%;box-sizing:border-box;font-size:18px;padding:12px;margin:6px 0 18px;"
              "border-radius:14px;border:1px solid #2e2029;background:#271a22;color:#fbe7f1}"
              "button{background:#ff5fa2;color:#2a0a19;font-weight:700;border:0}</style><h2>Unsere Liste</h2>" + body);
}

// Laeuft noch ein Verbindungsversuch, nimmt das WLAN weder neue Zugangsdaten noch eine Suche an
static void leave() {
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();
  delay(300);
}

static volatile uint32_t refusedAt = 0;   // Router hat abgelehnt, 0 = nein

static void onDisconnect(arduino_event_id_t, arduino_event_info_t info) {
  int reason = info.wifi_sta_disconnected.reason;
  if (reason == WIFI_REASON_ASSOC_LEAVE || reason == WIFI_REASON_STA_LEAVING || reason == WIFI_REASON_NO_AP_FOUND) return;
  Serial.printf("WLAN getrennt, Grund %d\n", reason);
  refusedAt = max(millis(), 1UL);
}

static void join(const String &name, const String &pass) {
  leave();
  refusedAt = 0;
  WiFi.setAutoReconnect(true);
  for (int i = 0; i < 5 && !(WiFi.STA.begin() && WiFi.STA.connect(name.c_str(), pass.c_str())); i++) { WiFi.disconnect(); delay(300); }
}

// Nach manchen Ablehnungen gibt die Bibliothek auf, obwohl der naechste Versuch klappt
static bool refused() { return refusedAt && WiFi.status() != WL_CONNECTED && millis() - refusedAt > 4000; }

static void openPortal() {
  leave();
  WiFi.mode(WIFI_AP_STA);
  int count = WiFi.scanNetworks();
  networkOptions = "";
  for (int i = 0; i < count && i < 30; i++)
    if (WiFi.SSID(i).length()) networkOptions += "<option>" + html(WiFi.SSID(i)) + "</option>";
  WiFi.scanDelete();
  WiFi.softAP(AP_NAME);   // offen, ohne Passwort
  dns.start(53, "*", WiFi.softAPIP());
  static bool routes = false;
  if (!routes) {
    routes = true;
    server.on("/", [] {
      portalUsed = millis();
      page("<form method=post action=/save><label>WLAN (nur 2,4 GHz)<select name=ssid>" + networkOptions +
           "</select></label><label>Passwort<input name=password type=password maxlength=63></label><button>Verbinden</button></form>");
    });
    server.on("/save", HTTP_POST, [] {
      portalSsid = server.arg("ssid");
      portalPassword = server.arg("password");
      portalSubmitted = portalSsid.length() > 0 && portalSsid.length() <= 32;
      page("<p>Der Knob verbindet sich jetzt. Das Ergebnis steht auf seinem Display.</p>");
    });
    // Alles andere auf das Formular lenken, damit das Handy die Seite selbst oeffnet
    server.onNotFound([] {
      server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
      server.send(302, "text/plain", "");
    });
  }
  server.begin();
  portalOpen = true;
  portalUsed = millis();
}

static void closePortal() {
  if (!portalOpen) return;
  server.stop();
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  portalOpen = false;
  if (WiFi.status() != WL_CONNECTED && ssid.length()) join(ssid, password);
}

static void tryPortalCredentials() {
  portalSubmitted = false;
  uint32_t start = millis();
  while (millis() - start < 800) { server.handleClient(); delay(10); }   // Antwortseite noch ausliefern
  join(portalSsid, portalPassword);
  start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_MS) {
    server.handleClient();
    delay(20);
    if (refused()) join(portalSsid, portalPassword);
  }
  if (WiFi.status() == WL_CONNECTED) {
    ssid = portalSsid;
    password = portalPassword;
    wifiPrefs.putString("ssid", ssid);
    wifiPrefs.putString("pass", password);
    closePortal();
  } else {
    leave();   // Portal bleibt offen fuer den naechsten Versuch
  }
  portalPassword = "";
  portalUsed = millis();
}

// ---------- Supabase ----------

static bool begin(HTTPClient &http, NetworkClientSecure &client, const String &url, bool withKey) {
  client.useBuiltinCACertBundle();   // Zertifikat wird geprueft
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  if (!http.begin(client, url)) return false;
  if (withKey) {
    http.addHeader("apikey", SUPA_KEY);
    http.addHeader("Authorization", "Bearer " SUPA_KEY);
  }
  return true;
}

// Schreibt done. false = spaeter noch einmal versuchen
static bool sendChange(const Change &c) {
  for (char ch : c.id) if (!isalnum(ch) && ch != '-') return true;
  NetworkClientSecure client;
  HTTPClient http;
  if (!begin(http, client, String(SUPA_URL "/rest/v1/entries?id=eq.") + c.id.c_str(), true)) return false;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Prefer", "return=minimal");
  int code = http.sendRequest("PATCH", c.done ? "{\"done\":true}" : "{\"done\":false}");
  http.end();
  Serial.printf("Abhaken: HTTP %d\n", code);
  return code >= 200 && code < 500;
}

static bool fetchEntries() {
  String reply;
  {
    NetworkClientSecure client;
    HTTPClient http;
    if (!begin(http, client, String(SUPA_URL) + QUERY, true)) return false;
    int code = http.GET();
    if (code == 200) reply = http.getString();
    else Serial.printf("Liste: HTTP %d\n", code);
    http.end();
  }
  std::vector<Entry> entries;
  bool same = reply.length() && reply == lastReply;
  if (!same && !parseEntries(reply.c_str(), entries)) return false;
  if (!same) {
    wantedPhotos.clear();
    std::vector<Entry *> order;   // wie in der Galerie, damit die neuesten Fotos zuerst da sind
    for (Entry &e : entries) order.push_back(&e);
    newestFirst(order);
    for (Entry *e : order) for (auto &url : e->images) wantedPhotos.push_back(url);
  }
  static int loads = 0;
  if (loads++ % 10 == 0) Serial.printf("Liste ok, frei: intern %u KB (kleinster Stand %u), PSRAM %u KB\n", (unsigned)(ESP.getFreeHeap() >> 10),
                                        (unsigned)(ESP.getMinFreeHeap() >> 10), (unsigned)(ESP.getFreePsram() >> 10));
  Guard g;
  shared.updated = time(nullptr);
  if (!shared.changes.empty()) return true;   // gerade abgehakt: diese Antwort ist schon veraltet
  if (!same) {
    lastReply = reply;
    shared.entries.swap(entries);
    shared.fresh = true;
  }
  return true;
}

static uint16_t *fetchPhoto(const std::string &url, bool &reached) {
  reached = true;
  if (url.rfind(SUPA_URL "/storage/", 0) != 0) return nullptr;   // nur eigener Speicher
  NetworkClientSecure client;
  HTTPClient http;
  if (!begin(http, client, url.c_str(), false)) return nullptr;
  uint16_t *pixels = nullptr;
  int code = http.GET(), size = http.getSize(), got = 0;
  reached = code > 0;
  uint32_t start = millis(), last = start;
  uint8_t *data = code == 200 && size > 0 && size <= MAX_PHOTO ? (uint8_t *)photoAlloc(size) : nullptr;
  if (data) {
    NetworkClient *stream = http.getStreamPtr();
    int reads = 0;   // ab und zu abgeben, sonst kommt der Leerlauf-Task nie dran
    while (got < size && millis() - last < 8000) {
      int n = stream->available();
      if (n > 0) n = stream->read(data + got, min(n, size - got));
      if (n > 0) { got += n; last = millis(); if (++reads % 16 == 0) delay(1); }
      else if (!stream->connected()) break;
      else delay(2);
    }
  }
  http.end();
  uint32_t loaded = millis();
  if (data && got == size) pixels = photoDecode(data, size);
  free(data);
  Serial.printf("Foto: HTTP %d, %d Bytes, laden %lu ms, entpacken %lu ms, %s\n", code, size,
                (unsigned long)(loaded - start), (unsigned long)(millis() - loaded), pixels ? "ok" : "fehlgeschlagen");
  return pixels;
}

// ---------- Task ----------

static void netTask(void *) {
  wifiPrefs.begin("wifi");
  ssid = wifiPrefs.getString("ssid", "");
  password = wifiPrefs.getString("pass", "");
  WiFi.persistent(false);
  WiFi.onEvent(onDisconnect, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.mode(WIFI_STA);
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org");
  if (ssid.length()) join(ssid, password);
  else openPortal();

  uint32_t lastSync = 0, started = millis(), rejoin = started;
  bool synced = false;
  for (;;) {
    int portal;
    uint32_t interval;
    Change change;
    bool hasChange;
    {
      Guard g;
      portal = shared.wantPortal;
      shared.wantPortal = -1;
      interval = shared.interval;
      hasChange = !shared.changes.empty();
      if (hasChange) change = shared.changes.front();
      shared.ssid = ssid.c_str();
      shared.wifi = !portalOpen && WiFi.status() == WL_CONNECTED;
      if (shared.wifi) shared.noWifi = false;   // gleich sichtbar, nicht erst nach dem Laden
      else shared.noData = false;
    }
    if (portal == 1 && !portalOpen) openPortal();
    bool unused = portalOpen && !portalSubmitted && millis() - portalUsed > PORTAL_MS;
    if ((portal == 0 || unused) && portalOpen && ssid.length()) {   // ohne gespeichertes WLAN bleibt nur die Einrichtung
      closePortal();
      started = rejoin = millis();              // dem alten WLAN wieder Zeit geben
    }
    if (portalOpen) {
      dns.processNextRequest();
      server.handleClient();
      if (portalSubmitted) { tryPortalCredentials(); started = millis(); }
    }

    bool online = !portalOpen && WiFi.status() == WL_CONNECTED;
    if (online || portalOpen) rejoin = millis();
    else if (ssid.length() && (refused() || millis() - rejoin > REJOIN_MS)) {
      rejoin = millis();
      join(ssid, password);
    }
    bool failed = !online && !portalOpen && millis() - started > CONNECT_MS + 5000;
    bool due = !lastSync || millis() - lastSync >= (synced ? interval : RETRY_MS);
    if (online && hasChange && (due || synced)) {
      synced = sendChange(change);
      if (synced) { Guard g; shared.changes.erase(shared.changes.begin()); due = true; }
      else lastSync = millis();
    }
    if (online && due) {
      synced = fetchEntries();
      lastSync = millis();
    } else if (online && synced) {
      for (auto &url : wantedPhotos) {   // je Durchlauf ein Foto, dazwischen Liste und Abhaken
        if (triedPhotos.size() >= MAX_PHOTOS || triedPhotos.count(url)) continue;
        bool reached;
        uint16_t *pixels = fetchPhoto(url, reached);
        if (WiFi.status() != WL_CONNECTED && !pixels) break;   // Verbindung weg: spaeter erneut
        if (!reached && ++photoTries[url] < 5) break;
        triedPhotos.insert(url);
        Guard g;
        shared.photos.push_back({url, pixels});
        break;
      }
    }
    {
      Guard g;
      shared.online = online && synced;
      shared.portal = portalOpen;
      shared.noWifi = failed;
      shared.noData = online && lastSync && !synced;
    }
    delay(portalOpen ? 5 : 50);
  }
}

// ---------- Nachrichten ----------

// Eigener Task, damit ein grosses Foto die Abfrage nicht aufhaelt. Die Verbindung bleibt offen,
// sonst kaeme alle fuenf Sekunden ein neuer TLS-Aufbau dazu.
static int chatRequest(HTTPClient &http, NetworkClientSecure &client, const String &path, const char *patch, String *reply) {
  if (!begin(http, client, String(SUPA_URL "/rest/v1/messages?") + path, true)) return -1;
  int code;
  if (patch) {
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Prefer", "return=minimal");
    code = http.sendRequest("PATCH", patch);
  } else {
    code = http.GET();
  }
  if (code > 0) {
    String body = http.getString();   // immer leeren, sonst ist die Verbindung nicht wiederverwendbar
    if (reply) *reply = body;
  }
  http.end();
  if (code <= 0) client.stop();
  return code;
}

// Antwort lesen, hoechstens limit Bytes. whole: nur mit bekannter Laenge und vollstaendig
static uint8_t *download(const std::string &url, int limit, bool whole, int &got) {
  got = 0;
  NetworkClientSecure client;
  HTTPClient http;
  if (!begin(http, client, url.c_str(), false)) return nullptr;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);   // kurze Links von "Teilen"
  if (!whole) http.useHTTP10(true);                         // ohne Stueckelung, der Anfang wird direkt gelesen
  int code = http.GET(), size = http.getSize();
  bool ok = code == 200 && (whole ? size > 0 && size <= limit : true);
  int want = whole ? size : size > 0 ? min(size, limit) : limit;
  uint8_t *data = ok ? (uint8_t *)photoAlloc(want + 1) : nullptr;
  if (data) {
    NetworkClient *stream = http.getStreamPtr();
    int reads = 0;   // ab und zu abgeben, sonst kommt der Leerlauf-Task nie dran
    uint32_t last = millis();
    while (got < want && millis() - last < 8000) {
      int n = stream->available();
      if (n > 0) n = stream->read(data + got, min(n, want - got));
      if (n > 0) { got += n; last = millis(); if (++reads % 16 == 0) delay(1); }
      else if (!stream->connected()) break;
      else delay(2);
    }
    data[got] = 0;
  }
  client.stop();
  http.end();
  if (code != 200) Serial.printf("GIF: HTTP %d\n", code);
  if (data && whole && got != size) { free(data); data = nullptr; }
  return data;
}

// Ein Link auf die Tenor-Seite nennt die Datei gleich am Anfang des HTML
static std::shared_ptr<Gif> fetchGif(const std::string &link) {
  if (gifIsPhoto(link)) {
    bool reached;
    uint16_t *px = fetchPhoto(link, reached);   // nimmt nur den eigenen Speicher an
    Serial.printf("Foto aus Nachricht: %s\n", px ? "ok" : "nicht ladbar");
    return px ? std::make_shared<Gif>((uint8_t *)px, PHOTO_SIZE * PHOTO_SIZE * 2, true) : nullptr;
  }
  uint32_t start = millis();
  std::string source = link;
  int size = 0;
  if (gifMedia(source, 0).empty()) {
    uint8_t *page = download(link, 48 * 1024, false, size);
    if (!page) return nullptr;
    source = (const char *)page;
    free(page);
  }
  for (char version : {'d', 'C', 'M'}) {   // beste zuerst, zu grosse werden vor dem Laden abgelehnt
    std::string url = gifMedia(source, version);
    if (url.empty()) break;
    uint8_t *data = download(url, MAX_GIF, true, size);
    if (!data) continue;
    if (!gifValid(data, size)) { free(data); continue; }
    Serial.printf("GIF: Fassung %c, %dx%d, %d Bytes in %lu ms\n", version, data[6] | data[7] << 8, data[8] | data[9] << 8, size,
                  (unsigned long)(millis() - start));
    return std::make_shared<Gif>(data, size);
  }
  Serial.println("GIF: nicht ladbar");
  return nullptr;
}

static void chatTask(void *) {
  static NetworkClientSecure client;
  static HTTPClient http;
  uint32_t last = 0, wait = 0, lastHistory = 0;
  bool historyDue = true, polled = false;
  std::string lastMe;
  int lastCode = 200;
  struct Loading { std::shared_ptr<Gif> gif; int tries = 0; };
  std::map<std::string, Loading> gifs;   // nach id der Nachricht
  for (;;) {
    delay(100);
    std::string me, seen, wantId, wantLink;
    bool portal;
    {
      Guard g;
      me = shared.me;
      portal = shared.portal;
      if (!shared.seen.empty()) seen = shared.seen.front();
      wantId = shared.wantId;
      wantLink = shared.wantLink;
    }
    if (me != lastMe) { lastMe = me; wait = 0; gifs.clear(); historyDue = true; }
    if (me.empty() || portal || WiFi.status() != WL_CONNECTED) { client.stop(); wait = 0; continue; }
    if (!wantId.empty() && polled) {     // zwischen zwei GIFs immer erst nach neuen Nachrichten sehen
      polled = false;
      wait = 0;
      client.stop();
      std::shared_ptr<Gif> gif = fetchGif(wantLink);
      Guard g;
      if (shared.wantId == wantId) shared.wantId.clear();
      shared.gifId = wantId;
      shared.gif = gif;
      continue;
    }
    if (millis() - last < wait) continue;

    if (!seen.empty()) {
      int code = chatRequest(http, client, String("id=eq.") + seen.c_str(), "{\"seen\":true}", nullptr);
      Serial.printf("Gelesen: HTTP %d\n", code);
      last = millis();
      wait = 2000;
      if (code >= 200 && code < 500) {   // sonst gleich noch einmal
        Guard g;
        shared.seen.erase(shared.seen.begin());
        wait = 0;
        historyDue = true;
      }
      continue;
    }

    polled = true;
    String reply;
    int code = chatRequest(http, client, String("select=id,text,author,created_at&author=neq.") + me.c_str() +
                           "&seen=eq.false&order=created_at.asc&limit=50", nullptr, &reply);
    last = millis();
    wait = code > 0 ? CHAT_MS : 1000;    // abgelaufene Verbindung: gleich neu aufbauen
    if (code != lastCode) Serial.printf("Nachrichten: HTTP %d\n", code);
    lastCode = code;
    std::vector<Message> messages;
    if (code != 200 || !parseMessages(reply.c_str(), messages)) continue;

    // Bestaetigte GIFs freigeben. Eine Nachricht erscheint erst, wenn ihr GIF da ist oder zweimal scheiterte
    for (auto it = gifs.begin(); it != gifs.end();) {
      bool open = std::any_of(messages.begin(), messages.end(), [&](const Message &m) { return m.id == it->first; });
      it = open ? std::next(it) : gifs.erase(it);
    }
    size_t ready = 0;
    int held = 0;
    std::string missing, link;
    for (; ready < messages.size(); ready++) {
      Message &m = messages[ready];
      if (m.link.empty()) continue;
      Loading &l = gifs[m.id];
      if (!l.gif && l.tries < 2) {
        if (held < MAX_GIFS) { missing = m.id; link = m.link; }
        break;
      }
      if (l.gif) held++;
      m.gif = l.gif;
    }
    messages.resize(ready);
    {
      Guard g;
      if (shared.me != me) continue;     // Benutzer inzwischen gewechselt
      shared.messages.swap(messages);
      shared.messagesFresh = true;
    }
    if (historyDue || millis() - lastHistory >= HISTORY_MS) {
      code = chatRequest(http, client, String("select=id,text,author,created_at&or=(seen.eq.true,author.eq.") + me.c_str() +
                         ")&order=created_at.desc&limit=30", nullptr, &reply);
      std::vector<Message> history;
      if (code == 200 && parseMessages(reply.c_str(), history)) {
        historyDue = false;
        lastHistory = millis();
        Guard g;
        if (shared.me != me) continue;
        shared.history.swap(history);
        shared.historyFresh = true;
      }
    }
    if (!missing.empty()) {
      client.stop();                     // Speicher fuer die Verbindung zu Tenor
      Loading &l = gifs[missing];
      l.tries++;
      l.gif = fetchGif(link);
      wait = 0;
    }
  }
}

// ---------- loop() ----------

static std::set<std::string> confirmed;   // am Knob bestaetigt, auch wenn Supabase es noch nicht weiss

static std::string clockText(time_t t, const char *format) {
  if (t < 1700000000) return "";   // Uhr noch nicht gestellt
  char text[16];
  struct tm local;
  localtime_r(&t, &local);
  strftime(text, sizeof text, format, &local);
  return text;
}

bool netPoll() {
  static uint32_t last = 0;
  if (millis() - last < 100) return false;
  last = millis();
  std::string today = clockText(time(nullptr), "%Y-%m-%d");
  bool redraw = today != model.today;
  model.today = today;
  Guard g;
  if (shared.fresh && shared.changes.empty()) {
    model.entries.swap(shared.entries);
    shared.fresh = false;
    shared.everLoaded = redraw = true;
  }
  for (Loaded &p : shared.photos) { photoSet(p.url, p.pixels); redraw = true; }
  shared.photos.clear();
  if (shared.messagesFresh) {
    shared.messagesFresh = false;
    std::vector<Message> next;
    for (Message &m : shared.messages) if (!confirmed.count(m.id)) next.push_back(m);
    bool same = std::equal(next.begin(), next.end(), model.messages.begin(), model.messages.end(),
                           [](const Message &a, const Message &b) { return a.id == b.id && a.text == b.text && a.gif == b.gif; });
    if (!same) { model.messages.swap(next); redraw = true; }
  }
  if (shared.historyFresh) {
    shared.historyFresh = false;
    bool same = std::equal(shared.history.begin(), shared.history.end(), model.history.begin(), model.history.end(),
                           [](const Message &a, const Message &b) { return a.id == b.id && a.text == b.text; });
    if (!same) model.history.swap(shared.history);
    // GIFs geloeschter Nachrichten freigeben
    model.views.erase(std::remove_if(model.views.begin(), model.views.end(), [](const GifView &v) {
      return v.loaded && std::none_of(model.history.begin(), model.history.end(), [&](const Message &m) { return m.id == v.id; });
    }), model.views.end());
    if (!same || !model.historyLoaded) redraw = true;
    model.historyLoaded = true;
  }
  if (!shared.gifId.empty()) {
    gifKeep(shared.gifId, shared.gif, true);
    redraw = true;
    shared.gifId.clear();
    shared.gif.reset();
  }
  model.updated = clockText(shared.updated, "%H:%M");
  // Ohne Datum waere der naechste Termin falsch, deshalb erst mit gestellter Uhr zeigen
  NetState net = shared.portal ? NET_SETUP : shared.everLoaded && !today.empty() ? NET_OK : shared.noWifi ? NET_NO_WIFI : shared.noData ? NET_OFFLINE : NET_LOADING;
  if (net != model.net || shared.online != model.online || (net != NET_OK && (shared.wifi != model.wifi || shared.ssid != model.ssid))) redraw = true;
  model.net = net;
  model.online = shared.online;
  model.wifi = shared.wifi;
  model.ssid = shared.ssid;
  const Message *next = net == NET_OK && shared.wantId.empty() ? gifPreload() : nullptr;
  if (next) {
    shared.wantId = next->id;
    shared.wantLink = next->link;
    gifKeep(next->id, nullptr, false);
  }
  return redraw;
}

void netPortal(bool on) { Guard g; shared.wantPortal = on; }

void netSetDone(const std::string &id, bool done) {
  Guard g;
  shared.changes.push_back({id, done});
}

void netSeen(const std::string &id) {
  for (char c : id) if (!isalnum(c) && c != '-') return;
  confirmed.insert(id);
  Guard g;
  shared.seen.push_back(id);
}

void netLoadGif(const std::string &id, const std::string &link) {
  // Beim Weiterblaettern zaehlt nur noch der neueste Wunsch
  model.views.erase(std::remove_if(model.views.begin(), model.views.end(), [](const GifView &v) { return !v.loaded; }), model.views.end());
  gifKeep(id, nullptr, false);
  Guard g;
  shared.wantId = id;
  shared.wantLink = link;
}

#ifdef USER_PIN
bool pinNeeded() { return true; }
bool pinCorrect(const std::string &pin) { return pin == USER_PIN; }
#else
bool pinNeeded() { return false; }
bool pinCorrect(const std::string &) { return true; }
#endif

static Preferences prefs;

void settingsSave() {
  prefs.putString("me", settings.me.c_str());
  prefs.putInt("bright", settings.brightness);
  prefs.putInt("interval", settings.interval);
  Guard g;
  shared.interval = settings.interval * 1000;
  if (shared.me != settings.me) {
    shared.me = settings.me;
    shared.messagesFresh = false;
    model.messages.clear();
    shared.historyFresh = false;
    model.history.clear();
    model.historyLoaded = false;
    model.views.clear();
  }
}

// TLS braucht je Verbindung rund 40 KB. Zwei zugleich passen nicht in den internen Speicher, deshalb ins PSRAM
static void *tlsAlloc(size_t n, size_t size) { return heap_caps_calloc_prefer(n, size, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }

void netBegin() {
  mbedtls_platform_set_calloc_free(tlsAlloc, heap_caps_free);
  lock = xSemaphoreCreateMutex();
  prefs.begin("liste");
  settings.me = prefs.getString("me", "").c_str();
  settings.brightness = constrain(prefs.getInt("bright", 80), 5, 100);
  settings.interval = constrain(prefs.getInt("interval", 30), 15, 60);
  shared.interval = settings.interval * 1000;
  shared.me = settings.me;
  // Zwei TLS-Verbindungen, die zugleich aufgebaut werden, belegen Kern 0 laenger als die ueblichen 5 s
  esp_task_wdt_config_t watchdog = {.timeout_ms = 30000, .idle_core_mask = 1, .trigger_panic = true};
  esp_task_wdt_reconfigure(&watchdog);
  xTaskCreatePinnedToCore(chatTask, "chat", 16384, nullptr, 1, nullptr, 0);
  xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 0);
}
