// The few pieces of libctru the shared frontend (source/) uses, for the PS Vita build.
// source/ctru_vita.c, ndsp_vita.c, httpc_vita.c and vita_frontend.c implement them on the
// Vita's own system calls. Only what source/ calls is here, with libctru's meaning.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include <malloc.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef volatile u8 vu8;
typedef volatile u32 vu32;
typedef s32 Result;
typedef u32 Handle;

#define BIT(n) (1U << (n))
#define U64_MAX UINT64_MAX
#define R_SUCCEEDED(r) ((r) >= 0)
#define R_FAILED(r) ((r) < 0)

// ---- Time: a tick is a microsecond ---------------------------------------------------------
#define SYSCLOCK_ARM11 1000000
#define CPU_TICKS_PER_MSEC 1000.0
u64 svcGetSystemTick(void);
u64 osGetTime(void);
// The 3DS's time() is the console's local time, so the shared code shows it with gmtime. Here time() is UTC.
struct tm *Vita_ClockTime(const time_t *t);
#define gmtime(t) Vita_ClockTime(t)   // milliseconds
void svcSleepThread(s64 ns);

// ---- Threads -------------------------------------------------------------------------------
typedef struct CtruThread *Thread;
typedef void (*ThreadFunc)(void *);
#define CUR_THREAD_HANDLE 0xFFFF8000
#define CUR_PROCESS_HANDLE 0xFFFF8001
// `prio` is the 3DS's (0x30 the main thread's, lower runs first); `core` 1 is the second core,
// any other value the third one: the game's thread has the first to itself.
Thread threadCreate(ThreadFunc entry, void *arg, size_t stack, int prio, int core, bool detached);
Result threadJoin(Thread t, u64 timeout_ns);
void threadFree(Thread t);
Result svcGetThreadPriority(s32 *out, Handle thread);

typedef struct { int32_t uid; } LightLock;   // both locks: a recursive kernel mutex
typedef LightLock RecursiveLock;
#define LIGHTLOCK_UNLOCKED { 0 }   // created by the first Lock
void LightLock_Init(LightLock *l);
void LightLock_Lock(LightLock *l);
void LightLock_Unlock(LightLock *l);
#define RecursiveLock_Init LightLock_Init
#define RecursiveLock_Lock LightLock_Lock
#define RecursiveLock_Unlock LightLock_Unlock

typedef enum { RESET_ONESHOT, RESET_STICKY } ResetType;
typedef struct { int32_t uid; ResetType type; } LightEvent;
void LightEvent_Init(LightEvent *e, ResetType type);
void LightEvent_Signal(LightEvent *e);
void LightEvent_Clear(LightEvent *e);
void LightEvent_Wait(LightEvent *e);
int LightEvent_WaitTimeout(LightEvent *e, s64 ns);   // non-zero: timed out

// ---- Memory --------------------------------------------------------------------------------
void *linearAlloc(size_t size);
void linearFree(void *p);
static inline u32 linearSpaceFree(void) { return 0; }
static inline Result svcFlushProcessDataCache(Handle p, u32 addr, u32 size) { (void)p, (void)addr, (void)size; return 0; }

// ---- The screens: vita_frontend.c shows them ------------------------------------------------
typedef enum { GFX_TOP, GFX_BOTTOM } gfxScreen_t;
typedef enum { GFX_LEFT, GFX_RIGHT } gfx3dSide_t;
enum { GSP_BGR8_OES = 1 };
static inline void gfxInit(int top, int bottom, bool vram) { (void)top, (void)bottom, (void)vram; }
static inline void gfxExit(void) {}
static inline bool gfxIs3D(void) { return false; }
static inline void gfxSet3D(bool on) { (void)on; }
static inline void gfxFlushBuffers(void) {}
void gfxSwapBuffers(void);
void gfxScreenSwapBuffers(gfxScreen_t screen, bool stereo);
static inline float osGet3DSliderState(void) { return 0.0f; }
static inline void osSetSpeedupEnable(bool on) { (void)on; }
void gspWaitForVBlank(void);

// ---- Input ----------------------------------------------------------------------------------
enum {
  KEY_A = BIT(0), KEY_B = BIT(1), KEY_SELECT = BIT(2), KEY_START = BIT(3), KEY_DRIGHT = BIT(4), KEY_DLEFT = BIT(5),
  KEY_DUP = BIT(6), KEY_DDOWN = BIT(7), KEY_R = BIT(8), KEY_L = BIT(9), KEY_X = BIT(10), KEY_Y = BIT(11),
  KEY_ZL = BIT(14), KEY_ZR = BIT(15),
};
typedef struct { u16 px, py; } touchPosition;
typedef struct { s16 dx, dy; } circlePosition;
static inline Result hidInit(void) { return 0; }
static inline void hidExit(void) {}
void hidScanInput(void);
u32 hidKeysDown(void);
u32 hidKeysUp(void);
u32 hidKeysHeld(void);
void hidTouchRead(touchPosition *pos);   // on the open overlay, in its 320x240; else 0, 0
void hidCircleRead(circlePosition *pos);

// ---- System ---------------------------------------------------------------------------------
static inline bool aptMainLoop(void) { return true; }   // the system suspends and closes the app by itself
static inline void aptSetChainloaderToSelf(void) {}
static inline Result APT_CheckNew3DS(bool *out) { *out = false; return 0; }
static inline Result APT_SetAppCpuTimeLimit(u32 percent) { (void)percent; return 0; }
static inline Result APT_GetAppCpuTimeLimit(u32 *percent) { *percent = 100; return 0; }
static inline Result romfsInit(void) { return 0; }
static inline Result romfsExit(void) { return 0; }
u8 osGetWifiStrength(void);   // 0..3

static inline Result ptmuInit(void) { return 0; }
static inline void ptmuExit(void) {}
static inline Result mcuHwcInit(void) { return 0; }
static inline void mcuHwcExit(void) {}
Result PTMU_GetBatteryLevel(u8 *level);   // 0..5
Result PTMU_GetBatteryChargeState(u8 *charging);
Result MCUHWC_GetBatteryLevel(u8 *percent);

typedef enum {
  CFG_LANGUAGE_JP, CFG_LANGUAGE_EN, CFG_LANGUAGE_FR, CFG_LANGUAGE_DE, CFG_LANGUAGE_IT, CFG_LANGUAGE_ES,
  CFG_LANGUAGE_ZH, CFG_LANGUAGE_KO, CFG_LANGUAGE_NL, CFG_LANGUAGE_PT, CFG_LANGUAGE_RU, CFG_LANGUAGE_TW,
} CFG_Language;
static inline Result cfguInit(void) { return 0; }
static inline void cfguExit(void) {}
Result CFGU_GetSystemLanguage(u8 *language);

typedef struct { u32 sectorSize, clusterSize, totalClusters, freeClusters; } FS_ArchiveResource;
enum { SYSTEM_MEDIATYPE_SD = 1 };
Result FSUSER_GetArchiveResource(FS_ArchiveResource *out, int media);

// ---- The system keyboard --------------------------------------------------------------------
typedef struct { char hint[96], initial[96]; bool password; } SwkbdState;
typedef enum { SWKBD_TYPE_NORMAL } SwkbdType;
typedef enum { SWKBD_BUTTON_NONE, SWKBD_BUTTON_LEFT, SWKBD_BUTTON_RIGHT } SwkbdButton;
#define SWKBD_BUTTON_CONFIRM SWKBD_BUTTON_RIGHT
enum { SWKBD_PASSWORD_HIDE_DELAY = 2 };
void swkbdInit(SwkbdState *kb, SwkbdType type, int buttons, int max_len);
void swkbdSetHintText(SwkbdState *kb, const char *text);
void swkbdSetInitialText(SwkbdState *kb, const char *text);
void swkbdSetPasswordMode(SwkbdState *kb, int mode);
SwkbdButton swkbdInputText(SwkbdState *kb, char *buf, size_t size);

// ---- NDSP: ndsp_vita.c ----------------------------------------------------------------------
enum { NDSP_WBUF_FREE, NDSP_WBUF_QUEUED, NDSP_WBUF_PLAYING, NDSP_WBUF_DONE };
enum { NDSP_INTERP_LINEAR = 1, NDSP_FORMAT_STEREO_PCM16 = 6 };
typedef struct ndspWaveBuf {
  const void *data_vaddr;
  u32 nsamples;
  bool looping;
  volatile u8 status;
  struct ndspWaveBuf *next;
} ndspWaveBuf;
typedef void (*ndspCallback)(void *);
Result ndspInit(void);
void ndspExit(void);
void ndspSetCallback(ndspCallback cb, void *arg);
void ndspChnReset(int ch);
static inline void ndspChnSetInterp(int ch, int type) { (void)ch, (void)type; }
static inline void ndspChnSetFormat(int ch, u16 format) { (void)ch, (void)format; }
void ndspChnSetRate(int ch, float rate);
void ndspChnSetMix(int ch, float mix[12]);
void ndspChnSetPaused(int ch, bool paused);
void ndspChnWaveBufAdd(int ch, ndspWaveBuf *buf);
void ndspChnWaveBufClear(int ch);
static inline Result DSP_FlushDataCache(const void *p, u32 size) { (void)p, (void)size; return 0; }
typedef enum { DSPHOOK_ONCANCEL = 2 } DSP_HookType;
typedef struct { int unused; } dspHookCookie;
static inline void dspHook(dspHookCookie *c, void (*fn)(DSP_HookType)) { (void)c, (void)fn; }
static inline void dspUnhook(dspHookCookie *c) { (void)c; }

// ---- HTTP: httpc_vita.c (libcurl) -----------------------------------------------------------
typedef struct { void *impl; } httpcContext;
typedef enum { HTTPC_METHOD_GET = 1, HTTPC_METHOD_POST = 2 } HTTPC_RequestMethod;
enum { SSLCOPT_DisableVerify = 1 << 9, HTTPC_KEEPALIVE_DISABLED = 0 };
#define HTTPC_RESULTCODE_DOWNLOADPENDING 0xd840a02b
Result httpcInit(u32 shared_mem);
void httpcExit(void);
Result httpcOpenContext(httpcContext *ctx, HTTPC_RequestMethod method, const char *url, u32 use_proxy);
Result httpcCloseContext(httpcContext *ctx);
static inline Result httpcSetSSLOpt(httpcContext *ctx, u32 options) { (void)ctx, (void)options; return 0; }
static inline Result httpcSetKeepAlive(httpcContext *ctx, int option) { (void)ctx, (void)option; return 0; }
Result httpcAddRequestHeaderField(httpcContext *ctx, const char *name, const char *value);
Result httpcAddPostDataRaw(httpcContext *ctx, const u32 *data, u32 size);
Result httpcBeginRequest(httpcContext *ctx);
Result httpcGetResponseStatusCodeTimeout(httpcContext *ctx, u32 *status, u64 timeout_ns);
Result httpcDownloadData(httpcContext *ctx, u8 *buf, u32 size, u32 *got);
