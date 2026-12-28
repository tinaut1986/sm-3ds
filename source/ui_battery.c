#include "ui_battery.h"

#include <stdio.h>

#include "ui_font.h"

enum {
  kStepMs = 125, kRound = 48,   // steps
  kArcSteps = 12, kArcLen = 7,  // the arcs along the shell: a run from the tip to the far end, the tail's length
  kBoltSteps = 8,               // the bolt inside: in from the tip, out at the far end, then nothing
};

static uint32_t Mix(uint32_t a, uint32_t b, int t) {   // t 0..256
  uint32_t out = 0xFF;
  for (int sh = 8; sh < 32; sh += 8) {
    const int ca = a >> sh & 0xFF, cb = b >> sh & 0xFF;
    out |= (uint32_t)(ca + (cb - ca) * t / 256) << sh;
  }
  return out;
}

static void Dot(Surface s, int x, int y, uint32_t c, int t) {
  if (!UiIn(kBatteryRect, x, y)) return;
  uint32_t *px = s.px + x * s.h + (s.h - 1 - y);
  *px = Mix(*px, c, t);
}

// 0..n-1, the same one for the same step and place: a repeated paint must not change the picture.
static int Noise(int a, int b, int c, int n) {
  uint32_t h = 2166136261u;
  h = (h ^ (uint32_t)a) * 16777619u, h ^= h >> 13;
  h = (h ^ (uint32_t)b) * 16777619u, h ^= h >> 13;
  h = (h ^ (uint32_t)c) * 16777619u, h ^= h >> 15;
  return (int)(h % (uint32_t)n);
}

int UiBattery_Step(const BatteryState *b, bool known, uint64_t now) {
  return known && b->charging ? (int)(now / kStepMs % kRound) : -1;
}

// `d` pixels along the shell from the tip, over the top (side -1) or under the bottom (side 1), to the middle of the
// far end; *ox, *oy point away from the shell.
static void AlongShell(int d, int side, int *x, int *y, int *ox, int *oy) {
  const int half = kBatteryH / 2, mid = kBatteryY + half;
  if (d <= half) { *x = kBatteryX + kBatteryW - 1, *y = mid + side * d, *ox = 1, *oy = 0; return; }
  d -= half;
  if (d < kBatteryW) { *x = kBatteryX + kBatteryW - 1 - d, *y = mid + side * half, *ox = 0, *oy = side; return; }
  d -= kBatteryW - 1;
  *x = kBatteryX, *y = mid + side * (half - d), *ox = -1, *oy = 0;
}

// The energy comes in by the tip, at the right, and goes left (owner).
static void DrawArcs(Surface s, int step) {
  enum { kPath = kBatteryH / 2 + kBatteryW + kBatteryH / 2 };
  const int head = (step % kArcSteps) * (kPath + kArcLen) / (kArcSteps - 1);
  for (int side = -1; side <= 1; side += 2) {
    int x, y, ox, oy;
    for (int i = kArcLen; i >= 0; i--) {
      const int d = head - i;
      if (d < 0 || d >= kPath) continue;
      AlongShell(d, side, &x, &y, &ox, &oy);
      const int off = Noise(step, side, d / 2, 3);
      Dot(s, x + ox * off, y + oy * off, Mix(RGB(255, 255, 255), RGB(70, 150, 255), i * 256 / kArcLen), 256 - i * 24);
    }
    if (head >= kPath || Noise(step, side, 77, 3)) continue;
    AlongShell(head, side, &x, &y, &ox, &oy);   // now and then the head throws a spark
    for (int i = 1; i <= 4; i++) {
      const int j = Noise(step, side, i, 3) - 1;
      Dot(s, x + ox * i + (oy ? j : 0), y + oy * i + (ox ? j : 0), RGB(190, 230, 255), 256 - i * 44);
    }
  }
}

static void DrawBolt(Surface s, int step) {
  enum { kIn = kBatteryW - 2 };
  const int k = step % kBoltSteps;
  if (k > 4) return;
  const int from = k < 3 ? 0 : (k - 2) * 7, to = k < 2 ? (k + 1) * 8 : kIn;   // columns from the tip
  int y = kBatteryY + kBatteryH / 2;
  for (int i = 0; i < to && i < kIn; i++) {
    const int x = kBatteryX + kBatteryW - 2 - i;
    if (i % 3 == 2) y = kBatteryY + 2 + Noise(step / kBoltSteps * 2 + k / 2, i, 5, 9);
    if (i < from) continue;
    Dot(s, x, y, RGB(150, 215, 255), 190);
    Dot(s, x, y + (Noise(step, i, 9, 2) ? 1 : -1), RGB(60, 120, 255), 130);
  }
}

void UiBattery_Draw(Surface s, const BatteryState *b, bool known, int step) {
  const int x = kBatteryX, y = kBatteryY, w = kBatteryW, h = kBatteryH;
  const uint32_t inside = RGB(20, 22, 34);
  uint32_t frame = RGB(120, 132, 158);
  if (step >= 0) {   // lit, and it breathes a little
    const int p = step % 12;
    frame = Mix(RGB(90, 150, 230), RGB(170, 225, 255), (p < 6 ? p : 12 - p) * 256 / 6);
  }
  UiFillRect(s, x + 1, y, w - 2, h, frame);
  UiFillRect(s, x, y + 1, w, h - 2, frame);
  UiFillRect(s, x + w, y + 4, 2, 5, frame);
  UiFillRect(s, x + 1, y + 1, w - 2, h - 2, inside);
  if (!known) {
    UiFillRect(s, x + 8, y + 6, 7, 1, RGB(58, 66, 84));
    return;
  }
  const int share = b->percent >= 0 ? b->percent : b->level * 20;
  uint32_t fill = step >= 0 ? RGB(70, 150, 240) : share <= 15 ? RGB(230, 80, 60) : share <= 35 ? RGB(235, 190, 70) : RGB(110, 205, 130);
  fill = Mix(fill, RGB(0, 0, 0), 115);   // darker, so the white number reads on it
  UiFillRect(s, x + 1, y + 1, (share * (w - 2) + 50) / 100, h - 2, fill);
  if (step >= 0) DrawBolt(s, step), DrawArcs(s, step);
  if (b->percent < 0) return;
  char num[12];
  snprintf(num, sizeof(num), "%d", b->percent);
  const int tx = x + (w - UiTextWidth(num, 1) + 1) / 2, ty = y + 3;
  if (step >= 0)   // a dark edge, so the bolt behind does not eat the number
    for (int i = 0; i < 4; i++) UiDrawText(s, tx + (i == 0) - (i == 1), ty + (i == 2) - (i == 3), 1, RGB(10, 30, 80), num);
  UiDrawText(s, tx, ty, 1, RGB(255, 255, 255), num);
}
