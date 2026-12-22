#include "ui_classic.h"

#include <stdio.h>
#include <string.h>

#include "src/types.h"
#include "src/sm_rtl.h"
#include "game_text.h"
#include "sm_map.h"
#include "ui_font.h"
#include "ui_lang.h"

#define kPauseTiles 0xB68000        // 4bpp, the characters of the tilemaps below
#define kWireframeCmp 0x82B257      // equipped_items & 0x101 of each of the four wireframes, then their tilemaps
#define kGridTile 0x812             // behind the map and the equipment
#define kBallOn 0x8FF
#define kBallOff 0xCFF

enum { kScreenW = 320 };
#define COL_SHADE RGB(165, 82, 0)
#define COL_CHIP_OFF RGB(107, 107, 107)

static uint32_t Color555(uint16_t c) {
  const unsigned r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
  return RGB(r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2);
}

// The colour index (0-15) of pixel (x, y) of a pause screen character.
static int TileIndex(int chr, int x, int y) {
  const uint8_t *p = (const uint8_t *)RomPtr(kPauseTiles + chr * 32) + y * 2;
  const int bit = 7 - x;
  return (p[0] >> bit & 1) | (p[1] >> bit & 1) << 1 | (p[16] >> bit & 1) << 2 | (p[17] >> bit & 1) << 3;
}

static void Dot(Surface s, int x, int y, uint32_t c) { UiFillRect(s, x, y, 1, 1, c); }

// ---- Text ------------------------------------------------------------------------
// The next character of a UTF-8 string in upper case (Latin-1; 0xFFFF beyond it).
static unsigned NextUpper(const char **str) {
  const unsigned char *p = (const unsigned char *)*str;
  unsigned c = p[0];
  int n = 1;
  if ((p[0] & 0xE0) == 0xC0 && p[1]) c = (p[0] & 0x1F) << 6 | (p[1] & 0x3F), n = 2;
  else if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2]) c = 0xFFFF, n = 3;
  *str += n;
  if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) c -= 0x20;
  return c;
}

// The letter under an accent.
static unsigned BaseLetter(unsigned c) {
  static const char kBase[] = "AAAAAAACEEEEIIIIDNOOOOO*OUUUUY";   // from 0xC0
  return c >= 0xC0 && c < 0xC0 + sizeof(kBase) - 1 ? (unsigned char)kBase[c - 0xC0] : c;
}

static int TitleWidth(const char *str) {
  int n = 0;
  while (*str) NextUpper(&str), n++;
  return n * 8;
}

// The area names' big letters (characters 0x30 on, A to Z), white; an accent is the 5x7 font's.
static void DrawTitle(Surface s, int x, int y, const char *str) {
  for (; *str; x += 8) {
    const unsigned c = NextUpper(&str), base = BaseLetter(c);
    if (base < 'A' || base > 'Z') continue;
    const int chr = 0x30 + (int)(base - 'A'), back = TileIndex(0x30, 0, 0);
    for (int py = 0; py < 8; py++)
      for (int px = 0; px < 8; px++)
        if (TileIndex(chr, px, py) != back) Dot(s, x + px, y + py, COL_TEXT);
    const uint8_t *mark = c <= 0xFF ? UiFont_Mark((unsigned char)c) : NULL;
    for (int row = 0; mark && row < 2; row++)
      for (int col = 0; col < kUiGlyphW; col++)
        if (mark[row] >> (kUiGlyphW - 1 - col) & 1) Dot(s, x + 1 + col, y - 2 + row, COL_TEXT);
    if (c == 0xC7) UiFillRect(s, x + 3, y + 8, 2, 1, COL_TEXT);
  }
}

// The item names on the equipment screen are pictures: their letters are cut from these, at the columns
// left empty between them (each word's characters, and what it reads without spaces).
static const struct { const char *text; uint16_t chars[8]; int n; } kWords[] = {
  { "VARIASUIT", { 0x100, 0x101, 0x102, 0x103, 0x104, 0x105 }, 6 },
  { "GRAVITY", { 0x0d0, 0x0d1, 0x0d2, 0x0d3 }, 4 },
  { "MORPHINGBALL", { 0x120, 0x121, 0x122, 0x123, 0x117, 0x118, 0x10f, 0x11f }, 8 },
  { "SCREWATTACK", { 0x0e0, 0x0e1, 0x0e2, 0x0e3, 0x0e4, 0x0e5, 0x0e6 }, 7 },
  { "HI-JUMPBOOTS", { 0x130, 0x131, 0x132, 0x133, 0x134, 0x135, 0x136 }, 7 },
  { "SPEEDBOOSTER", { 0x124, 0x125, 0x126, 0x127, 0x128, 0x129, 0x12a, 0x12b }, 8 },
  { "SPAZER", { 0x0e8, 0x0e9, 0x0ea, 0x0eb }, 4 },
};
enum { kLetterMaxW = 7 };
typedef struct { uint8_t w, col[kLetterMaxW]; } Letter;   // a column: bit 0 its top row
static Letter g_letters[128];

static void LoadLetters(void) {
  static bool loaded;
  if (loaded) return;
  loaded = true;
  // The game's names have no F, Q or X.
  g_letters['F'] = (Letter){ 4, { 0x7C, 0x14, 0x14, 0x04 } };
  g_letters['Q'] = (Letter){ 4, { 0x38, 0x44, 0x64, 0x78 } };
  g_letters['X'] = (Letter){ 5, { 0x44, 0x28, 0x10, 0x28, 0x44 } };
  for (size_t w = 0; w < sizeof(kWords) / sizeof(kWords[0]); w++) {
    const char *t = kWords[w].text;
    const int back = TileIndex(kWords[w].chars[0], 0, 0);
    Letter l = { 0 };
    for (int x = 0; x <= kWords[w].n * 8 && *t; x++) {
      uint8_t bits = 0;
      for (int y = 0; y < 8 && x < kWords[w].n * 8; y++)
        if (TileIndex(kWords[w].chars[x / 8], x & 7, y) != back) bits |= (uint8_t)(1 << y);
      if (bits && l.w < kLetterMaxW) {
        l.col[l.w++] = bits;
      } else if (!bits && l.w) {
        if (!g_letters[(unsigned char)*t].w) g_letters[(unsigned char)*t] = l;
        t++;
        l = (Letter){ 0 };
      }
    }
  }
}

int UiClassic_SmallText(Surface s, int x, int y, uint32_t c, const char *str) {
  if (UiLang_Translated()) {
    uint8_t px[8][kGameTextSmallW];
    memset(px, 0, sizeof(px));
    const int w = GameText_Small(str, px);
    for (int py = 0; py < 8; py++)
      for (int i = 0; i < w; i++)
        if (px[py][i]) Dot(s, x + i, y + py, c);
    return w;
  }
  LoadLetters();
  const int x0 = x;
  while (*str) {
    const unsigned ch = NextUpper(&str);
    const Letter *l = ch < 128 && g_letters[ch].w ? &g_letters[ch] : NULL;
    if (!l) {
      x += 3;
      continue;
    }
    for (int i = 0; i < l->w; i++)
      for (int row = 0; row < 8; row++)
        if (l->col[i] >> row & 1) Dot(s, x + i, y + row, c);
    x += l->w + 1;
  }
  return x - x0;
}

// ---- Frames ----------------------------------------------------------------------

// Straight into the buffer, a column at a time: it is most of the screen, and STATUS is redrawn at every shot.
static void DrawGrid(Surface s, int x0, int y0, int x1, int y1) {
  uint16_t px[64];
  SmMap_TilePixels(kGridTile, px);
  uint32_t column[8][240];
  for (int x = 0; x < 8; x++)
    for (int y = y0; y < y1; y++) {
      const uint16_t c = px[(y & 7) * 8 + x];
      column[x][y1 - 1 - y] = c ? Color555(c) : COL_BG;
    }
  for (int x = x0; x < x1; x++) memcpy(s.px + x * s.h + s.h - y1, column[x & 7], (size_t)(y1 - y0) * sizeof(uint32_t));
}

void UiClassic_Frame(Surface s, int y, int h, const char *title) {
  UiDrawWindow(s, (Rect){ 2, y + 2, 316, h - 3 }, false);
  DrawGrid(s, kClassicFrameX0, y + 8, kClassicFrameX1, y + h - 5);
  enum { kSignChar = 0x13A, kSignW = 6 };   // SAMUS: six characters
  const int w = title ? TitleWidth(title) : kSignW * 8, cx = kScreenW / 2;
  UiFillRect(s, cx - w / 2 - 14, y, w + 28, 8, COL_BG);
  static const uint32_t kPipe[4] = { RGB(99, 99, 99), RGB(189, 189, 189), RGB(255, 255, 255), RGB(99, 99, 99) };
  for (int k = 0; k < 3; k++)   // the pipe fades out in three ticks beside the title
    for (int i = 0; i < 4; i++) {
      Dot(s, cx - w / 2 - 8 - k * 2, y + 2 + i, kPipe[i]);
      Dot(s, cx + w / 2 + 7 + k * 2, y + 2 + i, kPipe[i]);
    }
  if (title) {
    DrawTitle(s, cx - w / 2, y, title);
    return;
  }
  const int back = TileIndex(0x30, 0, 0);
  for (int i = 0; i < w; i++)
    for (int py = 0; py < 8; py++)
      if (TileIndex(kSignChar + i / 8, i & 7, py) != back) Dot(s, cx - w / 2 + i, y + py, COL_TEXT);
}

void UiClassic_Panel(Surface s, Rect r, const char *title) {
  UiDrawPanel(s, r);
  const int w = UiTextWidth(title, 1) - 1, cx = r.x + r.w / 2;
  UiFillRect(s, cx - w / 2 - 4, r.y - 3, w + 8, 7, COL_BG);
  UiDrawText(s, cx - w / 2, r.y - 3, 1, COL_TEXT, title);
}

// ---- Equipment -------------------------------------------------------------------

static void DrawBall(Surface s, int x, int y, bool on) {
  uint16_t px[64];
  SmMap_TilePixels(on ? kBallOn : kBallOff, px);
  for (int i = 0; i < 64; i++)
    if (px[i] && px[i] != px[0]) Dot(s, x + (i & 7), y + (i >> 3), Color555(px[i]));
}

void UiClassic_Chip(Surface s, Rect r, const char *name, ChipState state, bool pressed) {
  if (state == kChipMissing) {
    if (name) UiClassic_SmallText(s, r.x + 10, r.y + (r.h - 8) / 2, COL_FAINT, name);
    for (int x = r.x + 4; !name && x < r.x + r.w - 5; x += 4) UiFillRect(s, x, r.y + r.h / 2, 2, 1, COL_FAINT);
    return;
  }
  const bool on = state == kChipOn;
  UiFillRect(s, r.x, r.y, r.w, r.h, on ? COL_SHADE : COL_BTN);
  UiFillRect(s, r.x, r.y, r.w - 1, r.h - 1, pressed ? COL_PRESSED : on ? COL_ON : COL_CHIP_OFF);
  DrawBall(s, r.x + 1, r.y + (r.h - 8) / 2, on);
  UiClassic_SmallText(s, r.x + 10, r.y + (r.h - 8) / 2, RGB(0, 0, 0), name);
}

void UiClassic_Samus(Surface s, int x, int y, unsigned equipped) {
  enum { kW = 64, kH = 136 };
  static uint32_t pic[kW * kH];   // the wireframe last drawn, 0: nothing there; decoding it takes longer than all the rest
  static int drawn = -1;
  const uint16_t *cmp = (const uint16_t *)RomPtr(kWireframeCmp);
  int suit = 0;
  while (suit < 3 && cmp[suit] != (equipped & 0x101)) suit++;
  if (suit != drawn) {
    drawn = suit;
    memset(pic, 0, sizeof(pic));
    const uint16_t *map = (const uint16_t *)RomPtr(0x820000 | cmp[4 + suit]);
    for (int i = 0; i < 8 * 17; i++) {
      uint16_t px[64];
      SmMap_TilePixels(map[i], px);
      for (int k = 0; k < 64; k++)   // green only: the white lines go to where the panels are on the SNES
        if (px[k] && (px[k] >> 5 & 31) > 20 && (px[k] & 31) < 24)
          pic[((i & 7) * 8 + (k & 7)) * kH + (i >> 3) * 8 + (k >> 3)] = Color555(px[k]);
    }
  }
  for (int px = 0; px < kW; px++) {
    uint32_t *dst = s.px + (x + px) * s.h + s.h - 1 - y;
    for (int py = 0; py < kH; py++)
      if (pic[px * kH + py]) dst[-py] = pic[px * kH + py];
  }
}

void UiClassic_Callout(Surface s, const int8_t (*step)[2], int x, int y, int steps) {
  UiFillRect(s, x - 1, y - 1, 3, 3, COL_TEXT);
  for (int i = 0; i < steps; i++) {
    const int dx = step[i][0], dy = step[i][1];
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, n = ax > ay ? ax : ay;
    for (int k = 1; k <= n; k++) Dot(s, x + dx * k / n, y + dy * k / n, COL_TEXT);
    x += dx, y += dy;
  }
}
