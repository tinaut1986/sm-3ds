// Host check of the Speed Booster jump with HEAVY PHYSICS: see run.sh.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "src/types.h"
#include "src/sm_rtl.h"
#include "src/sm_cpu_infra.h"
#include "src/config.h"
#include "src/snes/ppu.h"
#include "src/spc_player.h"
#include "src/variables.h"
#include "src/funcs.h"
#include "sm_map.h"
#include "sm_warp.h"
bool g_debug_flag, g_is_turbo, g_want_dump_memmap_flags, g_new_ppu = true, g_other_image;
struct SpcPlayer *g_spc_player;
int g_got_mismatch_count;
extern Snes *g_snes;
static uint8_t px[256 * 4 * 240];
void NORETURN Die(const char *e) { fprintf(stderr, "Die: %s\n", e); _exit(3); }
void Warning(const char *e) {}
void RtlDrawPpuFrame(uint8 *b, size_t p, uint32 f) {}
void RtlApuLock(void) {} void RtlApuUnlock(void) {} void RtlApuQueueLock(void) {} void RtlApuQueueUnlock(void) {}
int SDL_GetKeyFromName(const char *n) { return 0; }

enum { B = 0x01, START = 0x08, LEFT = 0x40, RIGHT = 0x80, A = 0x100 };   // the frontend's pad bits (main.c)
enum { kRoom = 0xAB8F };   // Post Crocomire Jump Room

static void Step(int in) {
  samus_health = 99;
  debug_invincibility = 7;
  g_snes->disableRender = 1;
  RtlRunFrame(in);
  SmWarp_AfterFrame();
}

// Runs left from the corridor's right end for `run` frames, then holds jump too. 1 if Samus gets onto the
// ledge of the left door (block column 9 or less, row 26 or above) or through that door.
static int RunAndJump(int run, int *peak_row) {
  int k, top = 0xffff, reached = 0;
  for (k = 0; k < run; k++) Step(LEFT | B);
  for (k = 0; k < 400; k++) {
    Step(LEFT | B | A);
    if (samus_y_pos < top) top = samus_y_pos;
    if (room_ptr != kRoom) { reached = 1; break; }
    if (samus_x_pos / 16 <= 9 && samus_y_pos / 16 <= 26) reached = 1;
    if (k > 10 && samus_y_dir == 0 && (samus_movement_type == 0 || samus_movement_type == 1)) break;   // landed
  }
  *peak_row = top / 16;
  return reached;
}

int main(int argc, char **argv) {
  ParseConfigFile(NULL);
  Snes *snes = SnesInit(argv[1]);
  g_spc_player = SpcPlayer_Create();
  SpcPlayer_Initialize(g_spc_player);
  PpuBeginDrawing(snes->snes_ppu, px, 256 * 4, 0);
  RtlReadSram();
  for (int i = 0; i < 20000; i++) {
    Step((i % 60 < 6) ? (i % 120 < 60 ? START : A) : 0);
    if (game_state == 8 && i > 100) break;
  }
  for (int i = 0; i < 120; i++) Step(0);
  SmWarp_Init();
  int n;
  const SmRoom *rooms = SmMap_Rooms(&n);
  for (int i = 0; i < n; i++)
    if (rooms[i].header == kRoom) SmWarp_ToRoom(&rooms[i], 0);   // the door above the corridor
  for (int k = 0, s8 = 0; k < 900; k++) {
    Step(0);
    if (game_state == 8) { if (++s8 > 60) break; } else s8 = 0;
  }
  if (room_ptr != kRoom) {
    printf("could not get into room %04X\n", kRoom);
    return 1;
  }
  // What a player has there: Varia, Morph Ball, Bombs, Hi-Jump, Speed Booster, Charge Beam. A power bomb
  // opened the corridor: its power bomb blocks (type C, BTS 9) are gone.
  collected_items = equipped_items = 0x0001 | 0x0004 | 0x1000 | 0x0100 | 0x2000;
  collected_beams |= 0x1000, equipped_beams |= 0x1000;
  for (int i = 0; i < room_width_in_blocks * room_height_in_blocks; i++)
    if ((level_data[i] >> 12) == 0xC && BTS[i] == 0x09) level_data[i] = 0, BTS[i] = 0;
  for (int k = 0; k < 200; k++) Step(RIGHT);   // the corridor's right end
  for (int k = 0; k < 30; k++) Step(0);
  for (int k = 0; k < 4; k++) Step(LEFT);
  RtlSaveLoad(kSaveLoad_Save, 1);
  // Every jump timing from the corridor to past the ramp's edge, 2 frames apart: how many reach the door.
  int reach[2] = { 0, 0 }, peak[2] = { 99, 99 };
  for (int heavy = 0; heavy < 2; heavy++) {
    for (int run = 10; run <= 160; run += 2) {
      fflush(stdout);
      pid_t pid = fork();
      if (pid == 0) {
        alarm(120);
        RtlSaveLoad(kSaveLoad_Load, 1);
        g_rtl_heavy_physics = heavy;
        int row, ok = RunAndJump(run, &row);
        _exit(ok ? 100 + row : 0);
      }
      int st;
      waitpid(pid, &st, 0);
      if (WIFEXITED(st) && WEXITSTATUS(st) >= 100) {
        reach[heavy]++;
        if (WEXITSTATUS(st) - 100 < peak[heavy]) peak[heavy] = WEXITSTATUS(st) - 100;
      }
    }
    printf("%s: %d of 76 jump timings reach the left door's ledge, highest row %d\n",
           heavy ? "heavy physics" : "original", reach[heavy], peak[heavy]);
  }
  // The original reaches it from 11 timings (top at row 14); HEAVY PHYSICS from 10 (row 13), none before
  // its Speed Booster jump was matched to the heavier gravity.
  const bool ok = reach[0] >= 10 && reach[1] >= 9;
  printf(ok ? "speed_jump_test: OK\n" : "speed_jump_test: FAILED (want >= 10 and >= 9)\n");
  return !ok;
}
