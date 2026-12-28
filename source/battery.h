// The console's battery, read by a thread of its own: the services take several milliseconds to answer on an
// Old 3DS, a late frame each time.
#pragma once

#include <stdbool.h>

typedef struct {
  int level;       // 0..5 (ptm:u)
  int percent;     // 0..100 (mcu::HWC), or -1 where that service cannot be used (a .3dsx, an emulator)
  bool charging;   // false too when plugged in and full
} BatteryState;

void Battery_Init(void);
void Battery_Exit(void);
// False until the first reading, or without ptm:u.
bool Battery_Get(BatteryState *out);
