// 2D drawing primitives for the bottom-screen UI and the top-screen overlay.
//
// Software-drawn straight into the framebuffer (RGBA8, column-major). Every
// screen-drawing call in bottom_ui.c goes through this header, so moving the UI
// to citro2d later only means reimplementing these few functions.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <3ds.h>

// Memory order in the RGBA8 framebuffer is A,B,G,R, i.e. R is the top byte.
#define RGB(r, g, b) (((uint32_t)(r) << 24) | ((uint32_t)(g) << 16) | ((uint32_t)(b) << 8) | 0xFFu)

// The UI's colours, in its two looks (OPTIONS -> THEME): the port's own, and CLASSIC, after the game's pause
// screen. X(name, port, classic); each one is the COL_<name> under it, the colour of the look in use, so it is
// not a constant expression.
#define UI_COLORS(X) \
  X(BG, RGB(14, 16, 28), RGB(0, 0, 0)) \
  X(PANEL, RGB(24, 28, 48), RGB(24, 16, 40)) \
  X(BORDER, RGB(58, 66, 104), RGB(99, 99, 99)) \
  X(TAB, RGB(34, 38, 64), RGB(66, 66, 74)) \
  X(TAB_ON, RGB(70, 96, 190), RGB(255, 181, 0)) \
  X(BTN, RGB(44, 50, 82), RGB(66, 66, 74)) \
  X(ON, RGB(30, 140, 84), RGB(255, 181, 0)) \
  X(OFF, RGB(120, 52, 52), RGB(66, 66, 74)) \
  X(TEXT, RGB(230, 232, 240), RGB(255, 255, 255)) \
  X(DIM, RGB(140, 148, 170), RGB(173, 173, 173)) \
  X(FAINT, RGB(70, 76, 100), RGB(99, 99, 99)) \
  X(GOOD, RGB(110, 220, 130), RGB(140, 239, 16)) \
  X(WARN, RGB(240, 200, 80), RGB(255, 239, 99)) \
  X(BAD, RGB(240, 100, 100), RGB(255, 90, 90)) \
  X(ENERGY, RGB(240, 190, 60), RGB(239, 107, 181)) \
  X(MISSILE, RGB(220, 90, 70), RGB(255, 255, 255)) \
  X(SUPER, RGB(90, 200, 110), RGB(255, 255, 255)) \
  X(PBOMB, RGB(230, 210, 80), RGB(255, 255, 255)) \
  X(RESERVE, RGB(110, 160, 240), RGB(214, 156, 222)) \
  X(TITLE, RGB(255, 215, 0), RGB(255, 181, 0)) \
  X(ACCENT, RGB(100, 220, 255), RGB(214, 156, 222)) \
  X(BOX, RGB(20, 70, 130), RGB(66, 66, 74))   /* default button body */ \
  X(BOX_EDGE, RGB(70, 130, 210), RGB(0, 0, 0))   /* default button border */ \
  X(PRESSED, RGB(90, 150, 220), RGB(255, 255, 255))   /* body of a button just tapped */ \
  X(PRESSED_EDGE, RGB(210, 235, 255), RGB(66, 0, 140)) \
  X(BEVEL, RGB(90, 130, 180), RGB(66, 66, 74))   /* the 1 px line at the top of a box */ \
  X(MODAL, RGB(10, 14, 24), RGB(0, 0, 0)) \
  X(MODAL_EDGE, RGB(40, 70, 120), RGB(99, 99, 99)) \
  X(SHEET, RGB(8, 11, 20), RGB(0, 0, 0))   /* body of the gold-framed windows */ \
  X(CELL, RGB(24, 32, 50), RGB(0, 0, 0))   /* an option: its box, and the lines between groups */ \
  X(CELL_EDGE, RGB(50, 80, 130), RGB(214, 156, 222)) \
  X(ON_BOX, RGB(20, 70, 40), RGB(255, 181, 0))   /* a switch that is on (its border: ON) */ \
  X(ON_EDGE, RGB(30, 140, 84), RGB(66, 0, 140)) \
  X(SEL, RGB(28, 54, 44), RGB(255, 181, 0))   /* the tab chosen in a window */ \
  X(SEL_EDGE, RGB(90, 220, 150), RGB(66, 0, 140)) \
  X(SEL_TEXT, RGB(180, 255, 210), RGB(0, 0, 0)) \
  X(ROW, RGB(28, 54, 44), RGB(66, 0, 140))   /* the row chosen in a table */ \
  X(ROW_EDGE, RGB(90, 220, 150), RGB(255, 181, 0)) \
  X(ROW_TEXT, RGB(180, 255, 210), RGB(255, 255, 255)) \
  X(PRIMARY, RGB(30, 55, 90), RGB(255, 181, 0))   /* a tab's main button */ \
  X(PRIMARY_EDGE, RGB(90, 160, 240), RGB(66, 0, 140)) \
  X(PRIMARY_TEXT, RGB(180, 225, 255), RGB(0, 0, 0)) \
  X(SORT, RGB(24, 40, 70), RGB(66, 66, 74)) \
  X(SORT_EDGE, RGB(70, 110, 170), RGB(0, 0, 0)) \
  X(SORT_TEXT, RGB(190, 220, 255), RGB(255, 255, 255)) \
  X(LOAD, RGB(24, 46, 70), RGB(66, 66, 74)) \
  X(LOAD_EDGE, RGB(80, 140, 200), RGB(0, 0, 0)) \
  X(SAVE, RGB(24, 60, 34), RGB(66, 66, 74)) \
  X(SAVE_EDGE, RGB(70, 150, 90), RGB(0, 0, 0)) \
  X(SAVE_TEXT, RGB(200, 235, 220), RGB(255, 255, 255)) \
  X(DANGER, RGB(64, 22, 22), RGB(255, 0, 0))   /* delete, reset (the EXIT button of the pause screen) */ \
  X(DANGER_EDGE, RGB(180, 60, 60), RGB(66, 0, 140)) \
  X(DANGER_TEXT, RGB(255, 150, 150), RGB(0, 0, 0)) \
  X(ARMED, RGB(120, 90, 20), RGB(255, 239, 99))   /* a button waiting for its second tap */ \
  X(ARMED_TEXT, RGB(255, 235, 150), RGB(0, 0, 0)) \
  X(SCROLL, RGB(60, 24, 36), RGB(49, 49, 57))   /* a scroll bar: its track and its thumb */ \
  X(SCROLL_THUMB, RGB(80, 160, 240), RGB(255, 181, 0)) \
  X(CARD, RGB(18, 22, 34), RGB(0, 0, 0))   /* a save state or an achievement in its list */ \
  X(CARD_EDGE, RGB(35, 45, 65), RGB(99, 99, 99)) \
  X(CARD_TEXT, RGB(220, 235, 255), RGB(255, 255, 255)) \
  X(DONE, RGB(16, 38, 26), RGB(24, 41, 0))   /* an unlocked achievement */ \
  X(DONE_EDGE, RGB(35, 120, 65), RGB(82, 140, 8)) \
  X(DONE_TITLE, RGB(140, 240, 170), RGB(140, 239, 16)) \
  X(DONE_TEXT, RGB(120, 255, 160), RGB(140, 239, 16)) \
  X(DONE_MARK, RGB(80, 255, 120), RGB(140, 239, 16)) \
  X(LOCKED_MARK, RGB(60, 75, 100), RGB(99, 99, 99)) \
  X(PLACE, RGB(170, 210, 245), RGB(214, 156, 222))   /* a state's area and room */ \
  X(NOTICE, RGB(120, 150, 210), RGB(189, 189, 189))   /* the border of a standing notice */ \
  X(NOTICE_MARK, RGB(245, 175, 45), RGB(255, 181, 0)) \
  X(NOTICE_TEXT, RGB(190, 210, 240), RGB(255, 255, 255)) \
  X(HUD_MARKED, RGB(48, 44, 14), RGB(66, 0, 140))   /* STATUS: the missile kind chosen */ \
  X(HUD_ACTIVE, RGB(240, 200, 80), RGB(255, 255, 255))   /* STATUS: the item in use */ \
  X(CHEAT, RGB(24, 34, 52), RGB(66, 66, 74))   /* DEBUG_TOOLS builds: GOD, MAX, ALL, FN */ \
  X(CHEAT_EDGE, RGB(60, 90, 140), RGB(0, 0, 0)) \
  X(CHEAT_TEXT, RGB(150, 190, 230), RGB(255, 255, 255)) \
  X(CHEAT_ON, RGB(110, 85, 20), RGB(255, 181, 0)) \
  X(CHEAT_ON_EDGE, RGB(255, 220, 90), RGB(66, 0, 140)) \
  X(FN_ON, RGB(110, 55, 10), RGB(255, 181, 0)) \
  X(ST_NONE, RGB(22, 26, 38), RGB(66, 66, 74))   /* a map station's button: not used, used, forced, every cell explored */ \
  X(ST_NONE_EDGE, RGB(45, 52, 70), RGB(0, 0, 0)) \
  X(ST_USED, RGB(18, 62, 32), RGB(255, 181, 0)) \
  X(ST_USED_EDGE, RGB(70, 220, 110), RGB(66, 0, 140)) \
  X(ST_FORCED, RGB(45, 30, 70), RGB(214, 156, 222)) \
  X(ST_FORCED_EDGE, RGB(170, 110, 240), RGB(66, 0, 140)) \
  X(ST_ALL, RGB(70, 45, 15), RGB(140, 239, 16)) \
  X(ST_ALL_EDGE, RGB(255, 170, 60), RGB(66, 0, 140))

typedef struct {
#define X(name, port, classic) uint32_t name;
  UI_COLORS(X)
#undef X
} UiPalette;
extern const UiPalette *g_ui_colors;

#define COL_BG (g_ui_colors->BG)
#define COL_PANEL (g_ui_colors->PANEL)
#define COL_BORDER (g_ui_colors->BORDER)
#define COL_TAB (g_ui_colors->TAB)
#define COL_TAB_ON (g_ui_colors->TAB_ON)
#define COL_BTN (g_ui_colors->BTN)
#define COL_ON (g_ui_colors->ON)
#define COL_OFF (g_ui_colors->OFF)
#define COL_TEXT (g_ui_colors->TEXT)
#define COL_DIM (g_ui_colors->DIM)
#define COL_FAINT (g_ui_colors->FAINT)
#define COL_GOOD (g_ui_colors->GOOD)
#define COL_WARN (g_ui_colors->WARN)
#define COL_BAD (g_ui_colors->BAD)
#define COL_ENERGY (g_ui_colors->ENERGY)
#define COL_MISSILE (g_ui_colors->MISSILE)
#define COL_SUPER (g_ui_colors->SUPER)
#define COL_PBOMB (g_ui_colors->PBOMB)
#define COL_RESERVE (g_ui_colors->RESERVE)
#define COL_TITLE (g_ui_colors->TITLE)
#define COL_ACCENT (g_ui_colors->ACCENT)
#define COL_BOX (g_ui_colors->BOX)
#define COL_BOX_EDGE (g_ui_colors->BOX_EDGE)
#define COL_PRESSED (g_ui_colors->PRESSED)
#define COL_PRESSED_EDGE (g_ui_colors->PRESSED_EDGE)
#define COL_BEVEL (g_ui_colors->BEVEL)
#define COL_MODAL (g_ui_colors->MODAL)
#define COL_MODAL_EDGE (g_ui_colors->MODAL_EDGE)
#define COL_SHEET (g_ui_colors->SHEET)
#define COL_CELL (g_ui_colors->CELL)
#define COL_CELL_EDGE (g_ui_colors->CELL_EDGE)
#define COL_ON_BOX (g_ui_colors->ON_BOX)
#define COL_ON_EDGE (g_ui_colors->ON_EDGE)
#define COL_SEL (g_ui_colors->SEL)
#define COL_SEL_EDGE (g_ui_colors->SEL_EDGE)
#define COL_SEL_TEXT (g_ui_colors->SEL_TEXT)
#define COL_ROW (g_ui_colors->ROW)
#define COL_ROW_EDGE (g_ui_colors->ROW_EDGE)
#define COL_ROW_TEXT (g_ui_colors->ROW_TEXT)
#define COL_PRIMARY (g_ui_colors->PRIMARY)
#define COL_PRIMARY_EDGE (g_ui_colors->PRIMARY_EDGE)
#define COL_PRIMARY_TEXT (g_ui_colors->PRIMARY_TEXT)
#define COL_SORT (g_ui_colors->SORT)
#define COL_SORT_EDGE (g_ui_colors->SORT_EDGE)
#define COL_SORT_TEXT (g_ui_colors->SORT_TEXT)
#define COL_LOAD (g_ui_colors->LOAD)
#define COL_LOAD_EDGE (g_ui_colors->LOAD_EDGE)
#define COL_SAVE (g_ui_colors->SAVE)
#define COL_SAVE_EDGE (g_ui_colors->SAVE_EDGE)
#define COL_SAVE_TEXT (g_ui_colors->SAVE_TEXT)
#define COL_DANGER (g_ui_colors->DANGER)
#define COL_DANGER_EDGE (g_ui_colors->DANGER_EDGE)
#define COL_DANGER_TEXT (g_ui_colors->DANGER_TEXT)
#define COL_ARMED (g_ui_colors->ARMED)
#define COL_ARMED_TEXT (g_ui_colors->ARMED_TEXT)
#define COL_SCROLL (g_ui_colors->SCROLL)
#define COL_SCROLL_THUMB (g_ui_colors->SCROLL_THUMB)
#define COL_CARD (g_ui_colors->CARD)
#define COL_CARD_EDGE (g_ui_colors->CARD_EDGE)
#define COL_CARD_TEXT (g_ui_colors->CARD_TEXT)
#define COL_DONE (g_ui_colors->DONE)
#define COL_DONE_EDGE (g_ui_colors->DONE_EDGE)
#define COL_DONE_TITLE (g_ui_colors->DONE_TITLE)
#define COL_DONE_TEXT (g_ui_colors->DONE_TEXT)
#define COL_DONE_MARK (g_ui_colors->DONE_MARK)
#define COL_LOCKED_MARK (g_ui_colors->LOCKED_MARK)
#define COL_PLACE (g_ui_colors->PLACE)
#define COL_NOTICE (g_ui_colors->NOTICE)
#define COL_NOTICE_MARK (g_ui_colors->NOTICE_MARK)
#define COL_NOTICE_TEXT (g_ui_colors->NOTICE_TEXT)
#define COL_HUD_MARKED (g_ui_colors->HUD_MARKED)
#define COL_HUD_ACTIVE (g_ui_colors->HUD_ACTIVE)
#define COL_CHEAT (g_ui_colors->CHEAT)
#define COL_CHEAT_EDGE (g_ui_colors->CHEAT_EDGE)
#define COL_CHEAT_TEXT (g_ui_colors->CHEAT_TEXT)
#define COL_CHEAT_ON (g_ui_colors->CHEAT_ON)
#define COL_CHEAT_ON_EDGE (g_ui_colors->CHEAT_ON_EDGE)
#define COL_FN_ON (g_ui_colors->FN_ON)
#define COL_ST_NONE (g_ui_colors->ST_NONE)
#define COL_ST_NONE_EDGE (g_ui_colors->ST_NONE_EDGE)
#define COL_ST_USED (g_ui_colors->ST_USED)
#define COL_ST_USED_EDGE (g_ui_colors->ST_USED_EDGE)
#define COL_ST_FORCED (g_ui_colors->ST_FORCED)
#define COL_ST_FORCED_EDGE (g_ui_colors->ST_FORCED_EDGE)
#define COL_ST_ALL (g_ui_colors->ST_ALL)
#define COL_ST_ALL_EDGE (g_ui_colors->ST_ALL_EDGE)

typedef enum { kThemePort, kThemeClassic, kThemeCount } UiTheme;
void UiTheme_Set(UiTheme theme);
extern UiTheme g_ui_theme;
static inline bool UiClassic(void) { return g_ui_theme == kThemeClassic; }

typedef struct { uint32_t *px; int w, h; } Surface;   // column-major, h px per column
typedef struct { int x, y, w, h; } Rect;

// Kept for symmetry with a future citro2d backend; the 5x7 font is compiled in.
bool UiDraw_Init(void);

// What the CPU draws a screen into: 32-bit pixels (0xRRGGBBAA), kept between frames.
Surface UiDraw_Screen(gfxScreen_t screen);

// Converts that to the screen's real (24-bit) back buffer, to be done right before the
// swap. If a swap is still waiting for its vblank, the "back" buffer is the one on screen,
// so this first waits for that vblank (see UiDraw_Swapped). `both_eyes`: the top screen is in
// 3D and shows the same image to both.
void UiDraw_Present(gfxScreen_t screen, bool both_eyes);
// The same for the rectangle `r` only (one screen, left eye).
void UiDraw_PresentRect(gfxScreen_t screen, Rect r);

// Call after every gfxSwapBuffers / gfxScreenSwapBuffers, and UiDraw_VBlankSeen after
// waiting for a vblank. UiDraw_WaitSwapShown blocks until the last swap is on screen.
void UiDraw_Swapped(void);
void UiDraw_VBlankSeen(void);
void UiDraw_WaitSwapShown(void);
// Milliseconds UiDraw_WaitSwapShown spent blocked on a vblank since the last call (for the
// perf recorder: part of what a present costs is waiting, not working).
float UiDraw_TakeWaitMs(void);

// Everything drawn after UiClipY stays within rows y0..y1-1, until UiNoClip.
void UiClipY(int y0, int y1);
// The columns x0..x1-1 too, until UiNoClip: for UiFillRect only (not text or images).
void UiClipX(int x0, int x1);
void UiNoClip(void);
void UiFillRect(Surface s, int x, int y, int w, int h, uint32_t c);
void UiFrameRect(Surface s, int x, int y, int w, int h, uint32_t c);   // 1 px outline
void UiDrawText(Surface s, int x, int y, int scale, uint32_t c, const char *str);
void UiDrawTextf(Surface s, int x, int y, uint32_t c, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
int UiTextWidth(const char *str, int scale);
void UiDrawButton(Surface s, Rect r, uint32_t bg, const char *label);
// CLASSIC draws these boxes as the buttons under the game's pause screen, or, with COL_CELL's border, as its
// panels; a label on a bright body is black there whatever colour is asked for.
// mzm-style box: 1 px border, body, 1 px bevel on top. `pressed` draws the tap flash.
void UiDrawBox(Surface s, Rect r, uint32_t body, uint32_t border, bool pressed);
// Box plus a centred label (nudged down 1 px while pressed).
void UiDrawBoxLabel(Surface s, Rect r, uint32_t body, uint32_t border, uint32_t text, bool pressed, const char *label);
void UiDrawTextCentered(Surface s, int cx, int y, uint32_t c, const char *str);
// A size x size image (row-major, RGB() pixels) with its top-left at (x, y); `gray` draws
// it in dimmed greys.
void UiBlit(Surface s, int x, int y, int size, const uint32_t *px, bool gray);
// Horizontal bar: `value` of `max` filled, with a dark track and outline.
void UiDrawBar(Surface s, int x, int y, int w, int h, int value, int max, uint32_t fill);

// The pause screen's panel: an empty box with a rounded lilac pipe around it (CLASSIC).
void UiDrawPanel(Surface s, Rect r);
// A window over a tab, its body and its frame (`gold`: the 2 px gold one).
void UiDrawWindow(Surface s, Rect r, bool gold);
// A scroll bar's track (rows y..y+h-1) and thumb.
void UiDrawScroll(Surface s, int x, int y, int w, int h, int thumb_y, int thumb_h);

static inline bool UiIn(Rect r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
