// "Unsere Liste" auf dem Elecrow CrowPanel 1.28". Board-Einstellungen und Flashen: siehe CLAUDE.md
#include "board.h"
#include "model.h"
#include "net.h"
#include "ui.h"
#include <lvgl.h>

void setup() {
  Serial.begin(115200);
  boardInit();
  netBegin();
  boardSetBrightness(settings.brightness);
  uiInit();
}

void loop() {
  for (InputEvent e = boardPoll(); e != IN_NONE; e = boardPoll()) uiInput(e);
  if (netPoll()) uiRefresh();
  lv_timer_handler();
  delay(5);
}
