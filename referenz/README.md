# Referenz aus dem Vorgängerprojekt

Zum Nachschlagen, nicht zum direkten Bauen: Es fehlen Grafiken, Konfiguration und die Anbindung an den Server.

| Datei | Brauchbar für |
|---|---|
| `ui_rotary.cpp` | Aufbau einer Oberfläche mit mehreren Bildschirmen: drehen blättert, drücken wählt, lang drücken führt zurück |
| `net.cpp`, `net.h` | WLAN-Einrichtung über das Handy (eigenes Netz mit Anmeldeseite), Zugangsdaten im Flash, HTTPS mit Zertifikatsprüfung, eigener Netz-Task. Serveraufrufe sind projektspezifisch. Am Gerät nicht vollständig getestet |
| `glass.cpp`, `glass.h` | Halbtransparente Flächen mit weichgezeichnetem Hintergrund, braucht eigene Hintergrundbilder |

Das Einrichtungsnetz in `net.cpp` ist offen: Das WLAN-Passwort geht dabei unverschlüsselt vom Handy zum Gerät.
