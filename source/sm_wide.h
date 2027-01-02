// WIDE view, game side (docs/PLAN.md P4.5): what the game does not do for the pixels
// outside its 256x224 view. The renderer side is GpuPpu_SetMargin (gpu_ppu.h).
//
// The game keeps 17 block columns of the BG1/BG2 tilemaps up to date (the view plus
// one) and rows 1..15 of 16; the tilemaps are 32 blocks wide. Before the PPU draws a
// frame (g_rtl_before_ppu_draw), the margin columns, and the rows the game leaves stale
// that the view now shows, are written straight into VRAM from the level data, exactly as
// the game's own column/row uploads would write them.
#pragma once

#include <stdbool.h>

#include "gpu_ppu.h"

// View for the next frames, in screen pixels: margin on each side, rows above and below
// the 224. All 0 = off (the game runs untouched). `hud_over_room`: the WIDE view proper,
// which shows the room under the HUD; without it the margin is only the 3D's edge columns
// (kStereoEdgePx) and the HUD's rows stay as the game draws them.
// Hide the HUD's status half (energy, reserve, ammunition, the selected weapon) and/or its minimap
// on the top screen: what the bottom screen's tab shows instead. Called every frame; both false =
// the HUD as the game draws it (and the game untouched). Only VRAM changes.
void SmWide_HideHud(bool status, bool map);

// The title's mode 7 scenes are on screen (game state 1 with BG mode 7, reg_BGMODE): the view is widened there too, with
// the plane in the margins (and nothing where the plane ends).
bool SmWide_TitleMode7(void);

// The options menu or the file select: wide with the starfield repeated and BG1's text cut to the 256 columns.
bool SmWide_MenuView(void);

// The death sequence once only Samus is drawn and the game over screen (states 21-26): wide like the menus, the
// backdrop (the death's white flashes, the game over's gradient) across the whole width and the layers cut to the
// 256 columns, without the menus' starfield.
bool SmWide_GameOverView(void);

// ... and its picture is loaded: the plane's empty parts show the generated art (scene_art.h, GpuPpu_SetSceneArt).
bool SmWide_TitleArt(void);

// Draygon's fight: the screen columns and output rows her body's picture (BG2) is in, so that the copy the tilemap's wrap
// shows above or below it, or beside it in the WIDE margins, is not drawn. False in any other case (no clip).
bool SmWide_Bg2Clip(int *x0, int *x1, int *y0, int *y1);
void SmWide_SetView(int margin_x, int extra_top, int extra_bottom, bool hud_over_room);

// The last frame's margins: 2 * margin_x in all, but leaning away from a room edge that
// would otherwise show (GpuPpu_SetMargins), where to draw the HUD so that it stays put on
// the screen (GpuPpu_SetHudX), and how far to move BG2 so its parallax follows the leaned
// view rather than the game's camera (GpuPpu_SetLayerShiftX).
void SmWide_Margins(int *left, int *right, int *hud_x, int *bg2_dx);

// The last frame's extra rows above and below the 224: extra_top + extra_bottom in all,
// leaning away from a room's top or bottom edge like the margins (GpuPpu_SetExtraRows),
// and the row to draw the HUD at so it stays put on the screen (GpuPpu_SetHudY).
void SmWide_Rows(int *top, int *bottom, int *hud_y);

// BG3 that must stay within the 256 px view, as it would repeat into the margins: the
// HUD's rows (0-30) and the message boxes' tilemap (item, save, map; BG3SC 0x58).
enum { kSmWideHudRows = 31, kSmWideMessageBoxMap = 0x5800 };

// Whether the last frame had its margins filled (gameplay, not a door transition). When
// false the margins hold whatever VRAM had and should be masked.
bool SmWide_Filled(void);

// Whether the last frame showed a mode 7 room (Ceres): nothing filled nor masked, and the
// plane goes on under the HUD (GpuPpu_SetMode7UnderHud).
bool SmWide_Mode7(void);

// The room is on screen, door transitions included: the game states the stereo planes
// apply in (StereoFrame.gameplay); title, menus, the pause map and cutscenes are flat.
bool SmWide_Gameplay(void);

// The room's rectangle in screen pixels for the last frame ([x0, x1) x [y0, y1)); the
// level data does not go beyond it, so outside it should be masked.
void SmWide_RoomRect(int *x0, int *y0, int *x1, int *y1);

// The power bomb's (and crystal flash's) real outline per captured line, for
// GpuPpu_SetWindow2Extent; NULL when there is no explosion.
const int16_t (*SmWide_Window2Extent(void))[2];
#ifdef GPU_BIG_VIEW
const int16_t (*SmWide_Window2ExtentTop(void))[2];   // GpuPpu_SetWindow2ExtentTop
// The last frame's blocks of BG1 (0) or BG2 (1) for GpuPpu_SetBigMap, when the view is larger than the tilemaps; NULL: the
// tilemap in VRAM has them all.
const uint16_t *SmWide_BigMap(int layer);
int SmWide_BigMapAt(int layer, bool vertical);   // the layer's scroll on it
// The escape warnings' text apart from the room, for GpuPpu_SetText (its VRAM words): not in the big maps then. Set before the frame.
void SmWide_SetTextApart(bool on);
const uint16_t *SmWide_Text(int *count);
int SmWide_LiquidRow(void);   // GpuPpu_SetLiquid
const uint16_t *SmWide_Bg2Rows(void);   // GpuPpu_SetBg2Rows
#endif

// The X-ray scope's (or a security eye's) cone per captured line for GpuPpu_SetWindowCone,
// when one was drawn this frame (and the window it uses); NULL otherwise.
const int16_t (*SmWide_WindowCone(int *window))[2];

// Black masks for a frame built with margins or extra rows: their parts outside the room
// or in a red scroll screen made of one block (filler), and all of them when they were
// not filled; in a mode 7 room, the margins of its mode 1 lines (`cap`: the frame's lines).
// (The HUD's BG3 stays out of the margins through GpuPpu_SetNarrowBg3Rows.)
void SmWide_AddMasks(GpuFrame *f, const PpuLineCapture *cap);
