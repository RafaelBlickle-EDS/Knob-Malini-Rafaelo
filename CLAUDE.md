# CrowPanel 1.28" – Startpaket

Drehknopf mit rundem Touch-Display: Elecrow CrowPanel 1.28" (Artikel DHE38128D), ESP32-S3, 240×240.
Dieses Paket enthält nur die Ansteuerung der Hardware. Was das Gerät tun soll, legt das neue Projekt fest.

## Inhalt

| Pfad | Zweck |
|---|---|
| `firmware/Knob/` | Lauffähiges Startprogramm: `Knob.ino` (Demo, ersetzen), `board.h`/`board.cpp` (Treiber), `fonts.h` und `font_ui_*.c` (Schriften mit Umlauten) |
| `doc/hardware.md` | Pins, Steckerbelegung, Stromversorgung, Stolperfallen |
| `doc/schaltplan-elecrow-v1.0.pdf` | Schaltplan des Herstellers |
| `setup/lv_conf.h` | LVGL-Einstellungen, gehört neben den Ordner der Bibliothek `lvgl` |
| `referenz/` | Code aus dem Vorgängerprojekt zum Nachschlagen, baut hier nicht |

## Aufbau

Die Oberfläche kennt nur `board.h`:

- `boardInit()` startet alles, auch LVGL. Danach können LVGL-Objekte angelegt werden.
- `boardPoll()` in `loop()` abfragen, bis `IN_NONE` kommt. Drehen und Drücken laufen über Interrupt bzw. einen eigenen Task und gehen auch beim Zeichnen nicht verloren.
- Touch kommt über normale LVGL-Events. Langes Berühren wird zu `IN_BACK`.
- `boardRing(0xRRGGBB)` setzt alle fünf LEDs am Rand, `boardSetBrightness(0..100)` das Display.

LVGL ist nicht threadsicher: nur aus `loop()` aufrufen. Netzwerk gehört in einen eigenen Task, der nur Daten bereitstellt (Muster: `referenz/net.cpp`).

## Bauen und Flashen

Versionen, mit denen gebaut wurde: Board-Paket `esp32` 3.3.13, `lvgl` 9.1.0, `GFX Library for Arduino` 1.6.7.

```sh
arduino-cli config init
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.13
arduino-cli lib install "lvgl@9.1.0" "GFX Library for Arduino@1.6.7"
cp setup/lv_conf.h "$(arduino-cli config get directories.user)/libraries/"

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

- Der Treiber lief im Vorgängerprojekt auf dem echten Gerät. Für dieses Paket wurde er auf das 1.28" gekürzt.
- Dieses Paket ist mit den oben genannten Versionen fehlerfrei kompiliert (30.12.2026, 578 KB, 18 % des Programmspeichers), aber noch nicht auf ein Gerät geflasht.
- Nicht am Gerät geprüft: externer Taster an GPIO 44 (laut Schaltplan richtig), I2C-Stecker, GPIO 4 und 12.

Erster Schritt: `firmware/Knob` flashen. Drehen ändert den Wert, Drücken schaltet die LED-Farbe, Tippen zeigt die Koordinaten, langes Drücken setzt zurück.

## Regeln

- Arduino-Paket 3.x verwenden. Der Code nutzt `ledcAttach` und die neue RMT-Schnittstelle, die es in 2.x nicht gibt.
- LVGL-9-Schnittstelle verwenden. Viele Beispiele im Netz sind für LVGL 8 und passen nicht.
- Schriften `font_ui_*` statt `lv_font_montserrat_*` nehmen, sonst fehlen Umlaute. `font_ui_66` enthält nur Ziffern, Leerzeichen, `%` und `:`.
- Zugangsdaten nicht einchecken.
