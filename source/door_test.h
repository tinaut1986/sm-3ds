#pragma once
// Door transition timing for DEBUG_TOOLS builds (issue #79, docs/debug-tools.md "Door timing"): one SD log line per
// door with its length and where the frames went, and a loop that crosses one door again and again on its own.
#include <stdbool.h>
#include <stdint.h>

// Main thread, around RtlRunFrame.
void DoorTest_BeforeFrame(void);
void DoorTest_AfterFrame(void);

// FTP thread: cross the door in direction `right` n times, back and forth (0 stops it).
void DoorTest_Loop(int n, bool right);
// FTP thread: n rooms of areas 0-4 one after another: warp to one of their side doors, cross it and come back (0 stops).
// Her energy is kept full. Never with RetroAchievements logged in: it goes through the whole game.
void DoorTest_Tour(int n, unsigned first_room);   // first_room: its address ($8F:xxxx), 0 = carry on
// Any thread: one line with the count and the last door.
void DoorTest_Status(char *out, unsigned cap);
// Main thread: the 3DS buttons (KEY_*) the loop holds this frame, 0 when it is off.
uint32_t DoorTest_Keys(void);
