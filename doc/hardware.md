# Hardware CrowPanel 1.28" (DHE38128D)

Quellen: Elecrows Schaltplan V1.0, Elecrows Beispielcode (Stand 22.12.2026) und der Treiber in `firmware/Knob/board.cpp`.

## Eckdaten

| | |
|---|---|
| Chip | ESP32-S3R8, 2 Kerne, bis 240 MHz, 16 MB Flash, 8 MB PSRAM (OPI) |
| Funk | WLAN nur 2,4 GHz, Bluetooth LE 5.0 |
| Display | rund, IPS, 240×240, GC9A01 über SPI |
| Touch | CST816D über I2C, Adresse 0x15 |
| Bedienung | Drehring, Druckknopf, Touch |
| LEDs | 5 × WS2812 am Rand, dazu eine grüne Betriebs-LED |
| Versorgung | 5 V, 1 A |
| Maße | 48 × 48 × 33 mm, 50 g |
| Betrieb | -20 bis 65 °C |

## Pins

| Funktion | GPIO | Hinweis |
|---|---|---|
| Strom Display und Touch | 1 | HIGH = an, zuerst setzen |
| 5 V an UART- und I2C-Stecker | 2 | HIGH = an |
| Display SCLK / MOSI / DC / CS / RST | 10 / 11 / 3 / 9 / 14 | SPI, 80 MHz, kein MISO |
| Hintergrundbeleuchtung | 46 | PWM, 5 kHz, 8 Bit |
| Touch SDA / SCL / RST / INT | 6 / 7 / 13 / 5 | INT wird vom Treiber nicht benutzt |
| Drehring A / B | 45 / 42 | Pull-ups auf der Platine |
| Druckknopf | 41 | LOW = gedrückt |
| LEDs am Rand | 48 | 5 × WS2812, Reihenfolge GRB |
| Betriebs-LED | 40 | LOW = an |
| I2C extern SDA / SCL | 38 / 39 | |
| UART TX / RX | 43 / 44 | |
| USB D- / D+ | 19 / 20 | direkt am Chip |
| BOOT-Taste | 0 | |
| Frei | 4, 12 | nur am FPC-Stecker und als Testpunkte, 3,3 V |

## Stecker (laut Schaltplan)

Die drei 4-poligen Buchsen haben 1,25 mm Raster (ZX-MX 1.25-4P) und sehen gleich aus. Pin 1 vor dem Anstecken nachmessen: Die Belegung kommt aus dem Schaltplan, nicht vom Gerät.

| Pin | UART | I2C | USB / Strom |
|---|---|---|---|
| 1 | RX (GPIO 44) | SCL (GPIO 39) | 5 V Eingang |
| 2 | TX (GPIO 43) | SDA (GPIO 38) | D- |
| 3 | 5 V Ausgang | 5 V Ausgang | D+ |
| 4 | GND | GND | GND |

FPC, 12-polig, 0,5 mm Raster:

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1, 2 | 5 V | 7 | SCL (GPIO 39) |
| 3 | GPIO 4 | 8 | SDA (GPIO 38) |
| 4 | GPIO 12 | 9 | USB D- |
| 5 | RX (GPIO 44) | 10 | USB D+ |
| 6 | TX (GPIO 43) | 11, 12 | GND |

**Die UART- und I2C-Stecker arbeiten mit 5-V-Pegel** (Pegelwandler, Pull-ups 10 kΩ auf 5 V). Bauteile, die nur 3,3 V vertragen, nicht direkt anschließen.

Externer Taster: zwischen UART Pin 1 (RX) und Pin 4 (GND). Der Pull-up ist auf der Platine.

## Startreihenfolge

1. GPIO 1 auf HIGH, sonst bleibt das Display dunkel und der Touch antwortet nicht. GPIO 2 auf HIGH, wenn an den Steckern 5 V gebraucht werden.
2. Touch zurücksetzen: GPIO 13 für 20 ms LOW, dann HIGH, 100 ms warten.
3. I2C auf 6/7 starten. Register `0xFE` mit `0xFF` beschreiben, sonst schläft der Touch-Chip ein und antwortet nicht mehr.
4. Display starten (IPS, Farben invertiert).
5. LVGL starten, zuletzt die Hintergrundbeleuchtung einschalten.

Touch lesen: ab Register `0x02` fünf Bytes: Anzahl Finger, X high (untere 4 Bit), X low, Y high (untere 4 Bit), Y low.

## Stolperfallen

- **Drehring:** vier Flanken je Rastung, einzelne gehen durch Prellen verloren. Deshalb zählt ein Schritt erst beim Einrasten. Per Interrupt auf beiden Pins lesen, Abfragen in `loop()` verliert Schritte.
- **Druckknopf:** in eigenem Task abfragen, sonst gehen kurze Klicks beim Zeichnen verloren.
- **Zeichenpuffer:** 40 Zeilen im internen Speicher, nicht im PSRAM. Große Bilder dagegen ins PSRAM.
- **USB CDC On Boot** eingeschaltet lassen. Sonst belegt `Serial` GPIO 43 und 44, und der externe Taster stört.
- **LEDs am Rand** sind sehr hell. `boardRing()` dimmt auf ein Viertel.
- **GPIO 0, 3, 45 und 46** bestimmen beim Einschalten den Startmodus. Nichts Zusätzliches anschließen.
- **I2C extern:** `Wire` gehört dem Touch. Für den Stecker `Wire1.begin(38, 39)` verwenden.
- **Rand:** Das Bild ist rund, in den Ecken ist nichts zu sehen. Text oben und unten schmal halten.
- **Elecrows Anleitungen widersprechen sich:** Ältere Texte nennen Arduino-Paket 2.0.14 und LVGL 8.3.11, die aktuellen Beispiele 3.3.8 und LVGL 9.1.0.

## Links

- Produkt: https://www.elecrow.com/crowpanel-1-28inch-hmi-esp32-rotary-display-240-240-ips-round-touch-knob-screen.html
- Wiki: https://www.elecrow.com/wiki/CrowPanel_1.28inch-HMI_ESP32_Rotary_Display.html
- GitHub (Beispiele, Schaltplan, 3D-Dateien, Werksfirmware): https://github.com/Elecrow-RD/CrowPanel-1.28inch-HMI-ESP32-Rotary-Display-240-240-IPS-Round-Touch-Knob-Screen

Zurück auf Werkszustand: im GitHub-Repo `factory_firmware/1.28 firmware/RotaryScreen_1_28.ino.merged.bin` an Adresse `0x0` flashen.
