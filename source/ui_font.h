#pragma once

#include <stdint.h>

// 7 rows of 5 bits (bit 4 = leftmost), or NULL for characters without a glyph
// (space and anything unknown: the caller just advances).
const uint8_t *UiFont_Glyph(unsigned char c);

// An accented letter's accent: 2 rows of 5 bits, drawn on the rows kUiMarkRise and
// kUiMarkRise - 1 above the glyph's top (a free row between). NULL = none.
const uint8_t *UiFont_Mark(unsigned char c);

// The PS Vita's buttons, in codes Latin-1 leaves free (UTF-8: "\xC2\x80"...).
#define kUiCircle "\xC2\x80"
#define kUiCross "\xC2\x81"
#define kUiTriangle "\xC2\x82"
#define kUiSquare "\xC2\x83"

enum { kUiGlyphW = 5, kUiGlyphH = 7, kUiAdvance = 6, kUiMarkRise = 3 };
