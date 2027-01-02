// libctru's threads, clock, battery and the like on the PS Vita (include/3ds.h).
#include <3ds.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <psp2/appmgr.h>
#include <psp2/apputil.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <psp2/sysmodule.h>
#include <psp2/system_param.h>

#include "vita_support.h"

// newlib's heap (the default is 32 MB). param.sfo's ATTRIBUTE2=12 gives the app the memory.
int _newlib_heap_size_user = 160 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 1024 * 1024;

void Vita_Init(void) {
  scePowerSetArmClockFrequency(444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(222);
  scePowerSetGpuXbarClockFrequency(166);
  // The game's thread alone on the first core; the sound and the rest go to the others (threadCreate).
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0);
  mkdir("ux0:data", 0777);
  mkdir(VITA_DATA_DIR, 0777);
  FILE *log = fopen(VITA_LOG_FILE, "w");   // emptied; then both streams append to it
  if (log) fclose(log);
  if (freopen(VITA_LOG_FILE, "a", stdout)) setvbuf(stdout, NULL, _IOLBF, 0);
  if (freopen(VITA_LOG_FILE, "a", stderr)) setvbuf(stderr, NULL, _IONBF, 0);
}

// ---- Time -----------------------------------------------------------------------------------

u64 svcGetSystemTick(void) { return sceKernelGetProcessTimeWide(); }
// Starts well above zero: the callers take 0 as "never".
u64 osGetTime(void) { return sceKernelGetProcessTimeWide() / 1000 + 1000000; }
struct tm *Vita_ClockTime(const time_t *t) {
  static bool known;
  static time_t offset;
  if (!known) {
    SceRtcTick utc, local;
    known = true;
    if (sceRtcGetCurrentTick(&utc) >= 0 && sceRtcConvertUtcToLocalTime(&utc, &local) >= 0)
      offset = (time_t)((int64_t)(local.tick - utc.tick) / 1000000);
  }
  const time_t shown = *t + offset;
  return (gmtime)(&shown);
}
void svcSleepThread(s64 ns) { sceKernelDelayThread(ns < 1000 ? 1 : (SceUInt)(ns / 1000)); }

// ---- Threads --------------------------------------------------------------------------------

struct CtruThread { ThreadFunc entry; void *arg; SceUID uid; bool detached; };

static int ThreadMain(SceSize size, void *argp) {
  (void)size;
  struct CtruThread *t = *(struct CtruThread **)argp;
  const bool detached = t->detached;
  t->entry(t->arg);
  if (detached) free(t);
  return detached ? sceKernelExitDeleteThread(0) : 0;
}

Thread threadCreate(ThreadFunc entry, void *arg, size_t stack, int prio, int core, bool detached) {
  struct CtruThread *t = (struct CtruThread *)calloc(1, sizeof(*t));
  if (!t) return NULL;
  t->entry = entry, t->arg = arg, t->detached = detached;
  int p = 160 + (prio - 0x30);   // 160: the Vita's default priority
  p = p < 64 ? 64 : p > 191 ? 191 : p;
  // newlib and the system's calls need more stack than the 3DS's do.
  const size_t size = (stack < 64 * 1024 ? 64 * 1024 : stack * 2 + 0xFFF) & ~(size_t)0xFFF;
  t->uid = sceKernelCreateThread("sm_thread", ThreadMain, p, size, 0,
                                 core == 1 ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2, NULL);
  if (t->uid < 0 || sceKernelStartThread(t->uid, sizeof(t), &t) < 0) {
    if (t->uid >= 0) sceKernelDeleteThread(t->uid);
    free(t);
    return NULL;
  }
  return t;
}

Result threadJoin(Thread t, u64 timeout_ns) {
  SceUInt us = timeout_ns / 1000 > 0x7FFFFFFF ? 0x7FFFFFFF : (SceUInt)(timeout_ns / 1000);
  return sceKernelWaitThreadEnd(t->uid, NULL, timeout_ns == U64_MAX ? NULL : &us);
}

void threadFree(Thread t) {
  if (!t) return;
  sceKernelDeleteThread(t->uid);
  free(t);
}

Result svcGetThreadPriority(s32 *out, Handle thread) {
  (void)thread;
  *out = 0x30;
  return 0;
}

void LightLock_Init(LightLock *l) { l->uid = sceKernelCreateMutex("sm_lock", SCE_KERNEL_MUTEX_ATTR_RECURSIVE, 0, NULL); }
void LightLock_Lock(LightLock *l) {
  if (!l->uid) LightLock_Init(l);
  sceKernelLockMutex(l->uid, 1, NULL);
}
void LightLock_Unlock(LightLock *l) { sceKernelUnlockMutex(l->uid, 1); }

void LightEvent_Init(LightEvent *e, ResetType type) {
  e->type = type;
  e->uid = sceKernelCreateEventFlag("sm_event", SCE_EVENT_WAITMULTIPLE, 0, NULL);
}
void LightEvent_Signal(LightEvent *e) { sceKernelSetEventFlag(e->uid, 1); }
void LightEvent_Clear(LightEvent *e) { sceKernelClearEventFlag(e->uid, ~1u); }

static int WaitEvent(LightEvent *e, SceUInt *us) {
  const int mode = SCE_EVENT_WAITOR | (e->type == RESET_ONESHOT ? SCE_EVENT_WAITCLEAR_PAT : 0);
  return sceKernelWaitEventFlag(e->uid, 1, mode, NULL, us);
}
void LightEvent_Wait(LightEvent *e) { WaitEvent(e, NULL); }
int LightEvent_WaitTimeout(LightEvent *e, s64 ns) {
  SceUInt us = ns < 1000 ? 1 : (SceUInt)(ns / 1000);
  return WaitEvent(e, &us) < 0;
}

void *linearAlloc(size_t size) { return memalign(64, size); }
void linearFree(void *p) { free(p); }

void gspWaitForVBlank(void) { sceDisplayWaitVblankStart(); }

// ---- System ---------------------------------------------------------------------------------

Result PTMU_GetBatteryLevel(u8 *level) {
  const int p = scePowerGetBatteryLifePercent();
  if (p < 0) return -1;
  *level = (u8)((p + 19) / 20);
  return 0;
}
Result PTMU_GetBatteryChargeState(u8 *charging) {
  *charging = scePowerIsBatteryCharging() > 0;
  return 0;
}
Result MCUHWC_GetBatteryLevel(u8 *percent) {
  const int p = scePowerGetBatteryLifePercent();
  if (p < 0) return -1;
  *percent = (u8)p;
  return 0;
}

Result CFGU_GetSystemLanguage(u8 *language) {
  static const struct { int vita; u8 ctr; } kMap[] = {
    { SCE_SYSTEM_PARAM_LANG_JAPANESE, CFG_LANGUAGE_JP }, { SCE_SYSTEM_PARAM_LANG_FRENCH, CFG_LANGUAGE_FR },
    { SCE_SYSTEM_PARAM_LANG_SPANISH, CFG_LANGUAGE_ES }, { SCE_SYSTEM_PARAM_LANG_GERMAN, CFG_LANGUAGE_DE },
    { SCE_SYSTEM_PARAM_LANG_ITALIAN, CFG_LANGUAGE_IT }, { SCE_SYSTEM_PARAM_LANG_DUTCH, CFG_LANGUAGE_NL },
    { SCE_SYSTEM_PARAM_LANG_PORTUGUESE_PT, CFG_LANGUAGE_PT }, { SCE_SYSTEM_PARAM_LANG_PORTUGUESE_BR, CFG_LANGUAGE_PT },
    { SCE_SYSTEM_PARAM_LANG_RUSSIAN, CFG_LANGUAGE_RU }, { SCE_SYSTEM_PARAM_LANG_KOREAN, CFG_LANGUAGE_KO },
    { SCE_SYSTEM_PARAM_LANG_CHINESE_S, CFG_LANGUAGE_ZH }, { SCE_SYSTEM_PARAM_LANG_CHINESE_T, CFG_LANGUAGE_TW },
  };
  SceAppUtilInitParam init;
  SceAppUtilBootParam boot;
  memset(&init, 0, sizeof(init));
  memset(&boot, 0, sizeof(boot));
  sceAppUtilInit(&init, &boot);
  int lang = -1;
  *language = CFG_LANGUAGE_EN;
  if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang) < 0) return -1;
  for (size_t i = 0; i < sizeof(kMap) / sizeof(kMap[0]); i++)
    if (kMap[i].vita == lang) *language = kMap[i].ctr;
  return 0;
}

Result FSUSER_GetArchiveResource(FS_ArchiveResource *out, int media) {
  (void)media;
  uint64_t max = 0, left = 0;
  if (sceAppMgrGetDevInfo("ux0:", &max, &left) < 0) return -1;
  *out = (FS_ArchiveResource){ 512, 32768, (u32)(max >> 15), (u32)(left >> 15) };
  return 0;
}

// ---- Network --------------------------------------------------------------------------------

bool Vita_NetStart(void) {
  static int state;   // 0 not tried, 1 up, -1 failed
  if (state) return state > 0;
  static char memory[1024 * 1024] __attribute__((aligned(64)));
  sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
  SceNetInitParam param = { memory, sizeof(memory), 0 };
  const int net = sceNetInit(&param);
  const int ctl = sceNetCtlInit();
  state = (net >= 0 || net == (int)SCE_NET_ERROR_EBUSY) && ctl >= 0 ? 1 : -1;
  if (state < 0) fprintf(stderr, "network: sceNetInit %08x, sceNetCtlInit %08x\n", net, ctl);
  return state > 0;
}

// Asked every frame by the clock line: the signal is read every two seconds.
u8 osGetWifiStrength(void) {
  static u64 next;
  static u8 bars;
  const u64 now = osGetTime();
  if (now < next) return bars;
  next = now + 2000;
  int st = 0;
  SceNetCtlInfo info;
  bars = 0;
  if (!Vita_NetStart() || sceNetCtlInetGetState(&st) < 0 || st != SCE_NETCTL_STATE_CONNECTED) return 0;
  bars = 3;
  if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE, &info) >= 0)
    bars = info.rssi_percentage >= 60 ? 3 : info.rssi_percentage >= 30 ? 2 : 1;
  return bars;
}
