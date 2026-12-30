#include "battery.h"

#include <3ds.h>

enum { kPeriodMs = 2000 };

static Thread g_thread;
static LightEvent g_stop;
// One word, so a reader never sees half a reading: bit 31 valid, 16 charging, 8..15 level, 0..7 percent (255: unknown).
static volatile u32 g_reading;

static void ReaderMain(void *arg) {
  (void)arg;
  const bool ptm = R_SUCCEEDED(ptmuInit()), hwc = R_SUCCEEDED(mcuHwcInit());
  do {
    u8 level = 0, charging = 0, percent = 0;
    if (ptm && R_SUCCEEDED(PTMU_GetBatteryLevel(&level)) && R_SUCCEEDED(PTMU_GetBatteryChargeState(&charging))) {
      if (!hwc || R_FAILED(MCUHWC_GetBatteryLevel(&percent))) percent = 255;
      else if (percent > 100) percent = 100;
      g_reading = 1u << 31 | (charging != 0) << 16 | (level > 5 ? 5 : level) << 8 | percent;
    }
  } while (LightEvent_WaitTimeout(&g_stop, kPeriodMs * 1000000LL) != 0);
  if (hwc) mcuHwcExit();
  if (ptm) ptmuExit();
}

void Battery_Init(void) {
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  LightEvent_Init(&g_stop, RESET_STICKY);
  // Under the game's thread, on its core: it runs while that one waits for the screen.
  g_thread = threadCreate(ReaderMain, NULL, 4096, prio < 0x3F ? prio + 1 : 0x3F, 0, false);
}

void Battery_Exit(void) {
  if (!g_thread) return;
  LightEvent_Signal(&g_stop);
  threadJoin(g_thread, U64_MAX);
  threadFree(g_thread);
  g_thread = NULL;
}

bool Battery_Get(BatteryState *out) {
#ifdef BATTERY_FAKE   // to see the icon in an emulator (EXTRA_CFLAGS="-DFULL_NATIVE -DBATTERY_FAKE"): 4 s at 72 %, 3 s at 12 %, 12 s charging
  const u32 t = (u32)(osGetTime() % 19000);
  *out = (BatteryState){ .level = 4, .percent = t >= 4000 && t < 7000 ? 12 : 72, .charging = t >= 7000 };
  return true;
#else
  const u32 r = g_reading;
  if (!(r >> 31)) return false;
  out->level = r >> 8 & 0xFF;
  out->percent = (r & 0xFF) == 255 ? -1 : (int)(r & 0xFF);
  out->charging = r >> 16 & 1;
  return true;
#endif
}
