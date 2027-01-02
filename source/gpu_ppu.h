// GPU renderer for the SNES PPU: turns one captured frame (the per-line register
// states from ppu_runLine, plus VRAM/CGRAM/OAM) into textures and a list of
// textured rectangles that a backend draws. docs/gpu-ppu-design.md explains the
// approach; this file is the part shared by every backend:
//
//  - gpu_ppu_3ds.c draws the list with citro3d on the console;
//  - gpu_ppu_ref.c draws it in software with the exact same rules, which is how the
//    list is checked against the CPU renderer on the PC (tools/gpu-ppu-test).
//
// It reproduces what the CPU renderer (PpuDrawWholeLine, mode 1) draws, including
// its quirks: BG3 priority-1 tiles always on top, the first sprite in OAM order wins
// over later ones whatever their priority. Not reproduced: the 32 sprites / 34 tiles
// per line limits. A colour window that splits a line becomes rectangles of clip /
// no-math per band. Mode 7 (one 1024x1024 plane, any matrix per line) is drawn as one
// affine quad per line. A layer window that hides part of a line is drawn by cutting the
// layer's quads to the visible spans. Frames it cannot draw (mode 7 EXTBG, VRAM written
// mid-frame, ...)
// are refused, and the caller draws them with the CPU.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "src/snes/ppu.h"

// RGBA5551 texels in the PICA200 layout: 8x8 blocks, row-major from the top of the
// image, Morton order inside a block. One SNES tile is exactly one block.
typedef struct GpuTex {
  uint16_t *px;
  int w, h;         // powers of two
  void *impl;       // backend data
} GpuTex;

static inline int GpuTexelIndex(int x, int y, int w) {
  static const uint8_t kMorton[64] = {
    0,  1,  4,  5,  16, 17, 20, 21, 2,  3,  6,  7,  18, 19, 22, 23,
    8,  9,  12, 13, 24, 25, 28, 29, 10, 11, 14, 15, 26, 27, 30, 31,
    32, 33, 36, 37, 48, 49, 52, 53, 34, 35, 38, 39, 50, 51, 54, 55,
    40, 41, 44, 45, 56, 57, 60, 61, 42, 43, 46, 47, 58, 59, 62, 63,
  };
  return (((y >> 3) * (w >> 3) + (x >> 3)) << 6) + kMorton[(y & 7) << 3 | (x & 7)];
}

// SNES BGR555 to RGBA5551 (alpha set).
static inline uint16_t GpuRgba5551(uint16_t c) {
  return (uint16_t)((c & 0x1f) << 11 | ((c >> 5) & 0x1f) << 6 | ((c >> 10) & 0x1f) << 1 | 1);
}

enum {
  kGpuQuadFlipX = 1,
  kGpuQuadFlipY = 2,
  kGpuQuadObj = 4,    // sprite: drawn first, the first sprite on a pixel wins
  kGpuQuadMath = 8,   // colour math applies where this quad is the visible pixel
  // Mode 7: the texel comes from ax/ay/adx/ady/ardx/ardy below instead of sx/sy.
  kGpuQuadAffine = 16,
  kGpuQuadBorder = 32,   // affine: transparent outside the 1024x1024 plane (else it wraps)
};

typedef struct {
  int16_t x, y, w, h;   // screen rectangle; may stick out left/right, rows stay in the band
  int16_t sx, sy;       // texel at the top-left corner before flipping; wraps around
  uint8_t tex;          // index into GpuFrame.tex
  uint8_t level;        // priority 1..15, higher wins over lower (the backdrop is 0)
  uint8_t flags;
  uint8_t plane;        // stereo plane chosen for this quad (StereoPlane + 1, GpuPpu_SetPlaneRule); 0 = by level
  // kGpuQuadAffine: plane position of the quad's top-left pixel, its step per pixel and
  // per row, in 1/256 texel, with the CPU renderer's 32-bit wrapping arithmetic: pixel
  // (x + i, y + r) shows texel ((ax + adx*i + ardx*r) >> 8, (ay + ady*i + ardy*r) >> 8),
  // both & 1023.
  int32_t ax, ay, adx, ady, ardx, ardy;
} GpuQuad;

// Lines that share every register except the BG scrolls. Within a band, a pixel's
// colour is (CPU renderer semantics):
//   main = colour of the highest-level quad, else the backdrop; black if `clip`
//   if `math` and that pixel's math flag (backdrop: backdrop_math):
//     other = add_subscreen && the subscreen has a quad there ? subscreen colour (halved
//             if `half`) : fixed colour (halved if `half` and !add_subscreen)
//     main = subtract ? max(main - other, 0) : min(main + other, 31)  (5-bit, per channel;
//            "halved" halves the result)
//   output = expand to 8 bits, times brightness / 15.
typedef struct {
  int y0, y1;              // output rows [y0, y1)
  bool black;              // forced blank
  uint8_t brightness;      // 0..15
  uint16_t backdrop;       // BGR555
  bool backdrop_math;
  bool clip;
  bool math;
  bool add_subscreen, subtract, half;
  uint16_t fixed;          // BGR555, of its first row
  bool fixed_rows;         // the fixed colour changes between its rows (a gradient): GpuBandFixed
  int main_first, main_count;   // quads; sprites come first
  int sub_first, sub_count;
  // A colour window that splits lines: rectangles where, on top of `clip` and `math`,
  // the main colour is clipped to black and/or colour math is prevented.
  int cw_first, cw_count;
} GpuBand;

typedef struct {
  int16_t x, y, w, h;
  bool clip, no_math;
} GpuCwRect;

#ifdef GPU_BIG_VIEW
enum {
  kGpuMaxQuads = 8192, kGpuMaxBands = 32, kGpuMaxTex = 48, kGpuRows = 224, kGpuMaxCwRects = 2048,
  // Up to 960x544 in all; next to a room's edge all of the margins or rows may be on one side.
  kGpuMaxMargin = 704, kGpuMaxMargins = 704,
  kGpuMaxMasks = 64, kGpuMaxExtraRows = 320,
};
#else
enum {
  kGpuMaxQuads = 4096, kGpuMaxBands = 32, kGpuMaxTex = 48, kGpuRows = 224, kGpuMaxCwRects = 1024,
  // Margins: up to 160 px a side and 256 in all (the citro3d targets are 512 wide).
  kGpuMaxMargin = 160, kGpuMaxMargins = 256,
  kGpuMaxMasks = 16, kGpuMaxExtraRows = 16,
};
#endif

// Drawn black over the finished image (e.g. the WIDE margins next to the HUD).
typedef struct {
  int16_t x, y, w, h;
} GpuMaskRect;

typedef struct {
  // Columns the frame covers: [0, 256), or wider for the WIDE view (GpuPpu_SetMargin).
  // Outside 0..255 the windows count as "outside" both windows, as the zelda3/snesrev
  // extra side space does. Rows: [0, 224), or with extra rows above and below
  // (GpuPpu_SetExtraRows), which repeat the first and last line's registers.
  int x0, x1, y0, y1;
  // The columns the present step shows: all of them, or just [0, 256) (GpuPpu_SetCropToView).
  int show_x0, show_x1;
  GpuTex *tex[kGpuMaxTex];
  int tex_count;
  GpuQuad quads[kGpuMaxQuads];
  int quad_count;
  GpuBand bands[kGpuMaxBands];
  int band_count;
  GpuCwRect cw[kGpuMaxCwRects];
  int cw_count;
  // The scene at one depth for both eyes (only the HUD list keeps its plane): the X-ray scope's cone is a window that
  // cuts the layers of several planes and the colour window's rectangles, which are not moved per eye, so with the 3D
  // on the cone's edges and the view's edge showed a line in one eye or the other (#69).
  bool flat_scene;   // GpuPpu_SetFlatScene
  // Cleared by GpuPpu_BuildFrame; the caller may add masks before drawing the frame.
  GpuMaskRect mask[kGpuMaxMasks];
  int mask_count;
  // The HUD's BG3 (bands within GpuPpu_SetNarrowBg3Rows), moved by GpuPpu_SetHudX/Y and
  // drawn over the finished image, masks included, in list order, without colour math:
  // the HUD keeps its place on the screen while the view leans, also onto rows of other
  // bands. Each pixel takes the brightness of the band its row belongs to.
  int hud_first, hud_count;
  uint16_t row_fixed[kGpuMaxExtraRows + kGpuRows + kGpuMaxExtraRows];   // per row from -kGpuMaxExtraRows (GpuBandFixed)
} GpuFrame;

// The fixed colour of row `row` (y0 <= row < y1) of band `b`. Lines that differ only in it are one band (the title's and
// the Ceres escape's gradients change it every few lines, which made up to 32 bands, each costing its passes again).
static inline uint16_t GpuBandFixed(const GpuFrame *f, const GpuBand *b, int row) {
  return b->fixed_rows ? f->row_fixed[row + kGpuMaxExtraRows] : b->fixed;
}

// Implemented by the backend. Texels start out as zero (transparent).
bool GpuBackend_TexCreate(GpuTex *t, int w, int h);
void GpuBackend_TexFree(GpuTex *t);
// The CPU changed texels in rows [y0, y1); flush them to where the GPU reads them.
void GpuBackend_TexWritten(GpuTex *t, int y0, int y1);
// One 8x8 block of texels (64 texels = 128 bytes in the Morton layout, `block` counted in
// blocks from the start of the texture) was rewritten. Cheaper than TexWritten when few,
// scattered blocks changed: only those are copied to the texture the GPU samples.
void GpuBackend_TexBlockWritten(GpuTex *t, int block);
// About to write texels for the next frame: the GPU may still be drawing the previous one
// from the same textures (they are written in place), so the backend waits for it here.
// Called at most once per GpuPpu_BuildFrame, and only when that frame writes texels.
void GpuBackend_BeforeTexWrite(void);

// Forget every cached texture. Required whenever VRAM changes other than through the
// PPU's data port (a loaded state, a reset). Cheap; the next frame decodes what it needs.
void GpuPpu_Invalidate(void);

// Pixels to add on the left and right of the next frames built: the WIDE view. BG layers
// and sprites are drawn there as the PPU would if the screen were wider; mode 7 rows stay
// 256 wide. Not necessarily even: next to a room edge the view leans away from it.
void GpuPpu_SetMargins(int left, int right);
static inline void GpuPpu_SetMargin(int margin) { GpuPpu_SetMargins(margin, margin); }

// Show only the 256 px view of the frames built next: the margins are there for the 3D
// (a layer moved by its plane's offset uncovers its edge columns), not to be seen.
void GpuPpu_SetCropToView(bool crop);

// The BG3 tilemap the game's message boxes use (item, save, map prompts): its quads go on the
// HUD's stereo plane, text in front of everything, over the room's own rules. -1 = none.
void GpuPpu_SetMessageBoxMap(int tilemap_adr);

// Where BG3 is drawn on the narrow (HUD) rows of GpuPpu_SetNarrowBg3Rows: columns
// [x, x + 256). 0 = where the PPU puts it; with uneven margins, the HUD keeps its place on
// the screen by moving by the difference.
void GpuPpu_SetHudX(int x);

// The same for rows: the HUD drawn at rows [y, y + its rows) instead of [0, ...), so it keeps
// its place when the extra rows lean to one side (GpuPpu_SetExtraRows(top, bottom) with
// top != bottom). HUD sprites move with it.
void GpuPpu_SetHudY(int y);

// The HUD spread towards the screen's edges (OPTIONS -> HUD SPREAD, #63): its status part (energy,
// reserve, ammunition: the BG3 columns before kGpuHudMapCol) `dx` columns to the left, the minimap
// `dx` to the right, both `dy` rows up. 0, 0 = as one piece, where GpuPpu_SetHudX/Y put it. Only the
// HUD's own BG3 rows: not its sprites (the Ceres timer, in the middle) nor a message box.
enum { kGpuHudMapCol = 208 };
void GpuPpu_SetHudSpread(int dx, int dy);

// With the 3D on in gameplay, sprites of a higher priority cover those of a lower one whatever their OAM order (the SNES
// goes by OAM order alone), so an enemy on a nearer plane than Samus is also drawn over her. Off: the SNES's order.
void GpuPpu_SetSpritePriorityOrder(bool on);
// Sprites of an OAM priority above `cap` (0..3) are drawn as `cap` (SmPlanes_SpriteCap); 3 = as they are.
void GpuPpu_SetSpriteCap(int cap);

// Added to a BG layer's horizontal scroll on every line of the next frames (0..2 = BG1..3).
void GpuPpu_SetLayerShiftX(int layer, int dx);

// Generated art for the title's mode 7 picture (400x240 words, rows from the top: 0 = nothing, a CGRAM index, or 0x8000 | BGR555; its (72, 7) is
// plane (0, 0)): drawn under the plane, with its matrix and palette, wherever the plane is empty. Set once; ShowSceneArt
// per frame.
bool GpuPpu_SetSceneArt(const uint16_t *idx);   // NULL: only asks whether it is set
void GpuPpu_ShowSceneArt(bool on);

// A BG layer is drawn only in the screen columns [x0, x1) and output rows [y0, y1) of the next frames (0..2 = BG1..3;
// each layer has its own; layer < 0 clears them all). For a layer that holds one picture on a tilemap smaller than the view plus its scroll: the
// tilemap repeats, and the picture's copy shows (Draygon's body, above it and, in WIDE, at the other side).
void GpuPpu_SetLayerClip(int layer, int x0, int x1, int y0, int y1);

#ifdef GPU_BIG_VIEW
// A view larger than the SNES's tilemaps (512x256 px): BG1 or BG2 (`layer` 0 or 1) of the next frames is drawn from `map`,
// kGpuBigMapSide tiles each way (1024x1024 px, where the layer's scroll repeats), instead of its tilemap in VRAM. Entries as
// the PPU's, kGpuBigMapNone where the view does not reach (such a tile is neither decoded nor shown). NULL: its own tilemap.
// `hofs`, `vofs`: the layer's scroll on the map. Scrolls a line has from HDMA may be cut to 9 bits (SM's waves), enough for a
// tilemap but not for this map: each line gets the one nearest to it.
enum { kGpuBigMapSide = 128, kGpuBigMapNone = 0xFFFF };
void GpuPpu_SetBigMap(int layer, const uint16_t *map, int hofs, int vofs);
// Text the game writes into BG1's or BG2's tilemap (the `count` VRAM words at `words`), which goes with the HUD instead of the
// room: PIXEL PERFECT X1 draws the HUD at X2. The layer's big map must not have it. NULL: none.
void GpuPpu_SetText(const uint16_t *words, int count);
// The room's liquid (water, lava, acid: BG3) has its surface at screen row `row`, which may be above or below the view:
// SM's scroll only says it for a surface in the view, and the many rows a large view adds have to go on from it.
// kGpuNoLiquid: none (those rows repeat the nearest line's).
enum { kGpuNoLiquid = -32768 };
void GpuPpu_SetLiquid(int row);
// BG2's horizontal scroll per output row (entry kGpuMaxExtraRows + row) where the game's own lines do not say it: the rows
// above and below the view and the HUD's (the scrolling sky, whose bands move at their own speeds). NULL: as the nearest line.
void GpuPpu_SetBg2Rows(const uint16_t *hscroll);
#endif

// Full position of each of the 128 OAM entries (INT16_MIN = unknown, a Y of 0x4000 or more
// = hidden), used instead of the 9-bit X and the wrapping 8-bit Y when set: with margins
// a sprite far off one side would read as one in the other side's margin, and one below
// the screen as one at the top. Set them only then (SM's WIDE view: g_rtl_oam_x/y); without
// margins they would hide what the SNES shows (a piece at x 500 appears at -12). NULL = none.
extern const int16_t *g_gpu_ppu_obj_x, *g_gpu_ppu_obj_y;
// Per OAM entry, non-zero: the sprite is part of the HUD and is drawn moved by the HUD's
// offset (GpuPpu_SetHudX/Y), as the HUD keeps its place when the view leans. NULL = none.
extern const uint8_t *g_gpu_ppu_obj_hud;

// The stereo plane a layer goes to in the current room, set by hand (source/sm_plane_fixes.inc, the layer
// workbench): `layer` 1..3 = BG1..BG3, 4 = sprites (`prio` the OAM priority 0..3), 5 = Mode 7; `prio` is the tile
// priority for the BGs. Returns a StereoPlane, or -1 to leave it to the depth function. Quads built while it says
// a plane carry it in GpuQuad.plane. NULL = none.
void GpuPpu_SetPlaneRule(int (*rule)(int layer, int prio));

// Tiles of BG1 and BG2 that go to another stereo plane than their layer (source/sm_plane_fixes.inc, SM_PLANE_FIX). For
// the tilemap surface of `layer` (1 = BG1, 2 = BG2), `tw` x `th` tiles, the hook fills `grid` (th rows of 64): per tile, bits 0-3 are 0 for a
// tile that stays or StereoPlane + 1 for one sent to that plane, bits 4-7 are 0 or the tile priority it is drawn with + 1 (the
// tile's own priority bit is replaced: it goes to the texture, and so the compositor level, of that priority). It returns how
// many are set (0 = none). Tiles sent to a plane are drawn from a texture of their own per plane and carry the plane in
// GpuQuad.plane, over the layer's own rule.
// NULL = none.
void GpuPpu_SetSlotPlanes(int (*slot_planes)(int layer, int tw, int th, uint8_t *grid));

// Mode 7 cells that go to another stereo plane than the plane's own (source/sm_m7_planes.inc): the hook returns the
// StereoPlane of cell `cell` (0..16383, row-major 128 x 128) showing tile `tile` (0..255), or -1 to keep the plane's; it
// is asked when the cell is decoded. `key` names the hook's current rules (the room): when it changes every cell is
// decoded again. Cells sent to a plane are decoded into a 1024x1024 texture of that plane (at most two planes; more go to
// the plane's own) and left transparent in the others, drawn with the same rows and carrying the plane in
// GpuQuad.plane. NULL = none. `base_plane` is the plane's own (where the cells the hook leaves go). In a texture of a
// plane farther than a cell's, that cell shows the nearest cell on that plane above it, else below it, at most
// `fill_reach` cells away (0 = none); `fill_mode` (NULL = always so) may say 1 for the nearest in its row instead, or -1
// for no fill: what the other eye sees
// beside a nearer cell, which has no picture of its own behind it. Only under the cell's own pixels, so the picture
// without 3D does not change.
void GpuPpu_SetMode7Planes(int (*cell_plane)(int cell, int tile), int key, int base_plane, int fill_reach,
                           int (*fill_mode)(int cell));

// Sprites do not wrap from the bottom to the top (SM's WIDE view: its HUD rows show
// sprites, which on the SNES never showed there).
void GpuPpu_SetNoSpriteWrap(bool no_wrap);

// Rows to add above and below the 224 of the next frames built (0..kGpuMaxExtraRows):
// the first band grows up and the last one down, BG layers keep their scroll, sprites
// show there (an SM sprite parked off-screen at x 0x180, y 0xE0 is left out).
void GpuPpu_SetExtraRows(int top, int bottom);

// Bands entirely within output rows [0, rows) keep BG3 within 0..255 when margins are
// on: SM's HUD is a 256 px BG3 tilemap that would repeat into them.
void GpuPpu_SetNarrowBg3Rows(int rows);

// Also narrow (and drawn at the HUD's place): any band whose BG3 uses this 32x32 tilemap
// (VRAM word address; -1 = none). SM's message boxes: BG3SC 0x58.
void GpuPpu_SetNarrowBg3Map(int tilemap_adr);

// Bands entirely within the narrow BG3 rows (the HUD, GpuPpu_SetNarrowBg3Rows) that are
// not mode 7 get the mode 7 plane on the main screen under them, from their own lines'
// matrix registers: SM switches to mode 7 below the HUD, so with WIDE the plane goes on
// under it (the HUD lines keep only BG3 and sprites there).
void GpuPpu_SetMode7UnderHud(bool on);

// Window 2's real extent per captured line, [x0, x1) in view columns, for shapes the game
// cuts to 0..255 (the power bomb): used instead of the registers on lines where cutting it
// as SM does gives exactly the captured WH2/WH3. x0 = kGpuWinNone: none. NULL = off.
enum { kGpuWinNone = -32768, kGpuWinFar = 16000 };
void GpuPpu_SetWindow2Extent(const int16_t (*ext)[2]);
#ifdef GPU_BIG_VIEW
// The same for the rows above the view: entry k is row -k (1..kGpuMaxExtraRows). `ext`'s lines after the 224th are used
// as they are. NULL: those rows repeat the first line's window.
void GpuPpu_SetWindow2ExtentTop(const int16_t (*ext)[2]);
#endif

// Window 1's or 2's (`window`) real shape per captured line for a cone the game cuts to
// 0..255 (SM's X-ray scope: 2, security eyes: 1): within the 256 px view the registers
// stand; where they touch the view's edge, or are empty, the cone's own columns in the
// margins are used. [x0, x1) in view columns, kGpuWinFar for unbounded, x0 = kGpuWinNone:
// no cone on that line. NULL = none.
void GpuPpu_SetWindowCone(int window, const int16_t (*cone)[2]);
// The frame's scene drawn at one depth for both eyes (GpuFrame.flat_scene): the X-ray scope (main.c).
void GpuPpu_SetFlatScene(bool on);

// Adds a black mask rectangle to `f`, clipped to its columns; false if the list is full.
bool GpuPpu_AddMask(GpuFrame *f, int x, int y, int w, int h);

// Builds `out` for the frame in `cap`. Returns false when the frame needs the CPU
// renderer; `*reason` then says why (a static string).
bool GpuPpu_BuildFrame(const Ppu *ppu, const PpuLineCapture *cap, GpuFrame *out, const char **reason);

typedef struct {
  int surfaces, tiles_decoded, sprites, screen_rows_composed, m7_cells_decoded;
  int tiles_reused, tiles_fresh, tiles_map, tiles_pal, tiles_char, tiles_plane;
  int art_decodes;   // the title's scene art decoded again (its colours changed)
  int tiles_deferred;   // BG tiles whose char data changed but whose decode waits for a later frame (GpuPpu_SetDeferTiles)   // tiles_reused: of tiles_decoded, copied from an identical tile decoded earlier in the frame   // why the BG tiles were decoded: new surface, tilemap entry changed, palette row changed, char data changed, plane fix changed
  // Time per stage of the last build, in g_gpu_ppu_clock units (0 without a clock):
  // line analysis + bands, VRAM/CGRAM diff, sprites, BG surfaces and quads, shadow copy.
  uint64_t t_lines, t_diff, t_sprites, t_bg, t_shadow;
} GpuPpuStats;

// Optional clock for the stage times above (the 3DS frontend sets svcGetSystemTick).
extern uint64_t (*g_gpu_ppu_clock)(void);
const GpuPpuStats *GpuPpu_LastStats(void);

// Animated BG tiles (their char data changed, nothing else) are decoded at most `per_frame` a frame, in
// tilemap rows from where the last frame stopped, the rest waiting (stale for a few frames) so a big
// animation does not make one frame long. 0 = every tile at once (the default: the host tests compare
// the picture with the CPU renderer's, which only a settled one equals). New tiles, tilemap, palette and
// plane changes are never deferred; palette changes only when `palettes` (a cycling palette then shows a few frames late,
// a few tile rows at a time).
void GpuPpu_SetDeferTiles(int per_frame, bool palettes);
int GpuPpu_PendingTiles(void);   // tiles still waiting, over every surface
