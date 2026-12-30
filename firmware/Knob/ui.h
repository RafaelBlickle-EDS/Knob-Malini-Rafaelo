#pragma once
#include "board.h"

void uiInit();                 // nach boardInit()
void uiInput(InputEvent e);
void uiRefresh();              // nach Aenderungen an model neu zeichnen
