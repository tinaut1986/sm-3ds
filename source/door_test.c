#include "door_test.h"
#include "build_config.h"

#if DEBUG_TOOLS
#include <3ds.h>
#include <malloc.h>
#include <stdio.h>

#include "src/types.h"
#include "src/funcs.h"
#include "src/variables.h"
#include "src/ida_types.h"

#include "debug_tools.h"
#include "sm_map.h"
#include "sm_warp.h"

enum { kSounds, kFadeOut, kAlign, kLoad, kMusic, kFadeIn, kOther, kPhases };
enum { kStuckFrames = 900, kTourStuckFrames = 420 };   // the loop gives up when no door opens in 15 s (7 s in a tour)

static bool g_in_door;
static unsigned g_frames[kPhases], g_total, g_count;
static uint16_t g_from;
static u64 g_start, g_last, g_longest;
static char g_line[240] = "no door yet";

static volatile int g_left;
static volatile bool g_right;
static int g_since, g_still, g_jump;   // frames since the last door, without moving, and left of the jump over a step

static volatile int g_tour;
static int g_stop, g_settle = -1;   // rooms tried so far; frames of gameplay since the warp

// The next room with a door on a side wall, far from the last one in the list so that the areas alternate.
static void NextStop(void) {
  int rooms;
  const SmRoom *r = SmMap_Rooms(&rooms);
  for (int tries = 0; tries < rooms; tries++) {
    g_stop++;
    const SmRoom *room = &r[(unsigned)g_stop * 101 % (unsigned)rooms];   // 101: prime, so every room comes up
    const int doors = SmWarp_DoorCount(room), which = doors ? g_stop / rooms % doors : 0;
    SmWarpDoorMark mark;
    if (room->area > 4 || !doors || !SmWarp_DoorOnMap(room, which, &mark) || mark.side > 1) continue;
    if (SmWarp_ToRoom(room, which) != kWarp_Ok) return;   // not now: the next frame tries the one after
    g_tour--;
    g_settle = 0;
    g_right = mark.side == 1;
    return;
  }
  g_tour = 0;
}

static void Tour(void) {
  if (g_tour <= 0 && g_settle < 0) return;
  samus_health = samus_max_health = 1499;   // she died in one room with a tank and a bit; a loaded state brings her own back
  if (g_left > 0) return;
  if (g_settle < 0) {
    NextStop();
  } else if (SmWarp_Ready() && ++g_settle > 120) {   // there, and the controls are back
    g_settle = -1;
    g_since = g_still = g_jump = 0;
    g_left = 2;
  }
}

static int Phase(void) {
  switch (door_transition_function | 0x820000) {
  case fnDoorTransitionFunction_WaitForSoundsToFinish: return kSounds;
  case fnDoorTransitionFunction_FadeOutScreen: return kFadeOut;
  case fnDoorTransitionFunction_ScrollScreenToAlignment: return kAlign;
  case fnDoorTransitionFunction_LoadMoreThings_Async: return kLoad;
  case fnDoorTransition_WaitForMusicToClear: return kMusic;
  case fnDoorTransition_FadeInScreenAndFinish: return kFadeIn;
  default: return kOther;
  }
}

static bool InDoor(void) { return game_state >= kGameState_9_HitDoorBlock && game_state <= kGameState_11_LoadingNextRoom; }

void DoorTest_BeforeFrame(void) {
  if (!InDoor()) return;
  const u64 now = svcGetSystemTick();
  if (!g_in_door) {
    g_in_door = true;
    g_total = 0;
    for (int i = 0; i < kPhases; i++) g_frames[i] = 0;
    g_from = room_ptr;
    g_start = g_last = now;
    g_longest = 0;
  }
  if (now - g_last > g_longest) g_longest = now - g_last;
  g_last = now;
  g_total++;
  g_frames[game_state == kGameState_11_LoadingNextRoom ? Phase() : kOther]++;
}

void DoorTest_AfterFrame(void) {
  Tour();
  if (g_left > 0 && ++g_since > (g_tour > 0 ? kTourStuckFrames : kStuckFrames)) {
    Debug_Log("door loop: stuck in room %04X at %u,%u with %d left", (unsigned)room_ptr, (unsigned)samus_x_pos, (unsigned)samus_y_pos, g_left);
    g_left = 0;
  }
  static uint16_t last_x;
  g_still = samus_x_pos == last_x ? g_still + 1 : 0;
  last_x = samus_x_pos;
  if (g_jump > 0) g_jump--;
  else if (g_still >= 30) g_jump = 24, g_still = 0;
  if (!g_in_door || InDoor()) return;
  g_in_door = false;
  if (game_state != kGameState_8_MainGameplay) return;   // a reset or a loaded state
  const double ms = 1000.0 / SYSCLOCK_ARM11;
  g_count++;
  snprintf(g_line, sizeof(g_line), "door %u: %04X -> %04X | %u frames, %.0f ms, longest %.1f ms | sounds %u, fade out %u, align %u, "
           "load+scroll %u, music %u, fade in %u, other %u | heap free %lu KB, linear free %lu KB",
           g_count, (unsigned)g_from, (unsigned)room_ptr, g_total, (double)(svcGetSystemTick() - g_start) * ms, (double)g_longest * ms,
           g_frames[kSounds], g_frames[kFadeOut], g_frames[kAlign], g_frames[kLoad], g_frames[kMusic], g_frames[kFadeIn], g_frames[kOther],
           (unsigned long)(mallinfo().fordblks >> 10), (unsigned long)(linearSpaceFree() >> 10));
  Debug_Log("%s", g_line);
  if (g_left > 0) {
    g_left--;
    g_right = !g_right;
    g_since = g_still = g_jump = 0;
  }
}

void DoorTest_Loop(int n, bool right) {
  g_right = right;
  g_since = 0;
  g_left = n;
}

void DoorTest_Tour(int n, unsigned first_room) {
  int rooms;
  const SmRoom *r = SmMap_Rooms(&rooms);
  for (int i = 0; first_room && i < rooms; i++)   // the tour starts at this room
    if (r[(unsigned)i * 101 % (unsigned)rooms].header == first_room) g_stop = i - 1;
  g_left = 0;
  g_settle = -1;
  g_tour = n;
}

uint32_t DoorTest_Keys(void) {
  if (g_left <= 0) return 0;
  // Towards the door, with a shot every 16 frames to open it and a jump when a step stops her (MODERN controls' buttons).
  return (g_right ? KEY_DRIGHT : KEY_DLEFT) | (g_since % 16 < 3 ? KEY_X : 0) | (g_jump > 0 ? KEY_A : 0);
}

void DoorTest_Status(char *out, unsigned cap) { snprintf(out, cap, "left=%d tour=%d %s", g_left, g_tour, g_line); }
#else   // debug_link.c is in every build
#include "door_test.h"
void DoorTest_Loop(int n, bool right) { (void)n; (void)right; }
void DoorTest_Tour(int n, unsigned first_room) { (void)n; (void)first_room; }
void DoorTest_Status(char *out, unsigned cap) { if (cap) out[0] = 0; }
uint32_t DoorTest_Keys(void) { return 0; }
#endif
