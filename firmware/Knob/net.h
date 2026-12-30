#pragma once
#include <string>

// WLAN, Supabase und Fotos in einem eigenen Task. Alle Funktionen aus loop() aufrufen.

void netBegin();                 // laedt auch die gespeicherten Einstellungen
bool netPoll();                  // uebernimmt Neues in model, true = neu zeichnen
void netPortal(bool on);         // Einrichtungsnetz "MalinRafael-Knob" auf/zu
void netSetDone(const std::string &id, bool done);
void netSeen(const std::string &id);   // Nachricht als gelesen melden
void netLoadGif(const std::string &id, const std::string &link);   // Ergebnis kommt in model.views
bool pinNeeded();                // Code vor dem Benutzerwechsel, steht in secrets.h
bool pinCorrect(const std::string &pin);
void settingsSave();
