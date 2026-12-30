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
#include <set>

static const char *AP_NAME = "MalinRafael-Knob";
static const uint32_t CONNECT_MS = 15000, RETRY_MS = 10000;
static const int MAX_PHOTO = 5 * 1024 * 1024, MAX_PHOTOS = 24;   // je 115 KB im PSRAM
static const char *QUERY = "/rest/v1/entries?select=id,title,emoji,kind,note,images,author,due,due_end,due_time,location,secret,done&order=created_at.asc";

struct Change { std::string id; bool done; };
struct Loaded { std::string url; uint16_t *pixels; };

// Gemeinsam mit loop(), nur unter lock anfassen
static SemaphoreHandle_t lock;
static struct {
  std::vector<Entry> entries;
  bool fresh = false, everLoaded = false, online = false, portal = false, failed = false;
  std::vector<Loaded> photos;
  std::vector<Change> changes;   // noch nicht an Supabase gemeldet
  int wantPortal = -1;           // -1 nichts, 0 schliessen, 1 oeffnen
  uint32_t interval = 30000;
  time_t updated = 0;
  std::string code;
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
static std::vector<std::string> wantedPhotos;
static std::set<std::string> triedPhotos;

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

static void openPortal() {
  WiFi.disconnect();   // sonst schlaegt die Suche fehl
  WiFi.mode(WIFI_AP_STA);
  int count = WiFi.scanNetworks();
  networkOptions = "";
  for (int i = 0; i < count && i < 30; i++)
    if (WiFi.SSID(i).length()) networkOptions += "<option>" + html(WiFi.SSID(i)) + "</option>";
  WiFi.scanDelete();
  // Verschluesselt, damit das WLAN-Passwort nicht offen durch die Luft geht
  char code[9];
  snprintf(code, sizeof code, "%08lu", (unsigned long)(esp_random() % 100000000));
  WiFi.softAP(AP_NAME, code);
  dns.start(53, "*", WiFi.softAPIP());
  static bool routes = false;
  if (!routes) {
    routes = true;
    server.on("/", [] {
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
  Guard g;
  shared.code = code;
}

static void closePortal() {
  if (!portalOpen) return;
  server.stop();
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  portalOpen = false;
  if (WiFi.status() != WL_CONNECTED && ssid.length()) WiFi.begin(ssid.c_str(), password.c_str());
}

static void tryPortalCredentials() {
  portalSubmitted = false;
  uint32_t start = millis();
  while (millis() - start < 800) { server.handleClient(); delay(10); }   // Antwortseite noch ausliefern
  WiFi.begin(portalSsid.c_str(), portalPassword.c_str());
  start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_MS) { server.handleClient(); delay(20); }
  if (WiFi.status() == WL_CONNECTED) {
    ssid = portalSsid;
    password = portalPassword;
    wifiPrefs.putString("ssid", ssid);
    wifiPrefs.putString("pass", password);
    closePortal();
  } else {
    WiFi.disconnect();   // Portal bleibt offen fuer den naechsten Versuch
  }
  portalPassword = "";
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

// Einziger Schreibzugriff: done setzen. false = spaeter noch einmal versuchen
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
    for (Entry &e : entries) for (auto &url : e.images) wantedPhotos.push_back(url);
  }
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

static uint16_t *fetchPhoto(const std::string &url) {
  if (url.rfind(SUPA_URL "/storage/", 0) != 0) return nullptr;   // nur eigener Speicher
  NetworkClientSecure client;
  HTTPClient http;
  if (!begin(http, client, url.c_str(), false)) return nullptr;
  uint16_t *pixels = nullptr;
  int code = http.GET(), size = http.getSize(), got = 0;
  uint32_t start = millis(), last = start;
  uint8_t *data = code == 200 && size > 0 && size <= MAX_PHOTO ? (uint8_t *)photoAlloc(size) : nullptr;
  if (data) {
    NetworkClient *stream = http.getStreamPtr();
    while (got < size && millis() - last < 8000) {
      int n = stream->available();
      if (n > 0) n = stream->read(data + got, min(n, size - got));
      if (n > 0) { got += n; last = millis(); }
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
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org");
  if (ssid.length()) WiFi.begin(ssid.c_str(), password.c_str());
  else openPortal();

  uint32_t lastSync = 0, started = millis();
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
    }
    if (portal == 1 && !portalOpen) openPortal();
    if (portal == 0) closePortal();
    if (portalOpen) {
      dns.processNextRequest();
      server.handleClient();
      if (portalSubmitted) { tryPortalCredentials(); started = millis(); }
    }

    bool online = !portalOpen && WiFi.status() == WL_CONNECTED;
    bool failed = !online && millis() - started > CONNECT_MS + 5000;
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
        uint16_t *pixels = fetchPhoto(url);
        if (WiFi.status() != WL_CONNECTED && !pixels) break;   // Verbindung weg: spaeter erneut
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
      shared.failed = failed || (online && lastSync && !synced);
    }
    delay(portalOpen ? 5 : 50);
  }
}

// ---------- loop() ----------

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
  model.updated = clockText(shared.updated, "%H:%M");
  // Ohne Datum waere der naechste Termin falsch, deshalb erst mit gestellter Uhr zeigen
  NetState net = shared.portal ? NET_SETUP : shared.everLoaded && !today.empty() ? NET_OK : shared.failed ? NET_OFFLINE : NET_LOADING;
  if (net != model.net || shared.online != model.online || shared.code != model.setupCode) redraw = true;
  model.net = net;
  model.online = shared.online;
  model.setupCode = shared.code;
  return redraw;
}

void netPortal(bool on) { Guard g; shared.wantPortal = on; }

void netSetDone(const std::string &id, bool done) {
  Guard g;
  shared.changes.push_back({id, done});
}

static Preferences prefs;

void settingsSave() {
  prefs.putString("me", settings.me.c_str());
  prefs.putInt("bright", settings.brightness);
  prefs.putInt("interval", settings.interval);
  Guard g;
  shared.interval = settings.interval * 1000;
}

void netBegin() {
  lock = xSemaphoreCreateMutex();
  prefs.begin("liste");
  settings.me = prefs.getString("me", "").c_str();
  settings.brightness = constrain(prefs.getInt("bright", 80), 5, 100);
  settings.interval = constrain(prefs.getInt("interval", 30), 15, 60);
  shared.interval = settings.interval * 1000;
  xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 0);
}
