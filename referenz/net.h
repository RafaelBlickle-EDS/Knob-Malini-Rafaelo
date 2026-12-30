#pragma once
#include "knob_protocol.h"

// WLAN, Koppeln und Abfrage. Laeuft in einem eigenen Task, die Oberflaeche fragt nur den Stand ab.

enum NetWifi { NET_OFFLINE, NET_PORTAL, NET_CONNECTING, NET_ONLINE };
enum NetPair { PAIR_IDLE, PAIR_BUSY, PAIR_OK, PAIR_INVALID, PAIR_TOO_MANY, PAIR_NO_WIFI, PAIR_ERROR };

struct NetStatus {
  NetWifi wifi = NET_OFFLINE;
  NetPair pair = PAIR_IDLE;
  bool paired = false;
  bool syncFailed = false;     // letzte Abfrage fehlgeschlagen, alte Werte bleiben stehen
  bool portalFailed = false;   // Zugangsdaten aus dem Portal haben nicht funktioniert
  char ssid[33] = "";
  char name[64] = "";
  KnobData data;
};

void netBegin();
uint32_t netVersion();                 // aendert sich bei jeder Aenderung des Stands
void netStatus(NetStatus &out);
void netPortal(bool on);               // Einrichtungsnetz "Simplex-Gadget" auf/zu
void netPair(const char *code);        // 6 Ziffern, Ergebnis in NetStatus::pair
void netSetBrightness(int percent);    // am Geraet geaendert, geht an Simplex Web
void netSetLedMode(int mode);
