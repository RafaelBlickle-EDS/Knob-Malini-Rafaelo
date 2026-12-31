# CrowPanel Knob – „Unsere Liste" auf dem Dreh-Display

**Bau-Anleitung & Spezifikation für die Umsetzung in VS Code (Claude / PlatformIO).**
Dieses Dokument ist so geschrieben, dass du es in dein leeres Projekt legst und Claude in VS Code Schritt für Schritt umsetzen lassen kannst. Jede Phase hat ein klares Abnahme-Kriterium.

---

## 0. Was gebaut wird (Kurzfassung)

Ein kleines, hübsches Begleitgerät zur bestehenden Web-App „Unsere Liste" (Malin & Rafael). Der runde ESP32-Knob verbindet sich per WLAN direkt mit **derselben Supabase-Datenbank** wie die App und zeigt:

- **Startscreen:** nächster anstehender Termin + Tage-Countdown
- **Geplant-Liste:** durch die Einträge drehen, nach Kategorie
- **Eintrag-Detail:** Titel, Datum/Uhrzeit, Ort, Notiz
- **Foto-Galerie:** durch die Bilder der Einträge drehen (rundes Vollbild)
- **Abhaken:** einen Eintrag als „Erlebtes" markieren (schreibt zurück in die DB)
- **Einstellungen:** Benutzer wählen (Rafael / Malin / Neutral), WLAN neu einrichten, Helligkeit, Aktualisierungs-Intervall

Bedienung: **Drehen** = navigieren/scrollen, **Druck** = auswählen/zurück (lang drücken), **Touch** = optional als Shortcut. Gleiches Pink/Schwarz-Thema wie die App.

> **Wichtig – Datenkonsistenz:** Der Knob nutzt exakt dieselbe Tabelle wie die App. Alles, was ihr am Knob abhakt, erscheint sofort in der App und umgekehrt. Keine zweite Datenbank, keine Synchronisation nötig.

---

## 1. Hardware

**Elecrow CrowPanel 1.28" HMI ESP32 Rotary Display (240×240 IPS Round Touch Knob)**

| Teil | Wert |
|---|---|
| MCU | **ESP32-S3R8** (Xtensa LX7 Dual-Core, bis 240 MHz) |
| RAM | 512 KB SRAM + **8 MB PSRAM** |
| Flash | **16 MB** |
| Display | 1,28″ IPS **rund, 240×240**, Treiber **GC9A01** (SPI), Helligkeit bis 400 cd/m² |
| Touch | kapazitiv (Controller-IC nicht im Datenblatt genannt – über Elecrow-Beispiel ermitteln, i. d. R. **CST816** via I²C) |
| Eingabe | **Dreh-Encoder** (CW/CCW) + **Druck** (Taster), zusätzlich RESET- und BOOT-Taste |
| Funk | WLAN **2,4 GHz** 802.11 b/g/n, **BLE 5.0** |
| Strom | 5 V / 1 A über MX1.25-Ladeport (kein Akku ab Werk → **dauerhaft per USB/5 V betreiben**) |
| Bus nach außen | 1× UART, 1× I²C (ZX-MX 1.25-4P), 12P-FPC Flash-Port |
| Größe | 48 × 48 × 33 mm |

**Offiziell unterstützter Stack:** Arduino IDE + **LVGL 9.5** (UI-Design via SquareLine Studio möglich).

**Links (zuerst ansehen, liefern die GPIO-Pins!):**
- Produktseite: https://www.elecrow.com/crowpanel-1-28inch-hmi-esp32-rotary-display-240-240-ips-round-touch-knob-screen.html
- GitHub (Beispiele, 3D-Dateien): https://github.com/Elecrow-RD/CrowPanel-1.28inch-HMI-ESP32-Rotary-Display-240-240-IPS-Round-Touch-Knob-Screen
- Wiki (Pinout, Bring-up, Treiber-Init): https://www.elecrow.com/wiki/CrowPanel_1.28inch-HMI_ESP32_Rotary_Display.html

> ⚠️ **Pins nicht raten.** Die genauen GPIOs für GC9A01 (SPI: SCK/MOSI/DC/CS/RST/BL), Touch (I²C: SDA/SCL/INT/RST) und Encoder (A/B/Button) stehen im Elecrow-Wiki und im Beispiel-Repo. **Phase 1 = deren funktionierendes LVGL-Beispiel zum Laufen bringen**, erst dann unsere App draufsetzen.

---

## 2. Architektur

```
         ┌──────────────────────────────┐
         │   CrowPanel Knob (ESP32-S3)  │
         │                              │
         │  LVGL UI  ──  App-State-Machine
         │     │                 │      │
         │  GC9A01 Display   Encoder/Touch
         │     │                        │
         │  WiFi (TLS/HTTPS)            │
         └──────────┬───────────────────┘
                    │  REST (PostgREST) + Storage
                    ▼
     https://<PROJEKT-ID>.supabase.co
        ├── /rest/v1/entries      (lesen + abhaken)
        └── /storage/v1/...        (Bilder)
                    ▲
                    │  (dieselbe DB)
         ┌──────────┴───────────┐
         │   Web-App „Unsere    │
         │   Liste" (Browser)   │
         └──────────────────────┘
```

Der Knob ist ein **dünner Client**: Er ruft die Supabase-REST-API direkt per HTTPS auf (kein eigener Server, kein n8n nötig). Lesen = `GET`, Abhaken = `PATCH`. Bilder kommen aus dem öffentlichen Storage-Bucket.

---

## 3. Tooling & Bibliotheken (VS Code + PlatformIO)

**VS Code Extensions:** „PlatformIO IDE" (bringt Toolchain, Build, Upload, Serial Monitor mit). Arduino-Framework für ESP32-S3.

**`platformio.ini` (Startpunkt):**
```ini
[env:crowpanel_knob]
platform = espressif32
board = esp32-s3-devkitc-1      ; ggf. an Elecrow-Beispiel anpassen (S3R8, 16MB flash, 8MB PSRAM)
framework = arduino
monitor_speed = 115200
board_build.arduino.memory_type = qio_opi   ; PSRAM aktiv (aus Elecrow-Beispiel übernehmen)
board_build.flash_mode = qio
board_build.partitions = default_16MB.csv
build_flags =
    -DBOARD_HAS_PSRAM
    -DLV_CONF_INCLUDE_SIMPLE
    -I include
lib_deps =
    lvgl/lvgl@^9.2.0
    lovyan03/LovyanGFX@^1.2.0      ; oder Arduino_GFX, je nach Elecrow-Beispiel
    bblanchon/ArduinoJson@^7.1.0
    tzapu/WiFiManager@^2.0.17      ; Captive-Portal für WLAN-Einrichtung
    bitbank2/JPEGDEC@^1.6.1        ; JPEG-Dekodierung für Galerie
```

> Welche Grafik-Lib (LovyanGFX vs. Arduino_GFX) und welche Pin-Config: **aus dem Elecrow-Beispiel übernehmen**, nicht neu erfinden. LVGL wird in beiden Fällen als Zeichenebene darübergelegt.

**Bibliotheken-Rollen:**
- **LVGL 9** – komplette UI (Screens, Listen, Animationen, runde Masken)
- **LovyanGFX / Arduino_GFX** – Low-Level-Treiber für GC9A01 + Touch
- **ArduinoJson 7** – Supabase-JSON parsen
- **WiFiManager** – Captive-Portal beim ersten Start
- **JPEGDEC** – Fotos der Galerie dekodieren
- **Preferences** (im Core enthalten) – Einstellungen & WLAN im NVS speichern

---

## 4. Datenbank-Zugriff (Supabase)

**Basis-URL:** `https://<PROJEKT-ID>.supabase.co`
**Publishable Key:** `<PUBLISHABLE_KEY>`

Die echten Werte stehen nur lokal in `secrets.h` (von Git ignoriert).

**Pflicht-Header bei jeder Anfrage:**
```
apikey: <PUBLISHABLE_KEY>
Authorization: Bearer <PUBLISHABLE_KEY>
```

> Der Knob schreibt **nur** `done` (Abhaken); alles andere bleibt lesend. Mehr nicht einbauen, als nötig.

### 4.1 Tabelle `entries` – relevante Spalten
| Spalte | Typ | Bedeutung |
|---|---|---|
| `id` | uuid | Primärschlüssel |
| `title` | text | Titel |
| `emoji` | text | Emoji/Icon des Eintrags |
| `kind` | text | `activity` \| `place` \| `fun` (Kategorie) |
| `note` | text | Notiz |
| `images` | json/array | Liste von Bild-URLs (public Storage) |
| `author` | text | `Rafael` \| `Malin` (wer angelegt hat) |
| `due` | date | Datum (Start) |
| `due_end` | date | Datum Ende (Zeitraum, optional) |
| `due_time` | text | Uhrzeit „HH:MM" (optional) |
| `location` | text | Ort (Text) |
| `lat`,`lng` | float | Koordinaten (für Knob nicht nötig) |
| `secret` | bool | geheimer Eintrag |
| `done` | bool | false = Geplant, true = Erlebtes |
| `created_at` | int8 | Zeitstempel (ms) |

### 4.2 Lese-Queries (PostgREST)

**Geplant-Liste (alle offenen, nach Erstellung):**
```
GET /rest/v1/entries?select=id,title,emoji,kind,note,images,author,due,due_end,due_time,location,secret,done&done=eq.false&order=created_at.asc
```

**Nächster Termin (für Startscreen):** offene Einträge mit Datum ab heute, früheste zuerst:
```
GET /rest/v1/entries?select=id,title,emoji,due,due_time,location,author,secret&done=eq.false&due=gte.<HEUTE_ISO>&order=due.asc&limit=1
```
`<HEUTE_ISO>` = `YYYY-MM-DD`, aus der RTC/NTP-Zeit gebildet (siehe 6.4).

**Galerie-Quelle:** einfach aus der Geplant-/Alle-Liste alle Einträge mit nicht-leerem `images` nehmen und deren URLs sammeln (kein Extra-Call nötig).

### 4.3 Abhaken
Eintrag auf „Erlebtes" setzen:
```
PATCH /rest/v1/entries?id=eq.<UUID>
Content-Type: application/json
Prefer: return=minimal
Body: {"done": true}
```
Zurück zu „Geplant": Body `{"done": false}`.

> Nach einem erfolgreichen PATCH lokal neu laden (GET), damit die Anzeige stimmt.

### 4.4 Identität & Geheim-Logik (muss die App spiegeln)
In den Einstellungen gewählter Benutzer = `me` (`"Rafael"`, `"Malin"` oder `""` für Neutral).

Ein Eintrag ist **sichtbar**, wenn:
```
sichtbar = !(secret == true && author != "" && author != me)
```
- `me = "Rafael"` → Rafaels geheime Einträge voll sichtbar, Malins geheime **verdeckt**.
- `me = "Malin"` → umgekehrt.
- `me = ""` (Neutral) → **alle** geheimen Einträge verdeckt.

**Verdeckte Einträge** (wie in der App) nicht ganz verstecken, sondern als Teaser zeigen: Icon 🎁, Titel „Geheim", nur das Datum sichtbar, **nicht** anklickbar/abhakbar. (Optional; wenn zu komplex für v1: in Neutral einfach ausblenden.)

---

## 5. Bilder / Galerie

**Problem:** Die `images`-URLs zeigen auf die **Originalfotos** (teils mehrere MB, teils Hochformat, teils vom iPhone). Der ESP32 kann die nicht 1:1 laden/zeigen.

**Lösung (empfohlen): serverseitige Thumbnails.** Zwei Wege:

**A) Supabase Image-Transformation (wenn der Plan es unterstützt):** Statt der Original-URL die Render-URL mit Zielgröße nutzen:
```
<BASIS>/storage/v1/render/image/public/list-images/<pfad>?width=240&height=240&resize=cover&quality=80
```
Einfach zu bauen: aus der gespeicherten Original-URL den Pfad extrahieren und die Render-URL zusammensetzen. Ergebnis ist ein kompaktes, quadratisches JPEG – perfekt für 240×240.

**B) Falls Transformation nicht verfügbar (Free-Plan): kleine Edge-Function `img`** (Deno), die das Original holt, auf 240 px skaliert und als JPEG zurückgibt. Grundgerüst:
```ts
// supabase/functions/img/index.ts
import { ImageMagick, initialize, MagickFormat } from "jsr:@imagemagick/magick-wasm";
await initialize();
Deno.serve(async (req) => {
  const url = new URL(req.url);
  const src = url.searchParams.get("u");            // Original-Bild-URL
  if (!src) return new Response("missing u", { status: 400 });
  const buf = new Uint8Array(await (await fetch(src)).arrayBuffer());
  const out = await new Promise<Uint8Array>((res) =>
    ImageMagick.read(buf, (img) => {
      img.resize(240, 240);                          // cover-artig zuschneiden optional
      img.format = MagickFormat.Jpeg;
      img.write(MagickFormat.Jpeg, (d) => res(d));
    }));
  return new Response(out, { headers: { "Content-Type": "image/jpeg", "Cache-Control": "public, max-age=86400" } });
});
```
Aufruf vom Knob: `<BASIS>/functions/v1/img?u=<original_url>`.

> **HEIC-Hinweis:** Fotos, die über „Fotomediathek" vom iPhone kommen, sind meist JPEG – gut. Reine HEIC-Dateien kann weder das Gerät noch die einfache Edge-Function dekodieren. In der Praxis selten; falls doch, zeigt die Galerie für so einen Eintrag ein Platzhalter-Icon.

**Auf dem Gerät:** Thumbnail per HTTPS in den PSRAM laden → mit **JPEGDEC** dekodieren → als LVGL-Canvas/Image auf das runde Display zeichnen. Beim Drehen in der Galerie immer nur das aktuelle (+ optional nächstes vorausladen) Bild im Speicher halten.

---

## 6. UI/UX-Konzept (rund, 240×240)

**Design-Sprache = wie die App:** Hintergrund Schwarz/Dunkel, Akzent **Pink `#e5327a`**, weiche runde Elemente, verspielt. Oben/unten durch die runde Form Platz lassen (Inhalte in einen ~200 px-Kreis zentrieren).

**Avatare/Autor:** kleiner Kreis „R" (dunkelgrau) / „M" (pink) wie in der App.

### 6.0 Design-System – exakte Tokens (aus der App übernommen)

Der runde Screen ist dunkel → wir nutzen die **Dark-Mode-Palette** der App 1:1. Alle Werte sind 24-bit-Hex; LVGL rechnet mit `lv_color_hex(0x…)` automatisch in RGB565 (GC9A01 = 16-bit) um.

**Hauptpalette (dunkel):**
| Rolle | Hex | Verwendung |
|---|---|---|
| Hintergrund | `#0f0a0d` → `#180f15` | Verlauf 175° (oder einfarbig `#0f0a0d`) |
| Karten-Fläche | `#1d141a` | Listen-/Detail-Kacheln |
| Text normal | `#fbe7f1` | Fließtext, Notiz |
| Text kräftig | `#f3d9e6` | Titel, Überschriften |
| Gedämpft | `#bf8ca6` | Meta, Labels, sekundär |
| Linie/Rahmen | `#2e2029` | 1px-Rahmen statt Schatten |
| Chip-Fläche | `#271a22` | Hintergrund von Chips/Feldern |
| **Akzent (Pink)** | `#ff5fa2` | aktive Elemente, Datum, Highlights |
| Akzent-Text | `#2a0a19` | Text **auf** Pink-Flächen |
| Erledigt/gedimmt | `#7a5468` | „Erlebtes", abgehakt |

**Feste Farben (theme-unabhängig):**
| Rolle | Hex |
|---|---|
| Avatar **Malin** | `#e5327a` (pink) |
| Avatar **Rafael** | `#45424a` (dunkelgrau) |
| Avatar sonstige | `#a07d8f` |

**Kategorie-Akzente (linker 4px-Rand & Icon-Tönung, wie Karten in der App):**
| Kategorie | Hex |
|---|---|
| Aktivität (`activity`) | `#ff5fa2` (Akzent) |
| Ort (`place`) | `#f3d9e6` (hell) |
| Kleinkram (`fun`) | `#ff9fc7` (helles Pink) |

**Typografie:**
- App nutzt System-Sans (SF Pro / Segoe / Roboto). Für den Knob eine saubere Sans **einbetten** – Empfehlung **Inter** oder LVGLs **Montserrat** (mehrere Gewichte/Größen).
- Gewichte: Titel **800/Bold**, Fließtext 400–600.
- Richtgrößen für 240 px (App-Werte in Klammern): großer Titel **22–26 px** (30), Eintrags-Titel **17–18 px** (17), Datum/Meta **13 px** (13), Labels **12 px** (12).

**Radien & Formen:**
- Karten **16 px**, große Flächen/Modal **20–22 px**, Chips/Buttons **Pill (999)** oder 12–14 px, Emoji-/Icon-Kachel **14 px**.
- Avatar: Kreis **26 px**, Schrift weiß **800**.
- **Schatten der App auf dem Display weglassen** (zu teuer) → stattdessen 1px-Linie `#2e2029`.
- Runde Safe-Zone: Inhalte in einen Kreis **Ø ~210–220 px** zentrieren, Ecken frei lassen.

**Komponenten (so wie in der App):**
- **Datum-Chip:** Pill, Text in Akzent-Pink `#ff5fa2`, Fläche = dezent (Akzent ~12 %), Prefix „📅", Format `Do, 24. Dez · 19:30 Uhr`.
- **Geheim-Chip:** Pill, Fläche Akzent-Pink, Text `#2a0a19`, „🎁 geheim".
- **Aktives Segment/Button:** Fläche Akzent, Text `#2a0a19`; inaktiv: transparent, Text gedämpft, Rahmen `#2e2029`.
- **Kategorie-Kante:** linke 4px-Kante in Kategorie-Farbe.

**`src/ui/theme.h` (fertig zum Einfügen):**
```c
#pragma once
#include <lvgl.h>
// Dunkles Thema (= App im Dark Mode), Referenz fuer den runden Screen
#define C_BG          lv_color_hex(0x0f0a0d)
#define C_BG2         lv_color_hex(0x180f15)
#define C_CARD        lv_color_hex(0x1d141a)
#define C_INK         lv_color_hex(0xfbe7f1)   // Text normal
#define C_STRONG      lv_color_hex(0xf3d9e6)   // Titel
#define C_MUTED       lv_color_hex(0xbf8ca6)   // sekundaer
#define C_LINE        lv_color_hex(0x2e2029)
#define C_CHIP        lv_color_hex(0x271a22)
#define C_ACCENT      lv_color_hex(0xff5fa2)   // Pink
#define C_ACCENT_INK  lv_color_hex(0x2a0a19)   // Text auf Pink
#define C_DONE        lv_color_hex(0x7a5468)
// Avatare (fix)
#define C_AV_MALIN    lv_color_hex(0xe5327a)
#define C_AV_RAFAEL   lv_color_hex(0x45424a)
// Kategorie-Akzente
#define C_KIND_ACTIVITY lv_color_hex(0xff5fa2)
#define C_KIND_PLACE    lv_color_hex(0xf3d9e6)
#define C_KIND_FUN      lv_color_hex(0xff9fc7)
```

**Emoji/Icons:** LVGL rendert bunte Emoji nicht ohne Weiteres. Pragmatisch:
- Pro Kategorie ein eigenes Icon (z. B. 🎯 Aktivität, ✈️ Ort, 🎀 Kleinkram) als kleine PNG/Symbole im Flash einbetten.
- Den `emoji`-Text des Eintrags **nicht** 1:1 rendern; stattdessen auf ein kuratiertes Icon-Set mappen (Fallback: Kategorie-Icon). So bleibt es scharf und schnell.

### 6.1 Screens & Navigation
```
[Home / Nächster Termin]
   └ drehen → wechselt Hauptbereiche (Karussell):  Home · Liste · Galerie · Einstellungen
   └ drücken (kurz) → Bereich öffnen

[Liste]  (Geplant)
   └ drehen → Eintrag für Eintrag (Snap, aktueller groß/zentriert)
   └ Kopf zeigt Kategorie-Filter (Alle/Aktivität/Ort/Kleinkram) – langer Druck schaltet Filter
   └ drücken → Detail öffnen

[Detail]
   └ zeigt Titel, 📅 Datum (+ Zeitraum/Uhrzeit), 📍 Ort, Notiz, Autor
   └ drehen → scrollt Notiz / blättert zu Fotos des Eintrags
   └ drücken → Aktion: „✓ Erlebt" (abhaken)  → Bestätigung → PATCH
   └ langer Druck → zurück

[Galerie]
   └ drehen → nächstes/voriges Foto (rundes Vollbild, Titel klein eingeblendet)
   └ drücken → zugehörigen Eintrag im Detail öffnen
   └ langer Druck → zurück

[Einstellungen]
   └ Benutzer: Rafael / Malin / Neutral  (dreh-auswählbar)
   └ WLAN neu einrichten (öffnet Captive-Portal erneut)
   └ Helligkeit (0–100 %)
   └ Aktualisierungs-Intervall (z. B. 15 / 30 / 60 s)
   └ Version / Status (WLAN, letzte Aktualisierung)
```

**Eingabe-Mapping (einheitlich):**
| Geste | Wirkung |
|---|---|
| Drehen CW/CCW | nächstes/voriges Element bzw. scrollen |
| Kurz drücken | Auswählen / Öffnen / Aktion ausführen |
| Lang drücken (~600 ms) | Zurück / eine Ebene höher |
| Touch-Tap (optional) | wie „kurz drücken" auf dem getippten Element |

### 6.2 Zustände / Feedback
- **Laden:** dezenter pinker Spinner im Kreis.
- **WLAN nicht erreichbar** (nach etwa 20 s, solange noch keine Liste geladen ist): Name des WLANs und die Wahl „Weiter warten" oder „Neues WLAN". Beim Warten sucht der Knob weiter und fragt nach einer Minute erneut. Das gespeicherte WLAN wird erst ersetzt, wenn das neue verbunden ist.
- **WLAN geht, Liste nicht erreichbar:** eigener Hinweis, der Knob versucht es weiter. Drücken öffnet die Einrichtung.
- **Abgehakt:** kurze Herz-/Konfetti-Animation, dann Liste aktualisiert.
- **Leerzustand:** freundlicher Text („Noch nichts geplant 🌱").

### 6.3 Captive-Portal (WLAN initial)
Beim ersten Start (oder nach „WLAN zurücksetzen"):
1. Knob öffnet eigenes WLAN `MalinRafael-Knob` (WiFiManager).
2. Handy verbindet sich → Portal öffnet automatisch → eigenes Netz + Passwort wählen.
3. Zugangsdaten landen verschlüsselt im NVS; danach verbindet sich der Knob selbst.
4. Am Display während der Einrichtung: QR/Anleitungstext („Verbinde dich mit MalinRafael-Knob").

### 6.4 Zeit
Nach WLAN-Verbindung **NTP** holen (`pool.ntp.org`, Zeitzone Europe/Berlin) → für „Nächster Termin", Countdown und das Bilden von `<HEUTE_ISO>`.

---

## 7. Projektstruktur
```
crowpanel-knob/
├─ platformio.ini
├─ include/
│  ├─ config.h            // feste Konstanten (Timings usw.), bindet secrets.h ein
│  └─ lv_conf.h           // LVGL-Konfiguration (aus Elecrow-Beispiel)
├─ src/
│  ├─ main.cpp            // setup/loop, Treiber-Init, LVGL-Tick
│  ├─ display.cpp/.h      // GC9A01 + LVGL-Anbindung (aus Elecrow-Beispiel)
│  ├─ input.cpp/.h        // Encoder + Button + Touch → LVGL-Events
│  ├─ net_wifi.cpp/.h     // WiFiManager, NTP, Verbindungsstatus
│  ├─ supabase.cpp/.h     // REST: fetchEntries(), patchDone(), URL-Bau
│  ├─ model.h             // struct Entry { ... }
│  ├─ images.cpp/.h       // Thumbnail laden + JPEGDEC → LVGL
│  ├─ settings.cpp/.h     // Preferences: user, brightness, interval
│  └─ ui/
│     ├─ ui_home.cpp      // Startscreen / nächster Termin
│     ├─ ui_list.cpp      // Geplant-Liste
│     ├─ ui_detail.cpp    // Eintrag-Detail + Abhaken
│     ├─ ui_gallery.cpp   // Foto-Galerie
│     ├─ ui_settings.cpp  // Einstellungen
│     └─ theme.h          // Farben, Fonts, Icon-Mapping
└─ data/                  // eingebettete Icons/Fonts (falls via SPIFFS/LittleFS)
```

**`include/config.h` (Vorlage):**
```c
#pragma once
#include "secrets.h"   // SUPA_URL, SUPA_KEY – nicht einchecken
#define AP_NAME    "MalinRafael-Knob"
#define NTP_TZ     "CET-1CEST,M3.5.0,M10.5.0/3"   // Europe/Berlin
#define DEFAULT_REFRESH_S  30
```

**`src/model.h` (Datenmodell):**
```c
struct Entry {
  String id, title, emoji, kind, note, author, location;
  String due, dueEnd, dueTime;   // leer = nicht gesetzt
  std::vector<String> images;
  bool secret = false;
  bool done = false;
  long long createdAt = 0;
};
```

---

## 8. Umsetzungs-Plan (Phasen mit Abnahme)

> Claude in VS Code bitte **Phase für Phase** umsetzen, jede erst committen/testen, bevor die nächste beginnt.

**Phase 0 – Projekt-Setup.** PlatformIO-Projekt anlegen, `platformio.ini` aus Abschnitt 3, leeres `main.cpp` kompiliert & flasht, Serial zeigt „boot ok".
*Abnahme:* Build + Upload läuft, Serial-Ausgabe erscheint.

**Phase 1 – Hardware-Bring-up (aus Elecrow-Beispiel).** GC9A01 + Touch + Encoder mit den **exakten Pins aus Wiki/Repo** initialisieren, LVGL-„Hello"-Screen zeigen, Encoder dreht einen Zähler, Button wird erkannt.
*Abnahme:* Display zeigt Text, Drehen ändert sichtbar einen Wert, Druck wird geloggt. **Erst wenn das stabil läuft, weiter.**

**Phase 2 – WLAN + Zeit.** WiFiManager-Captive-Portal, Zugangsdaten im NVS, NTP-Zeit holen, Status am Display.
*Abnahme:* Nach einmaliger Einrichtung verbindet sich der Knob selbst; aktuelle Uhrzeit korrekt.

**Phase 3 – Supabase lesen.** `fetchEntries()` (HTTPS GET), JSON in `std::vector<Entry>` parsen, sichtbar/geheim-Logik, Zählung ins Serial.
*Abnahme:* Serial listet die echten Einträge eurer Liste korrekt (Titel, Kategorie, Datum).

**Phase 4 – Home / Nächster Termin.** Startscreen mit nächstem Termin + Tage-Countdown, Auto-Refresh im Intervall.
*Abnahme:* Zeigt den tatsächlich nächsten anstehenden Termin; aktualisiert sich.

**Phase 5 – Geplant-Liste + Detail.** Dreh-Liste mit Snap, Kategorie-Filter (langer Druck), Detail-Screen mit allen Feldern.
*Abnahme:* Durch alle Einträge drehbar; Detail zeigt Datum/Uhrzeit/Ort/Notiz/Autor.

**Phase 6 – Abhaken (PATCH).** Im Detail „✓ Erlebt" → Bestätigung → `patchDone(id,true)` → Liste neu laden, Animation.
*Abnahme:* Abhaken am Knob setzt den Eintrag in der **Web-App** auf Erlebtes (gegenprüfen!).

**Phase 7 – Foto-Galerie.** Thumbnails (Abschnitt 5) laden, JPEGDEC → rundes Vollbild, Drehen blättert, Druck öffnet Detail.
*Abnahme:* Fotos erscheinen scharf, Blättern flüssig, kein Absturz bei großen Bildern.

**Phase 8 – Einstellungen.** Benutzer-Auswahl (wirkt auf Geheim-Logik), WLAN-Reset, Helligkeit, Intervall – alles im NVS persistent.
*Abnahme:* Benutzerwechsel ändert sichtbar, welche geheimen Einträge erscheinen; Einstellungen überleben Neustart.

**Phase 9 – Feinschliff.** Theme/Animationen, Leer-/Fehlerzustände, Screensaver (siehe Extras), Stabilitäts-Test über Stunden.
*Abnahme:* Läuft dauerhaft ohne Hänger; sieht „fertig" aus.

---

## 9. Robustheit / Troubleshooting (für Claude beachten)
- **PSRAM muss an sein** (Bilder/LVGL-Puffer), sonst Out-of-Memory. Build-Flags prüfen.
- **HTTPS:** `WiFiClientSecure` mit `setInsecure()` ist für den Start ok (Supabase-Zertifikat sonst als Root-CA einbetten).
- **JSON großzügig streamen** (ArduinoJson `deserializeJson` mit Filter, nur benötigte Felder), um RAM zu sparen.
- **Nur 1 Bild gleichzeitig dekodieren**; vorheriges Bild-RAM freigeben.
- **Netzwerk-Timeouts** abfangen → nicht blockieren, LVGL weiter bedienen (Fetch in eigener Task/Non-Blocking oder kurze Timeouts).
- **Rate:** Auto-Refresh nicht unter 15 s; bei Interaktion nur bei Bedarf neu laden.
- **Encoder entprellen**; Snap-Verhalten testen (ein „Klick" = ein Element).

---

## 10. Neue Ideen / optionale Extras (gerne auswählen)
Diese passen zum Gerät und zur Beziehung – such dir aus, was rein soll:

1. **🎲 „Drehen zum Würfeln".** Schneller Dreh am Startscreen zieht einen zufälligen geplanten Vorschlag („Heute das?"). Bringt die aus der App entfernte Überrasch-Funktion als physische, charmante Geste zurück.
2. **🖼️ Foto-Slideshow / Screensaver.** Nach X s Inaktivität: langsam durch eure Fotos + nächster-Termin-Countdown als Deko auf dem Tisch.
3. **💗 Konfetti/Herz-Animation beim Abhaken.** Kleine Belohnung, wenn ihr etwas gemeinsam erlebt habt.
4. **🌙 Nachtmodus.** Helligkeit nach Uhrzeit automatisch dimmen (z. B. ab 22 Uhr), morgens wieder hell.
5. **🔔 „Neu-Hinweis".** Erkennt beim Refresh einen neuen Eintrag der/des anderen → kurzer Toast „Neu: <Titel> 🎀".
6. **⏳ Countdown-Highlights.** Bei nahen Terminen (≤ 3 Tage) pulsiert der Akzent / zeigt „in 2 Tagen!".
7. **🎚️ Haptik-Gefühl.** Beim Drehen ein feines „Tick"-Zoom/Shake-Feedback im UI (ohne echten Vibrationsmotor).
8. **👤 Auto-Erkennung am Startscreen.** Oben klein anzeigen, als wer der Knob gerade „eingeloggt" ist (aus den Einstellungen).
9. **🗺️ Ort-Zeile statt Karte.** Statt echter Karte (auf rund unpraktisch) nur „📍 Ort" hübsch anzeigen – Karte bleibt der App vorbehalten.
10. **Zwei Knobs.** Da alles über dieselbe DB läuft, kann jede/r einen eigenen Knob haben – einfach zweites Gerät mit anderem „Benutzer" in den Einstellungen.

> Meine Empfehlung für v1: **1 (Würfeln), 3 (Abhak-Animation), 4 (Nachtmodus)** – wenig Aufwand, viel Charme. Den Rest später.

---

## 11. Was Claude in VS Code zuerst tun soll
1. Dieses Dokument lesen, dann **Elecrow-Wiki + Beispiel-Repo** öffnen und die **exakten Pins + Treiber-Init** übernehmen (Phase 1 steht und fällt damit).
2. `platformio.ini`, `config.h`, `lv_conf.h`, Ordnerstruktur aus Abschnitt 7 anlegen.
3. Streng nach **Phasen 0–9** vorgehen, jede mit ihrem Abnahme-Kriterium testen.
4. Supabase-Zugriffe genau nach Abschnitt 4 bauen (Header, Queries, PATCH).
5. Bei Unklarheiten zu Pins/Treibern **im Elecrow-Beispiel nachsehen**, nicht raten.

---

## 12. Anhang – Visual Parity (damit es sich wie die App anfühlt)

Alles hier ist **1:1 aus der echten App** übernommen. Wo sinnvoll, am Knob gleich halten; wo die runde Form es verlangt, sinngemäß anpassen.

### 12.1 Feste Texte / Wortlaut
| Ort | Text |
|---|---|
| Kopf-Titel | **Unsere Liste.** (Punkt in Akzent-Pink) |
| Untertitel | **von Malini & Rafaelo 🖤🎀** |
| Haupt-Navigation | **📋 Geplant** · **✨ Erlebtes** · **📸 Galerie** · **🗺️ Map** (Map am Knob weglassen) |
| Filter-Tabs | **Alle** · **🎯 Aktivitäten** · **✈️ Orte** · **🎀 Kleinkram** (mit Zähler) |
| Kategorie-Buttons (Anlegen) | **🎯 Aktivität** · **✈️ Ort** · **🎀 Kleinkram** |
| Ladeanzeige | **Lade eure Liste …** |
| Fuß-Zeile | **Gespeichert in Supabase · automatisch für euch beide aktuell.** |
| Benutzer-Anzeige | **Eingeloggt als <Name>** (mit Avatar-Kreis) |
| Datum leer (Karte) | **＋ Termin** |
| Geheim verdeckt (Titel/Chip) | Titel **Geheim**, Chip **🎁 geheim**, Datum **Termin folgt** |
| Geheim-Schalter | **🎁 Geheime Überraschung — nur für mich sichtbar** |

### 12.2 Leer- & Hinweistexte
- Geplant leer: **„Noch nichts geplant — trag oben eure erste Idee ein 🌱"**
- Erlebtes leer: **„Noch nichts erlebt — hakt Geplantes mit ✓ ab, dann landet es hier. 🎉"**
- Galerie leer: **„Noch keine Bilder — füge in einem Eintrag über ✎ ein Bild hinzu 📷"**
- Tipp (Geplant-Kopf): *„Tipp: In „Alle" kannst du Karten zwischen den Bereichen ziehen. Tippe eine Karte zum Bearbeiten/Verschieben."* → am Knob sinngemäß „Drehen = blättern, Druck = öffnen".
- Ohne Datum (Galerie-Meta): **„ohne Datum"**

### 12.3 Bestätigungs-Dialoge (Wortlaut der App)
- **Löschen** (am Knob nicht nötig, nur falls doch): Titel „Wirklich löschen?", Text „Dieser Eintrag wird dauerhaft entfernt.", Button „Löschen" (rot).
- **Abhaken:** Titel **„Nach Erlebtes verschieben?"**, Text **„Der Eintrag wandert zu Erlebtes."**, Button **„Verschieben"**.
- **Zurückholen:** Titel **„Zurück zu Geplant?"**, Button **„Verschieben"**.
- Fehlende Pflichtfelder: „Datum & Ort fehlen" (gilt in der App fürs Verschieben – am Knob optional, da wir nur abhaken).

### 12.4 Datums-Format (genau wie App)
`de-DE`, Wochentag kurz + Tag + Monat kurz, z. B. **„Do., 24. Dez."**
- Zeitraum: **„Do., 24. Dez. – Sa., 26. Dez."**
- Mit Uhrzeit: **„📅 Do., 24. Dez. · 19:30 Uhr"**

### 12.5 Karten-Anatomie (Eintrag)
So ist eine Karte in der App aufgebaut (→ am Knob als Detail/Listen-Element nachbauen):
```
┌──────────────────────────── 4px Kategorie-Kante links
│  ┌──────┐                         (R)  ← Avatar, oben rechts, Ø26
│  │ 🎯   │   Titel (fett, 17px)
│  │ Tile │                          ← Emoji-Kachel: 52×52, Radius 14,
│  └──────┘                            Fläche = Chip-Farbe, Emoji 30px
│  📅 Do., 24. Dez · 19:30 Uhr        ← Datum-Chip (Pill, Pink-Text)
│  📍 Ort                             ← Orts-Chip (nur wenn location)
│  [ Notiz-Block, Chip-Fläche ]       ← wenn note vorhanden
└────────────────────────────
```
- **Emoji-Kachel:** 52×52 px, Radius 14, Fläche `#271a22`, Emoji groß zentriert.
- **Titel:** 17–18 px, kräftig `#f3d9e6`, bricht um (Platz für Avatar rechts freilassen).
- **Avatar:** Kreis Ø26 oben rechts, Malin `#e5327a` / Rafael `#45424a`, weißer Buchstabe 800.
- **Kategorie-Kante:** linke 4px-Linie in Kategorie-Farbe.
- **Chips:** Datum (Pink), Ort (`📍 <text>`), Geheim (`🎁 geheim`).
- **Notiz:** eigener Block mit Chip-Fläche `#271a22`, Text `#fbe7f1`, Zeilenhöhe locker.

### 12.6 Screen-für-Screen: App → Knob
- **Home/Nächster Termin:** großes Emoji/Icon des Eintrags, Titel, „📅 … · Countdown (in X Tagen)", unten klein „Eingeloggt als <Name>".
- **Geplant-Liste:** je Element Emoji-Kachel + Titel + Datum-Chip + Kategorie-Kante; aktuelles Element zentriert/größer (Snap). Kopf zeigt aktiven Filter (Alle/🎯/✈️/🎀) mit Zähler.
- **Detail:** Aufbau wie Karte (12.5), zusätzlich Notiz-Block; Aktion „✓ Erlebt" als Pink-Button.
- **Galerie:** rundes Vollbild-Foto, unten halbtransparenter Streifen mit Titel + Datum; Punkt-Indikator (•••) für Position.
- **Einstellungen:** Liste mit Pink-Akzent für aktive Auswahl; Benutzer als drei Pills (Rafael/Malin/Neutral), aktiv = Pink-Fläche + `#2a0a19`-Text.

### 12.7 Icon-/Emoji-Mapping (Kategorie)
Da bunte Emoji auf LVGL aufwändig sind: pro Kategorie **ein** festes Icon einbetten, Eintrags-`emoji` darauf mappen (Fallback = Kategorie-Icon):
| Kategorie | Leit-Icon | Kante |
|---|---|---|
| `activity` | 🎯 | `#ff5fa2` |
| `place` | ✈️ / 📍 | `#f3d9e6` |
| `fun` | 🎀 | `#ff9fc7` |
Häufige Emoji (🏰 ⛷️ 🎪 💡 🔔 …) optional als kleine Mono-/Farb-PNGs ergänzen; sonst Leit-Icon.

### 12.8 Feel / Animationen (dezent, wie die App)
- Übergänge **weich** (150–200 ms), Elemente leicht skalieren/einblenden.
- Aktives Element „atmet" leicht (Scale 1.0→1.03).
- Beim Drehen: sanftes Snap, aktuelles Element hebt sich durch Akzent-Kante/Helligkeit ab.
- Beim Abhaken: kurze Herz-/Konfetti-Animation in Pink, dann Liste nachladen.
- Grundhaltung: **ruhig, verspielt, warm** – nichts blinkt hektisch.

---

*Erstellt als Bau-Spezifikation für „Unsere Liste" auf dem CrowPanel-Knob. Datenbank: Supabase-Projekt `<PROJEKT-ID>` (Tabelle `entries`, Bucket `list-images`). Stand: Dezember 2026.*

---

## 13. Chat: Nachrichten empfangen und bestätigen

Rafael schickt eine Nachricht aus der App, Malins Knob zeigt sie an. Der Knob empfängt und bestätigt nur, er antwortet nicht. Zugang (URL, Key, Header) wie in Abschnitt 4.

### 13.1 Tabelle `messages`

| Spalte | Typ | Bedeutung |
|---|---|---|
| `id` | uuid | Schlüssel |
| `text` | text | Inhalt, darf Emojis und einen Link zu einem GIF oder Foto enthalten |
| `author` | text | `"Rafael"` oder `"Malin"` |
| `created_at` | bigint | Zeitpunkt in Millisekunden |
| `seen` | bool | gelesen, Vorgabe `false` |

`seen` setzt **nur der Knob** beim Bestätigen, nie die App.

### 13.2 Abfragen

Etwa alle 5 Sekunden, in jedem Bildschirm, ungelesene Nachrichten der **anderen** Person holen. `<me>` ist der am Knob eingestellte Benutzer. Bei „Neutral" wird nicht abgefragt.

```
GET /rest/v1/messages?select=id,text,author,created_at&author=neq.<me>&seen=eq.false&order=created_at.asc
```

### 13.3 Anzeigen

Der Hinweis liegt über dem **Startbildschirm** und bleibt stehen, bis er bestätigt ist.

| Schritt | Display | LEDs |
|---|---|---|
| Nachricht wartet | 💌 „Nachricht von Rafael", „Drücken zum Öffnen" (bei mehreren „1 von 3 neuen", Drehen wechselt) | sanft grün pulsierend, 1,8 s je Zyklus, in jedem Bildschirm |
| Erster Druck oder Tippen | Nachricht öffnet sich und bleibt offen, Drehen scrollt langen Text | weiter grün, bei GIFs vorher Feuerwerk |
| Zweiter Druck oder Tippen | Nachricht schließt sich und gilt als gelesen, die nächste rückt nach | aus, sobald nichts mehr wartet |

### 13.4 Bestätigen

Je Druck genau die angezeigte Nachricht, damit keine ungelesen verschwindet:

```
PATCH /rest/v1/messages?id=eq.<UUID>
Content-Type: application/json
Prefer: return=minimal

{"seen": true}
```

Ohne Verbindung merkt sich der Knob die Bestätigung und meldet sie später nach, solange er eingeschaltet bleibt.

### 13.5 GIFs

Enthält `text` einen Link von `tenor.com`, zeigt der Knob das GIF statt des Links. Übriger Text steht als Zeile im Bild. App und Datenbank brauchen dafür nichts Besonderes.

- Die Tenor-Seite nennt die Datei `https://media1.tenor.com/m/<Kennung>AAAAC/….gif`. Mit `AAAAd` kommt dieselbe Größe mit mehr Bildern je Sekunde, mit `AAAAM` eine kleine Fassung (220 px). Der Knob probiert `d`, `C`, `M`.
- Höchstens 1,5 MB und 640 px je GIF und drei im Voraus. Die Nachricht erscheint erst, wenn ihr GIF geladen ist. Nach zwei Fehlversuchen kommt nur der Text.
- Beschädigte Dateien werden vor dem Abspielen aussortiert.

### 13.6 Fotos

Enthält `text` einen Link in den eigenen Supabase-Speicher (`/storage/v1/object/public/…`), zeigt der Knob das Foto im ganzen Kreis, mit demselben Ablauf wie beim GIF. Nur JPEG, höchstens 5 MB, die Mitte wird quadratisch ausgeschnitten. Die App sollte auf höchstens 1000 px verkleinern, dann ist es in etwa einer Sekunde da.

### 13.7 Verlauf

Menüpunkt 💌 „Nachrichten", vor den Einstellungen. Zeigt die letzten 30 gelesenen und eigenen Nachrichten, neueste zuerst: Absender, Zeit, Text. Drehen scrollt langen Text und blättert dann weiter, GIFs spielen von selbst. Die neuesten lädt der Knob im Hintergrund voraus (bis 1,5 MB, höchstens 3 MB im Speicher). Drücken führt zur Übersicht. Ungelesene erscheinen erst nach dem Bestätigen.

```
GET /rest/v1/messages?select=id,text,author,created_at&or=(seen.eq.true,author.eq.<me>)&order=created_at.desc&limit=30
```

### 13.8 Später möglich

- Schnell-Antworten (❤️ / „Ich denk an dich" / „Bis gleich!") per `POST /rest/v1/messages` mit `{"text":"❤️","author":"<Knob-Benutzer>","created_at":<ms>}`.
