# „Unsere Liste" auf dem CrowPanel 1.28"

Drehknopf mit rundem Touch-Display: Elecrow CrowPanel 1.28" (Artikel DHE38128D), ESP32-S3, 240×240.
Der Knob zeigt Einträge, nächsten Termin und Fotos aus derselben Supabase-Datenbank wie die Web-App. Anforderungen: `doc/CrowPanel_Liste_BUILD_GUIDE_2.md`.

## Inhalt

| Pfad | Zweck |
|---|---|
| `firmware/Knob/` | Firmware: `Knob.ino`, `board.*` (Treiber), `ui.cpp` (alle Bildschirme), `model.*` (Daten), `net.*` (WLAN, Supabase, Fotos), `photo.*` (JPEG verkleinern), `ring.*` (Lichteffekte), `theme.h` (Farben), `icons.c` und `font_*.c` (erzeugt) |
| `doc/hardware.md` | Pins, Steckerbelegung, Stromversorgung, Stolperfallen |
| `doc/schaltplan-elecrow-v1.0.pdf` | Schaltplan des Herstellers |
| `setup/lv_conf.h` | LVGL-Einstellungen, gehört neben den Ordner der Bibliothek `lvgl` |
| `tools/assets.py` | Erzeugt Schriften, Icons und Beispielfotos |
| `tools/vorschau/build.sh` | Zeichnet alle Bildschirme am Rechner nach `doc/vorschau.png`, ohne Gerät |
| `referenz/` | Code aus dem Vorgängerprojekt zum Nachschlagen, baut hier nicht |

## Aufbau

Die Oberfläche kennt nur `board.h`:

- `boardInit()` startet alles, auch LVGL. Danach können LVGL-Objekte angelegt werden.
- `boardPoll()` in `loop()` abfragen, bis `IN_NONE` kommt. Drehen und Drücken laufen über Interrupt bzw. einen eigenen Task und gehen auch beim Zeichnen nicht verloren.
- Touch kommt über normale LVGL-Events. Langes Berühren wird zu `IN_BACK`.
- `boardRing(farben)` setzt die fünf LEDs am Rand einzeln, `boardSetBrightness(0..100)` das Display. Die Lichteffekte stehen in `ring.cpp`.

LVGL ist nicht threadsicher: nur aus `loop()` aufrufen. Netzwerk gehört in einen eigenen Task, der nur Daten bereitstellt (`net.cpp`, Übergabe in `netPoll()`).

## Bauen und Flashen

Versionen, mit denen gebaut wurde: Board-Paket `esp32` 3.3.13, `lvgl` 9.1.0, `GFX Library for Arduino` 1.6.7, `JPEGDEC` 1.8.5, `ArduinoJson` 7.4.3.

```sh
arduino-cli config init
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.13
arduino-cli lib install "lvgl@9.1.0" "GFX Library for Arduino@1.6.7" "JPEGDEC@1.8.5" "ArduinoJson@7.4.3"
cp setup/lv_conf.h "$(arduino-cli config get directories.user)/libraries/"
cp -n firmware/Knob/secrets.example.h firmware/Knob/secrets.h   # dann URL und Key eintragen

FQBN=esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=huge_app,CDCOnBoot=cdc
arduino-cli compile --fqbn $FQBN firmware/Knob
arduino-cli board list                      # Port suchen, am Mac /dev/cu.usbmodem…
arduino-cli upload --fqbn $FQBN -p <PORT> firmware/Knob
arduino-cli monitor -p <PORT> -c baudrate=115200
```

`config init` nur ausführen, wenn es noch keine Konfiguration gibt.

In der Arduino IDE: Board `ESP32S3 Dev Module`, Flash Size `16MB`, PSRAM `OPI PSRAM`, Partition Scheme `Huge APP`, USB CDC On Boot `Enabled`.

Kein Port sichtbar oder Upload scheitert: BOOT halten, RESET kurz drücken, BOOT loslassen, erneut hochladen. Danach RESET drücken.

## Stand

- Läuft auf dem Gerät: WLAN-Einrichtung, Verbindung zu Supabase und Laden der Fotos (2,8 MB: 12,5 s laden, 1,6 s entpacken).
- Verschieben (Abhaken) ist auf Wunsch abgeschaltet: `CAN_MOVE` in `ui.cpp`. Der Knob schreibt nichts in die Datenbank.
- Nicht geprüft: Speicherbedarf im Dauerbetrieb.
- Geheime Einträge des anderen heißen „Geheim“. Das Datum ist immer sichtbar, das Emoji nur mit `reveal_emoji`, der Ort nur mit `reveal_loc` (Häkchen in der App).
- Das Einrichtungs-WLAN ist auf Wunsch offen, ohne Passwort.
- Serielle Ausgabe unter Windows mit DTR und RTS aus lesen. Sonst startet der Knob neu oder bleibt schwarz stehen.
- Supabase verkleinert keine Bilder (Tarif, HTTP 403). Der Knob lädt die Originale (bis 5 MB, höchstens 24 Fotos) und verkleinert sie selbst.
- Nicht am Gerät geprüft: externer Taster an GPIO 44 (laut Schaltplan richtig), I2C-Stecker, GPIO 4 und 12.

Bedienung: Drehen blättert, Drücken wählt, quer wischen oder langes Drücken führt zurück. Am Listenanfang (im Eintrag: ganz oben, drei Rastungen) weiter nach links drehen fragt, ob man zurück will. Zwei Rastungen nach rechts brechen die Rückfrage ohne Drücken ab. Filter in „Geplant": vor den ersten Eintrag drehen, dann drücken.

## Regeln

- Arduino-Paket 3.x verwenden. Der Code nutzt `ledcAttach` und die neue RMT-Schnittstelle, die es in 2.x nicht gibt.
- LVGL-9-Schnittstelle verwenden. Viele Beispiele im Netz sind für LVGL 8 und passen nicht.
- Schriften aus `assets.h` statt `lv_font_montserrat_*` nehmen, sonst fehlen Umlaute. `font_b64` enthält nur Ziffern, Leerzeichen und `%`.
- Das Repo ist öffentlich: keine Zugangsdaten, echten Einträge oder Fotos einchecken.
