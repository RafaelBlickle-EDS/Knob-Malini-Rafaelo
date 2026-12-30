#include "net.h"
#include "net_config.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>

static const uint32_t SYNC_MS = 60000, PORTAL_TIMEOUT_MS = 10 * 60000, CONNECT_MS = 15000;
static const int MAX_REPLY = 32 * 1024;

// Gemeinsam mit der Oberflaeche, nur unter lock anfassen
static SemaphoreHandle_t lock;
static NetStatus status;
static volatile uint32_t version = 1;
static int wantPortal = -1;                        // -1 nichts, 0 schliessen, 1 oeffnen
static char wantCode[7] = "";
static int newBrightness = -1, newLedMode = -1;    // noch nicht an den Server gemeldet
static uint32_t changedAt = 0;

// Nur im Netz-Task
static Preferences prefs;
static WebServer server(80);
static DNSServer dns;
static String token, ssid, password, portalSsid, portalPassword, networkOptions;
static bool portalOpen = false, portalSubmitted = false, syncNow = true;
static uint32_t portalSince = 0, lastSync = 0;

struct Guard {
  Guard() { xSemaphoreTake(lock, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(lock); }
};

static void changed() { version = version + 1; }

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
              "<title>Simplex Knob</title><style>body{font-family:system-ui;margin:24px;color:#17345F}"
              "select,input,button{display:block;width:100%;box-sizing:border-box;font-size:18px;padding:10px;margin:6px 0 16px}"
              "button{background:#17345F;color:#fff;border:0;border-radius:10px}</style><h2>Simplex Knob</h2>" + body);
}

static void showForm() {
  page("<form method=post action=/save><label>WLAN (nur 2,4 GHz)<select name=ssid>" + networkOptions +
       "</select></label><label>Passwort<input name=password type=password maxlength=63></label>"
       "<button>Verbinden</button></form>");
}

static void openPortal() {
  WiFi.disconnect();   // sonst schlaegt die Suche fehl
  WiFi.mode(WIFI_AP_STA);
  int count = WiFi.scanNetworks();
  networkOptions = "";
  for (int i = 0; i < count && i < 30; i++)
    if (WiFi.SSID(i).length()) networkOptions += "<option>" + html(WiFi.SSID(i)) + "</option>";
  WiFi.scanDelete();
  WiFi.softAP(KNOB_AP_NAME);
  dns.start(53, "*", WiFi.softAPIP());
  server.on("/", showForm);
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
  server.begin();
  portalOpen = true;
  portalSince = millis();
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
  { Guard g; status.wifi = NET_CONNECTING; status.portalFailed = false; changed(); }
  WiFi.begin(portalSsid.c_str(), portalPassword.c_str());
  start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_MS) delay(100);
  if (WiFi.status() == WL_CONNECTED) {
    ssid = portalSsid;
    password = portalPassword;
    prefs.putString("ssid", ssid);
    prefs.putString("pass", password);
    closePortal();
    syncNow = true;
  } else {
    WiFi.disconnect();
    Guard g;
    status.portalFailed = true;
    changed();
  }
  portalPassword = "";
}

// ---------- Simplex Web ----------

// Antwort als Text, leer bei Netz- oder HTTP-Fehler
static String call(const char *function, const char *body) {
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();   // Zertifikat wird geprueft
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  if (!http.begin(client, String(KNOB_URL) + "/rest/v1/rpc/" + function)) return "";
  http.addHeader("apikey", KNOB_KEY);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST((uint8_t *)body, strlen(body));
  String reply;
  if (code == 200 && http.getSize() <= MAX_REPLY) reply = http.getString();
  else Serial.printf("%s: HTTP %d\n", function, code);
  http.end();
  return reply;
}

static void forgetPairing() {
  token = "";
  prefs.remove("token");
  prefs.remove("name");
  Guard g;
  status.paired = false;
  status.name[0] = 0;
  status.data = KnobData();
  changed();
}

static void pair(const char *code) {
  NetPair result = PAIR_ERROR;
  if (WiFi.status() != WL_CONNECTED) result = PAIR_NO_WIFI;
  else {
    char id[24], body[96], newToken[65], name[64];
    uint64_t mac = ESP.getEfuseMac();
    snprintf(id, sizeof id, "knob-%02x%02x%02x", (unsigned)(mac >> 24 & 255), (unsigned)(mac >> 32 & 255), (unsigned)(mac >> 40 & 255));
    knobPairBody(body, sizeof body, code, id);
    switch (knobParsePair(call("knob_pair", body).c_str(), newToken, name, sizeof name)) {
      case KNOB_OK: {
        token = newToken;
        prefs.putString("token", token);
        prefs.putString("name", name);
        result = PAIR_OK;
        syncNow = true;
        Guard g;
        status.paired = true;
        status.data = KnobData();
        strlcpy(status.name, name, sizeof status.name);
        newBrightness = newLedMode = -1;
        break;
      }
      case KNOB_INVALID_CODE: result = PAIR_INVALID; break;
      case KNOB_TOO_MANY:     result = PAIR_TOO_MANY; break;
      default: break;
    }
  }
  Guard g;
  status.pair = result;
  changed();
}

static void syncServer() {
  lastSync = millis();
  syncNow = false;
  int brightness, ledMode;
  { Guard g; brightness = newBrightness; ledMode = newLedMode; }

  String name = WiFi.SSID(), ip = WiFi.localIP().toString();
  KnobDeviceStatus device = {name.c_str(), WiFi.RSSI(), ip.c_str(), KNOB_FIRMWARE, (uint32_t)(millis() / 1000)};
  char body[512];
  if (!knobSyncBody(body, sizeof body, token.c_str(), device, brightness, ledMode)) return;

  static KnobData data;   // zu gross fuer den Stack
  KnobReply reply = knobParseSync(call("knob_sync", body).c_str(), data);
  if (reply == KNOB_UNPAIRED) { forgetPairing(); return; }   // nur dann wird das Token geloescht

  Guard g;
  status.syncFailed = reply != KNOB_OK;
  if (reply == KNOB_OK) {
    data.receivedMs = millis();
    // Waehrend der Abfrage erneut geaendert? Dann gilt weiter der Wert vom Geraet
    if (newBrightness == brightness) newBrightness = -1; else data.brightness = newBrightness;
    if (newLedMode == ledMode) newLedMode = -1; else data.ledMode = newLedMode;
    status.data = data;
  }
  changed();
}

// ---------- Task ----------

static void netTask(void *) {
  prefs.begin("knob");
  ssid = prefs.getString("ssid", "");
  password = prefs.getString("pass", "");
  token = prefs.getString("token", "");
  {
    Guard g;
    status.paired = token.length() > 0;
    strlcpy(status.name, prefs.getString("name", "").c_str(), sizeof status.name);
    changed();
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (ssid.length()) WiFi.begin(ssid.c_str(), password.c_str());

  for (;;) {
    int portal;
    char code[7];
    bool dirty;
    {
      Guard g;
      portal = wantPortal;
      wantPortal = -1;
      strlcpy(code, wantCode, sizeof code);
      wantCode[0] = 0;
      dirty = (newBrightness >= 0 || newLedMode >= 0) && millis() - changedAt > 2000;   // erst wenn das Drehen ruht
    }
    if (portal == 1 && !portalOpen) openPortal();
    if (portal == 0) closePortal();
    if (portalOpen) {
      dns.processNextRequest();
      server.handleClient();
      if (portalSubmitted) tryPortalCredentials();
      if (portalOpen && millis() - portalSince > PORTAL_TIMEOUT_MS) closePortal();
    }
    if (*code) pair(code);

    bool online = WiFi.status() == WL_CONNECTED;
    NetWifi wifi = portalOpen ? NET_PORTAL : online ? NET_ONLINE : ssid.length() ? NET_CONNECTING : NET_OFFLINE;
    {
      Guard g;
      String now = online ? WiFi.SSID() : String();
      if (status.wifi != wifi || now != status.ssid) {
        if (status.wifi != wifi && wifi == NET_ONLINE) syncNow = true;
        status.wifi = wifi;
        strlcpy(status.ssid, now.c_str(), sizeof status.ssid);
        changed();
      }
    }
    if (online && !portalOpen && token.length() && (syncNow || dirty || millis() - lastSync >= SYNC_MS)) {
      // Nach einem Fehlschlag nicht sofort wieder, auch wenn noch eine Aenderung offen ist
      if (syncNow || millis() - lastSync >= 5000) syncServer();
    }
    delay(portalOpen ? 5 : 50);
  }
}

void netBegin() {
  lock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 1, nullptr, 0);
}

uint32_t netVersion() { return version; }

void netStatus(NetStatus &out) {
  Guard g;
  out = status;
}

void netPortal(bool on) {
  Guard g;
  wantPortal = on;
  if (on) status.portalFailed = false;
}

void netPair(const char *code) {
  Guard g;
  status.pair = PAIR_BUSY;   // sofort, damit die Oberflaeche kein altes Ergebnis sieht
  strlcpy(wantCode, code, sizeof wantCode);
  changed();
}

void netSetBrightness(int percent) {
  Guard g;
  newBrightness = percent;
  status.data.brightness = percent;
  changedAt = millis();
}

void netSetLedMode(int mode) {
  Guard g;
  newLedMode = mode;
  status.data.ledMode = mode;
  changedAt = millis();
}
