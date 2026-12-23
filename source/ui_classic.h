// The pieces of the game's pause screen that the CLASSIC look of the bottom screen is made of (OPTIONS ->
// THEME; docs/PLAN.md P4.28). Its art (Samus's wireframe, the title letters, the item names' letters, the
// grid, the ball of an item) is read from the player's ROM, where the pause screen's tiles are uncompressed:
// nothing of it is in this repository.
#pragma once

#include "ui_draw.h"

// The big frame, rows y..y+h-1 of the bottom screen, with the grid inside and `title` on its top edge
// (upper or lower case, UTF-8); NULL: the game's SAMUS sign.
void UiClassic_Frame(Surface s, int y, int h, const char *title);
enum { kClassicFrameX0 = 6, kClassicFrameX1 = 314 };   // the columns inside it

// A panel with its name on the top edge.
void UiClassic_Panel(Surface s, Rect r, const char *title);

// Text in the item names' font: the game's own letters in English, the port's small ones (those of the
// translated pause screen) in another language. It takes 8 rows. Returns its width.
int UiClassic_SmallText(Surface s, int x, int y, uint32_t c, const char *str);

// An item: on (orange, a red ball), off (grey), or missing (dashes; its name in grey when `name` is given).
typedef enum { kChipOn, kChipOff, kChipMissing } ChipState;
void UiClassic_Chip(Surface s, Rect r, const char *name, ChipState state, bool pressed);

// Samus in wireframe with the white lines to the panels, 64x136 at (x, y), in the suit and boots of `equipped` (equipped_items).
void UiClassic_Samus(Surface s, int x, int y, unsigned equipped);

// The rest of a white line, from where it leaves the wireframe to its panel.
void UiClassic_Callout(Surface s, const int8_t (*step)[2], int x, int y, int steps);
