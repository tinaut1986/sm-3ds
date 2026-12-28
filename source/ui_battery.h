// The battery at the right end of the tab bar: its charge in percent inside it, and electricity while it charges.
#pragma once

#include "battery.h"
#include "ui_draw.h"

enum { kBatteryX = 292, kBatteryY = 7, kBatteryW = 23, kBatteryH = 13 };   // the shell; its tip is 2 px more
// All a charging battery touches: the shell and its sparks. Nothing else may be drawn there.
static const Rect kBatteryRect = { 288, 3, 32, 20 };

// Which step of its round a charging battery is at (now in ms); -1 when it is not charging.
int UiBattery_Step(const BatteryState *b, bool known, uint64_t now);
// Draws it over the bar's own colour.
void UiBattery_Draw(Surface s, const BatteryState *b, bool known, int step);
